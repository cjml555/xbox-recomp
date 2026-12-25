# Estado base verificado — 24 de diciembre de 2026

**Proyecto:** recompilación estática de *Midnight Club: Los Angeles Complete Edition* (Xbox 360) a Android ARM64 con ReXGlue.
**Fecha:** 24 de diciembre de 2026, ~11:40 CST (UTC-6).
**Responsable de la ficha:** Documentador (`documenter`), con comprobaciones ejecutadas en el repo `/home/jhon/Proyectos/xbox-recomp`.
**Alcance:** estado base de la oleada M3 → M4 antes de que los entregables empiecen. No es un informe de QA ni sustituye el protocolo M4.
**Fuentes:** `README.md`, `PROGRESS.md`, `ISSUES.md`, `TEAM.md` y comprobaciones directas de archivos, git y dispositivo (se detallan en §4 y §5).
**Última actualización:** 24 de diciembre de 2026, cierre de jornada (se añade el avance de optimización en §1.1; la base verificada de las 11:40 se conserva).
**Regla de esta ficha:** no se inventan métricas ni pruebas. Todo dato está marcado como **verificado**, **documentado (no re-ejecutado)** o **pendiente**.

---

## 1. Resumen ejecutivo

- **Fase:** M3 (app Android, integración y build OK) → M4 (boot en dispositivo). El boot está **verificado en un dispositivo real**, pero **no formalizado** con protocolo ni captura de jugabilidad.
- **Dispositivo:** Motorola Edge 50 Fusion (`cusco`), Android 16, conectado y autorizado en `adb`. **TEAM.md afirma lo contrario** ("no tiene dispositivo ni `adb`"): esa afirmación es falsa en 2026-12-24.
- **APK instalado:** `com.mcla.recomp` 1.0.0 (versionCode 1), actualizado a las 11:34:32; su `sha256` es idéntico al `app-debug.apk` actual (13b66893…78d417f). La app está en ejecución con el menú a ~117 FPS, runtime inicializado (`xstart` 0x821322B8) y AAudio OK.
- **Jugabilidad:** un intento previo de pulsó **JUGAR** y llegó a `XEX image loaded`, `Module launch initiated - guest main thread running`, 30,047 funciones de guest mapeadas y ~94–117 FPS. La sesión visible actual (captura 11:35) está en el **menú**, no en el juego. No hay captura de título/juego ni registro formal de aceptación.
- **`game_hooks.cpp`:** 2.375 líneas / 73.100 bytes; 282 funciones; **124 `Hook_*`**, de las cuales **123 son no-op** (96 con `[Stub] … no-op on Android`, 26 con "hook installed" y sin lógica, 1 con log propio "SlotFreed … no-op") y **1** (`Hook_PumpWake`) solo hace pacing simple de frame. El dato de "283 stubs" **no se reproduce**: viene de un conteo de ocurrencias `stubx`/`(void)` en un archivo de 42 KB (`AUDITORIA_M3.md`), no de funciones.
- **Build/configuración:** las correcciones de **#010, #011 y #012 están en el árbol** (0 rutas `/home/jhona` en el CMake de la app, sin `glEsVersion` y con Vulkan `required=true`, C++23 unificado), y el toolchain legacy ya está parametrizado en el working tree (11:36, sin commitear). `ISSUES.md` las sigue listando como abiertas: **desfase documental, no técnico**.
- **Gaps reales que siguen:** `updater.cpp` (parseo JSON sin implementar), `shader_generator.cpp` (TODO de binario de shader) y `vulkan_catalog.cpp` (TODOs de drivers). M3 no está cerrado por esto.
- **Working tree:** 4 archivos modificados frente a `HEAD` — `game_hooks.cpp` (+96/−15; diagnóstico de audio y mejoras en `Patch_ArchiveList`), `build.gradle.kts` (+4/−1; `ndkVersion` y retirada de `-std=c++2b`), `jni/CMakeLists.txt` (+3/−1; `XEX_SOURCE` antes del chequeo de inputs) y `android-clang18-toolchain.cmake` (+75/−11; rutas parametrizadas) — además `TEAM.md` y `docs/team/` sin trackear. Los cambios de build (11:36) y `game_hooks.cpp` (11:33:50) son posteriores al build/APK (11:25:53), así que el código actual no está en el APK instalado.
- **Entregables de la oleada:** 0 de 5 cerrados. `ui-config.md` existe como borrador del Diseñador (636 líneas, 11:38); el Coder tiene cambios locales sin commitear en build (11:36). Esta ficha y `docs/team/README.md` son la base; no se aplicaron cambios a `PROGRESS.md` ni `ISSUES.md`.

---

