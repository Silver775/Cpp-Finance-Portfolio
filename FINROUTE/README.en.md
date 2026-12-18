# FINROUTE

**[Lee esta documentación en español](README.md)**

**Payment routing engine and fee simulation with C++20, deterministic CSV inputs and text and JSON reports**

FINROUTE reads a payment rail catalogue (fees, limits, daily capacity and settlement time) and a payment instruction file. It validates every instruction, rejects invalid ones with a stable reason code, assigns valid ones to the cheapest eligible rail and produces a reproducible report in text or JSON.

> Educational portfolio project. It uses fictional data, does not connect to real payment networks, does not handle real balances or accounts and is not a production treasury system.

## Features

- C++20 command-line application with no external runtime dependencies, built with CMake as `build/finroute` (`finroute.exe` on Windows).
- Strict rail CSV loading: any invalid row is a fatal error with line and reason.
- Tolerant instruction CSV loading: invalid rows are rejected with stable codes and the rest of the batch continues.
- Deterministic routing engine: ascending priority and, on ties, ascending instruction id; for each instruction it picks the active rail in the same currency with sufficient amount limits and capacity that has the lowest fee (ties: lower settlement time, then lower `rail_id`).
- Fees in integer minor units (`std::int64_t`) using *half-up* rounding and per-rail minimum and maximum bounds; no floating point.
- Per-rail daily capacity: rails with positive capacity consume it as instructions are routed; `0` means unlimited capacity.
- Fixed-column text reports and two-space indented JSON reports, both with `\n` line endings and stable ordering. The sample text report is byte-for-byte identical to the Java version of the portfolio and the JSON carries the same keys and values.
- Distinct exit codes: `0` success, `2` usage error, `4` rejected instructions present (default policy) and `12` fatal error.
- `build.sh`, `check.sh`, `run.sh`, `Makefile`, fictional sample data and quality gates with doctest and gcovr.

## Requirements and execution

Requires CMake 3.20+, a C++20 compiler (tested with MinGW-w64 g++ 13.1.0) and, for `check.sh`, `gcovr` 8.9. Locally verified on Windows with CMake 3.31.6, Ninja 1.12.1, g++ 13.1.0, doctest 2.4.11 and gcovr 8.9. From this directory:

```bash
./build.sh
./run.sh
./check.sh
```

- `./build.sh` configures CMake (default generator or `CMAKE_GENERATOR` when set), builds in `Release` and produces `build/finroute` (`build/finroute.exe` on Windows) and `build/finroute_tests`.
- `./run.sh` runs the binary on the sample data, writes `output/finroute-report.txt` and `output/finroute-report.json` and prints the text report. It exits `4`, which is expected because the sample batch contains rejected instructions; `--fail-on never` forces `0`.
- `./check.sh` builds a second instrumented configuration in `build-coverage`, runs the doctest suite and enforces gcovr gates of 85 % for lines and branches; it generates `coverage.txt`, `coverage.xml` and `coverage.html` inside `build-coverage/`.

`Makefile` targets:

```bash
make build
make check
make run
make clean
```

If the binary does not exist, `./run.sh` builds it first. Sample data lives in `data/rails.csv` and `data/instructions.csv`.

## CLI usage

```text
Usage: finroute [-hV] [--fail-on=rejects|never] [--format=text|json]
                --instructions=CSV [--output=FILE] --rails=CSV
Routes fictional payment instructions to the cheapest eligible rail.
```

| Option | Required | Description |
|---|---|---|
| `--rails=CSV` | Yes | CSV file with the rail catalogue and tariffs. |
| `--instructions=CSV` | Yes | CSV file with payment instructions. |
| `--format=text\|json` | No | Report format: `text` (default) or `json`. |
| `--output=FILE` | No | Writes the report to `FILE` (UTF-8, `\n`) instead of standard output. |
| `--fail-on=rejects\|never` | No | Exit policy: `rejects` (default, exits `4` when there are rejects) or `never` (always `0` when the run succeeds). |
| `-h`, `--help` | — | Prints help and exits `0`. |
| `-V`, `--version` | — | Prints `finroute 1.0.0` and exits `0`. |

Options accept both `--option value` and `--option=value`. `--help` and `--version` take precedence over any other argument or parse error, matching the Java reference CLI.

Examples:

