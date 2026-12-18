# RISKLENS

**[Lee esta documentación en español](README.md)**

**Payment risk decision REST API with C++20, a deterministic rule engine, idempotency and local JSON persistence**

RISKLENS evaluates every fictional payment against five configurable risk rules (high amount, cross-border operation, new customer with high amount, 24-hour evaluation velocity and recent prior decline), computes a score from 0 to 100, returns `ALLOW`, `REVIEW` or `DECLINE` with the ordered detail of every triggered rule, and stores the evaluation and its history. It exposes an HTTP/1.1 API, a deterministic console demo and health counters.

> Educational portfolio project. It uses fictional data, is not a real fraud engine, includes no authentication, TLS or high availability, and must not be used in production without additional controls.

## Features

- C++20 REST API with no external HTTP framework: an in-house HTTP/1.1 server over sockets (Winsock on Windows, POSIX elsewhere) with `POST /evaluations`, `GET /evaluations/{id}`, `GET /evaluations` and `GET /health`.
- Pure, ordered rule engine: all five rules are always evaluated (no short-circuit) and triggered rules are returned in a fixed order.
- Configurable score capped at 100 and decision thresholds: `score >= 70` → `DECLINE`, `score >= 30` → `REVIEW`, otherwise `ALLOW`.
- Optional idempotency through the `Idempotency-Key` header: same key and same payment → `200` with `replayed: true` and the stored evaluation; same key and different payment → `409 IDEMPOTENCY_KEY_REUSED`; no key or different keys → new evaluation.
- Strict JSON body validation: required fields, patterns, `amountMinor >= 1` and unknown property rejection.
- Uniform error envelope `{"error":{"code","message"}}` with stable codes and statuses `400`, `404`, `405`, `409`, `415`, `422` and `500`.
- Local persistence in a single JSON file with atomic writes (temporary file plus replacement) and in-memory indexes by id, idempotency key, customer and decision.
- Injectable clock: system clock in the server and fixed clock in the demo so output is reproducible.
- Deterministic demo `risklens demo`: no server, in-memory store, fixed clock `2026-01-15T10:00:00Z` and sequential ids; it prints 10 steps plus the `/health` summary and exits with code `0`.
- `build.sh`, `check.sh`, `run.sh`, `Makefile`, fictional sample data and quality gates with doctest and gcovr.

## Requirements and execution

Requires CMake 3.20+, a C++20 compiler with thread support (tested with MinGW-w64 g++ 13.1.0) and, for `check.sh`, `gcovr` 8.9. Locally verified on Windows with CMake 3.31.6, Ninja 1.12.1, g++ 13.1.0, doctest 2.4.11 and gcovr 8.9. From this directory:

```bash
./build.sh
./run.sh
./check.sh
```

- `./build.sh` configures CMake (default generator or `CMAKE_GENERATOR` when set), builds in `Release` and produces `build/risklens` (`build/risklens.exe` on Windows) and `build/risklens_tests`.
- `./run.sh` runs the deterministic demo and exits `0`.
- `./check.sh` builds a second instrumented configuration in `build-coverage`, runs the doctest suite and enforces gcovr gates of 90 % for lines and 85 % for branches; it generates `coverage.txt`, `coverage.xml` and `coverage.html` inside `build-coverage/`.

`Makefile` targets:

```bash
make build
make check
make run
make serve
make clean
```

`make serve` builds if needed and starts the API on `http://127.0.0.1:8080` with store `output/risklens-store.json`. If the binary does not exist, `./run.sh` builds it first. Sample data lives in `data/sample_payments.json`.

## Quick start

### Deterministic demo

```bash
./run.sh
# equivalent to:
./build/risklens demo
```

The demo uses an in-memory store, fixed clock `2026-01-15T10:00:00Z` and sequential ids `evl_000000000000000000000001`, ...; it calls the services directly, without opening ports or writing files. Verified output:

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