## 1.1 Progreso de la jornada — optimización del port Android (24-dic-2026, tarde)

- **Reloj del juego:** 21 % → **35–36 %**. El `frame step` del tick baja de **590 ms a 348 ms**;
  sigue a la mitad del tiempo real.
- **Mapa-sombra de protecciones** (`rexglue-sdk/src/core/memory_posix.cpp`): se mantiene una
  sombra de `allocs/dealloc/protect/MapFileView` y `QueryProtect` la consulta primero; desaparece
  el hilo caliente en `sscanf`/`ParseProcMapsLine` que releía `/proc/self/maps` en cada fallo MMIO.
- **Fences ARM64 en el codegen:** `sync`/`lwsync`/`eieio` dejan de ser no-op y emiten
  `__atomic_thread_fence(SEQ_CST / ACQ_REL / RELEASE)`; codegen regenerado (54 ficheros) con
  81 fences en 53 `.cpp` y parches de audio reaplicados en `.117` y `.79`.
- **Flags ARMv8.2-A:** `REXGLUE_ANDROID_ARMV82=ON` → `-march=armv8.2-a` (419 instrucciones LSE
  verificadas) + `-fno-emulated-tls`; SDK y APK reconstruidos sin regresiones de bucle.
- **`pump_wake_on_demand` portado de LARecomp** (`10978d3`): el `Sleep(ms)` del hilo de pacing
  pasa a `condition_variable::wait_for` señalado por `PumpWakeIfWaiting`; incluye watchdog de
  audio (40 ms → pausa 60 s; segundo aviso → off) y guarda de <4 CPUs.
- **Instrumentación de tick/handles/hilos:** `MCLA_TIMED_WRAPPER` para la cadena del tick,
  `MCLA_WaitTrace`, logs de `ObjectTable::AddHandle`, `NtReleaseSemaphore`, `XThread::Execute` y
  `ExCreateThread`. El handle de las esperas largas es `0xF8000498` (slot 294,
  `XObject::Type::Semaphore`), liberado por el hilo `0x821BC910` (handle `0xF8000508`) y por el
  hilo principal `0x003DD500` (28 veces en la medición).
- **Presentación descartada como cuello:** `vkQueuePresentKHR` promedia 0,3 ms (máx. 1–5 ms).
  El cuello está en la espera del tick (`823057E8` / `821C90C0`), con campana de 50–80 ms.
- **Prueba de drawers (`22c92f6`):** desregistrar los drawers de UI deja `PaintFromUIThread` a
  0,0 ms y la UI a 60 fps, pero el reloj del juego no cambia; como efecto colateral el HUD y el
  pad virtual no se dibujan mientras el juego corre.
- Detalle completo: `docs/team/cronologia-optimizacion-24dic.md`.

---

## 2. Estado por hito

| Hito | Estado documentado | Verificado hoy | Evidencia / límite |
|------|-------------------|----------------|--------------------|
| M0 Entorno | Completado (18-11-2026) | **Documentado; toolchain comprobada** | NDK 26.1.10909125, Clang 17.0.2 (target), CMake 3.31.0 y Ninja 1.12.1 vía `/home/jhon/tools/...`; en `PATH` aparecen CMake 4.5.2, Ninja 1.13.2 y JDK 27. El build documentado usa las rutas de `/home/jhon/tools`, no las de `PATH`. No se re-ejecutó el build de prueba. |
| M1 SDK ReXGlue ARM64 | Completado (18-11-2026) | **Documentado; artefacto presente** | El APK incluye `librexruntime.so` de 10.313.384 bytes y `librexgpu-xenos.so` de 4.881.432 bytes. El build de SDK no se re-ejecutó. |
| M2 Codegen MCLA | ~95% (en progreso) | **Documentado + comprobado parcialmente** | `m2-codegen/generated`: 122 `.cpp` + 123 `.h` + 2 `.cmake` + 4 stamps/config = 251 archivos; 0 archivos con `TODO`/`not implemented`; 126 MB. Conteo directo: 29.799 `DEFINE_REX_FUNC` y 29.803 `REX_FUNC_PROLOGUE`, frente a 29.797 en la docs (diferencia de 2–6, por patrón de conteo; no corregido sin validar). |
| M3 App Android | ~80% (en progreso) | **Integración y build verificados; gaps funcionales abiertos** | APK debug 57.312.943 bytes; `libmcla_main.so` 34.802.752 bytes (stripped, dentro del APK) y 34.802.008 en el output de strip; 16 símbolos JNI según docs (no re-verificado con `nm` hoy). 123/124 `Hook_*` no-op; `updater.cpp`, `shader_generator.cpp` y `vulkan_catalog.cpp` con stub/TODO. |
| M4 Boot en dispositivo | "0% / próximo" (PROGRESS) y "conectado" (otras partes) | **Verificado en dispositivo, no formalizado** | Dispositivo conectado; APK instalado con el mismo sha256; app en ejecución; menú a 117 FPS; runtime y AAudio OK; JUGAR previo llegó a guest running. Pendiente: protocolo, captura de jugabilidad y aceptación de QA. |
| M5 Jugabilidad y tuning | Pendiente (0%) | **Pendiente** | Depende de M3/M4. No se ha probado sesión de 30 min ni FPS sostenido. |
| M6 QA + entrega | Pendiente (0%) | **Pendiente** | Requiere release/firma (solo existe debug) y QA formal. |

