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

## Estado de partida (24-dic-2026)

- Fase actual: M3 (app Android, ~80%) → M4 (arranque en dispositivo).
- Codegen M2 completo: 29.797 funciones, 120 particiones, 251 archivos, 0 stubs generados.
- `libmcla_main.so`: 34,6 MB (arm64-v8a). APK debug: 55 MB.
- XEX: 9.252.864 bytes, título `545407F8`.
- Gaps de M3: 283 hooks de juego en stub; `updater.cpp`, `shader_generator.cpp` y `vulkan_catalog.cpp` incompletos; rutas absolutas `/home/jhona/...`; C++20 vs C++23; manifiesto que exige GLES3 en una app Vulkan-only.
- M4 pendiente: arranque en Motorola Edge 50 Fusion. Este entorno no tiene dispositivo ni `adb`.

## Primera oleada: M3 → M4

1. **Coder** — Endurecer la compilación: rutas portables, unificar C++23, corregir el manifiesto; verificar build. Auditar `game_hooks.cpp` y `stubs.cpp` para saber qué se omite.
2. **Investigador** — Clasificar los ~283 stubs por ruta de ejecución y marcar cuáles bloquean el arranque; documentar el mecanismo de hooks de ReXGlue y qué se necesita para que el guest avance.
3. **QA** — Protocolo M4 y criterios de aceptación; runbook de logcat y triaje de fallos; pruebas sin dispositivo (build, empaquetado, comprobaciones estáticas).
4. **Diseñador** — Especificación de UI/menú y opciones de gráficos/audio, alineada con el README y viable con Adreno 7xx/8xx.
5. **Documentador** — Actualizar `PROGRESS.md`, `ISSUES.md` y este documento con el estado real de la oleada.

## Entregables de la oleada

- Informe de clasificación de hooks y bloqueos de arranque (`docs/team/hooks-triage.md`).
- Parche o conjunto de cambios de build del coder, con verificación.
- Protocolo M4 ejecutable (`docs/team/m4-protocol.md`).
- Especificación de UI/configuración (`docs/team/ui-config.md`).
- Docs actualizados y esta tabla con el estado de cada rol.

## Regla de integración

Nada se cierra sin: cambio explicado, verificación real y documento actualizado si cambia el estado.