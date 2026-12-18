# Portfolio C++ Financiero

**[English version](README.md)**

Portfolio de dos aplicaciones C++20 inspiradas en operaciones de pago y decisiones de riesgo. Ambos proyectos usan CMake, código limpio por capas, datos ficticios deterministas, pruebas automatizadas con umbrales de cobertura gcovr, sin servicios externos en ejecución, scripts de compilación y ejecución, y documentación técnica en español e inglés.

## Proyectos

| Proyecto | Objetivo | Aspectos destacados | Documentación |
|---|---|---|---|
| FINROUTE | Motor de enrutamiento de pagos y simulación de comisiones | CLI C++20 pura, CSV de rieles estricto y CSV de instrucciones tolerante con analizador RFC 4180 propio, comisiones en unidades menores enteras con redondeo *half-up*, enrutamiento determinista con consumo de capacidad y desempates, informes texto/JSON, códigos de salida `0`/`2`/`4`/`12` | [ES](FINROUTE/README.md) · [EN](FINROUTE/README.en.md) |
| RISKLENS | Servicio REST de decisiones de riesgo de pagos | API HTTP/1.1 C++20 servida por un servidor de sockets propio (Winsock/POSIX), motor de puntuación puro con cinco reglas y umbrales/ventanas configurables, `Idempotency-Key` con hash SHA-256 del pago propio, almacén JSON local atómico, `demo` determinista con reloj fijo e ids secuenciales, sobre de error JSON uniforme | [ES](RISKLENS/README.md) · [EN](RISKLENS/README.en.md) |

Cada directorio de aplicación incluye su propio `README.md` (español), `README.en.md` (inglés), `CHANGELOG.md`, `docs/` (funcionamiento y notas de arquitectura), `tests/casos_prueba.md` (catálogo de casos de prueba), `data/`, `output/`, `build.sh`, `check.sh`, `run.sh` y un `Makefile`.

## Requisitos

- CMake 3.20 o superior (verificado localmente con CMake 3.31.6 en Windows).
- Un compilador C++20 con soporte de hilos (verificado localmente con MinGW-w64 g++ 13.1.0).
- Ninja es opcional (usado en la verificación local con Ninja 1.12.1); sirve cualquier generador soportado por CMake.
- `gcovr` 8.9 para `check.sh` (con `gcov` de la misma cadena de herramientas GCC).
- Bash para los scripts de shell.
- `make` es opcional: los scripts funcionan sin él.

Las dependencias están vendorizadas en cada proyecto bajo `third_party/` con sus licencias:

- doctest 2.4.11 (framework de pruebas).
- nlohmann/json 3.11.3 (serialización JSON en FINROUTE y serialización/almacén en RISKLENS).

No se necesita acceso a red ni descarga de paquetes para compilar.

## Compilación y pruebas

Desde la raíz del repositorio:

```bash
./build-all.sh
```

El script comprueba que `cmake` y `c++` están en el `PATH` y después ejecuta `build.sh` y `check.sh` en cada directorio de proyecto. Para trabajar con un solo proyecto:

```bash
cd FINROUTE
./build.sh
./run.sh
./check.sh
```

Cada `check.sh` compila una configuración `Debug` instrumentada en `build-coverage`, ejecuta la suite doctest con `ctest` y aplica puertas de cobertura gcovr (excluyendo código vendorizado, pruebas, `src/main.cpp` y ramas inalcanzables o de excepción):

- FINROUTE: cobertura de líneas >= 85 % y de ramas >= 85 %.
- RISKLENS: cobertura de líneas >= 90 % y de ramas >= 85 %.

Cada proyecto expone también `make build`, `make check`, `make run` y `make clean`; RISKLENS añade `make serve`. Las rutas de los scripts son relativas al directorio del proyecto, por lo que deben ejecutarse desde ese directorio o mediante los scripts incluidos.

Las ejecuciones de ejemplo de `./run.sh` son intencionadamente propias de cada dominio:

- FINROUTE ejecuta el binario con `data/rails.csv` y `data/instructions.csv`, escribe `output/finroute-report.txt` y `output/finroute-report.json` y termina con código `4` porque el lote de instrucciones de ejemplo contiene filas rechazadas (es el resultado esperado; `--fail-on never` fuerza `0`).
- RISKLENS ejecuta una demo determinista por consola con almacén en memoria, reloj fijo e ids secuenciales; imprime 10 pasos y el resumen de salud, y termina con código `0`. Para arrancar la API HTTP, ejecuta `./build/risklens` (`http://127.0.0.1:8080` por defecto, almacén JSON `output/risklens-store.json`).

## Verificación local

Ambos proyectos se compilaron y comprobaron localmente con MinGW-w64 g++ 13.1.0 y CMake 3.31.6 (Ninja 1.12.1, gcovr 8.9) en Windows (Git Bash):

| Proyecto | Pruebas superadas | Cobertura de líneas | Cobertura de ramas | Cobertura de funciones | Puertas de calidad |
|---|---:|---:|---:|---:|---|
| FINROUTE | 42 casos (387 aserciones) | 97,2 % (601/618) | 86,3 % (923/1070) | 100,0 % (38/38) | doctest, gcovr líneas/ramas >= 85 %, avisos como errores |
| RISKLENS | 71 casos (3631 aserciones) | 96,1 % (1248/1298) | 89,7 % (1619/1804) | 100,0 % (116/116) | doctest, gcovr líneas >= 90 % / ramas >= 85 %, avisos como errores |

No se declara nada sobre otras plataformas, versiones de compilador ni entornos de producción.

## GitHub Actions

Hay workflows dedicados que ejecutan la compilación y las puertas de calidad en Ubuntu con CMake, Ninja y gcovr cuando cambia una aplicación o su workflow:

- `.github/workflows/finroute-ci.yml` — FINROUTE
- `.github/workflows/risklens-ci.yml` — RISKLENS

Ambos workflows ejecutan `bash ./build.sh` y `bash ./check.sh` y también se pueden lanzar manualmente con `workflow_dispatch`. No se han ejecutado en GitHub desde este entorno local.

## Notas de plataforma

- Los scripts usan `cmake` y `c++` del `PATH`; define `CMAKE_GENERATOR=Ninja` (u otro generador) para elegir el generador de CMake.
- FINROUTE usa unidades menores enteras y no emplea coma flotante; sus informes usan saltos de línea `\n`.
- RISKLENS usa un servidor HTTP/1.1 propio sobre Winsock en Windows y sockets POSIX en el resto, y un fichero JSON local (`output/risklens-store.json` por defecto y en memoria para la `demo`); no hay servidor de base de datos, autenticación, TLS ni alta disponibilidad.

## Aviso

Todos los datos, identificadores, importes y contratos de API de ejemplo son ficticios. Estos proyectos son demostraciones educativas para portfolio, no sistemas de enrutamiento de pagos, tesorería, fraude o cumplimiento de riesgo listos para producción. Consulta las limitaciones conocidas de cada proyecto antes de utilizarlo.

## Contribuir

Consulta [CONTRIBUTING.md](CONTRIBUTING.md).

## Licencia

MIT. Consulta [LICENSE](LICENSE).