```bash
# Text report on screen (exits 4 with the sample data)
./build/finroute --rails data/rails.csv --instructions data/instructions.csv

# JSON report to a file, forcing exit 0
./build/finroute --rails data/rails.csv --instructions data/instructions.csv \
  --format json --output output/finroute-report.json --fail-on never
```

### Exit codes

| Code | Meaning |
|---:|---|
| `0` | Successful run (no rejects or `--fail-on never`); also `--help` and `--version`. |
| `2` | Usage error: unknown option, positional argument, missing required option or invalid option value. Message and help text go to `stderr`. |
| `4` | The report contains at least one rejected instruction and `--fail-on` is `rejects` (default). |
| `12` | Fatal error: missing file, invalid CSV header, invalid rail row, malformed CSV, I/O error or any other unhandled exception. The message is written to `stderr` as `error: <message>`. |

Help is plain text without ANSI colours so output is stable in consoles and CI.

## Input formats

Both files are read as UTF-8 with a custom RFC 4180 CSV parser: header on the first line, double quotes with escaped quotes (`""`), CRLF, LF or CR line endings, blank lines ignored and surrounding whitespace trimmed from every value. The header must match the expected names and order exactly; otherwise the process exits with code `12`. Blank lines are ignored and not counted: in messages and reports, the header is line `1` and the first data row is line `2`.

### `rails.csv`

Expected header:

```csv
rail_id,name,currency,fixed_fee_minor,variable_fee_bps,min_fee_minor,max_fee_minor,min_amount_minor,max_amount_minor,daily_capacity_minor,settlement_minutes,active
```

Every row is validated strictly; the first invalid row aborts the run with `invalid rails file: line <N>: <reason>`:

| Field | Rule |
|---|---|
| `rail_id` | `^[A-Z][A-Z0-9-]{1,23}$` and unique in the file. |
| `name` | Non-empty text, 1 to 60 characters. |
| `currency` | Exactly 3 uppercase letters (`EUR`, `GBP`, `USD`, ...). |
| `fixed_fee_minor` | Integer between `0` and `1,000,000,000,000`. |
| `variable_fee_bps` | Integer between `0` and `10000` (basis points; `10` = 0.10 %). |
| `min_fee_minor` | Integer between `0` and `1,000,000,000,000`. |
| `max_fee_minor` | Integer `>= min_fee_minor` and `<= 1,000,000,000,000`. |
| `min_amount_minor` | Integer between `1` and `1,000,000,000,000`. |
| `max_amount_minor` | Integer `>= min_amount_minor` and `<= 1,000,000,000,000`. |
| `daily_capacity_minor` | Integer between `0` and `1,000,000,000,000,000`; `0` = unlimited. |
| `settlement_minutes` | Integer between `0` and `10080` (7 days). |
| `active` | `true` or `false` (case-insensitive). Inactive rails are loaded but never eligible. |

Zero data rows are allowed (empty catalogue): every valid instruction is rejected with `NO_ELIGIBLE_RAIL`.

### `instructions.csv`

Expected header:

```csv
instruction_id,client_id,currency,amount_minor,priority
```

Each row is checked in this order; the first failing check determines the reject reason and the row is not processed:

| Order | Check | Reject reason |
|---:|---|---|
| 1 | Exactly 5 columns | `INVALID_COLUMNS` |
| 2 | `instruction_id` matches `^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$` | `INVALID_INSTRUCTION_ID` |
| 3 | `client_id` matches the same expression | `INVALID_CLIENT_ID` |
| 4 | `currency` matches `^[A-Z]{3}$` | `INVALID_CURRENCY` |
| 5 | `amount_minor` is an integer between `1` and `1,000,000,000,000` | `INVALID_AMOUNT` |
| 6 | `priority` is an integer between `1` and `9` | `INVALID_PRIORITY` |
| 7 | `instruction_id` did not appear in an earlier valid row | `DUPLICATE_INSTRUCTION_ID` |

Format rejects keep the raw instruction id from the row (empty when the cell is empty); `INVALID_COLUMNS` shows the first column when present. Rejects are sorted by ascending line number in the report. A validation reject never stops the batch.

## Routing rules

