# RISKLENS

**[Read this documentation in English](README.en.md)**

**API REST de decisiones de riesgo de pagos con C++20, motor de reglas determinista, idempotencia y persistencia local en JSON**

RISKLENS evalúa cada pago ficticio contra cinco reglas de riesgo configurables (importe alto, operación transfronteriza, cliente nuevo con importe alto, velocidad de evaluaciones en 24 horas y rechazo previo reciente), calcula una puntuación de 0 a 100, devuelve `ALLOW`, `REVIEW` o `DECLINE` con el detalle ordenado de cada regla activada y guarda la evaluación y su historial. Expone una API HTTP/1.1, una demo determinista por consola y contadores de salud.

> Proyecto educativo de portfolio. Usa datos ficticios, no es un motor antifraude real, no incluye autenticación, TLS ni alta disponibilidad y no debe usarse en producción sin controles adicionales.

## Funcionalidad

- API REST en C++20 sin framework HTTP externo: servidor HTTP/1.1 propio sobre sockets (Winsock en Windows, POSIX en el resto) con `POST /evaluations`, `GET /evaluations/{id}`, `GET /evaluations` y `GET /health`.
- Motor de reglas puro y ordenado: las cinco reglas se evalúan siempre (sin cortocircuito) y las reglas activadas se devuelven en orden fijo.
- Puntuación configurable con tope en 100 y umbrales de decisión: `score >= 70` → `DECLINE`, `score >= 30` → `REVIEW`, en otro caso `ALLOW`.
- Idempotencia opcional mediante cabecera `Idempotency-Key`: misma clave y mismo pago → `200` con `replayed: true` y la evaluación almacenada; misma clave y pago distinto → `409 IDEMPOTENCY_KEY_REUSED`; sin clave o con claves distintas → nueva evaluación.
- Validación estricta del cuerpo JSON: campos obligatorios, patrones, `amountMinor >= 1` y rechazo de propiedades desconocidas.
- Sobre de error uniforme `{"error":{"code","message"}}` con códigos estables y estados `400`, `404`, `405`, `409`, `415`, `422` y `500`.
- Persistencia local en un único fichero JSON con escritura atómica (fichero temporal y reemplazo) e índices en memoria por identificador, clave de idempotencia, cliente y decisión.
- Reloj inyectable: reloj del sistema en el servidor y reloj fijo en la demo para que la salida sea reproducible.
- Demo determinista `risklens demo`: sin servidor, con almacén en memoria, reloj fijo `2026-01-15T10:00:00Z` e identificadores secuenciales; imprime 10 pasos y el estado de `/health`, y termina con código `0`.
- Scripts `build.sh`, `check.sh`, `run.sh`, `Makefile`, datos ficticios de ejemplo y puertas de calidad con doctest y gcovr.

## Requisitos y ejecución

Requiere CMake 3.20 o superior, un compilador C++20 con hilos (probado con g++ 13.1.0 de MinGW-w64) y, para `check.sh`, `gcovr` 8.9. Verificado localmente en Windows con CMake 3.31.6, Ninja 1.12.1, g++ 13.1.0, doctest 2.4.11 y gcovr 8.9. Desde este directorio:

```bash
./build.sh
./run.sh
./check.sh
```

- `./build.sh` configura CMake (generador del sistema o `CMAKE_GENERATOR` si se define), compila en `Release` y genera `build/risklens` (`build/risklens.exe` en Windows) y `build/risklens_tests`.
- `./run.sh` ejecuta la demo determinista y devuelve `0`.
- `./check.sh` compila una segunda configuración instrumentada en `build-coverage`, ejecuta la suite doctest y aplica gcovr con umbrales del 90 % en líneas y del 85 % en ramas; genera `coverage.txt`, `coverage.xml` y `coverage.html` dentro de `build-coverage/`.

Objetivos de `Makefile`:

```bash
make build
make check
make run
make serve
make clean
```

`make serve` compila si hace falta y arranca la API en `http://127.0.0.1:8080` con el almacén `output/risklens-store.json`. Si el binario no existe, `./run.sh` lo construye antes. Los datos de ejemplo están en `data/sample_payments.json`.

