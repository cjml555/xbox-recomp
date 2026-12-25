# Tracker de Issues

Seguimiento de issues abiertas del proyecto MCLA Recomp — Android.

## Issues Activas

| ID | Título | Estado | Prioridad | Responsable |
|----|--------|--------|-----------|-------------|
| #001 | Thermal throttling en Snapdragon | Abierto | Crítica | Coder |
| #002 | eDRAM / tile rendering custom de Xenos | Abierto | Alta | Coder |
| #003 | Stutter de shaders en primera carga | Abierto | Alta | Coder |
| #004 | Mapeo de controles táctiles | Abierto | Media | Coder |
| #005 | Funciones MMIO no mapeadas | Abierto | Media | Coder |
| #006 | Dithered alpha en sombras (artístico) | Abierto | Baja | Coder |
| #009 | game_hooks.cpp: 123/124 `Hook_*` sin lógica de juego (fidelidad/jugabilidad) | Abierto | Crítica | Coder |
| #013 | `libdolphin.so` no encontrado (aviso no bloqueante) | Abierto | Baja | Coder / QA |

---

## Detalle de Issues

### #001 — Thermal throttling en Snapdragon
- **Estado:** Abierto
- **Prioridad:** Crítica
- **Responsable:** Coder
- **Descripción:** Los dispositivos Snapdragon sufren throttling térmico que reduce FPS drásticamente.
- **Mitigación:**
  - Limitar resolución por defecto (50-75%)
  - Monitorizar temperatura en runtime
  - Opciones de rendimiento configurables
- **Referencia:** PLAN.md §Riesgos #1

### #002 — eDRAM / tile rendering custom de Xenos
- **Estado:** Abierto
- **Prioridad:** Alta
- **Responsable:** Coder
- **Descripción:** La GPU Xenos de Xbox 360 usa formatos de eDRAM y tile rendering custom que requieren emulación.
- **Mitigación:**
  - Implementar fallbacks para formatos no soportados
  - Reutilizar fixes de LARecomp (Patch_SingleTile)
- **Referencia:** PLAN.md §Riesgos #2

### #003 — Stutter de shaders en primera carga
- **Estado:** Abierto
- **Prioridad:** Alta
- **Responsable:** Coder
- **Descripción:** Compilación de shaders en runtime causa stutter inicial.
- **Mitigación:**
  - Caché persistente en disco (`MESA_DISK_CACHE_SINGLE_FILE=1`)
  - Precache de shaders comunes
- **Referencia:** PLAN.md §Riesgos #3

### #004 — Mapeo de controles táctiles
- **Estado:** Abierto
- **Prioridad:** Media
- **Responsable:** Coder
- **Descripción:** Necesario implementar controles táctiles configurables para dispositivos sin gamepad.
- **Mitigación:**
  - UI de configuración de controles
  - Perfiles predefinidos
  - Soporte simultáneo táctil + gamepad
- **Referencia:** PLAN.md §Riesgos #4

### #005 — Funciones MMIO no mapeadas
- **Estado:** Abierto
- **Prioridad:** Media
- **Responsable:** Coder
- **Descripción:** Algunas funciones de hardware pueden no estar mapeadas inicialmente.
- **Mitigación:**
  - Hook de runtime para funciones descubiertas
  - Archivo `runtime_discovered.toml` (como en mcla-recomp)
- **Referencia:** PLAN.md §Riesgos #5

### #006 — Dithered alpha en sombras (artístico)
- **Estado:** Abierto
- **Prioridad:** Baja
- **Responsable:** Coder
- **Descripción:** Artefacto visual conocido en sombras con alpha dithered.
- **Mitigación:** Aceptar como limitación conocida (presente en LARecomp)
- **Referencia:** PLAN.md §Riesgos #6