1. **Processing order**: valid instructions are sorted by ascending `priority` and, on ties, ascending `instruction_id` (lexicographic). Lower-priority instructions are routed first and consume capacity first.
2. **Rail eligibility**: the rail must be `active`, have the same currency as the instruction, satisfy `min_amount_minor <= amount_minor <= max_amount_minor` and, when its daily capacity is positive, keep enough remaining capacity (`remaining >= amount_minor`). Capacity is reduced by the amount of every instruction routed to that rail.
3. **Fee**: `clamp(fixed_fee_minor + round_half_up(amount_minor * variable_fee_bps / 10000), min_fee_minor, max_fee_minor)`. Integer *half-up* rounding is computed as `(amount_minor * variable_fee_bps + 5000) / 10000`; the fee never leaves `[min_fee_minor, max_fee_minor]`.
4. **Selection**: among eligible rails, the one with the lowest fee wins. Ties: lower `settlement_minutes`; if still tied, lower `rail_id` lexicographically.
5. **No eligible rail**: the instruction is rejected with `NO_ELIGIBLE_RAIL` and consumes no capacity.
6. **Rail usage**: only rails that routed at least one instruction appear, sorted by `rail_id`. Remaining capacity is `unlimited` (JSON `null`) when the rail capacity is `0`; otherwise the remaining capacity is shown and may reach `0.00`.
7. **Totals by currency**: routed instructions are grouped by currency, sorted by ascending currency code, with instruction count, amount sum and fee sum.

All amounts are 64-bit integers in minor units (cents) and are only formatted with two decimals and a dot in reports (`25.00`, `0.08`).

## Sample result

`data/rails.csv` defines 7 rails (6 active and inactive `LEGACY-EUR`) and `data/instructions.csv` contains 17 fictional instructions. Verified result: **10 routed and 7 rejected**.

### Routed (in processing order)

| # | Line | Instruction | Client | Currency | Amount | Rail | Fee | Settlement |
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

Sample batch notes: `EU-INSTANT` has daily capacity `5000` and exhausts it with the first two 2500 instructions (priority 1), so INS-1003 (priority 2) can no longer use it and moves to `EU-CORE`. `INS-1004` (priority 2) picks `EU-BATCH` because its fee (0.02) is lower than `EU-CORE`'s (0.26). In USD, `INS-1009` ties at fee `120` between `US-ACH` and `US-WIRE` and `US-WIRE` wins on lower settlement time (30 vs 720 minutes).

### Rejected

| Line | Instruction | Reason |
|---:|---|---|
| 8 | INS-1007 | `NO_ELIGIBLE_RAIL` (EUR amount of 6,000,000 with no active rail accepting it) |
| 13 | INS-1012 | `INVALID_AMOUNT` (`amount_minor` = 0) |
| 14 | INS-1013 | `INVALID_CURRENCY` (`euro`) |
| 15 | INS-1014 | `NO_ELIGIBLE_RAIL` (no active rail for JPY) |
| 16 | INS-1004 | `DUPLICATE_INSTRUCTION_ID` (repeats the id from line 5) |
| 17 | INS-1015 | `INVALID_PRIORITY` (priority 10) |
| 18 | *(empty)* | `INVALID_INSTRUCTION_ID` (empty id) |

### Rail usage and totals

| Rail | Currency | Routed | Amount | Fees | Remaining capacity |
|---|---|---:|---:|---:|---:|
| EU-BATCH | EUR | 1 | 100.00 | 0.02 | unlimited |
| EU-CORE | EUR | 3 | 8025.00 | 1.55 | unlimited |
| EU-INSTANT | EUR | 2 | 50.00 | 0.16 | 0.00 |
| UK-FAST | GBP | 1 | 500.00 | 0.55 | unlimited |
| US-ACH | USD | 1 | 200.00 | 0.18 | unlimited |
| US-WIRE | USD | 2 | 8600.00 | 2.40 | unlimited |

| Currency | Routed | Amount | Fees |
|---|---:|---:|---:|
| EUR | 6 | 8175.00 | 1.73 |
| GBP | 1 | 500.00 | 0.55 |
| USD | 3 | 8800.00 | 2.58 |

Summary: `routed=10, rejected=7`.

## Report formats

### Text

Header `FINROUTE routing report` underlined with `=`, followed by the sections `Routed payments (N):`, `Rejected instructions (N):`, `Rail usage (N):`, `Totals by currency:` and the closing line `Summary: routed=R, rejected=J`. Empty sections show `(none)`. Columns are space-aligned and every amount uses two decimals.

### JSON

Object with keys `routes`, `rejects`, `railUsage` and `summary`:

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