## Inicio rápido

### Demo determinista

```bash
./run.sh
# equivalente a:
./build/risklens demo
```

La demo usa un almacén en memoria, reloj fijo `2026-01-15T10:00:00Z` e identificadores secuenciales `evl_000000000000000000000001`, ...; invoca directamente a los servicios, sin abrir puertos ni escribir ficheros. Salida verificada:

```text
RISKLENS deterministic demo
===========================
Profile: demo (web server disabled, in-memory store, fixed clock 2026-01-15T10:00:00Z, sequential ids)

[01] allow: low-value domestic payment            -> 201 ALLOW   score=0   hits=none id=evl_000000000000000000000001
[02] velocity seed 1                              -> 201 ALLOW   score=0   hits=none id=evl_000000000000000000000002
[03] velocity seed 2                              -> 201 ALLOW   score=0   hits=none id=evl_000000000000000000000003
[04] velocity seed 3                              -> 201 ALLOW   score=0   hits=none id=evl_000000000000000000000004
[05] velocity trigger: 4th payment in 24h window  -> 201 REVIEW  score=50  hits=HIGH_AMOUNT+VELOCITY_24H id=evl_000000000000000000000005
[06] new customer + high amount + cross-border    -> 201 REVIEW  score=45  hits=CROSS_BORDER+NEW_CUSTOMER_HIGH_AMOUNT id=evl_000000000000000000000006
[07] replay: same Idempotency-Key and payload     -> 200 REVIEW  score=45  hits=CROSS_BORDER+NEW_CUSTOMER_HIGH_AMOUNT id=evl_000000000000000000000006 replayed=true
[08] reuse Idempotency-Key with different amount  -> 409 IDEMPOTENCY_KEY_REUSED
[09] decline: new customer + high amount + cross-border -> 201 DECLINE score=75  hits=HIGH_AMOUNT+CROSS_BORDER+NEW_CUSTOMER_HIGH_AMOUNT id=evl_000000000000000000000007
[10] prior-decline review: cross-border after decline -> 201 REVIEW  score=35  hits=CROSS_BORDER+PRIOR_DECLINE_24H id=evl_000000000000000000000008

[health] status=UP version=1.0.0 rulesVersion=1 counts=ALLOW:4 REVIEW:3 DECLINE:1 total:8
Demo completed successfully.
```

Pasos que ilustra: pago doméstico de bajo importe (`ALLOW`, 0 puntos); tres pagos semilla para un cliente; cuarto pago de 100 000 unidades que activa `HIGH_AMOUNT` (+30) y `VELOCITY_24H` (+20) → `REVIEW` con 50; cliente nuevo con 60 000 y país de tarjeta distinto al de IP → `REVIEW` con 45 (`CROSS_BORDER` + `NEW_CUSTOMER_HIGH_AMOUNT`); replay de la misma clave con `replayed=true`; reutilización de la clave con otro importe → `409`; cliente nuevo con 150 000 USD y países distintos → `DECLINE` con 75; y una operación transfronteriza de 1 000 tras el rechazo → `REVIEW` con 35 (`CROSS_BORDER` + `PRIOR_DECLINE_24H`). Las 8 evaluaciones persistidas quedan en `ALLOW:4 REVIEW:3 DECLINE:1`.

Si la demo falla (por ejemplo, con una configuración inválida como `demo --decline-threshold 10`), el error se escribe en `stderr` como `error: <causa>` y el proceso termina con código `12`.

### Servidor HTTP

```bash
# API en http://127.0.0.1:8080 con el almacén output/risklens-store.json
./build/risklens

# Otro puerto, otra interfaz y otro fichero de almacén
./build/risklens serve --host=0.0.0.0 --port=18080 --store=output/local-store.json

# Puerto efímero elegido por el sistema operativo (se imprime al arrancar)
./build/risklens serve --port=0
```

Al arrancar, el servidor imprime `RISKLENS API listening on http://<host>:<puerto> (store: <ruta>)` y atiende peticiones hasta que el proceso se interrumpe. El puerto `0` permite elegir un puerto libre, útil para pruebas manuales.

### Recorrido con `curl`