Steps illustrated: low-value domestic payment (`ALLOW`, 0 points); three seed payments for one customer; a fourth payment of 100,000 units triggering `HIGH_AMOUNT` (+30) and `VELOCITY_24H` (+20) → `REVIEW` with 50; new customer with 60,000 and card country different from IP country → `REVIEW` with 45 (`CROSS_BORDER` + `NEW_CUSTOMER_HIGH_AMOUNT`); replay of the same key with `replayed=true`; reuse of the key with another amount → `409`; new customer with 150,000 USD and different countries → `DECLINE` with 75; and a 1,000 cross-border operation after the decline → `REVIEW` with 35 (`CROSS_BORDER` + `PRIOR_DECLINE_24H`). The 8 stored evaluations end up as `ALLOW:4 REVIEW:3 DECLINE:1`.

If the demo fails (for example, with an invalid configuration such as `demo --decline-threshold 10`), the error is written to `stderr` as `error: <cause>` and the process exits with code `12`.

### HTTP server

```bash
# API on http://127.0.0.1:8080 with store output/risklens-store.json
./build/risklens

# Another port, interface and store file
./build/risklens serve --host=0.0.0.0 --port=18080 --store=output/local-store.json

# Ephemeral port chosen by the operating system (printed on startup)
./build/risklens serve --port=0
```

On startup the server prints `RISKLENS API listening on http://<host>:<port> (store: <path>)` and serves requests until the process is interrupted. Port `0` picks a free port, which is handy for manual tests.

### `curl` walkthrough

```bash
BASE=http://localhost:8080

# 1. Health and counters
curl -s "$BASE/health"

# 2. Create an evaluation with an idempotency key (201, Location: /evaluations/evl_...)
curl -s -i -X POST "$BASE/evaluations" \
  -H 'Content-Type: application/json' \
  -H 'Idempotency-Key: sample-review-1' \
  -d '{"customerId":"CUST-1002","merchantId":"MER-2002","amountMinor":60000,"currency":"EUR","cardCountry":"DE","ipCountry":"FR"}'

# 3. Repeat the same request: 200 with replayed=true and the same id
curl -s -X POST "$BASE/evaluations" \
  -H 'Content-Type: application/json' \
  -H 'Idempotency-Key: sample-review-1' \
  -d '{"customerId":"CUST-1002","merchantId":"MER-2002","amountMinor":60000,"currency":"EUR","cardCountry":"DE","ipCountry":"FR"}'

# 4. Fetch and list
curl -s "$BASE/evaluations/<id>"
curl -s "$BASE/evaluations?decision=REVIEW&limit=10"
curl -s "$BASE/evaluations?customerId=CUST-1002"
```

The real server can be tried with the fictional bodies in `data/sample_payments.json`.

## Risk rules

Every payment is always evaluated against all five rules in this order. A triggered rule adds its points and an entry to `ruleHits`; rules that do not trigger add nothing.

| Order | Code | Default points | Condition (default values) |
|---:|---|---:|---|
| 1 | `HIGH_AMOUNT` | 30 | `amountMinor >= 100000` |
| 2 | `CROSS_BORDER` | 20 | `cardCountry != ipCountry` |
| 3 | `NEW_CUSTOMER_HIGH_AMOUNT` | 25 | No prior evaluations for the customer (full history) and `amountMinor >= 50000` |
| 4 | `VELOCITY_24H` | 20 | At least 3 prior evaluations for the customer with `createdAt >= now - 24h` |
| 5 | `PRIOR_DECLINE_24H` | 15 | At least 1 prior `DECLINE` evaluation for the customer with `createdAt >= now - 24h` |

- `rawScore` is the sum of the points of triggered rules; `score = min(100, rawScore)`.
- Decision: `score >= declineThreshold` (70) → `DECLINE`; `score >= reviewThreshold` (30) → `REVIEW`; otherwise `ALLOW`.
- History is computed **before** inserting the current evaluation: the evaluation never counts itself as prior.
- `NEW_CUSTOMER_HIGH_AMOUNT` uses the full historical count of prior evaluations for the customer, even days later. Window rules (`VELOCITY_24H` and `PRIOR_DECLINE_24H`) only count evaluations with `createdAt >= now - window` (inclusive boundary: exactly 24 h earlier counts; one second later does not).
- Timestamps are truncated to seconds before storing and comparing.
- `ruleHits` descriptions are deterministic:
  - `HIGH_AMOUNT`: `Amount <amount> is at or above the high-amount threshold <threshold>.`
  - `CROSS_BORDER`: `Card country <card> differs from IP country <ip>.`
  - `NEW_CUSTOMER_HIGH_AMOUNT`: `No prior evaluations for customer and amount <amount> is at or above <threshold>.`
  - `VELOCITY_24H`: `Customer has <n> prior evaluations within <window> (threshold <threshold>).`
  - `PRIOR_DECLINE_24H`: `Customer has <n> prior DECLINE evaluations within <window> (threshold <threshold>).`

