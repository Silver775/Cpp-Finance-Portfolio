# RISKLENS — Catálogo de casos de prueba

Todas las pruebas son automatizadas con doctest 2.4.11 y se ejecutan con `./check.sh` (o directamente con `./build/risklens_tests`). Resultado local de referencia: **71 casos superados, 3631 aserciones, 0 fallos**.

## 1. Motor de reglas (`test_rules.cpp`, 11 casos)

| Caso | Entrada | Resultado esperado |
|---|---|---|
| `ALLOW` sin hits | Cliente conocido, 2500 EUR, `DE`/`DE` | `score=0`, `ALLOW`, sin `ruleHits` |
| `HIGH_AMOUNT` en el umbral | `amountMinor=100000` | Hit con 30 puntos |
| `HIGH_AMOUNT` por debajo | `amountMinor=99999` | Sin hit |
| `CROSS_BORDER` | `DE`/`FR` | Hit con 20 puntos |
| `NEW_CUSTOMER_HIGH_AMOUNT` | 0 evaluaciones previas, importe 50000 | Hit con 25 puntos; con historial previo no se activa |
| `VELOCITY_24H` | 3 evaluaciones previas en ventana | Hit con 20 puntos y ventana `PT24H` en la descripción |
| `PRIOR_DECLINE_24H` | 1 `DECLINE` previo en ventana | Hit con 15 puntos; orden fijo con las demás reglas |
| Tope 100 | Las cinco reglas activadas | `score=100`, aunque la suma sea 110 |
| Configuración personalizada | Puntos, umbrales y ventanas distintos | Se usan los valores configurados |
| Umbral de cliente nuevo personalizado | Importe entre el umbral por defecto y el configurado | Solo se activa con el umbral efectivo; combinación con `CROSS_BORDER` → `REVIEW` |
| Fronteras de decisión | Puntuaciones 29/30 y 69/70 | `ALLOW`/`REVIEW` y `REVIEW`/`DECLINE` exactos |

## 2. Criptografía (`test_crypto.cpp`, 5 casos)

| Caso | Entrada | Resultado esperado |
|---|---|---|
| Vectores SHA-256 | Cadena vacía, `abc`, el zorro y 1 000 000 de `a` | Digest hexadecimal estándar |
| Hash canónico | Pago de referencia | `CUST-1|MER-1|60000|EUR|DE|FR` → `0bcc296b250e28ea77da898a584dccfcda7b19713b411346d211e11c0dba86a3` |
| Sensibilidad del hash | Cambiar cualquier campo | Hash distinto |
| Claves válidas | Ausente, 1 carácter, 80 caracteres, `.`/`:`/`_`/`-` internos | Aceptadas |
| Claves inválidas | Vacía, espacios, guion inicial, salto de línea, no ASCII, `/`, 81 caracteres | `422 INVALID_IDEMPOTENCY_KEY` con el mensaje documentado |

## 3. Configuración y CLI (`test_config.cpp`, 9 casos)

| Caso | Resultado esperado |
|---|---|
| Valores por defecto | Configuración válida, `rulesVersion=1`, umbrales 30/70 y ventanas 86 400 s |
| Versión de reglas | Rechaza vacía, solo espacios y más de 20 caracteres |
| Rangos | Rechaza umbrales/importes `< 1`, puntos fuera de 0–100 y acumula todos los errores |
| Orden de umbrales | Rechaza `reviewThreshold > declineThreshold` |
| Ventanas | Rechaza duraciones no positivas |
| Formato ISO-8601 | `86400` → `PT24H`, `0` → `PT0S`, negativos con `-` |
| Valores por defecto de la CLI | Modo `serve`, host `127.0.0.1`, puerto 8080, store `output/risklens-store.json` |
| Análisis de la CLI | Modos `serve`/`demo`, valores inline y separados, opciones de servidor solo en `serve` |
| Errores de uso | Opción desconocida, argumento inesperado, valor ausente, entero inválido, puerto fuera de rango, modo desconocido |

## 4. Almacén (`test_repository.cpp`, 8 casos)