```bash
BASE=http://localhost:8080

# 1. Estado y contadores
curl -s "$BASE/health"

# 2. Crear una evaluación con clave de idempotencia (201, Location: /evaluations/evl_...)
curl -s -i -X POST "$BASE/evaluations" \
  -H 'Content-Type: application/json' \
  -H 'Idempotency-Key: sample-review-1' \
  -d '{"customerId":"CUST-1002","merchantId":"MER-2002","amountMinor":60000,"currency":"EUR","cardCountry":"DE","ipCountry":"FR"}'

# 3. Repetir la misma petición: 200 con replayed=true y el mismo id
curl -s -X POST "$BASE/evaluations" \
  -H 'Content-Type: application/json' \
  -H 'Idempotency-Key: sample-review-1' \
  -d '{"customerId":"CUST-1002","merchantId":"MER-2002","amountMinor":60000,"currency":"EUR","cardCountry":"DE","ipCountry":"FR"}'

# 4. Consultar y listar
curl -s "$BASE/evaluations/<id>"
curl -s "$BASE/evaluations?decision=REVIEW&limit=10"
curl -s "$BASE/evaluations?customerId=CUST-1002"
```

Se puede probar el servidor real con los cuerpos ficticios de `data/sample_payments.json`.

## Reglas de riesgo

Cada pago se evalúa siempre contra las cinco reglas en este orden. Una regla que se cumple añade sus puntos y una entrada a `ruleHits`; las reglas que no se cumplen no añaden nada.

| Orden | Código | Puntos por defecto | Condición (valores por defecto) |
|---:|---|---:|---|
| 1 | `HIGH_AMOUNT` | 30 | `amountMinor >= 100000` |
| 2 | `CROSS_BORDER` | 20 | `cardCountry != ipCountry` |
| 3 | `NEW_CUSTOMER_HIGH_AMOUNT` | 25 | Sin evaluaciones previas del cliente (histórico completo) y `amountMinor >= 50000` |
| 4 | `VELOCITY_24H` | 20 | Al menos 3 evaluaciones previas del cliente con `createdAt >= ahora - 24h` |
| 5 | `PRIOR_DECLINE_24H` | 15 | Al menos 1 evaluación previa `DECLINE` del cliente con `createdAt >= ahora - 24h` |

- `rawScore` es la suma de los puntos de las reglas activadas; `score = min(100, rawScore)`.
- Decisión: `score >= declineThreshold` (70) → `DECLINE`; `score >= reviewThreshold` (30) → `REVIEW`; en otro caso `ALLOW`.
- El historial se calcula **antes** de insertar la evaluación actual: la propia evaluación nunca cuenta como previa.
- `NEW_CUSTOMER_HIGH_AMOUNT` usa el total histórico de evaluaciones previas del cliente, aunque hayan pasado días. Las reglas de ventana (`VELOCITY_24H` y `PRIOR_DECLINE_24H`) solo cuentan evaluaciones con `createdAt >= ahora - ventana` (frontera inclusiva: justo en el límite de 24 h cuenta; un segundo después ya no).
- Las marcas de tiempo se truncan a segundos antes de persistir y comparar.
- Las descripciones de `ruleHits` son deterministas:
  - `HIGH_AMOUNT`: `Amount <importe> is at or above the high-amount threshold <umbral>.`
  - `CROSS_BORDER`: `Card country <tarjeta> differs from IP country <ip>.`
  - `NEW_CUSTOMER_HIGH_AMOUNT`: `No prior evaluations for customer and amount <importe> is at or above <umbral>.`
  - `VELOCITY_24H`: `Customer has <n> prior evaluations within <ventana> (threshold <umbral>).`
  - `PRIOR_DECLINE_24H`: `Customer has <n> prior DECLINE evaluations within <ventana> (threshold <umbral>).`

Las ventanas se formatean como duraciones ISO-8601 (`PT24H` para 86 400 segundos). Ejemplos con la configuración por defecto: pago doméstico de 2500 de un cliente conocido → `ALLOW` 0; pago de 2500 con tarjeta `DE` e IP `FR` → `ALLOW` 20; primer pago de un cliente por 60 000 y países distintos → `REVIEW` 45; primer pago de un cliente por 150 000 con países distintos → `DECLINE` 75; pago de 1000 de un cliente con un `DECLINE` previo en 24 h y países distintos → `REVIEW` 35.

