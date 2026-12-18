# RISKLENS — Arquitectura

## 1. Resumen

RISKLENS es una aplicación C++20 sin framework HTTP externo, organizada en capas con dependencias dirigidas hacia el dominio:

```text
main ──► config ──► domain
  │
  ├──► demo ──► service ──► rules ──► domain
  │                │
  │                ├──► repository ──► domain
  │                └──► crypto
  │
  └──► http ──► api ──► service
                   └──► http (tipos de petición/respuesta)
```

- `main` elige el modo, construye las dependencias y traduce errores a códigos de salida.
- `config` analiza la línea de comandos y valida umbrales, puntos y ventanas.
- `rules` es un motor puro: recibe la petición y un `CustomerHistory` ya calculado.
- `repository` concentra el almacén en memoria o en fichero JSON.
- `service` orquesta idempotencia, historial, creación, consultas y salud.
- `api` traduce HTTP a llamadas de servicio, valida el cuerpo y serializa respuestas.
- `http` implementa un servidor HTTP/1.1 mínimo sobre sockets.
- `demo` recorre los servicios sin abrir puertos.
- `domain` contiene los registros, la decisión y los patrones de validación.

## 2. Componentes

| Componente | Responsabilidad |
|---|---|
| `main.cpp` | Punto de entrada. Gestiona `--help`/`--version`, analiza opciones, crea almacén/servicio/router/servidor o la demo, imprime el arranque y devuelve `0` o `12`. |
| `config.cpp` | `parse_cli`, `validate_config`, `format_duration_iso` y `usage_text`. Acepta opciones separadas o inline y acumula errores de validación. |
| `rules.cpp` | `RiskRuleEngine`: evalúa las cinco reglas en orden fijo, suma puntos, aplica tope 100 y decide. Constantes públicas con los códigos de regla. |
| `crypto.cpp` | SHA-256 propio, `payload_hash` canónico y `validate_idempotency_key`. |
| `repository.cpp` | `EvaluationStore` con `std::mutex`: inserción, búsqueda por id y por clave, listado reciente, contadores por cliente/ventana/decisión, carga y guardado JSON atómico. |
| `service.cpp` | `EvaluationService` (validación de clave, hash, replay/conflicto, historial, evaluación, inserción), `RandomIdGenerator`, `SequentialIdGenerator`, `build_health` y `truncate_to_seconds`. |
| `api.cpp` | `parse_evaluation_request`, formateo de instantes, serializadores JSON y `ApiRouter` con todos los endpoints y el sobre de error. |
| `http.cpp` | `HttpServer`: enlace, aceptación, lectura de una petición, análisis de método/ruta/cabeceras/cuerpo, límites y respuesta. |
| `demo.cpp` | `DemoRunner`: recorrido determinista de 10 pasos y resumen de salud. |
| `domain.hpp` / `domain.cpp` | `EvaluationRequest`, `EvaluationRecord`, `RuleHit`, `RuleEvaluation`, `CustomerHistory`, `Decision`, `to_string`/`parse_decision` y patrones. |
| `errors.hpp` | `ApiException` con estado HTTP, código y mensaje, y constructores para los errores de dominio. |
| `demo.hpp` | Interfaz de `DemoRunner`. |

## 3. Flujo de una evaluación

```text
POST /evaluations
  ├─ HttpServer lee la petición (límites 64 KiB / 1 MiB) ──► 400/413 INVALID_HTTP_REQUEST / PAYLOAD_TOO_LARGE
  ├─ ApiRouter comprueba Content-Type ──────────────────────► 415 UNSUPPORTED_MEDIA_TYPE
  ├─ parse_evaluation_request
  │    ├─ JSON mal formado / tipo / propiedad desconocida ──► 422 INVALID_REQUEST_BODY
  │    └─ campos inválidos ─────────────────────────────────► 422 VALIDATION_FAILED
  ├─ EvaluationService::create
  │    1. validate_idempotency_key(header) ─────────────────► 422 INVALID_IDEMPOTENCY_KEY
  │    2. payload_hash(request)
  │    3. store.findByIdempotencyKey(key) si hay clave
  │         ├─ existe y hash igual ────────────────────────► 200 replayed=true
  │         └─ existe y hash distinto ─────────────────────► 409 IDEMPOTENCY_KEY_REUSED
  │    4. createdAt = truncate_to_seconds(clock())
  │    5. historial: countAllByCustomer, countByCustomerSince, countDeclinesByCustomerSince
  │    6. RiskRuleEngine::evaluate(request, history)
  │    7. id = idGenerator(); construir EvaluationRecord
  │    8. store.insert(record)
  │         └─ DuplicateKeyError con clave → releer y replay/conflicto
  │    9. devolver EvaluationResult{record, replayed=false}
  └─ 201 Created + Location /evaluations/{id}
```

## 4. Decisiones de diseño

