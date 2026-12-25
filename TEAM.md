# Equipo MCLA — roles y reglas

Proyecto: recompilación estática de **Midnight Club: Los Angeles Complete Edition**
(Xbox 360, PowerPC) a Android ARM64 con ReXGlue.

## Composición (6 roles)

| Rol | Perfil | Función |
|---|---|---|
| Administrador | `default` (Jarvis) | Coordina, prioriza, integra, decide y representa al usuario. No es un especialista de ejecución: delega y verifica. |
| Coder | `coder` | Implementa y depura el puerto: C++, JNI, CMake, NDK/Android, build y parches. |
| Investigador | `researcher` | Investiga XEX, ReXGlue, runtime y hooks; entrega hallazgos con evidencia y priorización. |
| QA | `qa` | Define y ejecuta verificación: criterios de aceptación, builds, protocolo M4 y resultados. |
| Diseñador | `designer` | Diseña UI/UX Android, menú, controles y capa de gráficos/audio. |
| Documentador | `documenter` | Mantiene estado, decisiones, guías y trazabilidad en la documentación. |

## Acuerdos de trabajo

- Todo se responde en español.
- Evidencia antes de conclusión: ruta, línea, símbolo, comando o resultado real.
- No se declara algo verde sin ejecutarlo. Si no se pudo probar, se dice.
- Cambios mínimos y locales; el diff se explica y se verifica.
- Cada rol trabaja en su área. Si necesita tocar otra, avisa y espera la decisión del administrador.
- El administrador integra, detecta contradicciones y decide cuando dos criterios chocan.
- No se modifica la licencia ni se distribuyen copias del juego sin autorización.

## Estado de partida (24-dic-2026, corregido según `docs/team/estado.md`)

- Fase actual: M4 **alcanzado** (arranque, menú, título y gameplay, capturas en `docs/screenshots/`) → M5 (audio y rendimiento, en curso; `HEAD 441b4b3`).
- Codegen M2 completo: ~29.797 funciones, 120 particiones, 251 archivos, 0 stubs generados.
- `libmcla_main.so`: 34.802.752 B (arm64-v8a). APK debug: 57.312.943 B (instalado) / 40.808.125 B (rebuild limpio).
- XEX: 9.252.864 bytes, título `545407F8`.
- Gaps activos: 124 `Hook_*` en `game_hooks.cpp` (4 pump-wake funcionales + ~120 sin lógica de juego; ver `docs/team/hooks-triage.md`); `updater.cpp`, `shader_generator.cpp` y `vulkan_catalog.cpp` incompletos. #010/#011/#012 cerrados.
- Dispositivo: **Motorola Edge 50 Fusion (`cusco`), Android 16, conectado y autorizado en `adb`**; arranque, menú, título y gameplay; ~45–52 FPS reales presentados (HUD marcaba ~60, picos ~150 ms en título), `xstart 0x821322B8`, Vulkan y AAudio OK. Avance de jornada: reloj 21%→35–36%, frame step 590→348 ms (`docs/team/cronologia-optimizacion-24dic.md`).

## Primera oleada: M3 → M4 (entregada en `1d38321`, 24-dic-2026)

1. **Coder** — Build endurecido: rutas portables, C++23 unificado, manifiesto coherente y `assembleDebug` verificado (`docs/team/coder-build.md`).
2. **Investigador** — Clasificación de hooks/stubs y bloqueos de arranque (`docs/team/hooks-triage.md`), parches de codegen (`docs/team/generated-code-patches.md`) e investigación X360/Android (`docs/team/research-xbox360-android.md`).
3. **QA** — Protocolo M4 y runbook de triaje (`docs/team/m4-protocol.md`); ejecución formal pendiente.
4. **Diseñador** — Especificación de UI/configuración (`docs/team/ui-config.md`).
5. **Documentador** — Ficha base y propuestas (`docs/team/estado.md`, `docs/team/README.md`); aplicadas a `PROGRESS.md`, `ISSUES.md`, `README.md` y `TEAM.md` con autorización del administrador.

## Entregables de la oleada

- ✅ Informe de clasificación de hooks y bloqueos de arranque (`docs/team/hooks-triage.md`).
- ✅ Cambios de build del coder, con verificación (`docs/team/coder-build.md`).
- ✅ Protocolo M4 ejecutable (`docs/team/m4-protocol.md`); pendiente ejecutarlo.
- ✅ Especificación de UI/configuración (`docs/team/ui-config.md`).
- ✅ Docs actualizados y tabla de estado por rol.

## Regla de integración

Nada se cierra sin: cambio explicado, verificación real y documento actualizado si cambia el estado.