### #007 — Dependencia libtinfo.so.5 faltante para Clang 18
- **Estado:** Cerrado (2026-11-20 — verificado: ya no bloquea)
- **Prioridad:** Media
- **Responsable:** Coder
- **Descripción:** El build del SDK ReXGlue para host Linux fallaba durante linking al usar Clang 18.1.8 porque busca `libtinfo.so.5` que no está presente en el sistema (solo `libtinfo.so.6`).
- **Resolución (verificada en auditoría 2026-11-20):** El binario host `rexglue-sdk/out/linux-amd64/rexglue` (v0.10.0) ejecuta correctamente sin `libtinfo.so.5` (`ldd` sin dependencias faltantes) y el codegen de M2 se completó con él. La dependencia ya no bloquea ningún hito activo.
- **Nota:** `libtinfo.so.5` sigue ausente en el sistema; un rebuild host desde cero con Clang 18 podría volver a requerir el workaround (symlink desde `libtinfo.so.6`, paquete compat, o Clang 17).
- **Referencia:** PLAN.md §Riesgos; TIMELINE.md 19–20 nov 2026; BUILD_LOG.md

### #008 — XEX del juego no disponible para codegen
- **Estado:** Cerrado (2026-11-20 — RESUELTO)
- **Prioridad:** Crítica
- **Responsable:** Coordinador
- **Descripción:** No se podía ejecutar `rexglue codegen` sin el archivo binario XEX extraído del disco físico de Midnight Club: Los Angeles Complete Edition (título Xbox `545407F8`).
- **Resolución:** El usuario proporcionó el XEX en `/home/jhona/MCLA/default.xex` (9,252,864 bytes ≈ 9.2 MB; copia de trabajo en `m2-codegen/assets/default.xex`). Codegen ejecutado exitosamente: 251 archivos, 29,797 funciones, entry point `xstart = 0x821322B8` verificado.
- **Referencia:** PLAN.md (requisito M2), PROGRESS.md §Bloqueos Resueltos, M2_VERIFICATION_REPORT.md

### #009 — game_hooks.cpp: funciones hook stub (crítico para M4)
- **Estado:** Abierto
- **Prioridad:** Crítica
- **Responsable:** Coder
- **Descripción:** `m3-android/app/jni/src/game_hooks.cpp` (`HEAD = 441b4b3`) define 124 símbolos `Hook_*`: 4 de pump-wake funcionales (`Hook_PumpWake` con `wait_for`/condición, `Hook_PumpWakeRingWait`, `Hook_PumpWakeMixerDone`, `Hook_PumpWakeSlotFreed`) y el resto sin lógica de juego (96 con `[Stub] … (no-op on Android)`, 26 con "hook installed" y sin lógica, más hooks de diagnóstico/return `false`). Hay 237 llamadas a `LogStubOnce`. El dato histórico de "283 stubs" / "~452 `(void)`" viene de un conteo de ocurrencias sobre un archivo de 42 KB en `m3-android/AUDITORIA_M3.md` (20 nov 2026); hoy `stubx` = 0 y no se reproduce como conteo de funciones. M4 ya se alcanzó el 24 dic (arranque, menú, título y gameplay; ~45–52 FPS reales presentados), por lo que estos stubs no bloquean el boot pero sí la fidelidad y la jugabilidad completa (save/load, sistemas del motor). Además `updater.cpp` tiene el parseo JSON sin implementar (l. 76) y hay TODOs en `shader_generator.cpp` (l. 49) y `vulkan_catalog.cpp` (l. 31, 37).
- **Mitigación:**
  - Portar los hooks equivalentes de LARecomp/mcla-recomp (`larecomp-ref`) priorizando los críticos para boot
  - Priorizar por ruta de arranque y clasificar en `docs/team/hooks-triage.md`
  - Implementar updater (parseo JSON) y shader generator real
  - Completar instalación de drivers Turnip en vulkan_catalog
- **Referencia:** `docs/team/hooks-triage.md`, `docs/team/coder-build.md`, `docs/team/estado.md`; PROGRESS.md §M3 gaps

