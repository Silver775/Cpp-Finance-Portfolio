# FINROUTE — Catálogo de casos de prueba

Todas las pruebas son automatizadas con doctest 2.4.11 y se ejecutan con `./check.sh` (o directamente con `./build/finroute_tests`). Resultado local de referencia: **42 casos superados, 387 aserciones, 0 fallos**.

## 1. Carga de CSV (`test_csv.cpp`, 12 casos)

| Caso | Resultado esperado |
|---|---|
| Rieles válidos | Se cargan todos los campos, incluido `active` en mayúsculas o minúsculas |
| Fichero solo con cabecera, líneas vacías, CRLF y espacios | Catálogo vacío; líneas vacías ignoradas y campos recortados |
| Campos entrecomillados | Comas dentro de comillas, comillas escapadas `""` y signos `+` en enteros |
| Cabeceras entrecomilladas, espacios finales, campos multilínea y CR aislado | El analizador CSV los admite y numera correctamente |
| Rutas nulas, inexistentes y directorios | Error fatal con mensaje `cannot read ...` |
| Cabeceras inválidas y problemas estructurales | Error con la cabecera esperada o el número de columnas |
| CSV mal formado | Comilla sin cerrar o carácter tras la comilla de cierre → error de sintaxis |
| Valores de riel inválidos | Cada campo fuera de rango o con formato incorrecto produce un mensaje preciso con la línea |
| Instrucciones válidas y líneas | Se conservan las filas válidas y su número de línea ignorando líneas vacías |
| Instrucciones inválidas | Cada fila inválida se rechaza con su motivo estable en el orden de comprobaciones |
| Desbordamiento y primera fila inválida | Los números fuera de rango se rechazan; una primera fila inválida no reserva su identificador |
| Rutas, cabeceras y sintaxis de instrucciones | Errores fatales para fichero inexistente, cabecera incorrecta o CSV mal formado |

## 2. Comisiones (`test_fee.cpp`, 5 casos)

| Caso | Entrada | Resultado esperado |
|---|---|---|
| Fija más variable | Riel con parte fija y variable, importe positivo | `fixed + round_half_up(amount * bps / 10000)` recortado a `[min, max]` |
| Mitades exactas | Importe y `bps` que producen fracción `x.5` | Redondea hacia arriba |
| Recortes mínimo y máximo | Comisión bruta por debajo del mínimo o por encima del máximo | Se aplica `min_fee_minor` o `max_fee_minor` |
| `variable_fee_bps = 0` | Riel solo con tarifa fija | La comisión es la tarifa fija recortada |
| Importe no positivo y desbordamiento | `amountMinor <= 0` o producto fuera de `std::int64_t` | `std::invalid_argument` / `std::overflow_error` |

## 3. Enrutamiento (`test_routing.cpp`, 8 casos)

| Caso | Resultado esperado |
|---|---|
| Riel más barato | Se elige la comisión mínima y se calculan uso por riel y totales |
| Desempates | A igual comisión gana menor liquidación; si persiste, menor `rail_id` |
| Rieles no elegibles | Se ignoran rieles inactivos, de otra divisa o con importe fuera de límites |
| Prioridad, identificador y capacidad | Se procesa por prioridad y luego por identificador, consumiendo capacidad en ese orden |
| Capacidad agotada | La instrucción se rechaza con `NO_ELIGIBLE_RAIL` y no consume más capacidad |
| Rechazos previos | Los rechazos de validación se conservan y todos se ordenan por línea |
| Agregados multimoneda | Uso por riel ordenado por `rail_id` y totales por divisa ordenados por código |
| Lote vacío | Informe con listas vacías y resumen a cero |

## 4. Informes (`test_report.cpp`, 8 casos)

| Caso | Resultado esperado |
|---|---|
| Texto completo | Encabezado, secciones y columnas fijas con todos los datos |
| Secciones vacías | Se muestran como `(none)` |
| Rechazos en texto | Aparecen ordenados por línea |
| JSON estable | Claves, orden, tipos y valores documentados |
| JSON con rechazos y arrays vacíos | `rejects`, `routes` y `railUsage` se serializan correctamente |
| Formato de dinero | Dos decimales con punto y signo para negativos |
| Escritura en directorio anidado | Se crean los directorios padre y se conservan los saltos `\n` |
| Destino no escribible | Error `cannot write report:` |

## 5. CLI (`test_cli.cpp`, 9 casos)

| Caso | Resultado esperado |
|---|---|
| Datos de ejemplo | Informe de texto, 10 rutas y 7 rechazos, salida `4` |
| `--fail-on never` | Mismo informe con salida `0` |
| JSON en fichero anidado | Se crea el directorio y el JSON es válido |
| Opciones con `=` | Se aceptan `--rails=...`, `--format=json`, etc.; salida `0` si todo se enruta |
| Entradas ausentes o inválidas | Salida `12` con `error: ...` en `stderr` |
| Opciones inválidas | Salida `2` con mensaje y ayuda en `stderr` |
| Valores por defecto explícitos | `--format text` y `--fail-on rejects` funcionan igual que la omisión |
| Ayuda y versión | `--help`/`-h` y `--version`/`-V` devuelven `0` y la salida esperada |
| Errores de enrutamiento | La CLI imprime `error: ...` y devuelve `12` en lugar de lanzar una excepción |