**Nota de métricas:** los porcentajes de M2/M3 son heredados de 2026-11-20; no se han recalculado con un criterio nuevo. No se inventan porcentajes para M4.

### 2.1 Entregables de la oleada (a las 11:40 CST, 2026-12-24)

| # | Entregable | Rol | Estado a las 11:40 | Evidencia / nota |
|---|-----------|-----|--------------------|------------------|
| 1 | `hooks-triage.md` | Investigador | No iniciado | No existe en `docs/team/`. |
| 2 | Cambios de build + verificación | Coder | En curso, sin commitear | `build.gradle.kts` (+4/−1), `jni/CMakeLists.txt` (+3/−1) y `android-clang18-toolchain.cmake` (+75/−11) modificados a las 11:36; no compilados/validados y no en el APK. `game_hooks.cpp` (+96/−15, 11:33:50) es diagnóstico. |
| 3 | `m4-protocol.md` | QA | No iniciado | No existe. |
| 4 | `ui-config.md` | Diseñador | Borrador entregado (636 líneas, 11:38) | `docs/team/ui-config.md`, "Borrador para decisión del administrador"; requiere revisión del admin. |
| 5 | Docs actualizados + tabla por rol | Documentador | Pendiente decisión del admin | Esta ficha y el índice; no se aplicaron cambios a `PROGRESS.md`/`ISSUES.md`. |

---

## 3. Evidencia en dispositivo (M4)

Comandos y resultados del 2026-12-24 (hora local del dispositivo; el host mostró 11:35 CST):

| Comprobación | Resultado |
|------|-----------|
| `adb devices` | `ZY22KLVX6P  device` (autorizado, sin `unauthorized`) |
| `adb shell getprop ro.product.model` / `ro.product.device` / `ro.build.version.release` | `motorola edge 50 fusion` / `cusco` / `16` |
| `adb shell dumpsys package com.mcla.recomp` | `versionCode=1`, `versionName=1.0.0`, `lastUpdateTime=2026-12-24 11:34:32`, `firstInstallTime=2026-12-21 17:33:22` |
| `adb shell pm path com.mcla.recomp` | `/data/app/~~X-_QdoM7Mf7zrlbePlCnnA==/com.mcla.recomp-1pO7xfjST60aFvWyo2Nhow==/base.apk` |
| `sha256sum` instalado vs local | ambos `13b668934ee4f869f9eab564153394f14ff5d0df5be9e366cacc8e06578d417f` → **el APK instalado es el build actual** (mtime del APK: 11:25:53) |
| Proceso | `com.mcla.recomp` PID 19860 desde 11:35:16; el anterior (19576) se reinició |
| Logcat de arranque (11:35:16) | `Runtime initialized (xstart at 0x821322B8)`, `AAUDIO_SELFTEST OK`, `Menu system initialized (vulkan path)`, `Entering main game loop...` |
| Logcat de juego (11:34:46, proceso anterior) | `JUGAR clicked`, `XEX image loaded`, `Initializing rexcrt heap (256 MB)`, `Module launch initiated - guest main thread running`, `30047 guest functions mapped`, `FPS: 93.8` → `117` |
| Logcat de audio | `[aaudio] opened successfully: 2ch, 48000 Hz`, callbacks y `SubmitFrame` continuos |
| Logcat de advertencia | `Unable to open libdolphin.so: dlopen failed` (no detuvo el arranque) |
| Captura (`screencap`, 2400×1080, 2.161.253 bytes) | Menú principal `MIDNIGHT CLUB: LOS ANGELES`, botón **JUGAR** seleccionado, `v0.1.0`, overlay `117 FPS`, `FRAME 8.5 ms`, `RAM 3415 / 7461 MB` |

**Lectura:** el arranque hasta el menú y la inicialización del runtime/audio están verificados; el intento de JUGAR muestra que el guest lanza y corre, pero **no hay evidencia visual de título/jugabilidad** ni una sesión formal. El estado actual visible es el menú. **No se ejecutó el protocolo M4 ni se instaló nada nuevo**; se usó el APK ya instalado.

