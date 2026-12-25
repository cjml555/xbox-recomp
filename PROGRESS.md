# Progreso del Proyecto MCLA Recomp Android

Estado actual al 24 de diciembre de 2026 - M4 alcanzado, M5 en curso
(alineado con `README.md` en `256ef97`; capturas en `docs/screenshots/`)

## Resumen Ejecutivo

**Fase actual:** M4 — Boot en hardware real ✅ alcanzado → M5 — Audio y rendimiento 🔄 en curso  
**Progreso general:** no recalculado (dato heredado de 2026-11-20: ~55%)  
**Bloqueantes activos:** 0 críticos para arranque; gaps funcionales: `updater.cpp`, `shader_generator.cpp` y `vulkan_catalog.cpp` con stub/TODO; 123 de 124 funciones `Hook_*` sin lógica de juego (fidelidad/jugabilidad)  
**Evidencia del 2026-12-24:** Motorola Edge 50 Fusion (Android 16) arranca hasta menú, título y gameplay; capturas en `docs/screenshots/` (`launcher.webp`, `loading.webp`, `logo.webp`, `title.webp`, `title-los-angeles.webp`); runtime `xstart 0x821322B8`, Vulkan y AAudio OK. El README (`7542617`) corrigió la medición: ~45–52 FPS reales presentados (HUD del bucle marcaba ~60; picos de frametime ~150 ms en título).

---

## Estado por Hito

| Hito | Nombre | Estado | Responsable | Fecha inicio | Fecha fin | % | Notas |
|------|--------|--------|-------------|--------------|-----------|---|-------|
| M0 | Entorno | ✅ Completado | Coder | 2026-11-18 | 2026-11-18 | 100% | Toolchain verificada |
| M1 | SDK ReXGlue ARM64 | ✅ Completado | Coder | 2026-11-18 | 2026-11-18 | 100% | librexruntime.so generado |
| M2 | Codegen MCLA | 🔄 En progreso | Coder | 2026-11-19 | — | ~95% | Codegen completo (29,797 funciones); falta validación de funciones fallidas y hacks LARecomp |
| **M3** | **App Android** | **✅ Integración y build OK (gaps funcionales abiertos)** | **Coder** | **2026-11-19** | **—** | **~80% (heredado)** | **120 particiones en `libmcla_main.so` (34.802.752 B); APK 57.312.943 B instalado / 40.808.125 B rebuild limpio; 123/124 `Hook_*` no-op; updater/shader/vulkan con stub/TODO** |
| M4 | Boot en dispositivo | ✅ Alcanzado | Coder / QA | — | 2026-12-24 | **sin % formal** | **Motorola Edge 50 Fusion, Android 16; arranque, menú, título y gameplay (~45–52 FPS reales presentados); evidencia en `docs/screenshots/`** |
| M5 | Audio y rendimiento | 🔄 En curso | Coder | 2026-12-24 | — | 0% | AAudio estable; optimización CPU/GPU en curso (reloj de juego 21%→35–36%, frame step 590→348 ms; ver `docs/team/cronologia-optimizacion-24dic.md`); meta: 30 min sin crash y ≥30 FPS |
| M6 | QA + entrega | ⏳ Pendiente | QA | — | — | 0% | Entrega final (release/firma, docs, gráficos) |

---

## Detalle por Hito

### ✅ M0 — Entorno (COMPLETADO)
**Completado:** 18 de noviembre de 2026

- [x] NDK 26.1.10909125 instalado y verificado
- [x] CMake 3.31.0 disponible
- [x] Ninja 1.12.1 disponible
- [x] JDK 17+ configurado
- [x] Android SDK configurado
- [x] Drivers Turnip identificados para Adreno
- [x] Build de prueba compilado exitosamente

**Toolchain verificada:**
- NDK: 26.1.10909125
- Clang: 17.0.2 (ARM64), 18.1.8 (x86_64 host)
- CMake: 3.31.0
- Ninja: 1.12.1

---

### ✅ M1 — SDK ReXGlue ARM64 (COMPLETADO)
**Completado:** 18 de noviembre de 2026

- [x] ReXGlue v0.10.0 construido para `android-arm64`
- [x] Vulkan habilitado en build Android
- [x] `librexruntime.so` generado (86.5 MB)
- [x] Compatible con Android 24+
- [x] SDL3 video stubs creados (`SDL_VIDEO_DISABLED`)
- [x] Correcciones de link aplicadas (`-lpthread`, `-lrt` → bionic)

**Artefactos generados:**
- `rexglue-build-android/librexruntime.so` (86.5 MB)

---

### 🔄 M2 — Codegen MCLA (EN PROGRESO - ~95%)
**Inicio:** 19 de noviembre de 2026  
**Estado:** Codegen completo y verificado por auditoría (2026-11-20); pendiente validación final

