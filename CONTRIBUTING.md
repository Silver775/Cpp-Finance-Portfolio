# Contribuir

1. Mantén los datos de ejemplo ficticios: nada de cuentas, clientes, comercios, países reales asociados a personas ni secretos.
2. Documenta cualquier nueva regla de negocio en la documentación del proyecto (en español y en inglés cuando corresponda) y actualiza su `CHANGELOG.md`.
3. Añade casos normales, límites y errores a `tests/` y al catálogo `tests/casos_prueba.md`.
4. Respeta las puertas de calidad de cada proyecto: `./check.sh` con doctest, cobertura gcovr (mínimo 85 % en líneas y ramas en FINROUTE; 90 % en líneas y 85 % en ramas en RISKLENS) y compilación con avisos como errores (`-Wall -Wextra -Wpedantic`, más `-Wconversion -Wshadow` en las bibliotecas).
5. No afirmes compatibilidad de producción ni resultados de pruebas que no hayas ejecutado en la plataforma indicada.
6. Ejecuta `./build-all.sh` antes de enviar cambios.
7. Mantén los finales de línea `\n` (LF) y no mezcles ficheros generados (`build/`, `build-coverage/`, `output/*` salvo `.gitkeep`) en los commits.
