# FINROUTE — Funcionamiento

Este documento describe con detalle qué hace FINROUTE, cómo interpreta sus dos ficheros CSV, cómo decide el riel de cada instrucción y cómo se construyen los informes.

## 1. Visión general

FINROUTE recibe dos rutas de ficheros:

1. Un **catálogo de rieles** (`--rails`): cada riel define una divisa, una tarifa fija, una tarifa variable en puntos básicos, una comisión mínima y máxima, un importe mínimo y máximo, una capacidad diaria opcional, un tiempo de liquidación y si está activo.
2. Un **lote de instrucciones** (`--instructions`): cada instrucción tiene identificador, cliente, divisa, importe en unidades menores y prioridad.

El flujo es siempre el mismo:

1. Cargar y validar el catálogo de rieles. Cualquier problema es fatal (código `12`).
2. Cargar las instrucciones. Las filas válidas forman el lote; las inválidas se convierten en rechazos con motivo.
3. Enrutar las instrucciones válidas por orden de prioridad e identificador, descontando capacidad.
4. Renderizar el informe en texto o JSON y escribirlo en `--output` o en la salida estándar.

No hay estado entre ejecuciones ni acceso a red. La capacidad diaria solo se consume dentro de una ejecución.

## 2. Lectura de CSV

Ambos ficheros se leen como UTF-8 con un analizador propio compatible con RFC 4180:

- La cabecera debe coincidir exactamente, en nombres y orden, con la esperada. Si no, el proceso termina con `12` y un mensaje como `rails file: invalid header; expected rail_id,name,...`.
- Los campos pueden ir entre comillas dobles; una comilla literal se escribe `""`.
- Se admiten campos multilínea entre comillas y finales de línea CRLF, LF o CR.
- Se recortan los espacios y tabuladores alrededor de cada valor y de la cabecera.
- Las líneas vacías (o solo con espacios) se ignoran por completo: no cuentan para la numeración.
- La cabecera es la línea `1`; la primera fila de datos es la línea `2`. Los números de línea de los mensajes e informes siguen esta regla.
- Una comilla sin cerrar, un carácter inesperado tras una comilla de cierre o un número de columnas distinto del esperado producen un error fatal de CSV (`invalid CSV in <etiqueta>: <ruta> (...)`), salvo en instrucciones con un número incorrecto de columnas, que se rechazan como `INVALID_COLUMNS`.

## 3. Catálogo de rieles (`rails.csv`)

Cabecera esperada:

```csv
rail_id,name,currency,fixed_fee_minor,variable_fee_bps,min_fee_minor,max_fee_minor,min_amount_minor,max_amount_minor,daily_capacity_minor,settlement_minutes,active
```

Todas las filas se validan de forma estricta; la primera fila inválida aborta la ejecución con `invalid rails file: line <N>: <motivo>`:

| Campo | Regla | Mensaje de ejemplo |
|---|---|---|
| `rail_id` | `^[A-Z][A-Z0-9-]{1,23}$` y único en el fichero | `rail_id must match ^[A-Z][A-Z0-9-]{1,23}$` / `duplicate rail_id <id>` |
| `name` | Texto no vacío de 1 a 60 caracteres | `name must be 1-60 characters` |
| `currency` | Exactamente 3 letras mayúsculas | `currency must be 3 uppercase letters` |
| `fixed_fee_minor` | Entero entre `0` y `1 000 000 000 000` | `fixed_fee_minor must be between 0 and 1000000000000` |
| `variable_fee_bps` | Entero entre `0` y `10000` | `variable_fee_bps must be between 0 and 10000` |
| `min_fee_minor` | Entero entre `0` y `1 000 000 000 000` | `min_fee_minor must be between 0 and 1000000000000` |
| `max_fee_minor` | `>= min_fee_minor` y `<= 1 000 000 000 000` | `max_fee_minor must be >= min_fee_minor and <= 1000000000000` |
| `min_amount_minor` | Entero entre `1` y `1 000 000 000 000` | `min_amount_minor must be between 1 and 1000000000000` |
| `max_amount_minor` | `>= min_amount_minor` y `<= 1 000 000 000 000` | `max_amount_minor must be >= min_amount_minor and <= 1000000000000` |
| `daily_capacity_minor` | Entero entre `0` y `1 000 000 000 000 000`; `0` = sin límite | `daily_capacity_minor must be between 0 and 1000000000000000` |
| `settlement_minutes` | Entero entre `0` y `10080` | `settlement_minutes must be between 0 and 10080` |
| `active` | `true` o `false` (sin distinguir mayúsculas) | `active must be true or false` |

