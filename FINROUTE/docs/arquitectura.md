# FINROUTE — Arquitectura

## 1. Resumen

FINROUTE es una aplicación de línea de comandos C++20 sin framework y sin estado, organizada en capas pequeñas con dependencias unidireccionales:

```text
cli ──► csv ──► model
 │        │
 ├──────► service ──► model
 │           │
 └──────► report ──► model
```

- `cli` conoce las opciones, carga los CSV, invoca al motor y formatea/escribe el informe.
- `csv` solo depende de `model`, `error` y del analizador CSV propio.
- `service` es C++ puro: no conoce la CLI, ficheros ni JSON.
- `report` transforma un `RoutingReport` en texto o JSON.
- `model` contiene registros, enumerados y utilidades de formato.

El objetivo es que las reglas de negocio se puedan probar sin arrancar procesos ni tocar disco, y que la CLI sea una capa fina de orquestación.

## 2. Componentes

| Componente | Responsabilidad |
|---|---|
| `src/main.cpp` | Punto de entrada; convierte `argv` en `std::vector<std::string>` y delega en `finroute::execute`. |
| `include/finroute/cli.hpp` / `src/cli.cpp` | Análisis manual de opciones, ayuda, versión, orquestación, captura de errores y traducción a códigos de salida. |
| `include/finroute/csv.hpp` / `src/csv.cpp` | Analizador CSV RFC 4180 común, carga estricta de rieles y carga de instrucciones con rechazos. |
| `include/finroute/service.hpp` / `src/service.cpp` | `FeeCalculator` (comisiones en enteros) y `RoutingEngine` (orden, elegibilidad, selección, capacidad y agregados). |
| `include/finroute/report.hpp` / `src/report.cpp` | Formateadores de texto y JSON (`nlohmann::ordered_json`) y escritura de ficheros. |
| `include/finroute/model.hpp` / `src/model.cpp` | `Rail`, `Instruction`, `RejectReason`, `RoutingReport`, conversión de motivos a texto y formateo de dinero. |
| `include/finroute/error.hpp` | `FinRouteException`, error fatal con mensaje seguro para el usuario. |
| `third_party/` | doctest 2.4.11 y nlohmann/json 3.11.3 con sus licencias. |
| `tests/` | Suite doctest y `test_support.hpp`. |

## 3. Flujo de una ejecución

```text
main(argc, argv)
  └─ finroute::execute(args, std::cout, std::cerr)
       1. ¿--help/-h?  → ayuda, 0
       2. ¿--version/-V? → "finroute 1.0.0", 0
       3. parse_options
            ├─ error → mensaje + ayuda en stderr, 2
            └─ opciones válidas
       4. load_rails(--rails)
            ├─ error → "error: ..." en stderr, 12
            └─ RailCatalog
       5. load_instructions(--instructions)
            ├─ error estructural → 12
            └─ InstructionBatch (válidas + rechazos)
       6. RoutingEngine::route(catalog, batch)
            └─ RoutingReport
       7. format_text_report / format_json_report
       8. write_report(--output) o salida estándar
       9. si hay rechazos y --fail-on=rejects → 4; si no → 0
```

`execute` recibe `std::ostream&` para la salida y el error, lo que permite probar la CLI completa sin lanzar un proceso ni redirigir ficheros.

## 4. Decisiones de diseño

### 4.1 CSV propio y estricto

- Se implementa un analizador RFC 4180 en `csv.cpp` para no depender de Apache Commons CSV ni de otra biblioteca en tiempo de ejecución.
- La cabecera se analiza aparte y se compara exactamente con la esperada; así un BOM, un orden distinto o una columna extra producen un error claro.
- Las líneas vacías se saltan antes de asignar números de línea; la cabecera es la línea 1 y la primera fila de datos la 2.
- Un `headerSeen` booleano garantiza que la primera línea no vacía sea la cabecera y que las filas se numeren 2, 3, ... aunque haya líneas vacías al principio.
- Los errores de sintaxis CSV se envuelven con el nombre del fichero y la etiqueta (`rails file` / `instructions file`).

### 4.2 Rieles estrictos, instrucciones tolerantes

- Un riel inválido afecta a todo el enrutamiento y no se puede interpretar parcialmente: cualquier error es fatal.
- Una instrucción inválida es un dato de negocio: se convierte en un rechazo con motivo estable y el lote continúa.
- Los rechazos de validación se generan en el mismo orden de comprobaciones que documenta la guía funcional y luego se ordenan por línea en el informe.

### 4.3 Comisiones solo con enteros

- Todos los importes son `std::int64_t` en unidades menores; no se usa coma flotante en ningún cálculo.
- El redondeo *half-up* se implementa con `(amount * bps + 5000) / 10000` y comprobaciones previas de desbordamiento.
- El recorte a `[minFee, maxFee]` se aplica después del redondeo.
- `format_money` solo se usa al renderizar; el motor y los agregados trabajan con enteros.

### 4.4 Enrutamiento determinista

- Las instrucciones se ordenan por `priority` y, a igualdad, por `instructionId`; el orden es total y reproducible.
- La elegibilidad se comprueba en un predicado único (estado, divisa, límites y capacidad restante).
- La selección compara comisión, después liquidación y después `railId`, de modo que nunca hay empates ambiguos.
- La capacidad se descuenta en el mismo recorrido, después de elegir el riel, y solo para instrucciones enrutadas.
- Los agregados (uso por riel y totales por divisa) se construyen al final y se ordenan por `railId` y por divisa.

### 4.5 Informes estables