Windows are formatted as ISO-8601 durations (`PT24H` for 86,400 seconds). Examples with the default configuration: 2,500 domestic payment from a known customer → `ALLOW` 0; 2,500 payment with card `DE` and IP `FR` → `ALLOW` 20; first payment of a customer for 60,000 with different countries → `REVIEW` 45; first payment of a customer for 150,000 with different countries → `DECLINE` 75; 1,000 payment from a customer with a prior `DECLINE` within 24 h and different countries → `REVIEW` 35.

## HTTP API

All requests and responses use JSON (`application/json`) except unsupported-media-type errors. Timestamps are ISO-8601 UTC strings with second precision (for example `2026-01-15T10:00:00Z`). Errors use the envelope `{"error":{"code":"...","message":"..."}}`.

| Method and path | Description | Responses |
|---|---|---|
| `POST /evaluations` | Evaluates a payment. JSON body with `customerId`, `merchantId`, `amountMinor`, `currency`, `cardCountry`, `ipCountry`. Optional `Idempotency-Key` header. | `201` new (with `Location: /evaluations/{id}`), `200` replay (`replayed: true`, no `Location`), `409` key reused with another payment, `415` non-JSON content, `422` validation, body or key errors |
| `GET /evaluations/{id}` | Fetches a stored evaluation. | `200`, `404 EVALUATION_NOT_FOUND` |
| `GET /evaluations?decision=&customerId=&limit=50` | Lists evaluations from newest to oldest. Exact `decision` (`ALLOW`, `REVIEW`, `DECLINE`), `customerId` matching the identifier pattern, `limit` between 1 and 200. | `200` with `{"items":[...],"count":n}`, `400 INVALID_QUERY_PARAMETER` |
| `GET /health` | Status, version, rules version and counts by decision. | `200` |

The server accepts one request per connection and always replies with `Connection: close`, `Content-Length` and `Content-Type: application/json`. Limits are 64 KiB for headers and 1 MiB for the body; exceeding them or sending a malformed HTTP request produces a JSON error (`INVALID_HTTP_REQUEST` or `PAYLOAD_TOO_LARGE`).

### Evaluation request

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

| Field | Type | Validation | Error message |
|---|---|---|---|
| `customerId` | string | Required; `^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$` | `must not be null` / `must match ^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$ (1-40 characters)` |
| `merchantId` | string | Required; same pattern | same as `customerId` |
| `amountMinor` | integer | Required; `>= 1` | `must not be null` / `must be greater than or equal to 1` |
| `currency` | string | Required; `^[A-Z]{3}$` | `must not be null` / `must match ^[A-Z]{3}$ (three uppercase letters)` |
| `cardCountry` | string | Required; `^[A-Z]{2}$` | `must not be null` / `must match ^[A-Z]{2}$ (two uppercase letters)` |
| `ipCountry` | string | Required; `^[A-Z]{2}$` | same as `cardCountry` |

- Unknown properties are rejected.
- Malformed JSON, an empty body, `null`, an array, a wrong type (for example `amountMinor: "abc"`) or a number outside the 64-bit integer range produces `422 INVALID_REQUEST_BODY` with the message `Request body must be a valid JSON evaluation matching the schema without unknown fields.`
- Field errors are sorted by field name and joined with `"; "` as `field: message`. Example with every field wrong: `amountMinor: must be greater than or equal to 1; cardCountry: must match ^[A-Z]{2}$ (two uppercase letters); currency: ...; customerId: ...; ipCountry: ...; merchantId: ...`.
- A `Content-Type` other than `application/json` (the `charset` parameter is ignored) produces `415 UNSUPPORTED_MEDIA_TYPE` with `Content-Type must be application/json.`

### Evaluation response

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

