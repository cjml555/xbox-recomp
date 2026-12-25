# Índice de la oleada M3 → M4

**Proyecto:** recompilación estática de *Midnight Club: Los Angeles Complete Edition* (Xbox 360, PowerPC) a Android ARM64 con ReXGlue.
**Equipo:** 6 roles definidos en `TEAM.md` (administrador, coder, researcher, qa, designer, documentador).
**Oleada:** primera oleada M3 → M4, tal como está definida en `TEAM.md` (§"Primera oleada" y §"Entregables de la oleada").
**Fecha de este índice:** 24 de diciembre de 2026.
**Estado de la carpeta:** `docs/team/` no existía antes de 2026-12-24. Este archivo y `estado.md` son la base de la oleada; no sustituyen a `PROGRESS.md`, `ISSUES.md` ni `TEAM.md`.

---

## 1. Entregables y quién los hace

| # | Entregable | Rol | Estado | Depende de | Criterio de cierre | Ubicación |
|---|-----------|-----|--------|-----------|--------------------|----------|
| 1 | Informe de clasificación de hooks y bloqueos de arranque | Investigador (`researcher`) | No iniciado | — | Clasifica las 124 funciones `Hook_*` por ruta de ejecución (96 stub, 26 placeholders, 1 no-op con log propio, 1 pacing simple) y marca cuáles bloquean el arranque, con símbolo/ruta/evidencia | `docs/team/hooks-triage.md` |
| 2 | Parche o conjunto de cambios de build del coder, con verificación | Coder (`coder`) | En curso (cambios locales sin commitear) | — | Build verde desde configuración limpia; APK reproducible; rutas portables; C++23 unificado; manifiesto coherente; diff explicado y verificado | Cambios en el repo + evidencia de build (no un archivo fijo) |
| 3 | Protocolo M4 ejecutable | QA (`qa`) | No iniciado | (puede empezar; criterios finales de bloqueos dependen de #1) | Protocolo con pasos, comandos, criterios de aceptación M4, runbook de logcat, triaje de fallos y pruebas sin dispositivo | `docs/team/m4-protocol.md` |
| 4 | Especificación de UI/configuración | Diseñador (`designer`) | Borrador entregado (revisión del admin) | — | Especificación de UI/menú y opciones de gráficos/audio, alineada con `README.md` y viable con Adreno 7xx/8xx | `docs/team/ui-config.md` (636 líneas, 24-12-2026, "Borrador para decisión del administrador") |
| 5 | Docs actualizados y tabla de estado por rol | Documentador (`documenter`) | Pendiente decisión del administrador | Aprobación del admin para editar `PROGRESS.md`/`ISSUES.md` | Diff explicado, verificación real y `PROGRESS.md`/`ISSUES.md`/esta tabla con el estado real de la oleada | `PROGRESS.md`, `ISSUES.md`, `TEAM.md`, este índice |

**Leyenda de estados:** No iniciado · En curso · Bloqueado · Entregado (documento) · Verificado (evidencia ejecutada).

---

## 2. Estado de la oleada (24-dic-2026)

- **1 de 5 entregables en avance o en borrador, 0 cerrados.** `docs/team/ui-config.md` existe como borrador del Diseñador (636 líneas, 11:38 CST, "Borrador para decisión del administrador"). El Coder tiene cambios locales sin commitear en `build.gradle.kts`, `jni/CMakeLists.txt` y `android-clang18-toolchain.cmake` (11:36) más `game_hooks.cpp` (+96/−15). El equipo se creó el 24-dic-2026 (`TEAM.md`, 11:32 CST); los commits previos (hasta `b6602c2`, 23-dic-2026) son trabajo anterior a la oleada.
- **Cambios locales sin commitear (no forman parte del APK instalado):** `game_hooks.cpp` (+96/−15; diagnóstico de audio y mejoras en `Patch_ArchiveList`), `build.gradle.kts` (+4/−1; `ndkVersion` y retirada de `-std=c++2b`), `jni/CMakeLists.txt` (+3/−1; `XEX_SOURCE` antes del chequeo de inputs) y `android-clang18-toolchain.cmake` (+75/−11; rutas parametrizadas). El APK instalado corresponde al build de 11:25:53, anterior a todos ellos.
- **Actualizado 24-dic-2026:** con autorización del administrador se aplicaron las propuestas de `estado.md` §7 a `PROGRESS.md`, `ISSUES.md`, `README.md` y `TEAM.md` (adaptadas a `1d38321`). Tras `256ef97` (README rediseñado con capturas y M4 alcanzado), `PROGRESS.md`, `ISSUES.md` y `TEAM.md` se realinearon con ese estado y el README remoto se adoptó sin cambios locales. El estado histórico de la oleada se conserva en `estado.md`.
- **Hallazgo crítico para la oleada:** la documentación aún dice "283 stubs" y "sin dispositivo ni adb", pero el árbol tiene 124 `Hook_*` (123 no-op) y hay un dispositivo conectado con el APK instalado y en ejecución. Corregir la documentación es condición para no repartir trabajo mal medido.

---

## 3. Fuentes y método de este índice

Fuentes leídas:

- `TEAM.md` — roles, acuerdos, estado de partida y entregables de la oleada.
- `PROGRESS.md` — estado por hito, gaps, bloqueos resueltos y próximos pasos (fecha del contenido: 2026-11-20).
- `ISSUES.md` — issues #001–#012 y cierres #007/#008.
- `README.md` — estado actual, requisitos, build y estructura.
- `PLAN.md`, `CHANGELOG.md`, `BUILD_LOG.md`, `m3-android/AUDITORIA_M3.md` — contexto y origen de cifras antiguas.

Comprobaciones ejecutadas el 2026-12-24 (ver `estado.md` para el detalle y las salidas):

- Conteos y tamaños de archivos (`wc`, `grep`) de `game_hooks.cpp`, `updater.cpp`, `shader_generator.cpp`, `vulkan_catalog.cpp`, `CMakeLists.txt`, `AndroidManifest.xml` y el código generado de M2.
- `git status --short`, `git diff --stat` y `git diff` de `game_hooks.cpp`, `build.gradle.kts`, `jni/CMakeLists.txt` y `android-clang18-toolchain.cmake`.
- Lectura de `docs/team/ui-config.md` (borrador del Diseñador, 636 líneas) para el índice; no se valida su contenido técnico.
- `adb devices`, `adb shell getprop`, `dumpsys package`, `pm path`, `sha256sum` del APK instalado y local.
- `adb logcat -d` (arranque, runtime, audio, menú, JUGAR) y una captura de pantalla (`screencap`) para el estado visible.
- No se ejecutó un build limpio ni se instaló/reinstaló nada durante esta revisión.

---

## 4. Reglas de la oleada

1. **Evidencia antes de conclusión:** ruta, línea, símbolo, comando o resultado real. Sin ejecución, no se declara verde.
2. **No se cierra sin verificación y documento actualizado** si cambia el estado (`TEAM.md`, §"Regla de integración").
3. **Cada rol trabaja en su área.** Si necesita tocar otra, avisa y espera la decisión del administrador.
4. **Cambios mínimos y locales**; el diff se explica y se verifica.
5. **No se modifican `PROGRESS.md`/`ISSUES.md`** sin autorización del administrador; el documentador propone texto, no aplica.
6. Todo se responde en español; no se distribuye el juego ni se modifica la licencia.

---

## 5. Cómo actualizar este índice

- Cuando un entregable pase a **Entregado** o **Verificado**, actualizar su fila con fecha, evidencia (comando/salida o archivo) y, si aplica, el enlace al documento.
- El documentador mantiene el índice y `estado.md`; propone cambios a `PROGRESS.md`/`ISSUES.md` y los envía al administrador para decisión.
- Si dos criterios chocan (por ejemplo, "M3 80%" frente a "arranque en dispositivo verificado"), el administrador decide y se deja la decisión escrita aquí con fecha.
- Este índice se actualiza con la misma fecha que `estado.md`; no se mezclan fechas de última edición sin indicar cuál es cuál.