## API HTTP

Todas las peticiones y respuestas usan JSON (`application/json`) salvo los errores de contenido no soportado. Las marcas de tiempo son cadenas ISO-8601 UTC con precisión de segundos (por ejemplo `2026-01-15T10:00:00Z`). Los errores usan el sobre `{"error":{"code":"...","message":"..."}}`.

| Método y ruta | Descripción | Respuestas |
|---|---|---|
| `POST /evaluations` | Evalúa un pago. Cuerpo JSON con `customerId`, `merchantId`, `amountMinor`, `currency`, `cardCountry`, `ipCountry`. Cabecera opcional `Idempotency-Key`. | `201` nueva (con `Location: /evaluations/{id}`), `200` replay (`replayed: true`, sin `Location`), `409` clave reutilizada con otro pago, `415` contenido no JSON, `422` validación, cuerpo o clave inválidos |
| `GET /evaluations/{id}` | Obtiene una evaluación persistida. | `200`, `404 EVALUATION_NOT_FOUND` |
| `GET /evaluations?decision=&customerId=&limit=50` | Lista evaluaciones de la más reciente a la más antigua. `decision` exacta (`ALLOW`, `REVIEW`, `DECLINE`), `customerId` con el patrón de identificador, `limit` entre 1 y 200. | `200` con `{"items":[...],"count":n}`, `400 INVALID_QUERY_PARAMETER` |
| `GET /health` | Estado, versión, versión de reglas y contadores por decisión. | `200` |

El servidor acepta una petición por conexión y responde siempre con `Connection: close`, `Content-Length` y `Content-Type: application/json`. Los límites son 64 KiB para la cabecera y 1 MiB para el cuerpo; superarlos o enviar una petición HTTP mal formada produce un error JSON (`INVALID_HTTP_REQUEST` o `PAYLOAD_TOO_LARGE`).

### Petición de evaluación

```json
{
  "customerId": "CUST-1002",
  "merchantId": "MER-2002",
  "amountMinor": 60000,
  "currency": "EUR",
  "cardCountry": "DE",
  "ipCountry": "FR"
}
```

| Campo | Tipo | Validación | Mensaje de error |
|---|---|---|---|
| `customerId` | string | Obligatorio; `^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$` | `must not be null` / `must match ^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$ (1-40 characters)` |
| `merchantId` | string | Obligatorio; mismo patrón | igual que `customerId` |
| `amountMinor` | entero | Obligatorio; `>= 1` | `must not be null` / `must be greater than or equal to 1` |
| `currency` | string | Obligatorio; `^[A-Z]{3}$` | `must not be null` / `must match ^[A-Z]{3}$ (three uppercase letters)` |
| `cardCountry` | string | Obligatorio; `^[A-Z]{2}$` | `must not be null` / `must match ^[A-Z]{2}$ (two uppercase letters)` |
| `ipCountry` | string | Obligatorio; `^[A-Z]{2}$` | igual que `cardCountry` |

- Las propiedades desconocidas se rechazan.
- Un JSON mal formado, vacío, `null`, un array, un tipo incorrecto (por ejemplo `amountMinor: "abc"`) o un número fuera del rango de entero de 64 bits produce `422 INVALID_REQUEST_BODY` con el mensaje `Request body must be a valid JSON evaluation matching the schema without unknown fields.`
- Los errores de campos se ordenan por nombre de campo y se unen con `"; "` con el formato `campo: mensaje`. Ejemplo con todos los campos mal: `amountMinor: must be greater than or equal to 1; cardCountry: must match ^[A-Z]{2}$ (two uppercase letters); currency: ...; customerId: ...; ipCountry: ...; merchantId: ...`.
- Un `Content-Type` distinto de `application/json` (el parámetro `charset` se ignora) produce `415 UNSUPPORTED_MEDIA_TYPE` con `Content-Type must be application/json.`

### Respuesta de evaluación

