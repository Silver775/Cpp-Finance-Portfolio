# RISKLENS — Funcionamiento

Este documento describe con detalle el cálculo de la decisión de riesgo, el tratamiento del historial, la idempotencia, la validación de la API y el recorrido de la demo determinista.

## 1. Visión general

RISKLENS recibe un pago ficticio con seis campos (`customerId`, `merchantId`, `amountMinor`, `currency`, `cardCountry`, `ipCountry`) y opcionalmente una cabecera `Idempotency-Key`. El flujo es:

1. `HttpServer` acepta la conexión, lee una petición HTTP/1.1 y la entrega a `ApiRouter`.
2. `parse_evaluation_request` analiza el cuerpo JSON con nlohmann/json y valida los campos antes de llamar al servicio.
3. `EvaluationService::create` valida la cabecera de idempotencia, calcula el hash SHA-256 del pago y busca una evaluación previa con la misma clave.
4. Si no hay una evaluación previa que reutilizar, lee el historial del cliente, ejecuta `RiskRuleEngine::evaluate`, construye el registro y lo inserta en el almacén.
5. `ApiRouter` responde `201` con `Location: /evaluations/{id}`, o `200` con `replayed: true` si se trata de un replay idempotente.

Las excepciones esperadas (`ApiException`) se traducen al sobre `{"error":{"code","message"}}`; las inesperadas se convierten en `500 INTERNAL_ERROR` sin exponer detalles internos.

## 2. Arranque, modos y reloj

`main` examina los argumentos antes de analizar opciones:

- Si aparece `-h` o `--help`, imprime `usage_text()` y termina con `0`.
- Si aparece `-V` o `--version`, imprime `risklens 1.0.0` y termina con `0`.
- `--help` y `--version` tienen prioridad sobre cualquier otro argumento, igual que en las demás aplicaciones del portfolio.

Después, `parse_cli` decide el modo:

| Modo | Invocación | Almacén | Reloj | Identificadores | Red |
|---|---|---|---|---|---|
| `serve` (por defecto) | `risklens [serve] [opciones]` | Fichero JSON (`--store`) | Sistema UTC | Aleatorios | HTTP en `--host`:`--port` |
| `demo` | `risklens demo [opciones]` | En memoria | Fijo `2026-01-15T10:00:00Z` | Secuenciales | Desactivada |

En el servidor, `system_clock_millis()` devuelve los milisegundos epoch del reloj del sistema. En la demo, `demo_clock_millis()` construye el instante `2026-01-15T10:00:00Z` con `std::chrono`. En cada evaluación nueva, `EvaluationService` aplica `truncate_to_seconds` y usa esa marca como `createdAt`.

El historial se consulta con `nowMillis = createdAt`; por tanto todas las comparaciones de ventana usan el instante truncado de la nueva evaluación. Las 8 evaluaciones de la demo comparten `createdAt` porque el reloj está fijo.

## 3. Reglas de riesgo

`RiskRuleEngine::evaluate(request, history)` ejecuta siempre las cinco reglas en el orden de la tabla, sin cortocircuito. Cada regla que se cumple añade un `RuleHit{code, points, description}` a la lista.

| Orden | Código | Puntos | Condición | Ventana | Origen de los datos |
|---:|---|---:|---|---|---|
| 1 | `HIGH_AMOUNT` | 30 | `amountMinor >= highAmountThresholdMinor` (100 000) | — | Petición |
| 2 | `CROSS_BORDER` | 20 | `cardCountry != ipCountry` | — | Petición |
| 3 | `NEW_CUSTOMER_HIGH_AMOUNT` | 25 | `totalPriorEvaluations == 0 && amountMinor >= newCustomerAmountThresholdMinor` (50 000) | Histórico completo | `CustomerHistory.totalPriorEvaluations` |
| 4 | `VELOCITY_24H` | 20 | `velocityWindowEvaluations >= velocityPriorCountThreshold` (3) | `createdAt >= now - velocityWindow` (86 400 s) | `CustomerHistory.velocityWindowEvaluations` |
| 5 | `PRIOR_DECLINE_24H` | 15 | `priorDeclineWindowDeclines >= priorDeclineCountThreshold` (1) | `createdAt >= now - priorDeclineWindow` (86 400 s) | `CustomerHistory.priorDeclineWindowDeclines` |