- El texto usa columnas de ancho fijo y `std::setw`/`std::left` para que la salida sea reproducible y legible.
- El JSON usa `nlohmann::ordered_json` para conservar el orden de claves; se serializa con `dump(2)` y se añade `\n`.
- La escritura crea los directorios padre y escribe en modo binario para no alterar los saltos `\n` en Windows.
- Los errores de escritura se convierten en `FinRouteException` con el prefijo `cannot write report:`.

### 4.6 CLI manual y códigos de salida

- No se usa una librería de argumentos: el análisis es explícito y cabe en `cli.cpp`.
- Se aceptan `--opcion valor` y `--opcion=valor`; los argumentos posicionales, las opciones desconocidas, las opciones obligatorias ausentes y los valores inválidos producen código `2` con la ayuda en `stderr`.
- `--help` y `--version` se comprueban antes de analizar el resto y ganan a cualquier error.
- `FinRouteException` se traduce a `error: <mensaje>` y código `12`; cualquier otra excepción también se captura como fatal.
- La política `--fail-on` solo cambia el código final: el informe siempre incluye los rechazos.

## 5. Construcción y dependencias

- CMake 3.20+ con C++20 (`CMAKE_CXX_STANDARD 20`, sin extensiones del compilador).
- Biblioteca estática `finroute_core` con `model.cpp`, `csv.cpp`, `service.cpp`, `report.cpp` y `cli.cpp`; ejecutable `finroute` con `src/main.cpp`; ejecutable de pruebas `finroute_tests`.
- Dependencias vendorizadas en `third_party/`: doctest 2.4.11 y nlohmann/json 3.11.3, incluidas como directorios `SYSTEM` para no activar avisos de terceros.
- Avisos: `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` en la biblioteca y `-Wall -Wextra -Wpedantic -Werror` en el ejecutable y las pruebas; MSVC usa `/W4 /WX /utf-8`.
- `FINROUTE_ENABLE_COVERAGE=ON` añade `--coverage -O0 -g` y enlaza con `--coverage` (solo GNU).

## 6. Pruebas

| Fichero | Casos | Enfoque |
|---|---:|---|
| `test_csv.cpp` | 12 | Carga de rieles válidos, cabecera vacía, líneas vacías, CRLF, campos recortados, comillas con comas y comillas escapadas, campos multilínea, CR aislado, rutas nulas/inexistentes/directorio, cabeceras inválidas, CSV mal formado y valores inválidos con mensajes precisos. Carga de instrucciones con líneas y rechazos estables, desbordamiento, primera fila inválida y validación de rutas/cabeceras. |
| `test_fee.cpp` | 5 | Tarifa fija + variable con *half-up*, mitades exactas, recortes mínimo/máximo, `bps=0`, importes no positivos y desbordamiento. |
| `test_routing.cpp` | 8 | Riel más barato, desempates por liquidación e id, rieles inactivos/divisa/límites, orden por prioridad e id con capacidad, capacidad agotada, rechazos ordenados por línea, agregados multimoneda y lote vacío. |
| `test_report.cpp` | 8 | Secciones completas, secciones vacías como `(none)`, rechazos en orden de línea, forma/orden/valores del JSON, rechazos y arrays vacíos, formato de dinero, creación de directorios y destinos no escribibles. |
| `test_cli.cpp` | 9 | Datos de ejemplo con salida `4`, `--fail-on never`, JSON en fichero anidado, opciones con `=`, valores por defecto explícitos, errores fatales, errores de uso, ayuda/versión y errores de enrutamiento sin excepciones. |

Infraestructura de pruebas:

- `tests/test_support.hpp`: utilidades para crear ficheros temporales, capturar `std::ostream` y comparar cadenas.
- Todas las pruebas de CLI llaman a `finroute::execute` con vectores de argumentos y `std::ostringstream`; no se lanzan procesos.
- Resultado local: 42 casos y 387 aserciones superadas; cobertura 601/618 líneas (97,2 %), 923/1070 ramas (86,3 %) y 38/38 funciones (100 %).

## 7. Scripts e integración continua

- `build.sh`: configura CMake (generador del sistema o `CMAKE_GENERATOR`), compila en `Release` y genera `build/finroute` y `build/finroute_tests`.
- `check.sh`: configura `build-coverage` en `Debug` con `FINROUTE_ENABLE_COVERAGE=ON`, ejecuta `ctest` y aplica gcovr con umbrales del 85 % en líneas y ramas; genera `coverage.txt`, `coverage.xml` y `coverage.html`.
- `run.sh`: ejecuta el binario con los datos de ejemplo, escribe `output/finroute-report.txt` y `output/finroute-report.json`, muestra el informe de texto y devuelve `4` (esperado por los rechazos).
- `Makefile`: `build`, `check`, `run` y `clean`.
- `.github/workflows/finroute-ci.yml`: `ubuntu-latest`, `actions/checkout@v4`, instalación de Ninja y gcovr, `bash ./build.sh` y `bash ./check.sh` en `FINROUTE`, con filtros de ruta `FINROUTE/**` y el propio workflow. No se ha ejecutado en GitHub desde este entorno; la verificación local fue en Windows.

## 8. Limitaciones de diseño

- Simulación sin persistencia: cada ejecución parte de los dos CSV y no mantiene estado.
- Sin conversión de divisas, feriados, ventanas de corte ni congestión.
- Solo texto y JSON; sin salida CSV ni API HTTP.
- El CSV de rieles no admite filas inválidas parciales.
- Los desbordamientos de `std::int64_t` son errores fatales, no rechazos de fila.
- Los datos y tarifas son ficticios y no reflejan condiciones reales.