- Un entero no numérico o fuera de `std::int64_t` produce `<campo> must be an integer`.
- Se permite un catálogo sin filas de datos: todas las instrucciones válidas se rechazan con `NO_ELIGIBLE_RAIL`.
- Los rieles inactivos se cargan y se muestran en el catálogo, pero nunca son elegibles.

## 4. Instrucciones (`instructions.csv`)

Cabecera esperada:

```csv
instruction_id,client_id,currency,amount_minor,priority
```

Cada fila se comprueba en este orden; la primera comprobación que falla determina el rechazo y la fila no se procesa:

| Orden | Comprobación | Motivo de rechazo |
|---:|---|---|
| 1 | Exactamente 5 columnas | `INVALID_COLUMNS` |
| 2 | `instruction_id` cumple `^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$` | `INVALID_INSTRUCTION_ID` |
| 3 | `client_id` cumple la misma expresión | `INVALID_CLIENT_ID` |
| 4 | `currency` cumple `^[A-Z]{3}$` | `INVALID_CURRENCY` |
| 5 | `amount_minor` es entero entre `1` y `1 000 000 000 000` | `INVALID_AMOUNT` |
| 6 | `priority` es entero entre `1` y `9` | `INVALID_PRIORITY` |
| 7 | `instruction_id` no apareció en una fila válida anterior | `DUPLICATE_INSTRUCTION_ID` |

- Los rechazos por formato conservan el identificador bruto de la fila (vacío si la celda está vacía); en `INVALID_COLUMNS` se muestra la primera columna si existe.
- Los rechazos se ordenan por número de línea ascendente en el informe.
- Un rechazo de validación nunca detiene el lote; un error estructural de CSV (comillas mal formadas, por ejemplo) sí es fatal.
- Las filas con un número de columnas distinto de 5 se rechazan sin intentar interpretar el resto.

## 5. Comisiones

La comisión de un riel para un importe se calcula solo con enteros de 64 bits:

```text
bruta = fixed_fee_minor + round_half_up(amount_minor * variable_fee_bps / 10000)
fee   = clamp(bruta, min_fee_minor, max_fee_minor)
```

- El redondeo *half-up* se implementa como `(amount_minor * variable_fee_bps + 5000) / 10000`.
- Si `variable_fee_bps` es `0`, la comisión es la tarifa fija recortada.
- La comisión nunca sale del intervalo `[min_fee_minor, max_fee_minor]`.
- Un importe no positivo lanza `std::invalid_argument`; un producto o una suma que no caben en `std::int64_t` lanzan `std::overflow_error` y se convierten en error fatal.
- Todos los importes se manejan en unidades menores (céntimos) y solo se formatean a dos decimales con punto en los informes (`25.00`, `0.08`).

## 6. Enrutamiento

1. **Orden de procesamiento**: las instrucciones válidas se ordenan por `priority` ascendente y, a igualdad, por `instruction_id` ascendente (orden lexicográfico). Las instrucciones con prioridad menor se enrutan primero y consumen capacidad antes.
2. **Elegibilidad de un riel**: debe estar `active`, tener la misma divisa que la instrucción, cumplir `min_amount_minor <= amount_minor <= max_amount_minor` y, si su capacidad diaria es positiva, conservar capacidad restante suficiente (`restante >= amount_minor`). La capacidad se descuenta del importe de cada instrucción enrutada a ese riel.
3. **Selección**: entre los rieles elegibles se elige el de comisión más baja. Empates: menor `settlement_minutes`; si persiste el empate, menor `rail_id` en orden lexicográfico.
4. **Sin riel elegible**: la instrucción se rechaza con `NO_ELIGIBLE_RAIL` y no consume capacidad.
5. **Uso por riel**: solo aparecen los rieles que enrutaron al menos una instrucción, ordenados por `rail_id`. La capacidad restante es `unlimited` (JSON `null`) cuando la capacidad del riel es `0`; en caso contrario se muestra la capacidad restante, que puede quedar en `0.00`.
6. **Totales por divisa**: se agrupan las instrucciones enrutadas por divisa, ordenadas por código de divisa ascendente, con número de operaciones, suma de importes y suma de comisiones.

El motor es puro: recibe el catálogo y el lote ya cargados y devuelve un `RoutingReport` con rutas, rechazos, uso por riel y resumen. No conoce ficheros, argumentos ni formato de salida.