- `id`: `evl_` followed by 24 lowercase hex characters. In normal runs they are generated with `std::mt19937_64` seeded from `std::random_device`; in the demo they are sequential from `evl_000000000000000000000001`.
- `ruleHits`: only triggered rules, in the fixed order of the rules table.
- `replayed`: `false` on creations, single fetches and listings; `true` only on the `200` response of an idempotent replay.
- `GET /evaluations` returns `{"items":[<evaluation>, ...],"count":<n>}`, ordered by `createdAt` descending and, for equal instants, by insertion sequence descending (latest created first). `count` is the number of returned items.

### Idempotency

- `Idempotency-Key` is optional. When sent, it must match `^[A-Za-z0-9][A-Za-z0-9_.:-]{0,79}$`: 1 to 80 characters, starting with a letter or digit and continuing with letters, digits, `_`, `.`, `:` or `-`. An empty or invalid key produces `422 INVALID_IDEMPOTENCY_KEY` with the message `Idempotency-Key must match ^[A-Za-z0-9][A-Za-z0-9_.:-]*$ with 1 to 80 characters.`
- The payment hash is lowercase hex SHA-256 of `customerId|merchantId|amountMinor|currency|cardCountry|ipCountry`. JSON property order does not matter. SHA-256 is implemented inside the project (`src/crypto.cpp`), with no external cryptographic dependency.
- First request with a key → the evaluation is created with that key (`201`).
- Repetition with the same key and same hash → `200`, the stored evaluation is returned (same `id`, `createdAt`, `score`, `decision`, `ruleHits`) with `replayed: true`; no record is inserted.
- Repetition with the same key and a different hash → `409 IDEMPOTENCY_KEY_REUSED` with `Idempotency-Key was already used with a different payload.`
- Without the header, or with different keys, every request creates a new evaluation.
- The key is unique in the store. If two concurrent requests with the same key reach insertion, one wins and the other re-reads the key and applies the same replay or conflict logic based on the hash.

### Health

`GET /health` returns:

```json
{
  "status": "UP",
  "version": "1.0.0",
  "rulesVersion": "1",
  "counts": {"ALLOW": 0, "REVIEW": 0, "DECLINE": 0, "total": 0}
}
```

`version` is the compile-time constant `1.0.0`; `rulesVersion` comes from `--rules-version`. `counts` is computed from stored evaluations and `counts.total` is the sum of the decision counters.

### Errors

| HTTP | `error.code` | When |
|---:|---|---|
| `400` | `INVALID_QUERY_PARAMETER` | `decision` outside `ALLOW`/`REVIEW`/`DECLINE`, `customerId` not matching the pattern, `limit` outside 1–200 or non-numeric |
| `404` | `EVALUATION_NOT_FOUND` | `GET /evaluations/{id}` with a missing id (`Evaluation '<id>' was not found.`) |
| `404` | `NOT_FOUND` | Unknown route (`Resource not found.`) |
| `405` | `METHOD_NOT_ALLOWED` | Unsupported HTTP method for the route (`HTTP method is not supported for this resource.`); includes an `Allow` header |
| `409` | `IDEMPOTENCY_KEY_REUSED` | Idempotency key already used with a different payment |
| `415` | `UNSUPPORTED_MEDIA_TYPE` | `POST /evaluations` with `Content-Type` other than `application/json` |
| `422` | `VALIDATION_FAILED` | Invalid body fields; messages sorted and joined with `"; "` |
| `422` | `INVALID_REQUEST_BODY` | Malformed JSON, empty body, `null`, wrong type or unknown property |
| `422` | `INVALID_IDEMPOTENCY_KEY` | `Idempotency-Key` header with invalid format |
| `500` | `INTERNAL_ERROR` | Unhandled exception (`Unexpected server error.`) |

Specific query messages: `decision must be one of ALLOW, REVIEW, DECLINE.`, `limit must be between 1 and 200.`, `customerId must match ^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$ (1-40 characters).` and `Invalid value for query parameter 'limit'.` when `limit` is not an integer. In a URL, `+` decodes to a space, so a positive limit must be sent as `limit=5` or `limit=%2B5`.

## Configuration

Configuration is passed on the command line and validated at startup; invalid configuration writes `error: <message>` to `stderr` and exits with code `12`. Options accept both `--option value` and `--option=value`.