```json
{
  "id": "evl_000000000000000000000006",
  "customerId": "CUST-DEMO-CROSS",
  "merchantId": "MER-3001",
  "amountMinor": 60000,
  "currency": "EUR",
  "cardCountry": "DE",
  "ipCountry": "FR",
  "score": 45,
  "decision": "REVIEW",
  "rulesVersion": "1",
  "createdAt": "2026-01-15T10:00:00Z",
  "ruleHits": [
    {
      "code": "CROSS_BORDER",
      "points": 20,
      "description": "Card country DE differs from IP country FR."
    },
    {
      "code": "NEW_CUSTOMER_HIGH_AMOUNT",
      "points": 25,
      "description": "No prior evaluations for customer and amount 60000 is at or above 50000."
    }
  ],
  "replayed": false
}
```

- `id`: `evl_` seguido de 24 caracteres hexadecimales en minúscula. En ejecución normal se generan con `std::mt19937_64` sembrado con `std::random_device`; en la demo, de forma secuencial desde `evl_000000000000000000000001`.
- `ruleHits`: solo las reglas activadas, en el orden fijo de la tabla de reglas.
- `replayed`: `false` en creaciones, consultas individuales y listados; `true` solo en la respuesta `200` de un replay idempotente.
- `GET /evaluations` devuelve `{"items":[<evaluación>, ...],"count":<n>}`, ordenado por `createdAt` descendente y, a igualdad de instante, por secuencia de inserción descendente (la última creada primero). `count` es el número de elementos devueltos.

### Idempotencia

- La cabecera `Idempotency-Key` es opcional. Si se envía, debe cumplir `^[A-Za-z0-9][A-Za-z0-9_.:-]{0,79}$`: de 1 a 80 caracteres, empieza por letra o dígito y continúa con letras, dígitos, `_`, `.`, `:` o `-`. Una clave vacía o inválida produce `422 INVALID_IDEMPOTENCY_KEY` con el mensaje `Idempotency-Key must match ^[A-Za-z0-9][A-Za-z0-9_.:-]*$ with 1 to 80 characters.`
- El hash del pago es SHA-256 en hexadecimal minúscula de la cadena `customerId|merchantId|amountMinor|currency|cardCountry|ipCountry`. El orden de las propiedades JSON no influye. SHA-256 está implementado en el propio proyecto (`src/crypto.cpp`), sin dependencias criptográficas externas.
- Primera petición con una clave → se crea la evaluación con esa clave (`201`).
- Repetición con la misma clave y el mismo hash → `200`, se devuelve la evaluación almacenada (mismo `id`, `createdAt`, `score`, `decision`, `ruleHits`) con `replayed: true`; no se inserta ningún registro.
- Repetición con la misma clave y otro hash → `409 IDEMPOTENCY_KEY_REUSED` con `Idempotency-Key was already used with a different payload.`
- Sin cabecera, o con claves distintas, cada petición crea una evaluación nueva.
- La clave es única en el almacén. Si dos peticiones concurrentes con la misma clave llegan a la inserción, una gana y la otra relee la clave y aplica la misma lógica de replay o conflicto según el hash.

### Salud

`GET /health` devuelve:

```json
{
  "status": "UP",
  "version": "1.0.0",
  "rulesVersion": "1",
  "counts": {"ALLOW": 0, "REVIEW": 0, "DECLINE": 0, "total": 0}
}
```

`version` es la constante de compilación `1.0.0`; `rulesVersion` sale de `--rules-version`. `counts` se calcula sobre las evaluaciones almacenadas y `counts.total` es la suma de los contadores de decisión.

### Errores