### 4.1 Reglas puras y siempre completas

`RiskRuleEngine` no depende de almacenes, reloj ni HTTP. Recibe la petición y un `CustomerHistory` inmutable con los tres contadores ya calculados. Así:

- Las reglas se prueban de forma aislada con casos límite exactos (umbrales inclusivos, puntos configurables, tope 100).
- No hay cortocircuito: todas las reglas se evalúan siempre y `ruleHits` explica la puntuación completa en orden fijo.
- Cambiar `RuleSettings` cambia el comportamiento sin tocar el código.

### 4.2 Historial antes de insertar

`EvaluationService::create` consulta los contadores antes de construir e insertar el registro. El historial siempre excluye la evaluación actual y no requiere consultas sobre filas ya insertadas. Las ventanas usan `createdAtMillis >= now - window` con `now` truncado a segundos, por lo que la frontera es inclusiva y reproducible.

### 4.3 Idempotencia y concurrencia

- La búsqueda por clave y la inserción usan el mismo almacén protegido por mutex.
- La clave es única: `EvaluationStore::insert` recorre los registros y lanza `DuplicateKeyError` si el id o la clave ya existen.
- Si dos peticiones con la misma clave compiten, una inserta y la otra recibe `DuplicateKeyError`; el servicio la captura, relee la clave y responde con replay o conflicto según el hash.
- El replay devuelve el registro almacenado sin volver a evaluar reglas ni insertar filas; `replayed` es el único campo que cambia.

### 4.4 Persistencia

- El snapshot tiene `formatVersion`, `nextSeq` y `evaluations`; cada evaluación incluye `seq`, todos los campos del pago, `idempotencyKey` (o `null`), `payloadHash`, `score`, `decision`, `rulesVersion`, `createdAtMillis` y `ruleHits`.
- `nextSeq` se recupera como `max(nextSeq guardado, máximo seq + 1)`, lo que tolera ficheros editados o truncados.
- La escritura es atómica a nivel de fichero: se escribe `<store>.tmp`, se fuerza `flush` y se renombra sobre el destino. En Windows, si el destino existe, se elimina antes de reintentar el renombrado.
- Si el guardado falla, la inserción se deshace en memoria (`pop_back` y decremento de `nextSeq_`) y el error se propaga; el router lo convierte en `500`.
- El listado ordena por `createdAtMillis` descendente y `seq` descendente; los contadores recorren el vector en memoria.

### 4.5 Tiempo e identificadores inyectables

- `ClockFn` y `IdGeneratorFn` son `std::function`; el servidor usa `system_clock_millis` y `RandomIdGenerator`, y la demo usa `demo_clock_millis` y `SequentialIdGenerator`.
- Las pruebas inyectan un reloj mutable para mover el instante entre peticiones y comprobar las fronteras de 24 horas.
- `RandomIdGenerator` protege el motor `std::mt19937_64` con un mutex; `SequentialIdGenerator` usa un `std::atomic`.
- `truncate_to_seconds` implementa el truncamiento hacia abajo también para instantes negativos.

### 4.6 Errores estables

- `ApiException` lleva estado HTTP, código y mensaje; `ApiRouter` lo serializa en el sobre común.
- Los errores de validación se ordenan y unen para que el mensaje sea determinista.
- Los errores no controlados se responden como `500 INTERNAL_ERROR` sin detalles internos.
- El servidor HTTP usa códigos estables para sus propios fallos (`INVALID_HTTP_REQUEST`, `PAYLOAD_TOO_LARGE`) y siempre responde JSON.

### 4.7 Servidor HTTP propio

No se usa un framework HTTP para mantener el proyecto autocontenido y portable:

- Winsock en Windows (`ws2_32`) y sockets POSIX en el resto, con inicialización y limpieza de Winsock en el ciclo de vida de `HttpServer`.
- Una petición por conexión y `Connection: close`: suficiente para una API de demostración y mucho más simple de razonar.
- Cada conexión se atiende en un hilo `std::thread` separado; el router y el almacén son seguros entre hilos.
- Límites fijos para evitar consumos ilimitados: 64 KiB de cabecera y 1 MiB de cuerpo.
- El análisis HTTP es deliberadamente estricto: método, ruta, versión, cabeceras y `Content-Length`; no admite `chunked` ni `keep-alive`.

### 4.8 Demo determinista sin HTTP

- La demo construye un almacén en memoria y un servicio con reloj fijo; no arranca el servidor ni escribe el snapshot.
- `SequentialIdGenerator` produce `evl_000000000000000000000001`..`000008`, de modo que la salida es reproducible byte a byte.
- `DemoRunner` llama a los servicios directamente; los códigos y validaciones HTTP se cubren en las pruebas de API y HTTP y en la prueba manual con `curl`.

## 5. Construcción y dependencias