| Option | Default | Constraints | Use |
|---|---|---|---|
| `--host=HOST` | `127.0.0.1` | Serve only | Bind interface. |
| `--port=PORT` | `8080` | `0`–`65535`, serve only; `0` picks a free port | HTTP port. |
| `--store=FILE` | `output/risklens-store.json` | Serve only | JSON persistence file. |
| `--rules-version=VERSION` | `1` | Non-blank, max 20 characters | Stored in each evaluation and shown in `/health`. |
| `--high-amount-threshold-minor=N` | `100000` | `>= 1` | `HIGH_AMOUNT` threshold. |
| `--high-amount-points=N` | `30` | `0`–`100` | `HIGH_AMOUNT` points. |
| `--cross-border-points=N` | `20` | `0`–`100` | `CROSS_BORDER` points. |
| `--new-customer-amount-threshold-minor=N` | `50000` | `>= 1` | Amount threshold for `NEW_CUSTOMER_HIGH_AMOUNT`. |
| `--new-customer-points=N` | `25` | `0`–`100` | `NEW_CUSTOMER_HIGH_AMOUNT` points. |
| `--velocity-window-seconds=N` | `86400` | Positive duration in seconds | `VELOCITY_24H` window. |
| `--velocity-prior-count-threshold=N` | `3` | `>= 1` | Prior evaluations in the window required for `VELOCITY_24H`. |
| `--velocity-points=N` | `20` | `0`–`100` | `VELOCITY_24H` points. |
| `--prior-decline-window-seconds=N` | `86400` | Positive duration in seconds | `PRIOR_DECLINE_24H` window. |
| `--prior-decline-count-threshold=N` | `1` | `>= 1` | Prior declines in the window required for `PRIOR_DECLINE_24H`. |
| `--prior-decline-points=N` | `15` | `0`–`100` | `PRIOR_DECLINE_24H` points. |
| `--review-threshold=N` | `30` | `1`–`100` | Minimum score for `REVIEW`. |
| `--decline-threshold=N` | `70` | `1`–`100` | Minimum score for `DECLINE`; must be `>= review-threshold`. |

Example:

```bash
./build/risklens serve --port=18080 --store=output/local-store.json \
  --rules-version=2 --review-threshold=40 --decline-threshold=80
```

## Persistence

The server stores every evaluation in a single JSON file (`--store`, default `output/risklens-store.json`):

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

- The file is loaded at startup and rewritten after every successful insert through a temporary file `<store>.tmp` and a replacement; if writing fails, the record is rolled back from memory and the request returns `500`.
- An unreadable file or one with an invalid schema prevents startup (`error: cannot load store: ...`, code `12`). If the file does not exist, the store starts empty and the directory is created on the first write.
- Access is protected by a mutex: the server handles each connection on a thread and reads and writes are thread-safe.
- The store is a local file for a single process; there is no database server, versioned migrations or coordination between instances.

## Sample data

- `data/sample_payments.json`: three fictional payments with their `idempotencyKey` and body ready for `POST /evaluations`:
  - `sample-allow-1`: `CUST-1001` / `MER-2001`, 2500 EUR, `DE`/`DE` → `ALLOW` 0.
  - `sample-review-1`: `CUST-1002` / `MER-2002`, 60000 EUR, `DE`/`FR` → `REVIEW` 45 (`CROSS_BORDER` + `NEW_CUSTOMER_HIGH_AMOUNT`).
  - `sample-decline-1`: `CUST-1003` / `MER-2003`, 150000 USD, `US`/`NG` → `DECLINE` 75 (`HIGH_AMOUNT` + `CROSS_BORDER` + `NEW_CUSTOMER_HIGH_AMOUNT`).
- `output/`: directory of the default store (ignored by Git except `.gitkeep`); the demo writes no files because it uses an in-memory store.

## Structure