Cálculo:

```text
rawScore = suma de puntos de las reglas activadas
score    = min(100, rawScore)
si score >= declineThreshold (70):      decision = DECLINE
si no, si score >= reviewThreshold (30): decision = REVIEW
si no:                                  decision = ALLOW
```

Detalles:

- `score` es el valor publicado; `rawScore` puede superar 100 internamente (por ejemplo 110 con las cinco reglas) pero no se expone en la API ni se persiste.
- Las reglas se evalúan todas aunque la puntuación ya sea suficiente para `DECLINE`; `ruleHits` siempre explica la puntuación completa y en el orden fijo de la tabla.
- Una regla con 0 puntos configurados sigue apareciendo en `ruleHits` si su condición se cumple, con `points: 0`.
- Las descripciones se construyen con los valores efectivos de la petición y de la configuración:
  - `HIGH_AMOUNT`: `Amount <amountMinor> is at or above the high-amount threshold <highAmountThresholdMinor>.`
  - `CROSS_BORDER`: `Card country <cardCountry> differs from IP country <ipCountry>.`
  - `NEW_CUSTOMER_HIGH_AMOUNT`: `No prior evaluations for customer and amount <amountMinor> is at or above <newCustomerAmountThresholdMinor>.`
  - `VELOCITY_24H`: `Customer has <velocityWindowEvaluations> prior evaluations within <velocityWindow> (threshold <velocityPriorCountThreshold>).` La ventana se serializa como duración ISO-8601 (`PT24H`).
  - `PRIOR_DECLINE_24H`: `Customer has <priorDeclineWindowDeclines> prior DECLINE evaluations within <priorDeclineWindow> (threshold <priorDeclineCountThreshold>).`

### 3.1 Historial del cliente

Antes de insertar la nueva evaluación, `EvaluationService::create` consulta tres contadores en `EvaluationStore`:

| Contador | Consulta en memoria | Uso |
|---|---|---|
| `totalPriorEvaluations` | `countAllByCustomer(customerId)` | `NEW_CUSTOMER_HIGH_AMOUNT` (histórico completo, sin ventana) |
| `velocityWindowEvaluations` | `countByCustomerSince(customerId, createdAt - ventana)` | `VELOCITY_24H` |
| `priorDeclineWindowDeclines` | `countDeclinesByCustomerSince(customerId, createdAt - ventana)` | `PRIOR_DECLINE_24H` |

- La comparación es `createdAtMillis >= since`: una evaluación creada exactamente 24 horas antes **cuenta**; una creada 24 horas y un segundo antes ya no.
- Como la nueva evaluación todavía no está insertada, nunca se cuenta a sí misma.
- `totalPriorEvaluations` no caduca: un cliente con una evaluación de hace 72 horas sigue siendo cliente conocido y no activa `NEW_CUSTOMER_HIGH_AMOUNT`, aunque las ventanas de 24 horas estén vacías.
- La resta de la ventana es saturante: una ventana enorme no desborda `std::int64_t` y equivale a «sin límite inferior práctico».

## 4. Idempotencia

### 4.1 Cabecera

`validate_idempotency_key(rawKey)`:

- `std::nullopt` (cabecera ausente) → no se usa idempotencia; la petición crea siempre una evaluación nueva.
- Cadena que cumple `^[A-Za-z0-9][A-Za-z0-9_.:-]{0,79}$` → se usa como clave.
- Cualquier otro valor (vacío, solo espacios, empieza por `-` o `_`, espacios internos, salto de línea, caracteres no ASCII, más de 80 caracteres, `/`) → `ApiException` `422 INVALID_IDEMPOTENCY_KEY` con el mensaje `Idempotency-Key must match ^[A-Za-z0-9][A-Za-z0-9_.:-]*$ with 1 to 80 characters.`