| HTTP | `error.code` | Cuándo |
|---:|---|---|
| `400` | `INVALID_QUERY_PARAMETER` | `decision` fuera de `ALLOW`/`REVIEW`/`DECLINE`, `customerId` no cumple el patrón, `limit` fuera de 1–200 o no numérico |
| `404` | `EVALUATION_NOT_FOUND` | `GET /evaluations/{id}` con un id inexistente (`Evaluation '<id>' was not found.`) |
| `404` | `NOT_FOUND` | Ruta desconocida (`Resource not found.`) |
| `405` | `METHOD_NOT_ALLOWED` | Método HTTP no admitido para la ruta (`HTTP method is not supported for this resource.`); incluye cabecera `Allow` |
| `409` | `IDEMPOTENCY_KEY_REUSED` | Clave de idempotencia ya usada con otro pago |
| `415` | `UNSUPPORTED_MEDIA_TYPE` | `POST /evaluations` con `Content-Type` distinto de `application/json` |
| `422` | `VALIDATION_FAILED` | Campos del cuerpo inválidos; mensajes ordenados y unidos con `"; "` |
| `422` | `INVALID_REQUEST_BODY` | JSON mal formado, vacío, `null`, tipo incorrecto o propiedad desconocida |
| `422` | `INVALID_IDEMPOTENCY_KEY` | Cabecera `Idempotency-Key` con formato inválido |
| `500` | `INTERNAL_ERROR` | Excepción no controlada (`Unexpected server error.`) |

Mensajes concretos de parámetros: `decision must be one of ALLOW, REVIEW, DECLINE.`, `limit must be between 1 and 200.`, `customerId must match ^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$ (1-40 characters).` e `Invalid value for query parameter 'limit'.` cuando `limit` no es un entero. En una URL, `+` se decodifica como espacio, así que un límite positivo debe enviarse como `limit=5` o `limit=%2B5`.

## Configuración

La configuración se pasa por línea de comandos y se valida al arrancar; una configuración inválida escribe `error: <mensaje>` en `stderr` y termina con código `12`. Las opciones aceptan `--opcion valor` y `--opcion=valor`.

| Opción | Por defecto | Restricciones | Uso |
|---|---|---|---|
| `--host=HOST` | `127.0.0.1` | Solo `serve` | Interfaz de escucha. |
| `--port=PORT` | `8080` | `0`–`65535`, solo `serve`; `0` elige un puerto libre | Puerto HTTP. |
| `--store=FILE` | `output/risklens-store.json` | Solo `serve` | Fichero JSON de persistencia. |
| `--rules-version=VERSION` | `1` | No vacío, máximo 20 caracteres | Se guarda en cada evaluación y se muestra en `/health`. |
| `--high-amount-threshold-minor=N` | `100000` | `>= 1` | Umbral de `HIGH_AMOUNT`. |
| `--high-amount-points=N` | `30` | `0`–`100` | Puntos de `HIGH_AMOUNT`. |
| `--cross-border-points=N` | `20` | `0`–`100` | Puntos de `CROSS_BORDER`. |
| `--new-customer-amount-threshold-minor=N` | `50000` | `>= 1` | Umbral de importe de `NEW_CUSTOMER_HIGH_AMOUNT`. |
| `--new-customer-points=N` | `25` | `0`–`100` | Puntos de `NEW_CUSTOMER_HIGH_AMOUNT`. |
| `--velocity-window-seconds=N` | `86400` | Duración positiva en segundos | Ventana de `VELOCITY_24H`. |
| `--velocity-prior-count-threshold=N` | `3` | `>= 1` | Evaluaciones previas en ventana necesarias para `VELOCITY_24H`. |
| `--velocity-points=N` | `20` | `0`–`100` | Puntos de `VELOCITY_24H`. |
| `--prior-decline-window-seconds=N` | `86400` | Duración positiva en segundos | Ventana de `PRIOR_DECLINE_24H`. |
| `--prior-decline-count-threshold=N` | `1` | `>= 1` | Rechazos previos en ventana necesarios para `PRIOR_DECLINE_24H`. |
| `--prior-decline-points=N` | `15` | `0`–`100` | Puntos de `PRIOR_DECLINE_24H`. |
| `--review-threshold=N` | `30` | `1`–`100` | Puntuación mínima para `REVIEW`. |
| `--decline-threshold=N` | `70` | `1`–`100` | Puntuación mínima para `DECLINE`; debe ser `>= review-threshold`. |

Ejemplo:

```bash
./build/risklens serve --port=18080 --store=output/local-store.json \
  --rules-version=2 --review-threshold=40 --decline-threshold=80
```

## Persistencia