**Completado:**
- [x] Submódulo `rexglue-sdk` clonado (v0.10.0)
- [x] Submódulo `larecomp-ref` clonado (referencia completa)
- [x] Configuración (`larecomp_config.toml`) preparada
- [x] Manifest MCLA (`mcla_manifest.toml`) leído
- [x] Scripts de debug validados (`debug_magic.py`, `gdb_break.gdb`)
- [x] XEX disponible: `/home/jhona/MCLA/default.xex` (9,252,864 bytes ≈ 9.2 MB; copia en `m2-codegen/assets/default.xex`) → ISSUE #008 RESUELTO
- [x] `rexglue codegen` ejecutado: **251 archivos generados** (122 `.cpp` + 123 `.h` + 2 `.cmake` + 4 stamps/config)
- [x] **29,797 funciones** recompiladas (`DEFINE_REX_FUNC` / `REX_FUNC_PROLOGUE` 1:1 en 120 particiones)
- [x] Entry point verificado y alineado en toda la cadena: XEX header → config → init → register → `DEFINE_REX_FUNC(xstart)` en `0x821322B8`
- [x] 0 stubs / TODOs / funciones incompletas en código generado
- [x] Blocker de nombre de PCH resuelto
- [x] Blocker de estándar C++ resuelto (código generado compila con C++23 del SDK)

**Pendiente:**
- [ ] Verificar funciones fallidas críticas (revisión funcional, no solo estructural)
- [ ] Aplicar hacks de LARecomp/mcla-recomp al código generado

**Bloqueantes:** ninguno activo (ver §Bloqueos Resueltos)

---

### 🔄 M3 — App Android (EN PROGRESO - ~80%)
**Inicio:** 19 de noviembre de 2026  
**Estado:** Integración COMPLETA y compilando; APK debug generado

**Completado:**
- [x] MainActivity.java + JNI bridge (`jni_bridge.cpp`)
- [x] JNI exporta 17 métodos nativos `Java_com_mcla_recomp_MainActivity_*` (verificado por código; la tabla anterior reportaba 16)
- [x] CMake GLOB de los 120 `larecomp_recomp.N.cpp` integrado en `libmcla_main.so`
- [x] `libmcla_main.so` compilado: 34.802.752 B (stripped, arm64-v8a; 34.803.480 B en el rebuild limpio de `coder-build.md`)
- [x] **APK debug generado:** `m3-android/app/build/outputs/apk/debug/app-debug.apk` (57.312.943 B instalado y verificado en device; rebuild limpio posterior de 40.808.125 B en `docs/team/coder-build.md`, aún no instalado)
- [x] Crash logger (`crash_logger.cpp`), config manager (`config.cpp`), menú (`menu.cpp`)
- [x] Gamepad manager (`gamepad_manager.cpp`)
- [x] Estructura de shader generator, vulkan catalog, updater y game hooks presente