---

## 4. Comprobaciones de archivos y código (2026-12-24)

| Archivo / objeto | Comprobación | Valor verificado |
|-----------------|--------------|------------------|
| `m3-android/app/jni/src/game_hooks.cpp` | líneas / bytes | 2.375 / 73.100 |
| ídem | funciones parseadas | 282 |
| ídem | funciones `Hook_*` | 124 |
| ídem | `Hook_*` con `LogStubOnce` | 96 |
| ídem | `Hook_*` con "hook installed" (sin lógica) | 26 |
| ídem | `Hook_PumpWake` (pacing simple) | 1 |
| ídem | `Hook_PumpWakeSlotFreed` (no-op con log propio) | 1 |
| ídem | **no-op total** | **123 de 124** |
| ídem | llamadas a `LogStubOnce` | 240 (241 ocurrencias incluyendo la definición) |
| ídem | `git diff` vs `HEAD` | +96/−15; nuevas: `LogGuestString`, `BankIdFromSlot`, `BankHandleFromSlot`, `MCLA_Audio_WaitResult`, `MCLA_Audio_BankErrorPost`; no commiteado |
| `updater.cpp` | líneas / TODO | 84; l. 76: "Parse JSON - not implemented in this stub" |
| `shader_generator.cpp` | líneas / TODO | 100; l. 49: "TODO: Actually generate and write shader binary" |
| `vulkan_catalog.cpp` | líneas / TODO | 71; l. 31 y l. 37: instalación/desinstalación de drivers |
| `m3-android/app/jni/CMakeLists.txt` | `CMAKE_CXX_STANDARD` | l. 5: `23`; l. 6: `REQUIRED ON`; 0 coincidencias con `/home/jhona`; 0 con `cxx_std_23` |
| `m3-android/app/src/main/AndroidManifest.xml` | requisitos gráficos | l. 13: Vulkan `required="true"` v0x00020000; l. 14: `opengles.aep required="false"`; 0 coincidencias con `glEsVersion` |
| `android-clang18-toolchain.cmake` | rutas absolutas / estado | Modificado a las 11:36 (+75/−11) para parametrizar `CLANG_18_ROOT`, `ANDROID_NDK_HOME`/`ANDROID_NDK` y `ANDROID_NDK_SYSROOT`; 0 coincidencias con `/home/jhona` tras el cambio; no commiteado; no usado por el build de la app |
| `m3-android/app/build.gradle.kts` | cambios locales vs `HEAD` | +4/−1: añade `ndkVersion = "26.1.10909125"` y retira `-std=c++2b` (el estándar lo rige `jni/CMakeLists.txt`); no commiteado |
| `docs/team/ui-config.md` | entregable del Diseñador | 636 líneas / 60.397 bytes; declarado "Borrador para decisión del administrador"; no validado por QA |
| `m2-codegen/generated` | archivos / TODO | 122 `.cpp` + 123 `.h` + 2 `.cmake` + 4 stamps/config = 251; 0 archivos con `TODO`/`not implemented`; 126 MB |
| ídem | conteos de funciones | 29.799 `DEFINE_REX_FUNC`; 29.803 `REX_FUNC_PROLOGUE` (docs: 29.797) |
| APK debug | tamaño / libros | 57.312.943 bytes; `libmcla_main.so` 34.802.752; `librexruntime.so` 10.313.384; `librexgpu-xenos.so` 4.881.432; `libc++_shared.so` 1.330.832 |
| APK instalado | sha256 / versión | igual al local; 1.0.0 (versionCode 1); actualizado 11:34:32 |
| Repo | `git status --short` | `M m3-android/app/jni/src/game_hooks.cpp`; `?? TEAM.md` |
| Repo | `HEAD` | `b6602c2` (2026-12-23 00:01:09), "Evita el bloqueo al cerrar AAudio" |
| Toolchain | versiones | NDK 26.1.10909125; Clang 17.0.2; CMake 3.31.0 y Ninja 1.12.1 (rutas `/home/jhon/tools`); Gradle 8.6; JDK 27 en `PATH` (docs piden 17+, se cumple) |

**Lectura:** los tres gaps de `game_hooks` que la documentación atribuía a 283 stubs son menores en número y muy distintos en naturaleza: no son 283 stubs vacíos, sino 124 puntos de entrada con 123 sin lógica. Las correcciones de #010–#012 sí están en el árbol. Los TODOs de `updater`/`shader_generator`/`vulkan_catalog` siguen siendo reales.

---

## 5. Contradicciones detectadas (y quién debe corregirlas)

