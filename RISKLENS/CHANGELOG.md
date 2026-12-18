# Changelog — RISKLENS

## 1.0.0 — versión inicial

- API REST en C++20 sobre un servidor HTTP/1.1 propio (sockets POSIX o Winsock) con `POST /evaluations`, `GET /evaluations/{id}`, `GET /evaluations` y `GET /health`.
- Motor de reglas puro y ordenado con cinco reglas: `HIGH_AMOUNT` (+30), `CROSS_BORDER` (+20), `NEW_CUSTOMER_HIGH_AMOUNT` (+25), `VELOCITY_24H` (+20) y `PRIOR_DECLINE_24H` (+15).
- Puntuación con tope en 100 y decisiones `ALLOW` (< 30), `REVIEW` (>= 30) y `DECLINE` (>= 70), con umbrales, puntos y ventanas configurables por línea de comandos y validados al arrancar.
- Historial por cliente calculado antes de insertar: total histórico de evaluaciones previas, evaluaciones previas dentro de la ventana de velocidad y rechazos previos dentro de la ventana de rechazo, con frontera inclusiva y marcas truncadas a segundos.
- `POST /evaluations` con validación estricta del cuerpo (campos obligatorios, patrones, `amountMinor >= 1`, propiedades desconocidas prohibidas), `201` con cabecera `Location` y respuesta con `score`, `decision`, `rulesVersion`, `createdAt`, `ruleHits` ordenados y `replayed`.
- Idempotencia opcional con `Idempotency-Key` (1–80 caracteres `[A-Za-z0-9][A-Za-z0-9_.:-]*`): `200` con `replayed: true` para misma clave y mismo pago, `409 IDEMPOTENCY_KEY_REUSED` para misma clave y pago distinto, y hash SHA-256 propio del pago en forma canónica.
- `GET /evaluations/{id}` con `404 EVALUATION_NOT_FOUND`.
- `GET /evaluations` con filtros `decision` y `customerId`, `limit` 1–200 (por defecto 50), orden por `createdAt` descendente y secuencia descendente y respuesta `{"items":[...],"count":n}`.
- `GET /health` con estado, versión `1.0.0`, versión de reglas y contadores `ALLOW`, `REVIEW`, `DECLINE` y `total`.
- Sobre de error uniforme `{"error":{"code","message"}}` para validación, cuerpo ilegible, parámetros inválidos, método no permitido, contenido no soportado, ruta desconocida y error interno.
- Persistencia local en un fichero JSON (`output/risklens-store.json` por defecto) con carga al arrancar, escritura atómica mediante fichero temporal y reemplazo, y acceso protegido por mutex.
- Generación de identificadores `evl_<24 hex>` con `std::mt19937_64` en ejecución normal y secuencial en la demo.
- Demo determinista: almacén en memoria, reloj fijo `2026-01-15T10:00:00Z`, ids secuenciales y recorrido de 10 pasos con replay, conflicto, `REVIEW`, `DECLINE` y resumen de salud; código de salida `12` con `error: <causa>` en `stderr` ante fallo.
- Datos ficticios de ejemplo en `data/sample_payments.json`.
- Scripts `build.sh`, `check.sh`, `run.sh`, `Makefile` y `output/.gitkeep`.
- Pruebas doctest (71 casos, 3631 aserciones) con almacenes en memoria y en disco, reloj mutable y servidor HTTP real en el puerto `0`; cobertura gcovr mínima del 90 % en líneas y del 85 % en ramas.
- Documentación en español e inglés, guía funcional, notas de arquitectura y catálogo de casos de prueba.
- Workflow de integración continua para Ubuntu con CMake, Ninja y gcovr.