**Gaps funcionales pendientes (ver ISSUES #009 y #013):**
- [ ] `game_hooks.cpp`: 124 funciones `Hook_*` (estado en `HEAD 441b4b3`): 4 de pump-wake funcionales (`Hook_PumpWake`, `Hook_PumpWakeRingWait`, `Hook_PumpWakeMixerDone`, `Hook_PumpWakeSlotFreed`), el resto sin lógica de juego (96 con `[Stub] … no-op on Android`, 26 con "hook installed" y sin lógica, más hooks de diagnóstico/return `false`). 237 llamadas a `LogStubOnce`. M4 ya alcanzado; sigue siendo gap de fidelidad/jugabilidad (ISSUE #009). Ver `docs/team/hooks-triage.md`.
- [ ] `updater.cpp`: parseo JSON sin implementar (stub)
- [ ] `shader_generator.cpp`: TODO — generación/escritura real de binario de shader
- [ ] `vulkan_catalog.cpp`: TODOs — instalación/desinstalación de drivers Turnip
- [x] Rutas absolutas `/home/jhona/...` en CMake: 0 coincidencias en `m3-android/app/jni/CMakeLists.txt` y `android-clang18-toolchain.cmake` (corregido; #010 cerrado)
- [x] Manifest con GLES 3.0/AEP `required=true`: sin `glEsVersion`; `opengles.aep required="false"`; Vulkan `required="true"` (corregido; #011 cerrado)
- [x] Inconsistencia C++20 vs C++23: `CMAKE_CXX_STANDARD 23` + `REQUIRED ON` (l. 5–6); sin `cxx_std_23` duplicado (corregido; #012 cerrado)
- [ ] Validación funcional de storage/ISO (SAF + zero-copy fd) y audio AAudio en juego (AAudio abre a 48 kHz; falta prueba de salida durante gameplay)

---

### ✅ M4 — Boot en dispositivo (ALCANZADO, 24-dic-2026)
Motorola Edge 50 Fusion (Android 16): arranque, menú, pantalla de carga, título y gameplay con capturas en `docs/screenshots/`; ~45–52 FPS reales presentados (HUD del bucle marcaba ~60; picos de frametime ~150 ms en título), `Runtime initialized (xstart at 0x821322B8)`, Vulkan y `AAUDIO_SELFTEST OK`. Protocolo de referencia: `docs/team/m4-protocol.md`. Los gaps de hooks siguen abiertos para fidelidad de juego (ISSUE #009).

### 🔄 M5 — Audio y rendimiento (EN CURSO)
Audio AAudio estable (mezclador 187,5 Hz, `audio_maxqframes=16`, sin underruns tras arranque) y optimización CPU/GPU (límite de FPS 30/60/90/120/sin límite, fence wait con suspensión). Avance de cierre de jornada (24-dic, `441b4b3`): reloj de juego 21%→35–36%, frame step 590→348 ms, mapa-sombra `QueryProtect`, fences ARM64, ARMv8.2-A + `-fno-emulated-tls`, `pump_wake_on_demand` e instrumentación de tick/handles (`docs/team/cronologia-optimizacion-24dic.md`). Pendiente: sesión de 30 min sin crash y atacar los ~348 ms restantes del tick.

### ⏳ M6 — QA + entrega (PENDIENTE)
Solo existe build debug; falta APK release/firma y QA formal.

---

## Bloqueos Resueltos

### ✅ Resuelto: XEX no disponible (ISSUE #008)
- **Estado:** RESUELTO (verificado 2026-11-20)
- **Resolución:** XEX proporcionado por el usuario en `/home/jhona/MCLA/default.xex` (9.2 MB, título `545407F8`); codegen ejecutado exitosamente sobre él
- **Fecha identificación:** 2026-11-19 · **Fecha resolución:** 2026-11-19/20

### ✅ Resuelto: libtinfo.so.5 faltante (ISSUE #007)
- **Estado:** RESUELTO / ya no bloquea (verificado 2026-11-20)
- **Verificación:** El binario host `rexglue-sdk/out/linux-amd64/rexglue` (v0.10.0) ejecuta correctamente sin `libtinfo.so.5` (`ldd` sin dependencias faltantes); el codegen se completó con él
- **Nota:** El sistema solo tiene `libtinfo.so.6`; un rebuild host desde cero con Clang 18 podría volver a requerir el workaround (symlink o `libtinfo5`)
- **Fecha identificación:** 2026-11-19

---

## Próximos Pasos

### Inmediatos (M5 — audio y rendimiento)
1. [ ] Completar los `Hook_*` sin lógica de juego priorizando jugabilidad (save/load, input, rendering) según `docs/team/hooks-triage.md`; mantener el pump-wake y la instrumentación como base de medición.
2. [ ] Atacar los ~348 ms restantes del tick (`823057E8` / `821C90C0`) con la instrumentación ya en árbol (`docs/team/cronologia-optimizacion-24dic.md`).
3. [ ] Sesión de 30 min sin crash en device y verificación de audio AAudio durante gameplay completo.

### A corto plazo (M5)
4. [ ] Debug de errores de runtime en device (crash logger + logcat)
5. [ ] Implementar updater (parseo JSON) y shader generator real
6. [ ] Instalación de drivers Turnip vía vulkan_catalog
7. [ ] Validar funciones fallidas críticas del codegen y aplicar hacks LARecomp

### Medio plazo (M5→M6)
8. [ ] Tuning de rendimiento y mitigación de thermal throttling (objetivo ≥30 FPS estables)
9. [ ] Controles táctiles completos y gamepad físico
10. [ ] APK release, firma y QA formal

---

## Métricas de Avance

Los porcentajes de esta sección son heredados de 2026-11-20 y no se han recalculado con un criterio nuevo.

```
M0 ████████████████████████████████ 100% ✅
M1 ████████████████████████████████ 100% ✅
M2 ██████████████████████████████░░  95% 🔄
M3 ██████████████████████████░░░░░░  80% 🔄
M4 ░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░   0% ⏳
M5 ░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░   0% ⏳
M6 ░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░   0% ⏳
    0%        25%        50%        75%       100%
```

---

## Contacto del Equipo

- **Administrador (`default`/Jarvis):** coordinación, integración y decisiones.
- **Coder:** implementación, builds y debugging.
- **Investigador (`researcher`):** XEX/ReXGlue/hooks y hallazgos con evidencia.
- **QA (`qa`):** criterios de aceptación, protocolo M4 y resultados.
- **Diseñador (`designer`):** UI/UX y capa gráfica/audio.
- **Documentador (`documenter`):** estado, decisiones y trazabilidad.

---

*Última actualización: 24 de diciembre de 2026 (alineado con `HEAD 441b4b3`: README corregido en FPS reales, cronología de optimización, M4 alcanzado/M5 en curso; propuestas de `docs/team/estado.md` §7 aplicadas con autorización del administrador)*