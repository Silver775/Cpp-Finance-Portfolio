# C++ Finance Portfolio

**[Versión en español](README.es.md)**

Portfolio of two small C++20 applications inspired by payment operations and risk decisions. Both projects use CMake, clean layered code, deterministic fictional sample data, automated tests with gcovr coverage thresholds, no external runtime services, build/check/run scripts, and technical documentation in Spanish and English.

## Projects

| Project | Purpose | Highlights | Documentation |
|---|---|---|---|
| FINROUTE | Payment routing and fee simulation engine | Pure C++20 CLI, strict rail CSV and tolerant instruction CSV with a custom RFC 4180 parser, integer minor-unit fees with half-up rounding, deterministic routing with capacity consumption and tie-breaks, text/JSON reports, exit codes `0`/`2`/`4`/`12` | [ES](FINROUTE/README.md) · [EN](FINROUTE/README.en.md) |
| RISKLENS | REST payment risk decision service | C++20 HTTP/1.1 API served by an in-house socket server (Winsock/POSIX), pure five-rule scoring engine with configurable thresholds and windows, `Idempotency-Key` with an in-house SHA-256 payload hash, atomic local JSON store, deterministic `demo` with fixed clock and sequential ids, uniform JSON error envelope | [ES](RISKLENS/README.md) · [EN](RISKLENS/README.en.md) |

Each application directory contains its own `README.md` (Spanish), `README.en.md` (English), `CHANGELOG.md`, `docs/` (how it works and architecture notes), `tests/casos_prueba.md` (test-case catalogue), `data/`, `output/`, `build.sh`, `check.sh`, `run.sh`, and a `Makefile`.

## Requirements

- CMake 3.20 or newer (verified locally with CMake 3.31.6 on Windows).
- A C++20 compiler with thread support (verified locally with MinGW-w64 g++ 13.1.0).
- Ninja is optional (used for local verification with Ninja 1.12.1); any generator supported by CMake works.
- `gcovr` 8.9 for `check.sh` (with gcov from the same GCC toolchain).
- Bash for the shell scripts.
- `make` is optional: the scripts work without it.

Dependencies are vendored in each project under `third_party/` with their licences:

- doctest 2.4.11 (test framework).
- nlohmann/json 3.11.3 (JSON serialization in FINROUTE and serialization/store in RISKLENS).

No network access or package download is needed to build.

## Build and test

From the repository root:

```bash
./build-all.sh
```

The script checks that `cmake` and `c++` are on `PATH`, then runs `build.sh` and `check.sh` inside each project directory. To work on a single project:

```bash
cd FINROUTE
./build.sh
./run.sh
./check.sh
```

Each `check.sh` builds an instrumented `Debug` configuration in `build-coverage`, runs the doctest suite through `ctest`, and enforces gcovr coverage gates (excluding vendored code, tests, `src/main.cpp` and unreachable/exception-only branches):

- FINROUTE: line coverage >= 85 % and branch coverage >= 85 %.
- RISKLENS: line coverage >= 90 % and branch coverage >= 85 %.

Each project also exposes `make build`, `make check`, `make run`, and `make clean`; RISKLENS adds `make serve`. Paths in the scripts are relative to the project directory, so run them from that directory or through the supplied scripts.

Sample runs of `./run.sh` are intentionally domain-specific:

- FINROUTE runs the binary on `data/rails.csv` and `data/instructions.csv`, writes `output/finroute-report.txt` and `output/finroute-report.json`, and exits with code `4` because the sample instruction batch contains rejected rows (expected; `--fail-on never` forces `0`).
- RISKLENS runs a deterministic console demo with an in-memory store, fixed clock and sequential ids; it prints 10 steps plus the health summary and exits with code `0`. To start the HTTP API instead, run `./build/risklens` (default `http://127.0.0.1:8080`, JSON store `output/risklens-store.json`).

## Local verification

Both projects were built and checked locally with MinGW-w64 g++ 13.1.0 and CMake 3.31.6 (Ninja 1.12.1, gcovr 8.9) on Windows (Git Bash):

| Project | Tests passed | Line coverage | Branch coverage | Function coverage | Quality gates |
|---|---:|---:|---:|---:|---|
| FINROUTE | 42 test cases (387 assertions) | 97.2 % (601/618) | 86.3 % (923/1070) | 100.0 % (38/38) | doctest, gcovr line/branch >= 85 %, warnings as errors |
| RISKLENS | 71 test cases (3631 assertions) | 96.1 % (1248/1298) | 89.7 % (1619/1804) | 100.0 % (116/116) | doctest, gcovr line >= 90 % / branch >= 85 %, warnings as errors |

No claim is made for other platforms, compiler versions, or production environments.

## GitHub Actions

Dedicated workflows run the build and quality gates on Ubuntu with CMake, Ninja and gcovr when an application or its workflow changes:

- `.github/workflows/finroute-ci.yml` — FINROUTE
- `.github/workflows/risklens-ci.yml` — RISKLENS

Both workflows run `bash ./build.sh` and `bash ./check.sh` and can also be triggered manually with `workflow_dispatch`. They have not been executed on GitHub from this local environment.

## Platform notes

- The scripts use `cmake` and `c++` from `PATH`; set `CMAKE_GENERATOR=Ninja` (or another generator) to choose a CMake generator explicitly.
- FINROUTE uses integer minor units and no floating point; its reports use `\n` line endings.
- RISKLENS uses an in-house HTTP/1.1 server over Winsock on Windows and POSIX sockets elsewhere, and a local JSON file (`output/risklens-store.json` by default, in memory for the `demo`); there is no database server, authentication, TLS, or high availability.

## Disclaimer

All sample data, identifiers, amounts, and API contracts are fictional. These projects are educational portfolio demonstrations, not production payment-routing, treasury, fraud, or risk-compliance systems. Review each project's known limitations before use.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

MIT. See [LICENSE](LICENSE).