### #010 — Rutas absolutas en CMake (portabilidad)
- **Estado:** Cerrado (2026-12-21 — verificado en el árbol y commiteado en `1d38321`)
- **Prioridad:** Alta
- **Responsable:** Coder
- **Descripción:** `m3-android/app/jni/CMakeLists.txt` no contiene rutas `/home/jhona` (0 coincidencias); localiza el NDK desde `$ANDROID_NDK_HOME` o un SDK con `ndk/26.1.10909125` (l. 14–18). `android-clang18-toolchain.cmake` también fue parametrizado (`CLANG_18_ROOT`, `ANDROID_NDK_HOME`/`ANDROID_NDK`, `ANDROID_NDK_SYSROOT`, 0 coincidencias con `/home/jhona`), aunque no lo usa Gradle/AGP. Las cachés `.cxx/*/CMakeCache.txt` pueden contener rutas absolutas, pero son gitignoradas.
- **Referencia:** `docs/team/coder-build.md`; `docs/team/estado.md` §4

### #011 — Manifest exige GLES 3.0/AEP required en app Vulkan-only
- **Estado:** Cerrado (2026-12-21 — verificado)
- **Prioridad:** Media
- **Responsable:** Coder
- **Descripción:** `AndroidManifest.xml` (l. 13–14) declara Vulkan `required="true"` v0x00020000 y `opengles.aep required="false"`; no contiene `glEsVersion` (0 coincidencias). La app es Vulkan-only y el manifiesto no filtra dispositivos por GLES/AEP.
- **Referencia:** `docs/team/coder-build.md` §1; `docs/team/estado.md` §4

### #012 — Inconsistencia C++20 vs C++23 en CMake de la app
- **Estado:** Cerrado (2026-12-21 — verificado)
- **Prioridad:** Media
- **Responsable:** Coder
- **Descripción:** `m3-android/app/jni/CMakeLists.txt` fija `CMAKE_CXX_STANDARD 23` + `REQUIRED ON` (l. 5–6) y no usa `cxx_std_23` duplicado (0 coincidencias). `build.gradle.kts` retiró `-std=c++2b` y fija `ndkVersion = "26.1.10909125"`. El build usa `-std=gnu++2b` desde CMake.
- **Referencia:** `docs/team/coder-build.md` §1–2; `docs/team/estado.md` §4

### #013 — libdolphin.so no encontrado (aviso no bloqueante)
- **Estado:** Abierto (observado 2026-12-24)
- **Prioridad:** Baja
- **Responsable:** Coder / QA
- **Descripción:** logcat muestra `Unable to open libdolphin.so: dlopen failed: library "libdolphin.so" not found.` durante el arranque. No detuvo el inicio ni el menú; su impacto real no está medido.
- **Mitigación:** confirmar si `libdolphin.so` se necesita para algún camino (audio/XMA o plugins) o si el aviso es inofensivo; si se necesita, empaquetarlo o cargarlo por ruta definitiva.
- **Referencia:** `adb logcat -d` del 2026-12-24; `docs/team/estado.md` §3

---

## Historial de Issues Cerradas

| ID | Título | Estado | Fecha de cierre |
|----|--------|--------|-----------------|
| #007 | Dependencia libtinfo.so.5 faltante para Clang 18 | Cerrado (ya no bloquea; binario host funcional sin la librería) | 2026-11-20 |
| #008 | XEX del juego no disponible para codegen | Cerrado (XEX proporcionado; codegen completado) | 2026-11-20 |
| #010 | Rutas absolutas en CMake (portabilidad) | Cerrado (corregido en árbol y verificado) | 2026-12-21 |
| #011 | Manifest exige GLES 3.0/AEP required en app Vulkan-only | Cerrado (corregido en manifiesto y verificado) | 2026-12-21 |
| #012 | Inconsistencia C++20 vs C++23 en CMake de la app | Cerrado (C++23 unificado y verificado) | 2026-12-21 |

---

## Formato de Nueva Issue

```markdown
### #XXX — Título descriptivo
- **Estado:** Abierto / En progreso / Revisión / Cerrado
- **Prioridad:** Crítica / Alta / Media / Baja
- **Responsable:** [Rol]
- **Descripción:** [Descripción clara del problema]
- **Mitigación:** [Pasos para resolver o workaround]
- **Referencia:** [Enlace a documento relevante]
```
