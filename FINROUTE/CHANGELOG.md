# Changelog — FINROUTE

## 1.0.0 — versión inicial

- Aplicación CLI en C++20 con CMake, sin dependencias externas de ejecución, compilada como `build/finroute` (`finroute.exe` en Windows).
- Carga estricta del CSV de rieles (`data/rails.csv`): cabecera exacta, 12 columnas, identificadores únicos, tarifas, límites, capacidad, liquidación y estado `active`; cualquier fila inválida aborta con línea y motivo.
- Carga del CSV de instrucciones (`data/instructions.csv`): cabecera exacta y rechazo por fila con motivos estables (`INVALID_COLUMNS`, `INVALID_INSTRUCTION_ID`, `INVALID_CLIENT_ID`, `INVALID_CURRENCY`, `INVALID_AMOUNT`, `INVALID_PRIORITY`, `DUPLICATE_INSTRUCTION_ID`).
- Analizador CSV propio compatible con RFC 4180: comillas dobles, comillas escapadas, campos multilínea, CRLF/LF/CR, líneas vacías ignoradas y recorte de espacios.
- Numeración de líneas con la cabecera como línea 1, ignorando líneas vacías.
- Cálculo de comisiones en unidades menores enteras con redondeo *half-up* y límites mínimo y máximo por riel; detección de desbordamiento de `std::int64_t`.
- Motor de enrutamiento determinista: orden por prioridad e identificador, elegibilidad por estado, divisa, importe y capacidad restante, selección por menor comisión con desempate por liquidación e identificador de riel, y rechazo `NO_ELIGIBLE_RAIL`.
- Consumo de capacidad diaria por riel dentro de la ejecución; `0` significa capacidad ilimitada.
- Informe de texto de columnas fijas byte a byte idéntico al de la versión Java del portfolio con los datos de ejemplo.
- Informe JSON con nlohmann/json (`ordered_json`, sangría de dos espacios, salto de línea final) con las mismas claves, orden, tipos y valores que la versión Java.
- CLI con `--rails`, `--instructions`, `--format=text|json`, `--output`, `--fail-on=rejects|never`, `-h/--help` y `-V/--version`; opciones separadas o con `=`.
- Códigos de salida `0` correcto, `2` error de uso, `4` rechazos con la política por defecto y `12` error fatal, con mensajes `error: <mensaje>` en `stderr`.
- Datos ficticios de ejemplo en `data/rails.csv` y `data/instructions.csv` (7 rieles y 17 instrucciones; 10 enrutadas y 7 rechazadas).
- Scripts `build.sh`, `check.sh`, `run.sh`, `Makefile` y `output/.gitkeep`.
- Pruebas doctest (42 casos, 387 aserciones) con ficheros temporales, captura de `std::ostream` y cobertura gcovr mínima del 85 % en líneas y ramas.
- Documentación en español e inglés, guía funcional, notas de arquitectura y catálogo de casos de prueba.
- Workflow de integración continua para Ubuntu con CMake, Ninja y gcovr.