La cabecera llega a `ApiRouter` como cadena opcional (los nombres de cabecera se guardan en minúsculas) y el servicio la valida antes de cualquier otra comprobación.

### 4.2 Hash del pago

`payload_hash(request)` construye la cadena canónica:

```text
customerId|merchantId|amountMinor|currency|cardCountry|ipCountry
```

y devuelve su SHA-256 en hexadecimal minúscula de 64 caracteres. Los campos validados no pueden contener `|`, por lo que la concatenación es unívoca. El orden de las propiedades JSON no influye: dos cuerpos con los mismos valores y distinto orden producen el mismo hash. Cambiar cualquier campo (incluido el importe o alguno de los dos países) produce un hash distinto.

SHA-256 está implementado en `src/crypto.cpp` con las constantes estándar y se comprueba contra los vectores de referencia conocidos (cadena vacía, `abc`, el zorro y un millón de `a`).

### 4.3 Algoritmo

Con una clave válida `K` y un hash `H`:

1. Buscar una evaluación con `idempotencyKey == K`.
2. Si existe:
   - Si su `payloadHash == H` → devolver la evaluación almacenada con `replayed = true` (HTTP `200`, sin `Location`).
   - Si su `payloadHash != H` → `409 IDEMPOTENCY_KEY_REUSED` con `Idempotency-Key was already used with a different payload.`
3. Si no existe: calcular historial, evaluar reglas, insertar la evaluación con `idempotencyKey = K` y `payloadHash = H` y devolverla con `replayed = false` (HTTP `201`, `Location: /evaluations/{id}`).
4. Si la inserción lanza `DuplicateKeyError` (otra petición concurrente insertó la misma clave entre la búsqueda y la inserción): volver a leer la evaluación por `K` y aplicar el paso 2 (replay o conflicto).

Notas:

- Las evaluaciones sin clave guardan `idempotencyKey` como `null` en el JSON y no participan en ninguna comparación de idempotencia.
- Las evaluaciones sin clave también guardan su `payloadHash`, pero no se usa para reutilizarlas.
- Un replay no inserta registros ni recalcula reglas: devuelve exactamente `score`, `decision`, `createdAt`, `rulesVersion` y `ruleHits` almacenados.
- La búsqueda por clave y la inserción están protegidas por el mutex del almacén, de modo que dos hilos no pueden insertar la misma clave a la vez; el camino de `DuplicateKeyError` cubre la carrera entre la búsqueda previa y la inserción.

## 5. Validación de la petición

`parse_evaluation_request` trabaja sobre un objeto JSON:

| Campo | Tipo | Regla | Mensaje |
|---|---|---|---|
| `customerId` | string | Obligatorio; `^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$` | `must not be null` / `must match ^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$ (1-40 characters)` |
| `merchantId` | string | Obligatorio; mismo patrón | igual |
| `amountMinor` | entero | Obligatorio; `>= 1` | `must not be null` / `must be greater than or equal to 1` |
| `currency` | string | Obligatorio; `^[A-Z]{3}$` | `must not be null` / `must match ^[A-Z]{3}$ (three uppercase letters)` |
| `cardCountry` | string | Obligatorio; `^[A-Z]{2}$` | `must not be null` / `must match ^[A-Z]{2}$ (two uppercase letters)` |
| `ipCountry` | string | Obligatorio; `^[A-Z]{2}$` | igual |

- Un campo ausente o `null` produce solo `must not be null`; no se acumulan los mensajes de patrón o de mínimo.
- `amountMinor` debe ser un entero JSON dentro del rango de `std::int64_t`; un decimal, una cadena o un número fuera de rango produce `INVALID_REQUEST_BODY`.
- Las propiedades desconocidas se rechazan.
- Los errores de campo se formatean como `campo: mensaje`, se ordenan alfabéticamente y se unen con `"; "`. Si no hay errores de campo, el mensaje es `Request validation failed.`
- Cualquier problema de lectura del cuerpo (JSON mal formado, cuerpo vacío, `null`, array, tipo incorrecto, propiedad desconocida) produce `422 INVALID_REQUEST_BODY` con el mensaje fijo `Request body must be a valid JSON evaluation matching the schema without unknown fields.`