## 7. Informes

### 7.1 Texto

Estructura:

```text
FINROUTE routing report
=======================

Routed payments (N):
  #  Line  Instruction  Client   Currency  Amount      Rail        Fee     Settlement
...

Rejected instructions (N):
  Line  Instruction  Reason
...

Rail usage (N):
  Rail  Currency  Routed  Amount  Fees  Remaining capacity
...

Totals by currency:
  Currency  Routed  Amount  Fees
...

Summary: routed=R, rejected=J
```

- Las secciones vacías muestran `(none)`.
- Las columnas se alinean con espacios y los importes usan dos decimales.
- El orden de las rutas es el de procesamiento (prioridad e identificador), el de los rechazos es por línea y el del uso por riel es por `rail_id`.
- El texto termina con un salto de línea `\n` y no contiene colores ANSI.
- Con los datos de ejemplo, el informe es byte a byte idéntico al de la versión Java del portfolio (mismo hash SHA-256).

### 7.2 JSON

Objeto con las claves `routes`, `rejects`, `railUsage` y `summary`:

```json
{
  "routes": [
    {
      "line": 2,
      "instructionId": "INS-1001",
      "clientId": "CLI-001",
      "currency": "EUR",
      "amountMinor": 2500,
      "priority": 1,
      "railId": "EU-INSTANT",
      "feeMinor": 8,
      "settlementMinutes": 1
    }
  ],
  "rejects": [
    { "line": 8, "instructionId": "INS-1007", "reason": "NO_ELIGIBLE_RAIL" }
  ],
  "railUsage": [
    {
      "railId": "EU-INSTANT",
      "currency": "EUR",
      "routedCount": 2,
      "amountMinor": 5000,
      "feeMinor": 16,
      "remainingCapacityMinor": 0
    }
  ],
  "summary": {
    "routedCount": 10,
    "rejectedCount": 7,
    "totalsByCurrency": {
      "EUR": { "routedCount": 6, "amountMinor": 817500, "feeMinor": 173 }
    }
  }
}
```

- Se usa `nlohmann::ordered_json` con sangría de dos espacios y un salto de línea final.
- `remainingCapacityMinor` es `null` para rieles sin límite de capacidad.
- El orden de claves es el mostrado. nlohmann/json escribe `"clave": valor` con un espacio tras los dos puntos, por lo que el espaciado no es byte a byte igual al de Jackson, pero claves, orden, tipos y valores coinciden con la versión Java.
- Los ficheros se escriben como UTF-8 sin alterar los saltos `\n`; si el directorio de destino no existe, se crea.

## 8. CLI y códigos de salida

```text
Usage: finroute [-hV] [--fail-on=rejects|never] [--format=text|json]
                --instructions=CSV [--output=FILE] --rails=CSV
```

| Código | Significado |
|---:|---|
| `0` | Ejecución correcta (sin rechazos o con `--fail-on never`); también `--help` y `--version`. |
| `2` | Error de uso: opción desconocida, argumento posicional, opción obligatoria ausente o valor de opción inválido. El mensaje y la ayuda se escriben en `stderr`. |
| `4` | El informe contiene al menos una instrucción rechazada y `--fail-on` es `rejects` (valor por defecto). |
| `12` | Error fatal: fichero inexistente, cabecera CSV inválida, fila de riel inválida, CSV mal formado, error de E/S, desbordamiento u otra excepción no controlada. El mensaje se escribe en `stderr` como `error: <mensaje>`. |

- Las opciones aceptan `--opcion valor` y `--opcion=valor`.
- `--help` y `--version` tienen prioridad sobre cualquier otro argumento o error de análisis.
- La ayuda es texto plano sin colores ANSI.
- `--format` y `--fail-on` aceptan explícitamente sus valores por defecto (`text` y `rejects`).

## 9. Resultado con los datos de ejemplo

`data/rails.csv` define 7 rieles (6 activos y `LEGACY-EUR` inactivo) y `data/instructions.csv` contiene 17 instrucciones ficticias. Resultado verificado: **10 enrutadas y 7 rechazadas**.

### 9.1 Enrutadas (en orden de procesamiento)