In the real JSON output, indentation is two spaces and object keys appear in the order shown; `remainingCapacityMinor` is `null` for unlimited rails. nlohmann/json writes `"key": value` with one space after the colon, so whitespace is not byte-for-byte identical to Jackson, but keys, order, types and values match the Java version. Files generated by `./run.sh` live in `output/finroute-report.txt` and `output/finroute-report.json` (ignored by Git).

## Sample data

- `data/rails.csv`: 7 fictional rails in EUR, GBP and USD with fixed and variable fees, amount limits, capacity and settlement; `LEGACY-EUR` is inactive.
- `data/instructions.csv`: 17 fictional instructions covering normal routing, capacity exhaustion, fee ties, inactive rails, currencies without rails and every reject reason.
- `output/`: destination of `./run.sh` reports (kept in Git with `.gitkeep`).

## Structure

- `include/finroute/`: public headers (`model.hpp`, `error.hpp`, `csv.hpp`, `service.hpp`, `report.hpp`, `cli.hpp`).
- `src/main.cpp`: entry point; delegates to `finroute::execute`.
- `src/cli.cpp`: manual option parsing, help, version, orchestration and error-to-exit-code translation.
- `src/csv.cpp`: shared RFC 4180 CSV parser, strict rail loader and instruction loader with rejects.
- `src/service.cpp`: `FeeCalculator` (integer fees) and `RoutingEngine` (ordering, eligibility, selection, capacity and aggregates).
- `src/report.cpp`: text and JSON formatters (`nlohmann::ordered_json`) and file writing.
- `src/model.cpp`: reject reason text conversion and money formatting.
- `third_party/`: vendored dependencies with their licences (`doctest` 2.4.11 and `nlohmann/json` 3.11.3).
- `tests/`: doctest suite (`test_csv.cpp`, `test_fee.cpp`, `test_routing.cpp`, `test_report.cpp`, `test_cli.cpp`) and `test_support.hpp`.
- `tests/casos_prueba.md`: test case catalogue (Spanish).
- `docs/funcionamiento.md`: formats, validations, rules and exit codes (Spanish).
- `docs/arquitectura.md`: layers, determinism, design decisions and tests (Spanish).
- `CMakeLists.txt`: static library `finroute_core`, executable `finroute`, tests `finroute_tests` and option `FINROUTE_ENABLE_COVERAGE`.

## Tests and quality

`./check.sh` builds in `Debug` with gcov instrumentation, runs the doctest suite and enforces two quality gates with gcovr:

- **Tests**: 42 doctest test cases with 387 assertions (12 CSV loading, 8 routing engine, 5 fees, 8 reports and 9 CLI).
- **gcovr 8.9 coverage** (excluding `third_party/`, `tests/`, `src/main.cpp` and unreachable or exception-only branches): minimum 85 % for lines and branches. Local result: 601/618 lines (97.2 %), 923/1070 branches (86.3 %) and 38/38 functions (100 %).
- **Warnings**: the library builds with `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` and the executable and tests with `-Wall -Wextra -Wpedantic -Werror` (MSVC uses `/W4 /WX`).

Tests use doctest 2.4.11, temporary files for CSV and output, and `std::ostream` capture to check CLI output and exit codes without spawning processes. No external services or network are used. Local reference result: 42 test cases passed, 0 failures.

## Continuous integration

Workflow [`../.github/workflows/finroute-ci.yml`](../.github/workflows/finroute-ci.yml) runs on `ubuntu-latest`, installs Ninja and gcovr, and runs `bash ./build.sh` and `bash ./check.sh` inside `FINROUTE` when `FINROUTE/**` or the workflow itself changes. It has not been executed on GitHub from this local environment.

## Known limits

- It is a deterministic simulation without persistence: every run starts from the two given CSV files and keeps no state between runs. Daily capacity is only consumed within one run.
- No currency conversion: an instruction can only use rails in its own currency.
- Holidays, cut-off windows, settlement schedules and congestion are not modelled; `settlement_minutes` is a fixed rail value.
- Only text and JSON output formats exist; there is no CSV output or HTTP API.
- The rail CSV admits no partial invalid rows: any error is fatal. The instructions CSV only admits rows with exactly 5 columns; rows with malformed quotes or CSV syntax errors abort the run as a fatal error.
- Large numbers that overflow `std::int64_t` in fee calculations or sums are detected and propagated as fatal errors; they are not converted into row rejects.
- Included data is fictional and fees are invented; they do not reflect real payment network terms.
- It is not a production system and does not replace a real treasury or routing engine.

## Licence

MIT. See [`../LICENSE`](../LICENSE).