## 6. API HTTP

### 6.1 `POST /evaluations`

- Consume `application/json`; el parámetro `charset` se ignora. Otro `Content-Type` produce `415 UNSUPPORTED_MEDIA_TYPE` (`Content-Type must be application/json.`).
- Cabecera opcional `Idempotency-Key`.
- Respuesta nueva: `201 Created`, `Location: /evaluations/{id}` y cuerpo `EvaluationResponse`.
- Respuesta replay: `200 OK`, sin cabecera `Location`, cuerpo con `replayed: true`.
- Errores: `409`, `415`, `422`.

Forma de `EvaluationResponse` (orden de claves):

```json
{
  "id": "evl_...",
  "customerId": "...",
  "merchantId": "...",
  "amountMinor": 60000,
  "currency": "EUR",
  "cardCountry": "DE",
  "ipCountry": "FR",
  "score": 45,
  "decision": "REVIEW",
  "rulesVersion": "1",
  "createdAt": "2026-01-15T10:00:00Z",
  "ruleHits": [{"code": "CROSS_BORDER", "points": 20, "description": "..."}],
  "replayed": false
}
```

Los identificadores se generan con `IdGeneratorFn`: en ejecución normal, `RandomIdGenerator` usa `std::mt19937_64` sembrado con `std::random_device` y produce `evl_` + 24 hex; en la demo, `SequentialIdGenerator` usa un contador atómico que empieza en 1 y formatea `evl_%024x`.

### 6.2 `GET /evaluations/{id}`

- `200 OK` con `EvaluationResponse` y `replayed: false`.
- `404 EVALUATION_NOT_FOUND` con `Evaluation '<id>' was not found.` si no existe.
- Las reglas se devuelven en el orden en que se guardaron.

### 6.3 `GET /evaluations`

Parámetros opcionales:

| Parámetro | Regla | Error |
|---|---|---|
| `decision` | Debe ser exactamente `ALLOW`, `REVIEW` o `DECLINE` (mayúsculas) | `400 INVALID_QUERY_PARAMETER`: `decision must be one of ALLOW, REVIEW, DECLINE.` |
| `customerId` | Debe cumplir `^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$` | `400 INVALID_QUERY_PARAMETER`: `customerId must match ^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$ (1-40 characters).` |
| `limit` | Entero entre 1 y 200; por defecto 50 | `400 INVALID_QUERY_PARAMETER`: `limit must be between 1 and 200.` o `Invalid value for query parameter 'limit'.` si no es entero |

- El orden es `createdAt` descendente y, dentro del mismo segundo, `seq` descendente: la evaluación más reciente primero.
- La respuesta es `{"items":[...],"count":n}`, con `replayed: false` en todos los elementos y `count` igual al número de elementos devueltos.
- Un filtro sin coincidencias devuelve `200` con `items: []` y `count: 0`.
- Los parámetros se decodifican con `%XX`; `+` se interpreta como espacio, igual que en una query string de formulario.

### 6.4 `GET /health`

```json
{
  "status": "UP",
  "version": "1.0.0",
  "rulesVersion": "1",
  "counts": {"ALLOW": 0, "REVIEW": 0, "DECLINE": 0, "total": 0}
}
```

- `counts` recorre las evaluaciones almacenadas; las decisiones sin registros valen 0 y `total` es la suma.
- `version` es `kVersion` (`1.0.0`); si `build_health` recibe una versión vacía, usa `unknown`.
- `rulesVersion` sale de `--rules-version`.

### 6.5 Errores

`ApiRouter::handle` nunca lanza: captura `ApiException` y la convierte en su estado y código, y captura cualquier otra excepción como `500 INTERNAL_ERROR`.