- `include/risklens/`: public headers (`domain.hpp`, `config.hpp`, `errors.hpp`, `rules.hpp`, `crypto.hpp`, `repository.hpp`, `service.hpp`, `api.hpp`, `http.hpp`, `demo.hpp`).
- `src/main.cpp`: entry point; handles `--help`/`--version`, selects `serve` or `demo` mode and maps errors to code `12`.
- `src/config.cpp`: option parsing, configuration validation and ISO-8601 duration formatting.
- `src/rules.cpp`: pure, ordered `RiskRuleEngine` with the five rules.
- `src/crypto.cpp`: in-house SHA-256, canonical payment hash and `Idempotency-Key` validation.
- `src/repository.cpp`: `EvaluationStore`, in memory or backed by JSON, with mutex and atomic writes.
- `src/service.cpp`: `EvaluationService` (idempotency, history, creation and queries), id generators and health.
- `src/api.cpp`: body parsing and validation, response serialization and `ApiRouter`.
- `src/http.cpp`: in-house HTTP/1.1 server over sockets, request parsing and responses.
- `src/demo.cpp`: deterministic 10-step walkthrough and final health summary.
- `third_party/`: vendored dependencies with their licences (`doctest` 2.4.11 and `nlohmann/json` 3.11.3).
- `tests/`: doctest suite (`test_rules.cpp`, `test_crypto.cpp`, `test_config.cpp`, `test_repository.cpp`, `test_service.cpp`, `test_api.cpp`, `test_http.cpp`, `test_demo.cpp`) and `test_support.hpp`.
- `tests/casos_prueba.md`: test case catalogue (Spanish).
- `docs/funcionamiento.md`: rules, windows, idempotency, API and demo (Spanish).
- `docs/arquitectura.md`: layers, HTTP server, persistence, determinism and tests (Spanish).
- `CMakeLists.txt`: static library `risklens_core`, executable `risklens`, tests `risklens_tests` and option `RISKLENS_ENABLE_COVERAGE`.

## Tests and quality

`./check.sh` builds in `Debug` with gcov instrumentation, runs the doctest suite and enforces two quality gates with gcovr:

- **Tests**: 71 doctest test cases with 3631 assertions (11 rules, 5 cryptography, 9 configuration, 8 store, 16 service, 14 API, 5 HTTP and 3 demo).
- **gcovr 8.9 coverage** (excluding `third_party/`, `tests/`, `src/main.cpp` and unreachable or exception-only branches): minimum 90 % for lines and 85 % for branches. Local result: 1248/1298 lines (96.1 %), 1619/1804 branches (89.7 %) and 116/116 functions (100 %).
- **Warnings**: the library builds with `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` and the executable and tests with `-Wall -Wextra -Wpedantic -Werror` (MSVC uses `/W4 /WX`).

Tests use doctest 2.4.11, in-memory or temporary-directory stores, a mutable clock and a real HTTP server on port `0` to exercise the complete network path. No external services or Internet are used. Local reference result: 71 test cases passed, 0 failures.

## Continuous integration

Workflow [`../.github/workflows/risklens-ci.yml`](../.github/workflows/risklens-ci.yml) runs on `ubuntu-latest`, installs Ninja and gcovr, and runs `bash ./build.sh` and `bash ./check.sh` inside `RISKLENS` when `RISKLENS/**` or the workflow itself changes. It has not been executed on GitHub from this local environment.

## Known limits

- Local JSON store in a single process: no distributed database, replica or coordination between instances. Two servers against the same file are not supported.
- No authentication, authorisation, TLS, quotas, rate limiting or encryption at rest. It must not be exposed directly to the Internet.
- The HTTP server is deliberately minimal: one request per connection, no `keep-alive`, no compression, no `chunked` and fixed limits of 64 KiB for headers and 1 MiB for the body.
- The rules are an educational, fixed simulation of thresholds and points; there are no sanctions lists, fraud models, per-merchant history, customer origin country or refunds/voids.
- History is computed at evaluation time from stored evaluations; there are no retroactive evaluations or rescheduling of `createdAt`.
- Windows and clock use UTC; dates are truncated to seconds, so two requests within the same second share `createdAt`.
- The idempotency key is optional and never expires; there is no endpoint to revoke it or delete evaluations.
- `GET /evaluations` has no cursor pagination or configurable order: only decision and customer filters and a maximum limit of 200.
- There are no metrics, traces or store checks beyond the counters in `GET /health`; `/health` always returns `UP` while the process can serve the request.
- The rules version is an informational string: changing points or thresholds does not update it automatically.
- The demo uses an in-memory store, fixed clock and sequential ids, and calls the services directly; it does not start the HTTP server or persist data.
- Included data is fictional; it is not a fraud or compliance service.

## Licence

MIT. See [`../LICENSE`](../LICENSE).