| # | Documento / afirmación | Realidad verificada | Efecto | Corrección propuesta |
|---|-----------------------|---------------------|--------|----------------------|
| 1 | `TEAM.md` §Estado de partida: "Este entorno no tiene dispositivo ni `adb`" | Dispositivo Motorola Edge 50 Fusion conectado, `adb` funcional, APK instalado y en ejecución | El plan M4 parte de un supuesto falso; el documentador podría declarar M4 imposible | `TEAM.md` (admin/documentador): corregir a "dispositivo conectado; formalización pendiente" |
| 2 | `PROGRESS.md`, `README.md`, `ISSUES.md` (#009), `TEAM.md`: "283 stubs" / "~452 `(void)`" | 124 `Hook_*`; 123 no-op; 240 llamadas a `LogStubOnce`; el conteo viejo era de ocurrencias en un archivo de 42 KB | Se prioriza trabajo mal medido y se oculta que `Hook_PumpWake` ya hace pacing | Actualizar #009 y el resumen de M3; conservar el conteo verificado |
| 3 | `PROGRESS.md` M4: "0% / próximo" | Boot verificado en dispositivo (menú + runtime + audio; JUGAR previo a guest running) | El hito parece no empezar cuando ya tiene evidencia | Marcar M4 "verificado, no formalizado" y dejar el % como no calculado |
| 4 | `PROGRESS.md`/`TEAM.md`: "34,6 MB" y "55 MB" | `libmcla_main.so` 34.802.752 bytes; APK 57.312.943 bytes (54,66 MiB) | Cifras ligeramente obsoletas | Actualizar a las medidas del 24-12-2026 |
| 5 | `README.md` §Salida de video: "API: OpenGL ES 3.0 (GLSurfaceView)" | La app es Vulkan-only (AUDITORIA_M3; manifiesto Vulkan `required=true`, sin `glEsVersion`) | Documenta un backend que no es el real | Corregir README a Vulkan (+ Turnip) |
| 6 | `ISSUES.md` #010–#012: abiertas | Corregidas en el árbol (CMake sin `/home/jhona`, manifiesto sin `glEsVersion`, C++23 unificado); el toolchain legacy ya está parametrizado en el working tree (11:36) | Issues abiertas sin trabajo pendiente propio | Cerrar #010–#012 con evidencia; commitear/validar el toolchain parametrizado |
| 7 | `PROGRESS.md` §Contacto: "Marketing/Gráficos", "Traductor" | `TEAM.md` define 6 roles: admin, coder, researcher, qa, designer, documentador | Organigrama incoherente | Sustituir por los 6 roles de `TEAM.md` |
| 8 | `README.md` créditos: "Control de Calidad", "Traductor" | Roles de `TEAM.md`: QA y Documentador (no hay Traductor en el equipo) | Créditos desactualizados | Alinear créditos con `TEAM.md` |

**No son contradicciones:** `PROGRESS.md` sí dice que el Motorola Edge 50 Fusion está "conectado y disponible", y `PROGRESS.md` M2 afirma 0 stubs/TODO en el código generado, lo cual se comprobó (0 archivos). El problema de `PROGRESS.md` es la fecha (20-11-2026) y la mezcla de estados M3/M4.

---

## 6. Límites de esta verificación

- **No se ejecutó** un build limpio, `assembleRelease`, ni una instalación/reinstalación nueva. El APK instalado se comparó por hash con el build existente.
- **No se validó con un build** los cambios locales de 11:36 (`build.gradle.kts`, `jni/CMakeLists.txt`, `android-clang18-toolchain.cmake`): están sin commitear y el APK instalado (11:25:53) no los incluye.
- **No se probó** jugabilidad sostenida, audio dentro de juego, SAF/acceso a ISO ni controles físicos.
- **No se verificó** con `nm` los 16 símbolos JNI ni se re-ejecutó el codegen; esos datos son documentados y parcialmente contrastados por artefactos.
- **No se aplicaron** cambios a `PROGRESS.md`, `ISSUES.md` ni `TEAM.md`. `docs/team/` contiene este índice, esta ficha y el borrador `ui-config.md` del Diseñador.
- Los timestamps de `logcat` son hora local del dispositivo; el host estaba en 11:35 CST en el momento de la captura.

---

## 7. Propuestas de edición (NO aplicadas)

> Estado histórico: esta sección recoge las propuestas del 24-dic-2026 para decisión del administrador. **Actualizado posteriormente el 24-dic-2026:** con autorización del administrador se aplicaron a `PROGRESS.md`, `ISSUES.md`, `README.md` y `TEAM.md`, adaptadas a `1d38321` (cambios de build y toolchain ya commiteados) y luego a `256ef97` (README rediseñado con capturas y M4 alcanzado).

### 7.1 `PROGRESS.md`

**P1. Cabecera (l. 3)**
- Antes: `Estado actual al 20 de noviembre de 2026 - Auditoría técnica completa (M0–M3 verificados)`
- Después:
```
Estado actual al 24 de diciembre de 2026 - Base verificada para la oleada M3→M4
(documentación y comprobaciones de archivos; QA formal pendiente)
```

**P2. Resumen ejecutivo (l. 7–10)**
- Antes: el bloque con `~55%`, `0 críticos` y `Próximo objetivo: M4 ... conectado`.
- Después:
```
**Fase actual:** M3 — App Android (integración y build OK) → M4 Boot en dispositivo (verificado en dispositivo; formalización QA pendiente)
**Progreso general:** no recalculado (dato heredado de 2026-11-20: ~55%)
**Bloqueantes activos:** 0 críticos conocidos; gaps funcionales de M3: updater.cpp, shader_generator.cpp y vulkan_catalog.cpp con stub/TODO; 123 de 124 funciones Hook_* no funcionales
**Evidencia del 2026-12-24:** APK instalado en Motorola Edge 50 Fusion (Android 16), sha256 idéntico al build de 11:25:53; app en ejecución con menú a ~117 FPS, runtime inicializado (xstart 0x821322B8) y AAudio OK; un JUGAR previo llegó a module launch/guest running (log 11:34:46). Sin protocolo QA formal ni captura de jugabilidad.
```

**P3. Tabla de hitos (l. 18–24)**
- Fila M3: sustituir el 55 MB/34,6 MB implícito y "~80%" por:
`| **M3** | **App Android** | **🟡 En progreso (integración y build OK; gaps funcionales)** | **Coder** | **2026-11-19** | **—** | **~80% (heredado)** | **Integración y build verificados; APK 57.312.943 B; libmcla_main.so 34.802.752 B; 123/124 Hook_* no-op; updater/shader/vulkan con stub/TODO** |`
- Fila M4:
`| M4 | Boot en dispositivo | 🟡 Verificado en dispositivo (no formalizado) | Coder / QA | — | — | **sin % formal** | **Motorola Edge 50 Fusion, Android 16; APK instalado y en ejecución; menú 117 FPS; JUGAR previo llegó a guest running** |`

**P4. Gaps de M3 (l. 104–112)**
- Sustituir el bullet de 283 stubs por:
```
- [ ] `game_hooks.cpp`: 124 funciones `Hook_*`; 123 no-op (96 con `[Stub] … no-op on Android`, 26 con "hook installed" y sin lógica, 1 con log propio "SlotFreed … no-op"); 1 (`Hook_PumpWake`) solo hace pacing simple. 240 llamadas a `LogStubOnce`. Crítico para M4 (ISSUE #009).
```
- Sustituir los bullets de rutas/manifiesto/C++ por:
```
- [x] Rutas absolutas `/home/jhona/...` en `m3-android/app/jni/CMakeLists.txt`: 0 coincidencias (corregido; #010 cerrado en código; residuo: toolchain legacy no usado).
- [x] Manifest con GLES 3.0/AEP `required=true`: sin `glEsVersion`; `opengles.aep required="false"`; Vulkan `required="true"` (corregido; #011 cerrado en código).
- [x] C++20 vs C++23: `CMAKE_CXX_STANDARD 23` + `REQUIRED ON` (l. 5–6); sin `cxx_std_23` duplicado (corregido; #012 cerrado en código).
```
- Mantener los tres bullets de TODO y añadir: `- [ ] Validación funcional de storage/ISO (SAF + zero-copy fd) y audio AAudio en juego (AAudio abre a 48 kHz; falta prueba de salida durante gameplay).`

**P5. Sección M4-M6 (l. 116–117)**
- Sustituir por:
```
### 🟡 M4 — Boot en dispositivo (verificado en dispositivo, no formalizado)
El 2026-12-24 se comprobó con `adb`: Motorola Edge 50 Fusion (Android 16) conectado; APK instalado con el mismo sha256 que `app-debug.apk` (13b66893…78d417f); app en ejecución con menú a ~117 FPS, `Runtime initialized (xstart at 0x821322B8)` y `AAUDIO_SELFTEST OK`; un intento previo de JUGAR mostró `XEX image loaded`, `Module launch initiated - guest main thread running` y 30.047 funciones de guest mapeadas. La sesión visible actual está en el menú. Pendiente: protocolo formal (`m4-protocol.md`), captura/vídeo de jugabilidad y aceptación de QA. Dependientes de cerrar los gaps funcionales de M3. Ver PLAN.md.
```

**P6. Próximos pasos (l. 139–142)**
- Ítem 1: `[ ] Completar los 123 Hook_* no funcionales (96 stub + 26 placeholders + 1 no-op con log propio), priorizando los del camino de arranque; Hook_PumpWake ya tiene pacing simple.`
- Ítem 2: `[ ] Conservar las correcciones de #010/#011/#012 y cubrir el toolchain legacy android-clang18-toolchain.cmake (sigue con /home/jhona, no usado por el build de la app).`
- Ítem 3: `[ ] Ejecutar el protocolo M4: actualizar el APK, capturar logcat desde el arranque y confirmar título/jugabilidad; formalizar la aceptación.`

**P7. Contacto del equipo (l. 173–178)**
- Sustituir la lista por:
```
- **Administrador (`default`/Jarvis):** coordinación, integración y decisiones.
- **Coder:** implementación, builds y debugging.
- **Investigador (`researcher`):** XEX/ReXGlue/hooks y hallazgos con evidencia.
- **QA (`qa`):** criterios de aceptación, protocolo M4 y resultados.
- **Diseñador (`designer`):** UI/UX y capa gráfica/audio.
- **Documentador (`documenter`):** estado, decisiones y trazabilidad.
```

**P8. Pie (l. 183)**
- `*Última actualización: 24 de diciembre de 2026 (base verificada; cambios de PROGRESS/ISSUES propuestos, no aplicados)*`

**P9. Métricas (antes del bloque de barras, l. 158)**
- Añadir: `Los porcentajes de esta sección son heredados de 2026-11-20 y no se han recalculado con un criterio nuevo.`

---

### 7.2 `ISSUES.md`

**I1. #009 — descripción (l. 105) y mitigación**
- Sustituir la descripción por:
```
**Descripción:** `m3-android/app/jni/src/game_hooks.cpp` (2.375 líneas / 73.100 bytes el 2026-12-24) define 282 funciones; 124 son `Hook_*`. De ellas: 96 llaman `LogStubOnce` (trazo `[Stub] … (no-op on Android)`), 26 solo logan "hook installed" y sin lógica, 1 (`Hook_PumpWakeSlotFreed`) es no-op con log propio y 1 (`Hook_PumpWake`) implementa un pacing simple de frame. Es decir, 123 de 124 `Hook_*` no implementan lógica de juego; hay 240 puntos de llamada a `LogStubOnce`. El dato de "283 stubs" / "~452 `(void)`" viene de `m3-android/AUDITORIA_M3.md` (2026-11-20), que contaba ocurrencias `stubx` y `(void)` en un archivo de 42 KB; hoy `stubx` = 0 y `(void)` = 416 en 73.100 bytes, así que no es un conteo de funciones y no se reproduce. Sin hooks reales de save/Load, rendering e input del motor, el boot a juego es frágil; el 2026-12-24 se observó un JUGAR previo que llegó a `Module launch initiated - guest main thread running` (30.047 funciones mapeadas, ~94–117 FPS) y la sesión actual está en el menú. Además `updater.cpp` tiene el parseo JSON sin implementar (l. 76) y hay TODOs en `shader_generator.cpp` (l. 49) y `vulkan_catalog.cpp` (l. 31, 37).
```
- Añadir al final de la mitigación:
```
  - Priorizar por ruta de arranque y clasificar en `docs/team/hooks-triage.md`; los cambios locales de 2026-12-24 (+96/−15 sin commitear) son diagnóstico de audio y mejoras de `Patch_ArchiveList`, no implementaciones de hooks.
```

**I2. #010 — estado y descripción (l. 112–120)**
- Estado: `Cerrado (2026-12-21 — verificado en el árbol para el build de la app); el toolchain legacy queda atendido en working tree (2026-12-24, sin commitear)`.
- Descripción: "`m3-android/app/jni/CMakeLists.txt` no contiene rutas `/home/jhona` (0 coincidencias); localiza el NDK desde `$ANDROID_NDK_HOME` o un SDK con `ndk/26.1.10909125` (l. 14–18). Build verificado por el APK de 11:25:53 y su hash instalado. Residuo ya atendido en el working tree: `android-clang18-toolchain.cmake` fue modificado a las 11:36 (+75/−11) para parametrizar `CLANG_18_ROOT`/`ANDROID_NDK_HOME`/`ANDROID_NDK_SYSROOT` y ya no contiene `/home/jhona`; falta commitearlo y validar un build con ese toolchain. Las cachés `.cxx/*/CMakeCache.txt` tienen rutas absolutas pero son gitignoradas."

**I3. #011 — estado y descripción (l. 122–130)**
- Estado: `Cerrado (2026-12-21 — verificado)`.
- Descripción: "`AndroidManifest.xml` (l. 13–14) declara Vulkan `required="true"` v0x00020000 y `opengles.aep required="false"`; no contiene `glEsVersion` (0 coincidencias). La app es Vulkan-only y el manifiesto no filtra dispositivos por GLES/AEP."

**I4. #012 — estado y descripción (l. 132–139)**
- Estado: `Cerrado (2026-12-21 — verificado)`.
- Descripción: "`m3-android/app/jni/CMakeLists.txt` fija `CMAKE_CXX_STANDARD 23` + `REQUIRED ON` (l. 5–6) y no usa `cxx_std_23` duplicado (0 coincidencias). El build actual (APK de 11:25:53) usa esa configuración."

**I5. Nueva issue propuesta (no aplicada): #013**
```
### #013 — libdolphin.so no encontrado (aviso no bloqueante)
- **Estado:** Abierto (observado 2026-12-24)
- **Prioridad:** Baja
- **Responsable:** Coder / QA
- **Descripción:** logcat muestra `Unable to open libdolphin.so: dlopen failed: library "libdolphin.so" not found.` durante el arranque (11:34:46). No detuvo el inicio ni el menú; su impacto real no está medido.
- **Mitigación:** confirmar si `libdolphin.so` se necesita para algún camino (audio/XMA o plugins) o si el aviso es inofensivo; si se necesita, empaquetarlo o cargarlo por ruta definitiva.
- **Referencia:** `adb logcat -d` del 2026-12-24; PROGRESS.md §M3 (audio).
```

**I6. Historial de cerradas (l. 143–148)**
- Añadir filas: `#010` (2026-12-21, corregido en árbol), `#011` (2026-12-21, corregido en árbol), `#012` (2026-12-21, corregido en árbol). Fechas a confirmar con el autor del cambio antes de cerrar; la ficha solo verifica el estado del archivo, no quién lo cambió.

---

## 8. Pendientes explícitos

1. Formalizar M4 con `docs/team/m4-protocol.md` y una captura/vídeo de jugabilidad (no solo logcat/menú).
2. Probar audio AAudio durante gameplay (ahora solo apertura de stream y callbacks en menú/arranque).
3. Probar SAF/acceso a ISO y zero-copy fd.
4. Commitear y validar el toolchain parametrizado por el Coder (11:36, +75/−11) y reconstruir; confirmar que no queden rutas absolutas. Compilar/verificar también `build.gradle.kts` y `jni/CMakeLists.txt` (11:36) y reconstruir el APK.
5. Revisar si `libdolphin.so` es necesario (#013 propuesta).
6. Recalcular porcentajes de M3/M4 solo con un criterio escrito; no mantener `~80%`/`0%` como hechos.
7. Conciliar 29.797 (docs) vs 29.799/29.803 (conteo directo) de funciones generadas.
8. Confirmar si el working tree (4 archivos: `game_hooks.cpp` +96/−15, `build.gradle.kts` +4/−1, `jni/CMakeLists.txt` +3/−1 y `android-clang18-toolchain.cmake` +75/−11) se commitea y reconstruir el APK; hasta entonces, el código actual no coincide con el instalado.
9. Actualizar `README.md` (Vulkan, créditos, fecha) y `TEAM.md` (dispositivo, 283, tamaños) — fuera de las dos propuestas principales, pero necesario para que la documentación no repita errores.
10. Preparar release/firma (solo existe debug; AUDITORIA_M3 lo señala).

---

## 9. Registro

| Fecha | Hora | Acción | Por |
|-------|------|-------|-----|
| 2026-12-24 | ~11:40 CST | Lectura de `README.md`, `PROGRESS.md`, `ISSUES.md`, `TEAM.md`; conteos de archivos; `git status/diff`; `adb devices`, `getprop`, `dumpsys package`, `pm path`, `sha256sum`, `logcat`, `screencap` | Base verificada de la oleada; sin aplicar cambios a `PROGRESS.md`/`ISSUES.md` |
| 2026-12-24 | ~11:45 CST | Creación de `docs/team/README.md` y de esta ficha | Inicio del índice y estado base |
| 2026-12-24 | cierre de jornada | Actualización con el avance de optimización: reloj 21 % → 35–36 %, frame step 590 → 348 ms, mapa-sombra, fences ARM64, ARMv8.2-A, `pump_wake_on_demand` e instrumentación (§1.1); detalle en `cronologia-optimizacion-24dic.md` | Documentador |
| 2026-12-24 | posterior | Aplicación de las propuestas de §7 a `PROGRESS.md`, `ISSUES.md`, `README.md` y `TEAM.md` (adaptadas a `1d38321`) con autorización del administrador | Sincronización documental |