| Excepción / situación | HTTP | Código | Mensaje |
|---|---:|---|---|
| `ApiException` de dominio | el de la excepción | el de la excepción | el de la excepción |
| Campos inválidos | `422` | `VALIDATION_FAILED` | campos ordenados unidos con `"; "` |
| Cuerpo ilegible | `422` | `INVALID_REQUEST_BODY` | mensaje fijo |
| Parámetro de query no numérico | `400` | `INVALID_QUERY_PARAMETER` | `Invalid value for query parameter '<nombre>'.` |
| Método no admitido | `405` | `METHOD_NOT_ALLOWED` | `HTTP method is not supported for this resource.` y cabecera `Allow` |
| Contenido no soportado | `415` | `UNSUPPORTED_MEDIA_TYPE` | `Content-Type must be application/json.` |
| Ruta desconocida | `404` | `NOT_FOUND` | `Resource not found.` |
| Cualquier otra excepción | `500` | `INTERNAL_ERROR` | `Unexpected server error.` |

Códigos de dominio de `ApiException`: `INVALID_REQUEST_BODY` (`422`), `INVALID_IDEMPOTENCY_KEY` (`422`), `IDEMPOTENCY_KEY_REUSED` (`409`), `EVALUATION_NOT_FOUND` (`404`) e `INVALID_QUERY_PARAMETER` (`400`).

### 6.6 Servidor HTTP

`HttpServer` es un servidor bloqueante y deliberadamente pequeño:

- Se enlaza a `--host` y `--port` (Winsock en Windows, sockets POSIX en otros sistemas) y acepta conexiones en un bucle.
- Cada conexión se atiende en un hilo independiente y se cierra tras una única petición (`Connection: close`).
- Límites: 64 KiB de cabecera y 1 MiB de cuerpo. Superarlos produce `PAYLOAD_TOO_LARGE`; una petición mal formada produce `INVALID_HTTP_REQUEST`.
- La respuesta incluye siempre `Content-Type: application/json`, `Content-Length` y `Connection: close`; se usa `Connection: close` también en errores.
- Los códigos sin frase estándar (por ejemplo `418` o `204`) usan la frase `Unknown`, pero el estado numérico es el correcto.

## 7. Configuración

`parse_cli` reconoce los modos `serve` y `demo`, opciones con valor separado o inline (`--port 8080` o `--port=8080`) y valida el resultado con `validate_config`:

- `rulesVersion`: no vacío, máximo 20 caracteres.
- Umbrales de importe y de conteo: `>= 1`.
- Puntos y umbrales de decisión: `0`–`100` (los umbrales de decisión, `1`–`100`).
- `reviewThreshold <= declineThreshold`.
- `velocityWindowSeconds` y `priorDeclineWindowSeconds` positivos.

Los errores se acumulan y se unen con `"; "`; `main` imprime `error: <mensaje>` en `stderr` y devuelve `12`. Las opciones `--host`, `--port` y `--store` solo son válidas en modo `serve`; usarlas con `demo` produce `option --port is only valid in serve mode` (con el nombre de la primera opción de servidor usada).

## 8. Demo determinista

`main` crea un `EvaluationStore` sin fichero (en memoria), un `SequentialIdGenerator`, un `EvaluationService` con el reloj fijo y un `DemoRunner`:

1. `DemoRunner::run` construye la salida completa en un `std::ostream` y la imprime al final.
2. Llama a `EvaluationService::create` y a `build_health` directamente, sin pasar por HTTP.
3. El intento de conflicto del paso 08 captura `ApiException` y comprueba que el estado sea `409` y el código `IDEMPOTENCY_KEY_REUSED`; si no se lanza, la demo falla con una invariante rota.
4. Cualquier `std::exception` en el modo demo se captura en `main`, se imprime `error: <mensaje>` en `stderr` y se devuelve `12`.

Pasos y valores verificados:

| Paso | Etiqueta | Cliente / comercio | Importe, divisa, tarjeta/IP | Clave | Resultado |
|---:|---|---|---|---|---|
| 01 | allow: low-value domestic payment | CUST-DEMO-ALLOW / MER-1001 | 2500 EUR DE/DE | `demo-allow-1` | `201 ALLOW`, 0, sin hits, `evl_...001` |
| 02–04 | velocity seed 1..3 | CUST-DEMO-VELOCITY / MER-2001 | 1000 EUR DE/DE | `demo-velocity-1..3` | `201 ALLOW`, 0, sin hits, `evl_...002..004` |
| 05 | velocity trigger: 4th payment in 24h window | CUST-DEMO-VELOCITY / MER-2001 | 100000 EUR DE/DE | `demo-velocity-4` | `201 REVIEW`, 50, `HIGH_AMOUNT+VELOCITY_24H`, `evl_...005` |
| 06 | new customer + high amount + cross-border | CUST-DEMO-CROSS / MER-3001 | 60000 EUR DE/FR | `demo-cross-1` | `201 REVIEW`, 45, `CROSS_BORDER+NEW_CUSTOMER_HIGH_AMOUNT`, `evl_...006` |
| 07 | replay: same Idempotency-Key and payload | igual al paso 06 | igual | `demo-cross-1` | `200 REVIEW`, 45, mismos hits, mismo id, `replayed=true` |
| 08 | reuse Idempotency-Key with different amount | CUST-DEMO-CROSS / MER-3001 | 65000 EUR DE/FR | `demo-cross-1` | `409 IDEMPOTENCY_KEY_REUSED` |
| 09 | decline: new customer + high amount + cross-border | CUST-DEMO-DECLINE / MER-4001 | 150000 USD US/NG | `demo-decline-1` | `201 DECLINE`, 75, `HIGH_AMOUNT+CROSS_BORDER+NEW_CUSTOMER_HIGH_AMOUNT`, `evl_...007` |
| 10 | prior-decline review: cross-border after decline | CUST-DEMO-DECLINE / MER-4001 | 1000 EUR DE/FR | `demo-decline-2` | `201 REVIEW`, 35, `CROSS_BORDER+PRIOR_DECLINE_24H`, `evl_...008` |

Al final: `[health] status=UP version=1.0.0 rulesVersion=1 counts=ALLOW:4 REVIEW:3 DECLINE:1 total:8` y `Demo completed successfully.` La demo no escribe ficheros ni abre puertos.

## 9. Datos de ejemplo

`data/sample_payments.json` contiene tres muestras ficticias con `name`, `idempotencyKey` y `body`:

| Muestra | Cliente / comercio | Importe | Países | Clave | Resultado con un cliente nuevo |
|---|---|---|---|---|---|
| `allow-low-value-domestic` | CUST-1001 / MER-2001 | 2500 EUR | DE/DE | `sample-allow-1` | `ALLOW` 0 |
| `review-new-customer-cross-border` | CUST-1002 / MER-2002 | 60000 EUR | DE/FR | `sample-review-1` | `REVIEW` 45 |
| `decline-new-customer-high-amount-cross-border` | CUST-1003 / MER-2003 | 150000 USD | US/NG | `sample-decline-1` | `DECLINE` 75 |

Los resultados asumen un primer pago de cada cliente en el almacén; repetir una muestra con la misma clave devuelve el replay correspondiente.

## 10. Persistencia y concurrencia

- El almacén con fichero carga el JSON al construir `EvaluationStore`. Si el fichero no existe, empieza vacío; si existe pero no se puede leer o no cumple el esquema, lanza `cannot load store: <ruta> (<detalle>)` y el servidor no arranca.
- `nextSeq` se toma como `max(nextSeq guardado, máximo seq + 1)` para tolerar ficheros editados a mano.
- Cada inserción correcta reescribe el snapshot completo (`formatVersion`, `nextSeq`, `evaluations`) con `dump(2)` y salto de línea final.
- La escritura usa `<store>.tmp` y `std::filesystem::rename`; en Windows, si el destino existe, se elimina y se reintenta el reemplazo. Si algo falla, se borra el temporal, se deshace la inserción en memoria y se propaga el error.
- Todas las operaciones del almacén toman un `std::mutex`, por lo que el servidor multihilo puede leer y escribir sin carreras.
- No hay transacciones entre procesos ni bloqueo de fichero: el almacén está pensado para un único proceso.