| Caso | Resultado esperado |
|---|---|
| Secuencias | `seq` creciente y búsqueda por id |
| Duplicados | Id o clave repetidos lanzan `DuplicateKeyError` sin avanzar `nextSeq` |
| Contadores | Total por cliente, evaluaciones desde un instante y rechazos desde un instante |
| Listado | Más reciente primero, desempate por `seq`, filtros por decisión/cliente y límite |
| Persistencia | El snapshot JSON se escribe, se recarga y conserva todos los campos |
| Snapshot corrupto | `cannot load store:` con el detalle |
| `nextSeq` bajo | Se recupera del máximo `seq` + 1 |
| Fallo de escritura | La inserción se deshace y el almacén sigue utilizable |

## 5. Servicio (`test_service.cpp`, 16 casos)

| Caso | Resultado esperado |
|---|---|
| Creación `ALLOW` | Id secuencial, `createdAt` truncado a segundos, `replayed=false` |
| Id desconocido | `404 EVALUATION_NOT_FOUND` |
| `REVIEW` ordenado | Hits `CROSS_BORDER` + `NEW_CUSTOMER_HIGH_AMOUNT`; la regla de cliente nuevo no se repite en la segunda evaluación |
| `DECLINE` y rechazo previo | 75 y después 35 con `PRIOR_DECLINE_24H` |
| Velocidad | La cuarta evaluación del cliente activa `VELOCITY_24H` |
| Replay y conflicto | Misma clave y pago → `replayed=true`; otro importe → `409` |
| Clave inválida | Se valida antes de tocar el almacén |
| Claves distintas o sin clave | Evaluaciones nuevas e independientes |
| Concurrencia | Varias creaciones con la misma clave producen una sola fila |
| Frontera de 24 h | Justo en el límite cuenta; un segundo después no |
| Cliente recurrente | Sigue siendo conocido tras expirar las ventanas |
| Ventanas enormes | Sin desbordamiento de enteros |
| Versión de reglas | Se guarda la configurada; un error del almacén se propaga sin clave |
| Listado | Filtros y validación de parámetros |
| Salud | Versión, versión de reglas y contadores por decisión |
| Generadores y truncamiento | Ids `evl_<24 hex>`, secuencia y truncamiento correctos |

## 6. API y serialización (`test_api.cpp`, 14 casos)

| Caso | Resultado esperado |
|---|---|
| Cuerpo válido | `EvaluationRequest` con todos los campos |
| Cuerpo inválido | JSON mal formado, no objeto, propiedad desconocida y tipo incorrecto → `INVALID_REQUEST_BODY` |
| Campos inválidos | Mensajes ordenados y unidos con `"; "` |
| Campos ausentes/nulos | Solo `must not be null` por campo |
| Formato de instantes | `2026-01-15T10:00:00Z` |
| Serializadores | Orden de claves y sobres documentados |
| Creación y consulta | `201`, `Location` y `200` por id |
| Id desconocido | `404 EVALUATION_NOT_FOUND` |
| Idempotencia y contenido | `200` replay, `409` conflicto y `415` |
| Método no permitido | `405` con `Allow` correcto |
| Ruta desconocida | `404 NOT_FOUND` |
| Listado | Filtros `decision`, `customerId`, `limit` y `400` por parámetros inválidos |
| Salud | Contadores y versión personalizada |
| Fallo inesperado | `500 INTERNAL_ERROR` con sobre uniforme |

## 7. Servidor HTTP (`test_http.cpp`, 5 casos)

| Caso | Resultado esperado |
|---|---|
| API real | Peticiones loopback a `/health`, creación y consulta |
| Cuerpo en fragmentos | Se lee el cuerpo completo aunque llegue en varios `send` |
| Petición mal formada | Error JSON estable (`INVALID_HTTP_REQUEST`) |
| Fallo del handler | `500`; estados personalizados (por ejemplo `418`) se respetan |
| Enlace y frases | Error de puerto ocupado y frases de estado estándar/`Unknown` |

## 8. Demo (`test_demo.cpp`, 3 casos)

| Caso | Resultado esperado |
|---|---|
| Diez pasos | Ids `evl_...001`–`...008`, decisiones y contadores `ALLOW:4 REVIEW:3 DECLINE:1 total:8` |
| Repetibilidad | Dos ejecuciones producen exactamente la misma salida |
| Configuración personalizada | La demo refleja la versión de reglas y los umbrales configurados |