El servidor guarda todas las evaluaciones en un único fichero JSON (`--store`, por defecto `output/risklens-store.json`):

```json
{
  "formatVersion": 1,
  "nextSeq": 2,
  "evaluations": [
    {
      "seq": 1,
      "id": "evl_...",
      "customerId": "CUST-1",
      "merchantId": "MER-1",
      "amountMinor": 60000,
      "currency": "EUR",
      "cardCountry": "DE",
      "ipCountry": "FR",
      "idempotencyKey": "sample-review-1",
      "payloadHash": "0bcc296b...",
      "score": 45,
      "decision": "REVIEW",
      "rulesVersion": "1",
      "createdAtMillis": 1768471200000,
      "ruleHits": [
        {"code": "CROSS_BORDER", "points": 20, "description": "..."}
      ]
    }
  ]
}
```

- El fichero se carga al arrancar y se reescribe tras cada inserción correcta mediante un fichero temporal `<store>.tmp` y un reemplazo; si la escritura falla, el registro se descarta de memoria y la petición devuelve `500`.
- Un fichero ilegible o con un esquema inválido impide arrancar (`error: cannot load store: ...`, código `12`). Si el fichero no existe, el almacén empieza vacío y el directorio se crea en la primera escritura.
- El acceso está protegido por un mutex: el servidor atiende cada conexión en un hilo y las lecturas y escrituras son seguras entre hilos.
- El almacén es un fichero local para un único proceso; no hay servidor de base de datos, migraciones versionadas ni coordinación entre varias instancias.

## Datos de ejemplo

- `data/sample_payments.json`: tres pagos ficticios con su `idempotencyKey` y su cuerpo listo para `POST /evaluations`:
  - `sample-allow-1`: `CUST-1001` / `MER-2001`, 2500 EUR, `DE`/`DE` → `ALLOW` 0.
  - `sample-review-1`: `CUST-1002` / `MER-2002`, 60000 EUR, `DE`/`FR` → `REVIEW` 45 (`CROSS_BORDER` + `NEW_CUSTOMER_HIGH_AMOUNT`).
  - `sample-decline-1`: `CUST-1003` / `MER-2003`, 150000 USD, `US`/`NG` → `DECLINE` 75 (`HIGH_AMOUNT` + `CROSS_BORDER` + `NEW_CUSTOMER_HIGH_AMOUNT`).
- `output/`: directorio del almacén por defecto (ignorado por Git salvo `.gitkeep`); la demo no escribe ficheros porque usa un almacén en memoria.

## Estructura

- `include/risklens/`: cabeceras públicas (`domain.hpp`, `config.hpp`, `errors.hpp`, `rules.hpp`, `crypto.hpp`, `repository.hpp`, `service.hpp`, `api.hpp`, `http.hpp`, `demo.hpp`).
- `src/main.cpp`: punto de entrada; gestiona `--help`/`--version`, elige modo `serve` o `demo` y traduce errores a código `12`.
- `src/config.cpp`: análisis de opciones, validación de configuración y formato de duraciones ISO-8601.
- `src/rules.cpp`: `RiskRuleEngine` puro y ordenado con las cinco reglas.
- `src/crypto.cpp`: SHA-256 propio, hash canónico del pago y validación de `Idempotency-Key`.
- `src/repository.cpp`: `EvaluationStore` en memoria o respaldado por JSON, con mutex y escritura atómica.
- `src/service.cpp`: `EvaluationService` (idempotencia, historial, creación y consultas), generadores de identificadores y salud.
- `src/api.cpp`: análisis y validación del cuerpo, serialización de respuestas y `ApiRouter`.
- `src/http.cpp`: servidor HTTP/1.1 propio sobre sockets, análisis de peticiones y respuestas.
- `src/demo.cpp`: recorrido determinista de 10 pasos y salud final.
- `third_party/`: dependencias vendorizadas con sus licencias (`doctest` 2.4.11 y `nlohmann/json` 3.11.3).
- `tests/`: suite doctest (`test_rules.cpp`, `test_crypto.cpp`, `test_config.cpp`, `test_repository.cpp`, `test_service.cpp`, `test_api.cpp`, `test_http.cpp`, `test_demo.cpp`) y `test_support.hpp`.
- `tests/casos_prueba.md`: catálogo de casos de prueba.
- `docs/funcionamiento.md`: reglas, ventanas, idempotencia, API y demo.
- `docs/arquitectura.md`: capas, servidor HTTP, persistencia, determinismo y pruebas.
- `CMakeLists.txt`: biblioteca estática `risklens_core`, ejecutable `risklens`, pruebas `risklens_tests` y opción `RISKLENS_ENABLE_COVERAGE`.