| # | Línea | Instrucción | Cliente | Divisa | Importe | Riel | Comisión | Liquidación |
|---:|---:|---|---|---|---:|---|---:|---:|
| 1 | 2 | INS-1001 | CLI-001 | EUR | 25.00 | EU-INSTANT | 0.08 | 1 min |
| 2 | 3 | INS-1002 | CLI-002 | EUR | 25.00 | EU-INSTANT | 0.08 | 1 min |
| 3 | 6 | INS-1005 | CLI-005 | EUR | 3000.00 | EU-CORE | 0.55 | 240 min |
| 4 | 4 | INS-1003 | CLI-003 | EUR | 25.00 | EU-CORE | 0.25 | 240 min |
| 5 | 5 | INS-1004 | CLI-004 | EUR | 100.00 | EU-BATCH | 0.02 | 1440 min |
| 6 | 9 | INS-1008 | CLI-008 | GBP | 500.00 | UK-FAST | 0.55 | 3 min |
| 7 | 11 | INS-1010 | CLI-010 | USD | 5000.00 | US-WIRE | 1.20 | 30 min |
| 8 | 12 | INS-1011 | CLI-011 | USD | 200.00 | US-ACH | 0.18 | 720 min |
| 9 | 7 | INS-1006 | CLI-006 | EUR | 5000.00 | EU-CORE | 0.75 | 240 min |
| 10 | 10 | INS-1009 | CLI-009 | USD | 3600.00 | US-WIRE | 1.20 | 30 min |

Observaciones: `EU-INSTANT` tiene capacidad diaria de `5000` y la agota con las dos primeras instrucciones de 2500 (prioridad 1), de modo que INS-1003 (prioridad 2) ya no puede usarla y pasa a `EU-CORE`. `INS-1004` (prioridad 2) elige `EU-BATCH` porque su comisión (0.02) es menor que la de `EU-CORE` (0.26). En USD, `INS-1009` empata a comisión `120` entre `US-ACH` y `US-WIRE` y gana `US-WIRE` por menor liquidación (30 frente a 720 minutos).

### 9.2 Rechazadas

| Línea | Instrucción | Motivo |
|---:|---|---|
| 8 | INS-1007 | `NO_ELIGIBLE_RAIL` (importe EUR de 6 000 000 sin riel activo que lo admita) |
| 13 | INS-1012 | `INVALID_AMOUNT` (`amount_minor` = 0) |
| 14 | INS-1013 | `INVALID_CURRENCY` (`euro`) |
| 15 | INS-1014 | `NO_ELIGIBLE_RAIL` (no hay riel activo en JPY) |
| 16 | INS-1004 | `DUPLICATE_INSTRUCTION_ID` (repite el identificador de la línea 5) |
| 17 | INS-1015 | `INVALID_PRIORITY` (prioridad 10) |
| 18 | *(vacío)* | `INVALID_INSTRUCTION_ID` (identificador vacío) |

### 9.3 Uso por riel y totales

| Riel | Divisa | Enrutadas | Importe | Comisiones | Capacidad restante |
|---|---|---:|---:|---:|---:|
| EU-BATCH | EUR | 1 | 100.00 | 0.02 | unlimited |
| EU-CORE | EUR | 3 | 8025.00 | 1.55 | unlimited |
| EU-INSTANT | EUR | 2 | 50.00 | 0.16 | 0.00 |
| UK-FAST | GBP | 1 | 500.00 | 0.55 | unlimited |
| US-ACH | USD | 1 | 200.00 | 0.18 | unlimited |
| US-WIRE | USD | 2 | 8600.00 | 2.40 | unlimited |

| Divisa | Enrutadas | Importe | Comisiones |
|---|---:|---:|---:|
| EUR | 6 | 8175.00 | 1.73 |
| GBP | 1 | 500.00 | 0.55 |
| USD | 3 | 8800.00 | 2.58 |

Resumen: `routed=10, rejected=7`.

## 10. Errores y límites

- El CSV de rieles no admite filas inválidas parciales: cualquier error es fatal.
- El CSV de instrucciones solo admite filas con exactamente 5 columnas; las filas con comillas mal formadas o errores estructurales abortan la ejecución como error fatal.
- No hay conversión de divisas: una instrucción solo puede usar rieles de su misma divisa.
- No se modelan feriados, ventanas de corte, horarios de liquidación ni congestión; `settlement_minutes` es un valor fijo del riel.
- Los números grandes que desbordan `std::int64_t` en el cálculo de comisiones o en las sumas se detectan y se propagan como error fatal; no se convierten en rechazo de fila.
- Solo existen los formatos de salida de texto y JSON; no hay salida CSV ni API HTTP.