- CMake 3.20+ con C++20 (`CMAKE_CXX_STANDARD 20`, sin extensiones del compilador).
- Biblioteca estática `risklens_core` con todos los módulos salvo `main.cpp`; ejecutable `risklens`; ejecutable de pruebas `risklens_tests`.
- Dependencias vendorizadas en `third_party/`: doctest 2.4.11 y nlohmann/json 3.11.3, incluidas como directorios `SYSTEM` para no activar avisos de terceros.
- `find_package(Threads REQUIRED)` y `ws2_32` en Windows.
- Avisos: `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` en la biblioteca y `-Wall -Wextra -Wpedantic -Werror` en el ejecutable y las pruebas; MSVC usa `/W4 /WX /utf-8`.
- `RISKLENS_ENABLE_COVERAGE=ON` añade `--coverage -O0 -g` y enlaza con `--coverage` (solo GNU).

## 6. Pruebas

| Fichero | Casos | Enfoque |
|---|---:|---|
| `test_rules.cpp` | 11 | `ALLOW` sin hits, cada regla en su umbral inclusivo y por debajo, orden fijo, tope 100, configuración personalizada, umbral de cliente nuevo y fronteras 30/70. |
| `test_crypto.cpp` | 5 | Vectores SHA-256 estándar (vacío, `abc`, el zorro, 1 M de `a`), hash canónico estable y sensible a cada campo, y validación de claves. |
| `test_config.cpp` | 9 | Valores por defecto, versión de reglas, rangos, orden de umbrales, ventanas positivas, formato ISO-8601 y análisis de la CLI (modos, valores inline/separados y errores). |
| `test_repository.cpp` | 8 | Secuencias, duplicados, contadores, orden y filtros del listado, persistencia y recarga, snapshots corruptos, recuperación de `nextSeq` y rollback si falla la escritura. |
| `test_service.cpp` | 16 | Creación `ALLOW`, `REVIEW`, `DECLINE`, velocidad, replay/conflicto, validación previa al almacén, claves distintas, concurrencia, fronteras de 24 h, cliente recurrente, ventanas enormes, versión de reglas, listado y salud. |
| `test_api.cpp` | 14 | Análisis del cuerpo, formato de instantes, serializadores, creación/consulta, 404, idempotencia, 405 con `Allow`, 404 de ruta, listado y parámetros, salud y `500`. |
| `test_http.cpp` | 5 | API real sobre loopback, cuerpos en varios fragmentos, peticiones mal formadas, fallos del handler y errores de enlace/frases de estado. |
| `test_demo.cpp` | 3 | Diez pasos y contadores, repetibilidad byte a byte y configuración personalizada. |

Infraestructura de pruebas:

- `tests/test_support.hpp`: `TempDir` para ficheros temporales, `epoch_millis` y `base_millis` para construir instantes.
- Reloj mutable (`std::function`) para mover el tiempo entre peticiones.
- Servidor HTTP real en el puerto `0` para probar el recorrido completo de red sin depender de un puerto fijo.
- Resultado local: 71 casos y 3631 aserciones superadas; cobertura 1248/1298 líneas (96,1 %), 1619/1804 ramas (89,7 %) y 116/116 funciones (100 %).

## 7. Scripts e integración continua

- `build.sh`: configura CMake (generador del sistema o `CMAKE_GENERATOR`), compila en `Release` y genera `build/risklens` y `build/risklens_tests`.
- `check.sh`: configura `build-coverage` en `Debug` con `RISKLENS_ENABLE_COVERAGE=ON`, ejecuta `ctest` y aplica gcovr con umbrales del 90 % en líneas y 85 % en ramas; genera `coverage.txt`, `coverage.xml` y `coverage.html`.
- `run.sh`: ejecuta `build/risklens demo` y construye el binario si falta.
- `Makefile`: `build`, `check`, `run`, `serve` y `clean`.
- `.github/workflows/risklens-ci.yml`: `ubuntu-latest`, `actions/checkout@v4`, instalación de Ninja y gcovr, `bash ./build.sh` y `bash ./check.sh` en `RISKLENS`, con filtros de ruta `RISKLENS/**` y el propio workflow. No se ha ejecutado en GitHub desde este entorno; la verificación local fue en Windows.

## 8. Limitaciones de diseño

- Almacén JSON local para un único proceso; sin migraciones versionadas (el esquema es fijo) ni bloqueo entre procesos.
- Sin autenticación, TLS, cuotas ni rate limiting.
- `/health` no comprueba dependencias externas (no las hay) ni la integridad del fichero más allá de la carga inicial.
- La versión de reglas es manual; no se deriva de la configuración.
- El listado no tiene paginación por cursor.
- El servidor HTTP no implementa `keep-alive`, `chunked`, compresión ni HTTP/2.
- La demo no pasa por la capa HTTP: los códigos y validaciones HTTP se cubren en las pruebas de API/HTTP y en la prueba manual con `curl` sobre el servidor real.