## Pruebas y calidad

`./check.sh` compila en `Debug` con instrumentación gcov, ejecuta la suite doctest y aplica dos puertas de calidad con gcovr:

- **Pruebas**: 71 casos doctest con 3631 aserciones (11 de reglas, 5 de criptografía, 9 de configuración, 8 de almacén, 16 de servicio, 14 de API, 5 de HTTP y 3 de demo).
- **Cobertura gcovr 8.9** (excluyendo `third_party/`, `tests/`, `src/main.cpp` y ramas inalcanzables o de excepción): mínimo del 90 % en líneas y del 85 % en ramas. Resultado local: 1248/1298 líneas (96,1 %), 1619/1804 ramas (89,7 %) y 116/116 funciones (100 %).
- **Avisos**: la biblioteca se compila con `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` y el ejecutable y las pruebas con `-Wall -Wextra -Wpedantic -Werror` (MSVC usa `/W4 /WX`).

Las pruebas usan doctest 2.4.11, almacenes en memoria o en directorios temporales, un reloj mutable y un servidor HTTP real en el puerto `0` para comprobar el recorrido completo de red. No se usan servicios externos ni Internet. Resultado local de referencia: 71 casos superados, 0 fallos.

## Integración continua

El workflow [`../.github/workflows/risklens-ci.yml`](../.github/workflows/risklens-ci.yml) se ejecuta en `ubuntu-latest`, instala Ninja y gcovr, y ejecuta `bash ./build.sh` y `bash ./check.sh` dentro de `RISKLENS` cuando cambia `RISKLENS/**` o el propio workflow. No se ha ejecutado en GitHub desde este entorno local.

## Límites conocidos

- Almacén JSON local en un único proceso: no hay base de datos distribuida, réplica ni coordinación entre varias instancias. Dos servidores contra el mismo fichero no están soportados.
- No hay autenticación, autorización, TLS, cuotas, control de tasa ni cifrado de datos en reposo. No debe exponerse directamente a Internet.
- El servidor HTTP es deliberadamente mínimo: una petición por conexión, sin `keep-alive`, sin compresión, sin `chunked` y con límites fijos de 64 KiB de cabecera y 1 MiB de cuerpo.
- Las reglas son una simulación educativa y fija de umbrales y puntos; no hay listas de sanciones, modelos de fraude, historial por comercio, país de origen del cliente ni devoluciones o anulaciones.
- El historial se calcula en el momento de la evaluación con las evaluaciones ya almacenadas; no existen evaluaciones retroactivas ni reprogramación de `createdAt`.
- Las ventanas y el reloj usan la zona UTC; las fechas se truncan a segundos, por lo que dos peticiones dentro del mismo segundo comparten `createdAt`.
- La clave de idempotencia es opcional y no caduca; no hay endpoint para revocarla ni para borrar evaluaciones.
- `GET /evaluations` no tiene paginación por cursor ni orden configurable: solo filtros por decisión y cliente y un límite máximo de 200.
- No hay métricas, trazas ni comprobaciones de la base distintos de los contadores de `GET /health`; `/health` siempre responde `UP` si el proceso puede atender la petición.
- La versión de reglas es una cadena informativa: cambiar puntos o umbrales no la actualiza automáticamente.
- La demo usa un almacén en memoria, reloj fijo e identificadores secuenciales, y llama a los servicios directamente; no arranca el servidor HTTP ni persiste datos.
- Los datos incluidos son ficticios; no es un servicio antifraude ni de cumplimiento normativo.

## Licencia

MIT. Consulta [`../LICENSE`](../LICENSE).
