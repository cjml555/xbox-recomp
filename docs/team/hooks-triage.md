# Triaje de hooks y stubs — MCLA (Xbox 360) → Android ARM64 con ReXGlue

**Fecha:** 24 de diciembre de 2026.
**Autor:** Investigador (`researcher`), con comprobaciones ejecutadas en `/home/jhon/Proyectos/xbox-recomp`.
**Alcance:** clasificar los hooks/stubs del puerto, distinguir los que afectan al arranque del gameplay básico de los cosméticos/posterior, explicar el mecanismo de invocación en ReXGlue y priorizar el trabajo. **No se modifica código de producto.**
**Referencia de código:** `HEAD = b6602c2` (`game_hooks.cpp` 2.375 líneas / 73.100 bytes) y el working tree a las 11:46 (`game_hooks.cpp` 2.403 líneas / 74.360 bytes, +139/−28 vs HEAD; otra edición concurrente añadió diagnóstico de audio y mejoras a `Patch_ArchiveList`). Los números de línea de este informe corresponden al snapshot de 2.403 líneas; los símbolos son la referencia estable.
**Entorno:** el contexto decía que no había dispositivo ni `adb`. En la práctica `adb devices` mostró `ZY22KLVX6P device` y la app `com.mcla.recomp` estaba en ejecución (PID 20525). Se usó solo `logcat`/`dumpsys` de lectura; no se reinstaló, no se intervinieron toques y no se recompiló. La evidencia de runtime es de una sesión, no de QA formal.

---

## 1. Resumen ejecutivo

- **`game_hooks.cpp` tiene 282 funciones `bool`/`void`** (working tree; 280 en HEAD), de las cuales **124 son `Hook_*`**. **240 sitios llaman a `LogStubOnce`** (241 ocurrencias contando la definición del propio helper). De las 282: **240 son stub-log**, **35 son placeholders/diagnósticos** sin lógica y **7 son funcionales** (modifican registros/memoria o devuelven `true`).
- **De los 124 `Hook_*`: 96 son stub-log, 26 placeholders/log-only y 2 funcionales** (`Hook_EnablePMSave`, `Hook_PumpWake`). Es decir, **122 no alteran el flujo** y 2 lo hacen de forma cruda (uno fuerza `r4=1`/`true` para el menú de guardado dev; otro duerme `ms` y devuelve `true`). La ficha del documentador (`docs/team/estado.md`) cuenta 96 + 26 + 1 (`Hook_PumpWakeSlotFreed`, no-op con log propio) + 1 (`Hook_PumpWake`) = 124 y 123 no-op; la diferencia con esta ficha es solo de clasificación de `Hook_EnablePMSave`, que sí escribe `r4=1` y devuelve `true`.
- **El dato de “283 stubs” no se reproduce.** Viene de dos lugares distintos: (a) `m3-android/AUDITORIA_M3.md` (2026-11-20) cuenta **283 ocurrencias `stubx` y 452 `(void)` en un archivo de 42 KB**, no funciones; hoy `stubx=0` y `(void)=416` en 74.360 bytes. (b) El commit inicial `a59b501` tiene **exactamente 283 funciones hook, todas stubs** (`SDL_Log("… called - stub")`, 0 `LogStubOnce`). Ese es el origen más probable de la cifra heredada. Hoy hay **282 funciones y 240 stubs activos**.
- **El arranque no está bloqueado por los stubs.** En el dispositivo: menú a ~117 FPS; `JUGAR` → `XEX image loaded` → `30047 guest functions mapped` → `Module launch initiated - guest main thread running` → 96–117 FPS. Se capturaron **60 stubs distintos** (18 `Hook_*` + 42 `Patch_*`/`MCLA_*`/`Showroom*`/`VehicleRecords*`/`RpcHook_StateActivate`/`SkipIntro`) durante arranque, menú y un JUGAR. **Ningún stub es un bloqueo verificado**; el riesgo es de fidelidad/funcionalidad, no de llegada al menú.
- **`stubs.cpp` es una capa distinta y más pequeña de lo que sugiere la documentación:** 103 macros `DEFINE_STUB_*`; 83 nombres aparecen en el código generado (604 llamadas `__imp__…` y 28 plain), 20 no se referencian. Solo los 4 `DEFINE_STUB_2` de `Ke*` definen también el símbolo `__imp__…` que usa el generador (`KeSetEvent` 13, `KeWaitForSingleObject` 11, `KeDelayExecutionThread` 1, `KeWaitForMultipleObjects` 1), y por tanto **sobrescriben implementaciones reales de ReXGlue** con no-ops. `sprintf` se define con prefijo `ppc_`, no sobrescribe `__imp__sprintf`. El resto de stubs son de nombre plain y el generador resuelve `__imp__`, salvo unas pocas `grc*`/`D3D` que tienen cuerpo real generado y cuya definición está comentada en `stubs.cpp`.
- **Priorización propuesta:** P0 = 7 funcionales + stubs de arranque/progresión (vars de plataforma, clock/sesión, archivos/inflate/segments, timing, bypass de contenido/DLC, teclado, cámara/menú); P1 = gameplay básico (input, física, vehículos, audio, red, retos, scripts); P2 = cosmético/posterior (UI, showroom, records, retoques gráficos); P3 = diagnóstico/probes. El anexo A aplica esta escala a las 282.

---

## 2. Metodología

1. **Estática en `game_hooks.cpp`.** Se parsearon las definiciones top-level `bool`/`void` con emparejamiento de llaves y se clasificó por contenido:
   - `stub-log`: contiene `LogStubOnce` y no escribe registros/memoria ni devuelve `true`.
   - `placeholder`: no usa `LogStubOnce`, pero tampoco tiene escrituras útiles; loguea “hook installed”/diagnóstico y retorna `false`/`void`.
   - `functional`: escribe registros/memoria (`ctx.r*`, `WriteGuest`/`ReadGuest`, `REX_STORE`), devuelve `true`, o tiene lógica de timing/parcheo.
   Comandos: `grep -cE "^(bool|void) …"`, `grep -c LogStubOnce`, y un script de Python con split por definiciones y conteo de llaves (ver §10).
2. **Cross-referencia con el código generado.** Se recorrieron los 120 `m2-codegen/generated/larecomp_recomp.*.cpp` con un único pase de tokenizador (no una regex por símbolo, que era demasiado lento con 126 MB): **282/282 funciones definidas tienen al menos una llamada; 580 sitios en total**. No hay hooks muertos. El generador inyecta la llamada en el punto exacto del guest; el nombre de la función invitada encadena la dirección (`rex_sub_8265B430` = 0x8265B430).
3. **Ejecución observada (dispositivo).** `adb logcat -d -v brief --pid=20525 | grep "\[Stub\]"` y deduplicado por nombre: **60 stubs distintos**. Se contrastó con el conjunto de 240 stub-log. También se revisó la secuencia de arranque/JUGAR y el FPS.
4. **`stubs.cpp` y resolución de símbolos.** Se contaron las 103 macros y se hizo un scan sobre el código generado para cada nombre, separando `name(` y `__imp__name(`; se cruzó con `nm -D --defined-only` de `libmcla_main.so` y `librexruntime.so` para ver qué definición gana y cuáles símbolos ReXGlue exporta.
5. **Límites.** No se compiló, no se instaló nada nuevo y no se probó jugabilidad sostenida. La observación de 60 stubs es de una sesión con una entrada de JUGAR; no cubre misiones, tráfico, audio en juego, red o save/load. Las líneas pueden mostrar por ediciones concurrentes; los símbolos y el conteo son estables.

---

## 3. Conteo verificado y origen de los 283

| Concepto | Valor verificado | Evidencia |
|---|---:|---|
| `game_hooks.cpp` (working tree, 11:46) | 2.403 líneas / 74.360 bytes | `wc -l -c` |
| Ídem HEAD `b6602c2` | 2.375 líneas / 73.100 bytes; 280 definiciones | `git show HEAD:…` |
| Funciones `bool`/`void` definidas | **282** (working) / **280** (HEAD) | parseo top-level |
| Funciones `Hook_*` | **124** | prefijo |
| Llamadas a `LogStubOnce` | **240** (241 ocurrencias con la definición) | `grep -c` |
| stub-log / placeholder / funcional | **240 / 35 / 7** = 282 | clasificación por cuerpo |
| `Hook_*` stub-log / placeholder / funcional | **96 / 26 / 2** = 124 | prefijo + tipo |
| Sitios de llamada en código generado | **580** para las 282 | un solo pase de tokens |
| Funciones definidas sin llamada | **0** | mismo pase |
| `stubs.cpp` macros | **103** | `DEFINE_STUB_(EMPTY|2)` |
| Nombres de `stubs.cpp` usados en generado | **83** (604 `__imp__` + 28 plain) | scan sobre 120 `.cpp` |
| Nombres de `stubs.cpp` no usados | **20** | ídem |
| `stubx` en `game_hooks.cpp` | **0** | `grep -c` |
| `(void)` en `game_hooks.cpp` | **416** | `grep -c` |
| `called - stub` en `game_hooks.cpp` | **0** | `grep -c` |
| `called - stub` en `a59b501` | **283** (y 283 definiciones) | `git show a59b501:…` |

**Por qué “283” no es el conteo actual.** El informe de auditoría de 2026-11-20 (`m3-android/AUDITORIA_M3.md`, §4.1) dice “283 ocurrencias `stubx` y 452 `(void)` en 42 KB”. Eso es un conteo de ocurrencias en un archivo anterior, no de funciones: hoy `stubx=0`, `(void)=416` en 74.360 bytes. Además, el commit inicial `a59b501` (19-11-2026) tenía 283 funciones hook **todas stubs** con el texto `called - stub`; esa cifra se copió a `PROGRESS.md`, `README.md`, `ISSUES.md` (#009) y `TEAM.md` como “283 stubs”. Desde entonces se han implementado/reemplazado varios y el número real ha bajado: 244 stubs en `4d18271`/`dc257bc`, 241 stub-log + placeholders en el árbol actual. **Conclusión: 283 es histórico, no el estado actual; el estado actual es 282 funciones / 240 stub-log / 124 `Hook_*` / 7 funcionales.**

---

## 4. Cómo se invocan los hooks en ReXGlue y qué hace falta para una implementación real

### 4.1 El mecanismo “de verdad” de ReXGlue

`rexglue-sdk/include/rex/hook.h` expone:

- `REX_HOOK(subroutine, function)` → define `extern "C" REX_FUNC(subroutine)` que llamada `rex::ppc::HostToGuestFunction<function>(ctx, base)`. `REX_FUNC` es `void x(PPCContext&, uint8_t*)` (`rex/ppc/func.h:45`). La función nativa usa tipos planos y el *marshal* traduce registros/argumentos.
- `REX_EXPORT(name, function)` → `REX_HOOK` + un `PPCFuncRegistrar` estático que registra el símbolo en el registro global para búsqueda por ordinal/núcleo.
- `REX_STUB`, `REX_STUB_LOG`, `REX_STUB_RETURN` → stubs que loguean/retornan un valor por defecto.
- `REX_IMPORT(symbol, callable, sig)` → callable tipado de una función recompilada; `ImportFunction` traduce argumentos y devuelve por `ctx.r3`/f1.
- `CallFrame` para llamadas laterales aisladas (copia r1/r13/fpscr).

Ese es el camino previsto para un kernel/export: el símbolo del guest se resuelve al export ordinal (`export_table.inc`) y el hook sustituye la implementación.

### 4.2 Lo que hace este puerto (codegen, no registro dinámico)

`game_hooks.cpp` **no** usa `REX_HOOK` para los `Hook_*`. El codegen inserta llamadas directas en el cuerpo de cada función recompilada:

- Bool: `if (Hook_X(ctx.rN)) { goto loc_…; } else { …código recompilado… }`. `true` = el hook atendió el bloque y se salta el recompilado; `false` = se continúa con el código generado (la mayoría de stubs devuelven `false`).
- Void: `Hook_X(ctx.rN, ctx.rM);` como llamada de observación/secuenciación, sin alterar el flujo.
- Declaraciones: `extern bool Hook_X(PPCRegister& rN);`, donde `PPCRegister` es un alias de `rex::ppc::Register`. La definición vive en `game_hooks.cpp` y se enlaza en `libmcla_main.so`.

Consecuencias: el mapeo dirección→hook es **tiempo de compilación** (580 sitios, 282 símbolos), no una tabla de registro runtime; no hay lookup por ordinal para los `Hook_*`; y si el código generado se regenera con direcciones distintas, los hooks deben seguir coincidiendo con los sitios. Los `stubs.cpp` sí son símbolos C resolubles por el linker/ReXGlue (`DEFINE_STUB_2` define `name` y `__imp__name`; `DEFINE_STUB_EMPTY` solo `name`).

### 4.3 Qué hace falta para una implementación real

1. **Semántica del guest**: leer/escribir memoria de invitado con `mcla::ReadGuestBE32/WriteGuestU8`/`GetMembase()` (no dereferenciar punteros invitados como C++), respetar big-endian y los desplazamientos exactos.
2. **Registros y estado**: escribir solo los salidas documentadas (`r3`, f1, cr3, etc.) y preservar el resto; cuidar `fpscr`/FP si se tocan floats. Un hook que deja `r3` sin tocar puede producir un “éxito” espurio (pasa los stubs `void`).
3. **Convención de retorno**: `true` solo si el hook reemplazó el bloque (se salta el recompilado); `false` para dejar que corra. En `void` no hay retorno: el efecto debe ser el lado destructivo/observado.
4. **Reentrancia y hilos**: los hooks pueden correr en el hilo del guest y en el de audio (`PumpWake`, `Hook_PumpWake*`); no bloquear sin límite, no tomar locks que el guest también tome, y hacer *logging* deduplicado (`LogStubOnce`) para no inundar logcat.
5. **Cobertura**: los 580 sitios / 282 símbolos; si una función se llama en 8 ramas (`Hook_SquashWorldMatrix`) o en 4 (`MCLA_CustomMusic_CueGain`), la implementación debe ser válida en todas. Regenerar el codegen si cambian direcciones.
6. **Observabilidad y test**: contadores por hook, traza con LR/argumentos, y una sesión con entrada/scripts para ver qué stubs realmente se ejecutan (hoy 60/240). Los 7 funcionales son el modelo: `MCLAFixedStepPath` escribe `f11` desde `[r3+0x58]`, `MCLAFrameDelta` acota `r8` y limita el frame, `MCLAUseRealDelta` devuelve `true`, `Patch_ArchiveList` antepone archivos, `Patch_FenceSpinThrottle` hace yield y salta 32 NOPs, `Hook_EnablePMSave` escribe `r4=1`/`true`, `Hook_PumpWake` duerme `ms`.
7. **Riesgo actual**: los 4 `Ke*` de `stubs.cpp` son no-ops de primitivas de sincronización (`KeSetEvent` 13 llamadas `__imp__`, `KeWaitForSingleObject` 11). El app corre, pero un no-op puede alterar latencia/orden en rutas no cubiertas. Hay que decidir si se restauran las implementaciones de ReXGlue o se implementan eventos/temporizadores reales.

---

## 5. Tabla de priorización (subset priorizado; el anexo A cubre las 282)

`Obs.` = apareció en la captura de logcat del 2026-12-24 (60 stubs). `Impacto en arranque` es una estimación estática + observación; **no hay fila con bloqueo verificado**.

### 5.1 Funcionales (verificar/prototipar primero)

| Símbolo | Evidencia | Cat. | Impacto en arranque | Prior. |
|---|---|---|---|---|
| `Hook_EnablePMSave` | `game_hooks.cpp:415` — escribe `r4=1`, `return true` (menú Save dev) | (a) | Medio-alto si falta: expone guardado dev; parche crudo | P0 |
| `Hook_PumpWake` | `game_hooks.cpp:490` — `sleep_for(ms)` y `true` | (a) | Medio-alto: sincronía de audio/hilo; dormir `ms` puede bloquear | P0 |
| `MCLAFixedStepPath` | `game_hooks.cpp:1868` — `f11 = [r3+0x58]` | (a) | Medio: timestep fijo | P0 |
| `MCLAFrameDelta` | `game_hooks.cpp:1933` — acota `r8` y `EnforceFrameLimit()` | (a) | Medio: clamp/limitador de frame | P0 |
| `MCLAUseRealDelta` | `game_hooks.cpp:711` — `return true` | (a) | Medio: delta real vs 30 Hz | P0 |
| `Patch_ArchiveList` | `game_hooks.cpp:2089` — antepone `xarchive_mods/audio/music.rpf` | (a) | Alto: carga de archivos/banks; corrige dirty-disc | P0 |
| `Patch_FenceSpinThrottle` | `game_hooks.cpp:803` — `yield()` + salto 32 NOPs | (b) | Bajo-medio: CPU del hilo de render | P0 |

### 5.2 Arranque/progresión (P0 no-ops; observados salvo marca)

| Símbolo | Evidencia | Cat. | Impacto en arranque | Prior. |
|---|---|---|---|---|
| `Hook_PlatformVarInit` | `game_hooks.cpp:1147` stub-log, `false` | (a) | Alto si falta (vars de plataforma); observado, no bloqueó | P0 · Obs |
| `Hook_DisplayGammaType` | `game_hooks.cpp:1026` stub-log | (a) | Medio (gamma de display); observado | P0 · Obs |
| `Hook_ClockSessionReady` | `game_hooks.cpp:1010` stub-log | (a) | Alto (clock/sesión); observado | P0 · Obs |
| `Hook_StringTableLanguage` | `game_hooks.cpp:637` stub-log | (a) | Medio (localización); observado | P0 · Obs |
| `Hook_ListViewPopulate` | `game_hooks.cpp:450` stub-log | (a) | Medio (lista de menú); observado | P0 · Obs |
| `Hook_KeyboardFeed` | `game_hooks.cpp:1048` stub-log | (b) | Alto (input); observado | P0 · Obs |
| `Patch_PlatformPush` | `game_hooks.cpp:830` stub-log | (a) | Alto (push de plataforma); observado | P0 · Obs |
| `Patch_BypassVehicleDLC` | `game_hooks.cpp:2131` stub-log | (a) | Alto (contenido/DLC); observado | P0 · Obs |
| `Patch_BypassContentCheck` | `game_hooks.cpp:759` stub-log | (a) | Alto (content check); no observado | P0 |
| `Patch_DeltaTime` / `Patch_DeltaTimePre` | `game_hooks.cpp:2146` / `2151` stub-log | (a) | Medio (delta/timing); observados | P0 · Obs |
| `Patch_DevOptionRegistered` | `game_hooks.cpp:2155` stub-log | (a) | Medio (opciones dev); observado | P0 · Obs |
| `MCLA_StreamOpenResult` | `game_hooks.cpp:2033` stub-log | (a) | Alto (open de stream); observado | P0 · Obs |
| `MCLA_FileOpenResult` | `game_hooks.cpp:1862` stub-log | (a) | Alto (file open); observado | P0 · Obs |
| `MCLA_InflateStep` | `game_hooks.cpp:1993` stub-log | (a) | Alto (inflate); observado | P0 · Obs |
| `MCLA_ResourceSegments` | `game_hooks.cpp:2014` stub-log | (a) | Alto (resource segments); observado | P0 · Obs |
| `MCLATimeScaleOverride` | `game_hooks.cpp:2039` stub-log | (a) | Medio (time scale); observado | P0 · Obs |
| `Hook_SessionCreateObject` | `game_hooks.cpp:1301` stub-log | (a/b) | Alto (creación de objeto de sesión); no observado | P0 |
| `Hook_LzxDecompressPre` / `Post` | `game_hooks.cpp:1066` / `1076` placeholder | (a) | Alto (descompresión LZX); no observados | P0 |
| `Hook_ClockStarting` / `Hook_ClockResolveOwner` | `game_hooks.cpp:1015` / `1005` stub-log | (a) | Alto (clock); no observados | P0 |
| `Hook_EnablePMTeste` | `game_hooks.cpp:430` stub-log | (a) | Medio (save test); no observado | P0 |
| `Hook_PumpWakeRingWait` | `game_hooks.cpp:508` stub-log | (a) | Medio (ring wait de audio); no observado | P0 |
| `Hook_RmrEnter` / `Hook_RmrPump` | `game_hooks.cpp:1217` / `1222` stub-log | (b) | Medio (RMR); no observados | P1 |
| `Hook_MenuKeyDispatch` / `MenuCameraPick` / `PopulateRedirect` | `game_hooks.cpp:462` / `456` / `484` stub-log | (a) | Medio (menús); no observados | P0/P1 |
| `Hook_ControlCaptureKey` / `ControlLabel` / `ControllerMenuKey` | `game_hooks.cpp:368` / `381` / `396` placeholder | (a/b) | Medio (controles UI); no observados | P1 |

### 5.3 Gameplay básico (P1)

| Símbolo | Evidencia | Cat. | Impacto en arranque | Prior. |
|---|---|---|---|---|
| `Hook_CameraSystem` / `PrePublish` / `PostUpdate` / `MatrixPublish` | `game_hooks.cpp:916` / `906` / `901` / `896` stub-log | (b) | Medio (cámara); observados | P1 · Obs |
| `Hook_MenuCameraFinal` | `game_hooks.cpp:1101` stub-log | (b) | Medio (cámara de menú); observado | P1 · Obs |
| `Hook_TimeOfDay` | `game_hooks.cpp:1332` stub-log | (b) | Bajo-medio (time of day); observado | P1 · Obs |
| `Hook_UiCamCtrl` / `UiCamDone` | `game_hooks.cpp:1359` / `1365` stub-log | (b/c) | Bajo (cámara UI); observados | P2 · Obs |
| `Hook_VibrationSet` | `game_hooks.cpp:1494` stub-log | (b) | Bajo (haptics); observado | P1 · Obs |
| `Hook_NetLinkWhileDown` / `WhileUp` | `game_hooks.cpp:1117` / `1122` stub-log | (b) | Medio (red); observado/Down | P1 · Obs |
| `Hook_PropOwnerCreated` / `Freed` | `game_hooks.cpp:1186` / `1192` stub-log | (b) | Medio (spawn/free de props); observado/Created | P1 · Obs |
| `Hook_TournamentPump` | `game_hooks.cpp:1342` stub-log | (b) | Medio (torneo); observado | P1 · Obs |
| `Hook_SquashSelectVehicle` / `WorldMatrix` / `InjectMatrix` | `game_hooks.cpp:1312` / `1317` / `1306` stub-log | (b) | Medio (squash); no observados | P1 |
| `Hook_TireOffsetWheels` / `WheelSlip` / `WheelHudGear` | `game_hooks.cpp:1337` / `1506` / `1500` stub-log | (b) | Medio (ruedas/UI); no observados | P1 |
| `Hook_TriggerLineSweep` / `TriggersHud` | `game_hooks.cpp:1347` / `1354` stub-log | (b) | Medio (triggers); no observados | P1 |
| `Hook_RoadReflCarsEnter` / `Gate` / `Plane` | `game_hooks.cpp:1227` / `1234` / `1239` stub-log | (b) | Medio (reflexos); no observados | P1 |
| `Hook_Challenge*` (6) | `game_hooks.cpp:957-989` stub-log | (b) | Medio (retos); no observados | P1 |
| `Hook_LeaderboardWrite` | `game_hooks.cpp:1059` stub-log | (b) | Medio (leaderboard); no observado | P1 |
| `Hook_CaptureDistrict` / `CapturePMContinue` | `game_hooks.cpp:922` / `927` stub-log | (b) | Medio (captura); no observados | P1 |
| `Hook_InviteSend/ReceiveProbe`, `DumpJoinBlob` | `game_hooks.cpp:1042` / `1036` / `1031` stub-log | (b) | Medio (invitaciones/red); no observados | P1 |
| `Hook_NetBigSessionDefault` / `Flag` | `game_hooks.cpp:1107` / `1112` stub-log | (b) | Medio (red sesión grande); no observados | P1 |
| `Hook_LanAccept` | `game_hooks.cpp:443` stub-log | (b) | Medio (LAN); no observado | P1 |
| `Hook_PMLodTrafficClick` | `game_hooks.cpp:477` stub-log | (b) | Medio (click LOD/traffic); no observado | P1 |
| `Hook_MapInputTick` / `PadBitsFinalize` | `game_hooks.cpp:1087` / `1127` placeholder | (b) | Medio (input); no observados | P1 |
| `Hook_ScriptButtonRead` / `ScriptPadRead` / `Script*Refused/Ask/Answer` | `game_hooks.cpp:1244` / `1276` / `1257-1295` placeholder/stub-log | (b) | Medio (scripts/input); no observados | P1 |
| `Hook_CarbonPartPop/Push/Toggle`, `CarbonUiTick`, `CarbonGarageProbe/Select` | `game_hooks.cpp:316-353`, `945`, `932-937` | (b/c) | Medio/bajo (garage Carbon); no observados | P1/P2 |
| `MCLA_CineCamUpdate`, `MCLA_GameCamActive/InGame`, `MCLA_CustomMusic_Install/CueGain`, `MCLAAmbientDensityTuning` | `game_hooks.cpp:1765`, `1972-1977`, `1820-1826`, `1525` stub-log | (b) | Bajo-medio (cine/game cam/música/audio); observados | P1 · Obs |
| `MCLA_ShaderGroupLookup_82193AF8` | `game_hooks.cpp:687` stub-log | (a/c) | Bajo-medio (lookup de shader); observado | P2 · Obs |

### 5.4 Cosmético/posterior (P2) y diagnóstico (P3)

| Símbolo | Evidencia | Cat. | Impacto en arranque | Prior. |
|---|---|---|---|---|
| `Patch_60FPS_Byte`, `Patch_AspectRatio_*` (3), `Patch_DisableMSAA`, `Patch_DisableMotionBlur`, `Patch_DofComposite`, `Patch_FOVScale`, `Patch_ImpostorShadowGuard`, `Patch_SingleTile`, `Patch_ScaleTrafficLOD`, `Patch_DebugCam`, `Patch_AmbientCascadeClient/Draw` | `game_hooks.cpp:721-784`, `2075-2165`, `2211-2216` stub-log | (c) | Bajo (retoques gráficos/perf); observados | P2 · Obs |
| `Patch_UiPiece_Begin/End`, `Patch_UiWorldIcons_Begin/End` | `game_hooks.cpp:2248-2262` stub-log | (c) | Bajo (UI); observados/End | P2 |
| `ShowroomRows_8269381C`, `VehicleRecords_8238C2C0`, `RpcHook_StateActivate` | `game_hooks.cpp:2276`, `2291`, `2266` stub-log | (c) | Bajo (showroom/records/RPC); observados | P2 · Obs |
| `SkipIntro` | `game_hooks.cpp:866` stub-log | (c) | Bajo (intro); observado | P2 · Obs |
| `Hook_UiColor_*` (5), `Hook_UiScene*` (4), `Hook_UiSmoothDraw`, `Hook_SwfContextEnter` | `game_hooks.cpp:1322`, `1369-1477` placeholder | (c) | Bajo (UI); no observados | P2 |
| `MCLA_TuneFieldProbe`, `MCLA_GuestInterruptProbe`, `MCLA_StreamBufferProbe`, `MCLA_LogVoiceFlagStore`, `MCLA_Audio_*`, `MCLAFrameStart` | `game_hooks.cpp:…` diagnósticos | (c) | Ninguno (solo traza) | P3 |
| `Hook_FlashCommandLog`, `Hook_LanAccept` (si se re-clasifica como debug) | `game_hooks.cpp:437`, `443` stub-log | (c) | Bajo/diagnóstico | P2/P3 |

---

## 6. Patrones repetitivos

1. **`LogStubOnce` + `return false`/void** (240). El helper deduplica por nombre con `unordered_set` y mutex (`game_hooks.cpp:29-36`), así que un hook en el hot path loguea una línea como máximo. Los stubs no toman argumentos útiles: los hacen `void` y no hay estado.
2. **Placeholder con `call_once` “hook installed”** (35). Algunos añaden diagnóstico real: `Hook_MenuKeyDispatch` lee vtable/key una vez; `MCLA_UI_SkipMissingLights` comenta que devuelve `false` a propósito; `Hook_EnablePMSave` rompe el patrón al escribir `r4=1`/`true`.
3. **Símbolos con dirección en el nombre** (25 `VehicleRecords_8238C2C0`…`8279ABF0`, más `ShowroomRows_8269381C`, `MCLA_ShaderGroupLookup_82193AF8`, `MCLA_CarShaderBindDone_823794C8/…548`, `MCLA_TrafficBoundRelease_8259AA40`). Son hooks de post-proceso/lookup disociados del nombre semántico; el nombre es la pista de dirección.
4. **Pares pre/post y familias**: `LzxDecompressPre/Post`, `DeltaTime/DeltaTimePre`, `UiPiece_Begin/End`, `UiWorldIcons_Begin/End`, `CameraPrePublish/PostUpdate`, `PropOwnerPoseGuard/SyncGuard`, `AspectRatio` ×3, `Challenge*` ×6, `Invite*` ×2, `Script*Ask/Answer/Refused` ×5. A menudo los dos miembros son stubs y comparten funciones invitadas vecinas.
5. **Clúster de parcheo gráfico/perf** (`Patch_60FPS`, `AspectRatio*`, `DisableMSAA/MotionBlur/Imposter`, `DofComposite`, `FOVScale`, `SingleTile`, `ScaleTrafficLOD`, `EdramLimit`, `DebugCam`, `AmbientCascade*`, `UiPiece/WorldIcons`). Son parches pensados para hardware moderno; al ser no-op, el comportamiento es el del guest (vanilla).
6. **Clúster de diagnóstico** (`MCLA_Audio_BankError/Opened/WaitResult`, `MCLA_TuneFieldProbe`, `MCLA_GuestInterruptProbe`, `MCLA_StreamBufferProbe`, `MCLA_LogVoiceFlagStore`, `MCLAFrameStart`). Algunos se consultan cada frame; el dedupe es esencial. No implementan lógica.
7. **Forma del stub**: todos los parámetros invitados se declaran y se ignoran (`(void)rN`); no hay `__imp__` en `game_hooks.cpp` (eso es `stubs.cpp`); no hay globals de estado en los stubs puros, salvo las watch/diagnósticos (`g_voice_watch`, contadores de audio).
8. **Dos sitios es lo normal**; algunos tienen 4/6/8 (`Hook_SquashWorldMatrix` 8, `Patch_DisableMotionBlur` 4, `MCLA_CustomMusic_CueGain` 4, `MCLA_MapCursorMagnetGuard` 4). Un stub debe ser válido en todas las ramas.

---

## 7. Arranque observado (evidencia de dispositivo)

| Comprobación | Resultado |
|---|---|
| `adb devices` | `ZY22KLVX6P device` |
| `adb shell pidof com.mcla.recomp` | `20525` |
| Arranque | `Runtime initialized (xstart at 0x821322B8)`, `AAUDIO_SELFTEST OK`, `Menu system initialized (vulkan path)`, `Entering main game loop...`, `FPS: ~117` |
| JUGAR | `JUGAR clicked` → `XEX image loaded` → `crash trace: 30047 guest functions mapped` → `Module launch initiated - guest main thread running` → `FPS: 96-117` |
| Stubs | 60 nombres distintos `[Stub] … (no-op on Android)`; 18 `Hook_*` y 42 `Patch_*`/`MCLA_*`/`ShowroomRows`/`VehicleRecords_8238C2C0`/`RpcHook_StateActivate`/`SkipIntro` |
| Lectura | El arranque hasta menú y un JUGAR funcionan con 122/124 `Hook_*` sin lógica; los stubs no son bloqueos verificados. La sesión es una; no hay prueba de jugabilidad sostenida ni de rutas no cubiertas. |

> Nota: el APK instalado (11:25:53) es anterior a los últimos cambios de `game_hooks.cpp` (11:33/11:46). La captura corresponde al APK instalado, no al working tree.

---

## 8. `stubs.cpp`: la segunda capa (símbolos de kernel/CRT/XAM/XAudio)

- 103 macros; 83 nombres referenciados por el generador (604 `__imp__` + 28 plain); 20 sin referencias.
- El generador usa `__imp__name` en 604 sitios y `name` en 28 (esas 28 son `D3DDevice_CreateTexture`/`grc*` con cuerpo real generado y definición comentada en `stubs.cpp`).
- Solo `DEFINE_STUB_2` para `KeDelayExecutionThread`, `KeSetEvent`, `KeWaitForSingleObject`, `KeWaitForMultipleObjects` define también `__imp__name`. Eso es lo que puede ganar a ReXGlue en el enlazado dinámico (`libmcla_main.so` exporta el `__imp__`; `librexruntime.so` también). Consecuencia: **4 primitivas de kernel son no-ops en la app** (`KeSetEvent` 13 llamadas, `KeWaitForSingleObject` 11, `KeDelayExecutionThread` 1, `KeWaitForMultipleObjects` 1). `sprintf` se define como `ppc___imp__sprintf`/`ppc____imp__sprintf`, no como `__imp__sprintf`, así que no lo reemplaza.
- Los otros 99 stubs son de nombre plain; salvo las excepciones `grc*/D3D`, el generador no los usa (usa `__imp__`), así que son defensivos/herencia, no el camino caliente. Aun así, 20 no se referencian y conviene saber si son código muerto o se usan desde dentro de ReXGlue.
- **Recomendación de triage:** auditar con `nm`/disassembler si los 4 `Ke*` deben restituirse; no asumir que “stubs.cpp = 103 bloqueos”. El riesgo real de `stubs.cpp` es la sustitución silenciosa de implementaciones correctas, no la ausencia de símbolos.

---

## 9. Preguntas abiertas y siguientes pasos

1. **¿Cuáles de los ~180 stubs no observados se ejecutan en juego real?** Hace falta una sesión con entrada/scripts (misiones, tráfico, audio, red, save/load), no solo un JUGAR idle. La captura actual cubre arranque/menú/early JUGAR.
2. **¿Los 4 `Ke*` deben restituirse a ReXGlue o implementarse?** Verificar si el no-op afecta a waits/señales en rutas no cubiertas; medir latencia/FPS con ellos activos y desactivados.
3. **¿`Hook_EnablePMSave` y `Hook_PumpWake` son correctos o parches crudos?** `EnablePMSave` fuerza `r4=1`/`true` (¿se salta una validación?); `PumpWake` duerme `ms` en el hilo (¿impacta en FPS/latencia?). Probar con y sin el patch.
4. **¿El APK instalado incluye el working tree?** No: el APK es de 11:25:53 y el working tree de `game_hooks.cpp` es 11:33/11:46. Cualquier verificación funcional debe reconstruir/instalar primero.
5. **¿Los 20 stubs de `stubs.cpp` no referenciados son código muerto?** ¿Las 28 plain refs son solo `grc*/D3D` con cuerpos reales? ¿Hay usos internos de ReXGlue que los necesitan?
6. **¿Conviene unificar `stubs.cpp` con las exportaciones de ReXGlue** para evitar duplicados/preemción y tener una sola fuente de verdad? Requiere decidir por símbolo y verificar el enlazado.
7. **Documentación:** actualizar #009/`PROGRESS`/`README`/`TEAM` de “283 stubs” a 282/240/124/7 y aclarar el origen en `AUDITORIA_M3.md`; decidir si se mantiene el histórico o se corrige.
8. **Estabilidad del working tree:** otra edición concurrente modificó `game_hooks.cpp` (+139/−28). Congelar/revisar antes de implementar para que los conteos y líneas no cambien bajo los pies.
9. **Categoría del anexo:** es una cota por nombres/patrones; la tabla principal detalla los casos priorizados. Una validación manual de las 282 filas es recomendable antes de usar el anexo como fuente de verdad.

---

## 10. Comandos y evidencia reproducible

```bash
# Conteos estáticos
wc -l -c m3-android/app/jni/src/game_hooks.cpp
grep -cE '^(bool|void) [A-Za-z0-9_]+\(' m3-android/app/jni/src/game_hooks.cpp
grep -c LogStubOnce m3-android/app/jni/src/game_hooks.cpp
grep -c '(void)' m3-android/app/jni/src/game_hooks.cpp
grep -c 'stubx' m3-android/app/jni/src/game_hooks.cpp
git show HEAD:m3-android/app/jni/src/game_hooks.cpp | grep -cE '^(bool|void) [A-Za-z0-9_]+\('
git show a59b501:m3-android/app/jni/src/game_hooks.cpp | grep -c 'called - stub'

# Llamadas en el generado (un pase, no regex por símbolo)
python3 - <<'PY'
import re, glob, collections
files = glob.glob('m2-codegen/generated/larecomp_recomp.*.cpp')
gh = open('m3-android/app/jni/src/game_hooks.cpp', encoding='utf-8', errors='replace').read()
defined = set(re.findall(r'^(?:bool|void)\s+([A-Za-z0-9_]+)\s*\(', gh, re.M))
calls = collections.Counter()
tok = re.compile(r'(?<![A-Za-z0-9_])([A-Za-z_][A-Za-z0-9_]*)\s*\(')
for f in files:
    for line in open(f, encoding='utf-8', errors='replace'):
        for m in tok.finditer(line):
            if m.group(1) in defined:
                calls[m.group(1)] += 1
print(len(defined), sum(1 for v in calls.values() if v), sum(calls.values()))
PY

# stubs.cpp vs generado
python3 - <<'PY'
import re, glob
src = open('m3-android/app/jni/src/stubs.cpp').read()
names = re.findall(r'DEFINE_STUB_(?:EMPTY|2)\((\w+)', src)
pat = re.compile(r'(?<![A-Za-z0-9_])(__imp__)?(' + '|'.join(re.escape(n) for n in names) + r')\s*\(')
counts = {n: [0, 0] for n in names}
for f in glob.glob('m2-codegen/generated/larecomp_recomp.*.cpp'):
    for line in open(f, encoding='utf-8', errors='replace'):
        for m in pat.finditer(line):
            counts[m.group(2)][1 if m.group(1) else 0] += 1
print(len(names), sum(1 for v in counts.values() if sum(v)), sum(v[0] for v in counts.values()), sum(v[1] for v in counts.values()))
PY

# Dispositivo / runtime (solo lectura)
adb devices
adb shell pidof com.mcla.recomp
adb logcat -d -v brief --pid=20525 | grep -E '\[Stub\]|Module launch|30047|XEX image|FPS:'
adb logcat -d -v brief --pid=20525 | grep '\[Stub\]' | sed -E 's/.*\[Stub\] ([^ ]+).*/\1/' | sort -u | wc -l

# Símbolos y resolución
nm -D --defined-only m3-android/app/build/intermediates/cxx/Debug/b17nq425/obj/arm64-v8a/libmcla_main.so | grep -E 'Ke(SetEvent|WaitForSingleObject|DelayExecutionThread|WaitForMultipleObjects)'
nm -D --defined-only rexglue-sdk/out/android-arm64/librexruntime.so | grep -E 'Ke(SetEvent|WaitForSingleObject|DelayExecutionThread|WaitForMultipleObjects)'
```

**Límites declarados:** no se recompiló ni se instaló nada; no se probó jugabilidad sostenida, audio en juego, red o save/load; la observación de 60 stubs es de una sesión; las líneas son del snapshot de 2.403 líneas y el archivo puede seguir cambiando.

### Anexo A — tabla completa de las 282 funciones

`Tipo`: stub-log = solo `LogStubOnce`; placeholder = log "hook installed"/diagnóstico sin lógica; funcional = modifica registros/memoria o devuelve `true`. `Obs.` = aparece en la captura de logcat del 2026-12-24 (60 stubs). `Guest` = función del invitado que contiene la llamada; el nombre encadena la dirección (`rex_sub_8265B430` = 0x8265B430). `Sitios` = puntos de llamada en el código generado (580 en total para las 282). Categoría: (a) arranque/inicialización, (b) gameplay básico, (c) cosmético/posterior. Prioridad: P0 arranque/progresión o funcional, P1 gameplay básico, P2 cosmético/posterior, P3 diagnóstico/probe. El anexo es una cota automática por nombres/patrones; la tabla §5 es el juicio priorizado y manda en caso de discrepancia.

**A.1 Hook_*** — 124 funciones

| Símbolo | Tipo | Línea | Sitios | Guest (dirección) | Cat. | Prior. | Obs. |
|---|---|---|---|---:|---:|---|---|
| `Hook_BrowserCreateGameVeto` | stub-log | 310 | 2 | rex_sub_8225E4B0 (0x8225E4B0), rex_sub_8226BAD0 (0x8226BAD0) | c | P2 | — |
| `Hook_CarbonPartPop` | placeholder | 316 | 2 | rex_sub_823537C8 (0x823537C8), rex_sub_8235D500 (0x8235D500) | b | P1 | — |
| `Hook_CarbonPartPush` | placeholder | 335 | 2 | rex_sub_823537C8 (0x823537C8), rex_sub_8235D500 (0x8235D500) | b | P1 | — |
| `Hook_CarbonToggle` | placeholder | 353 | 2 | rex_sub_82699F38 (0x82699F38), rex_sub_826AB520 (0x826AB520) | b | P1 | — |
| `Hook_ControlCaptureKey` | placeholder | 368 | 2 | rex_sub_8271E9A0 (0x8271E9A0), rex_sub_82727010 (0x82727010) | a | P0 | — |
| `Hook_ControlLabel` | placeholder | 381 | 2 | rex_sub_82674BB0 (0x82674BB0), rex_sub_82679678 (0x82679678) | a | P0 | — |
| `Hook_ControllerMenuKey` | placeholder | 396 | 2 | rex_sub_8264AB50 (0x8264AB50), rex_sub_8264D0D8 (0x8264D0D8) | a | P0 | — |
| `Hook_EnablePMSave` | functional | 415 | 2 | rex_sub_8265B430 (0x8265B430), rex_sub_82660310 (0x82660310) | a | P0 | — |
| `Hook_EnablePMTeste` | stub-log | 430 | 2 | rex_sub_8265B430 (0x8265B430), rex_sub_82660310 (0x82660310) | a | P0 | — |
| `Hook_FlashCommandLog` | stub-log | 437 | 2 | rex_sub_82215A60 (0x82215A60), rex_sub_82220FE0 (0x82220FE0) | c | P2 | — |
| `Hook_LanAccept` | stub-log | 443 | 2 | rex_sub_82638248 (0x82638248), rex_sub_8263B9A0 (0x8263B9A0) | c | P2 | — |
| `Hook_ListViewPopulate` | stub-log | 450 | 2 | rex_sub_82627C28 (0x82627C28), rex_sub_82631FD0 (0x82631FD0) | a | P0 | sí |
| `Hook_MenuCameraPick` | stub-log | 456 | 2 | rex_sub_82651E30 (0x82651E30), rex_sub_82654960 (0x82654960) | a | P0 | — |
| `Hook_MenuKeyDispatch` | stub-log | 462 | 2 | rex_sub_8262FDF0 (0x8262FDF0), rex_sub_826309E0 (0x826309E0) | a | P0 | — |
| `Hook_PMLodTrafficClick` | stub-log | 477 | 2 | rex_sub_826623A8 (0x826623A8), rex_sub_82668660 (0x82668660) | b | P1 | — |
| `Hook_PopulateRedirect` | stub-log | 484 | 2 | rex_sub_8221D158 (0x8221D158), rex_sub_82220308 (0x82220308) | c | P2 | — |
| `Hook_PumpWake` | functional | 490 | 2 | rex_sub_8213CA88 (0x8213CA88), rex_sub_82144888 (0x82144888) | a | P0 | — |
| `Hook_PumpWakeRingWait` | stub-log | 508 | 2 | rex_sub_82148A10 (0x82148A10), xstart | a | P0 | — |
| `Hook_RexGlueCancel` | stub-log | 518 | 2 | rex_sub_826623A8 (0x826623A8), rex_sub_82668660 (0x82668660) | a | P0 | — |
| `Hook_RmrDownloadFile` | stub-log | 524 | 2 | rex_sub_824F3B50 (0x824F3B50), rex_sub_824F7578 (0x824F7578) | c | P2 | — |
| `Hook_RmrGetTableSize` | stub-log | 536 | 2 | rex_sub_824F2380 (0x824F2380), rex_sub_824F6DE8 (0x824F6DE8) | c | P2 | — |
| `Hook_RmrOverwriteFile` | stub-log | 547 | 2 | rex_sub_824F39F8 (0x824F39F8), rex_sub_824F7468 (0x824F7468) | c | P2 | — |
| `Hook_RmrOverwriteUserData` | stub-log | 561 | 2 | rex_sub_824F4770 (0x824F4770), rex_sub_824F7638 (0x824F7638) | c | P2 | — |
| `Hook_RmrRateRecord` | stub-log | 573 | 2 | rex_sub_824F4970 (0x824F4970), rex_sub_824F7188 (0x824F7188) | c | P2 | — |
| `Hook_RmrReadByGamer` | stub-log | 584 | 2 | rex_sub_824BB3E8 (0x824BB3E8), rex_sub_824F6EA0 (0x824F6EA0) | c | P2 | — |
| `Hook_RmrReadByRank` | stub-log | 596 | 2 | rex_sub_824F3C00 (0x824F3C00), rex_sub_824F70A8 (0x824F70A8) | c | P2 | — |
| `Hook_RmrReadRandom` | stub-log | 609 | 2 | rex_sub_824F4550 (0x824F4550), rex_sub_824F6FA0 (0x824F6FA0) | c | P2 | — |
| `Hook_RmrUploadFile` | stub-log | 623 | 2 | rex_sub_824F4428 (0x824F4428), rex_sub_824F7308 (0x824F7308) | c | P2 | — |
| `Hook_StringTableLanguage` | stub-log | 637 | 2 | rex_sub_821FB1C8 (0x821FB1C8), rex_sub_82218A38 (0x82218A38) | a | P0 | sí |
| `Hook_BrowserJoinSession` | stub-log | 871 | 2 | rex_sub_8226BCF0 (0x8226BCF0), sub_8226B868 (0x8226B868) | b | P1 | — |
| `Hook_BrowserLanResult` | stub-log | 876 | 2 | rex_sub_824DEAA8 (0x824DEAA8), rex_sub_824FD178 (0x824FD178) | c | P2 | — |
| `Hook_BrowserLiveResult` | stub-log | 882 | 2 | rex_sub_824F2F10 (0x824F2F10), rex_sub_824FC7B0 (0x824FC7B0) | c | P2 | — |
| `Hook_CacheVinylPaint` | stub-log | 888 | 2 | rex_sub_8234B8A8 (0x8234B8A8), rex_sub_8236D850 (0x8236D850) | c | P2 | — |
| `Hook_CameraMatrixPublish` | stub-log | 896 | 2 | rex_sub_8220AA68 (0x8220AA68), sub_82207CA0 (0x82207CA0) | a | P0 | sí |
| `Hook_CameraPostUpdate` | stub-log | 901 | 2 | rex_sub_822C0320 (0x822C0320), sub_822BFB90 (0x822BFB90) | a | P0 | sí |
| `Hook_CameraPrePublish` | stub-log | 906 | 2 | rex_sub_822C0320 (0x822C0320), sub_822BFB90 (0x822BFB90) | a | P0 | sí |
| `Hook_CameraStateUpdate` | stub-log | 911 | 2 | rex_sub_82319260 (0x82319260), rex_sub_8231CE30 (0x8231CE30) | b | P1 | — |
| `Hook_CameraSystem` | stub-log | 916 | 2 | rex_sub_822C0320 (0x822C0320), sub_822BFB90 (0x822BFB90) | a | P0 | sí |
| `Hook_CaptureDistrict` | stub-log | 922 | 2 | rex_sub_822A69F8 (0x822A69F8), rex_sub_822ADEC0 (0x822ADEC0) | c | P2 | — |
| `Hook_CapturePMContinue` | stub-log | 927 | 2 | rex_sub_8265B430 (0x8265B430), rex_sub_82660310 (0x82660310) | c | P2 | — |
| `Hook_CarbonGarageProbe` | stub-log | 932 | 2 | rex_sub_8269E340 (0x8269E340), rex_sub_826A5528 (0x826A5528) | b | P1 | — |
| `Hook_CarbonGarageSelect` | stub-log | 937 | 2 | rex_sub_82699F38 (0x82699F38), rex_sub_826AB520 (0x826AB520) | b | P1 | — |
| `Hook_CarbonUiTick` | placeholder | 945 | 2 | rex_sub_821FA110 (0x821FA110), rex_sub_821FC588 (0x821FC588) | a | P0 | — |
| `Hook_ChallengeClockGate` | stub-log | 957 | 2 | rex_sub_8227B160 (0x8227B160), rex_sub_82282EB8 (0x82282EB8) | b | P1 | — |
| `Hook_ChallengeHostPublishGate` | stub-log | 962 | 2 | rex_sub_8227DBB8 (0x8227DBB8), rex_sub_822837B8 (0x822837B8) | b | P1 | — |
| `Hook_ChallengeIsGroupHost` | stub-log | 968 | 2 | rex_sub_8227DBB8 (0x8227DBB8), rex_sub_822837B8 (0x822837B8) | b | P1 | — |
| `Hook_ChallengeProp3Gate` | stub-log | 973 | 2 | rex_sub_8227B160 (0x8227B160), rex_sub_82282EB8 (0x82282EB8) | b | P1 | — |
| `Hook_ChallengeProposeRoute` | stub-log | 978 | 2 | rex_sub_82278EB0 (0x82278EB0), rex_sub_8227B770 (0x8227B770) | b | P1 | — |
| `Hook_ChallengeResolveChallenger` | stub-log | 984 | 2 | rex_sub_8227B160 (0x8227B160), rex_sub_82282EB8 (0x82282EB8) | b | P1 | — |
| `Hook_ChallengeTimeGate` | stub-log | 989 | 2 | rex_sub_8227B160 (0x8227B160), rex_sub_82282EB8 (0x82282EB8) | b | P1 | — |
| `Hook_ClockAmOwner` | stub-log | 995 | 2 | rex_sub_8226AF90 (0x8226AF90), rex_sub_8226D120 (0x8226D120) | a | P0 | — |
| `Hook_ClockOwnerRecord` | stub-log | 1000 | 2 | rex_sub_8226AF90 (0x8226AF90), rex_sub_8226D120 (0x8226D120) | a | P0 | — |
| `Hook_ClockResolveOwner` | stub-log | 1005 | 2 | rex_sub_8226AF90 (0x8226AF90), rex_sub_8226D120 (0x8226D120) | a | P0 | — |
| `Hook_ClockSessionReady` | stub-log | 1010 | 2 | rex_sub_8226AF90 (0x8226AF90), rex_sub_8226D120 (0x8226D120) | a | P0 | sí |
| `Hook_ClockStarting` | stub-log | 1015 | 2 | rex_sub_8226AF90 (0x8226AF90), rex_sub_8226D120 (0x8226D120) | a | P0 | — |
| `Hook_ControlMapRebuilt` | stub-log | 1021 | 2 | rex_sub_822A4B28 (0x822A4B28), rex_sub_822A4DE8 (0x822A4DE8) | b | P1 | — |
| `Hook_DisplayGammaType` | stub-log | 1026 | 2 | rex_sub_82413660 (0x82413660), rex_sub_82426B68 (0x82426B68) | a | P0 | sí |
| `Hook_DumpJoinBlob` | stub-log | 1031 | 2 | rex_sub_8238B128 (0x8238B128), rex_sub_8238B7E0 (0x8238B7E0) | b | P1 | — |
| `Hook_InviteReceiveProbe` | stub-log | 1036 | 2 | rex_sub_8226B2A0 (0x8226B2A0), rex_sub_8226D8F8 (0x8226D8F8) | b | P1 | — |
| `Hook_InviteSendProbe` | stub-log | 1042 | 2 | rex_sub_8227FBC0 (0x8227FBC0), rex_sub_8228B4A0 (0x8228B4A0) | b | P1 | — |
| `Hook_KeyboardFeed` | stub-log | 1048 | 2 | rex_sub_82613DB8 (0x82613DB8), rex_sub_82614C70 (0x82614C70) | a | P0 | sí |
| `Hook_LanFillElement` | stub-log | 1052 | 2 | rex_sub_8221D158 (0x8221D158), rex_sub_82220308 (0x82220308) | c | P2 | — |
| `Hook_LeaderboardWrite` | stub-log | 1059 | 2 | rex_sub_82514E68 (0x82514E68), rex_sub_8252C658 (0x8252C658) | b | P1 | — |
| `Hook_LzxDecompressPre` | placeholder | 1066 | 2 | rex_sub_821D1F00 (0x821D1F00), rex_sub_821D5E10 (0x821D5E10) | a | P0 | — |
| `Hook_LzxDecompressPost` | placeholder | 1076 | 2 | rex_sub_821D1F00 (0x821D1F00), rex_sub_821D5E10 (0x821D5E10) | a | P0 | — |
| `Hook_MapInputTick` | placeholder | 1087 | 2 | rex_sub_82627B48 (0x82627B48), rex_sub_8262A688 (0x8262A688) | b | P1 | — |
| `Hook_MenuCameraFinal` | stub-log | 1101 | 2 | rex_sub_822C0320 (0x822C0320), sub_822BFB90 (0x822BFB90) | a | P0 | sí |
| `Hook_NetBigSessionDefault` | stub-log | 1107 | 2 | rex_sub_82286348 (0x82286348), rex_sub_82289F20 (0x82289F20) | b | P1 | — |
| `Hook_NetBigSessionFlag` | stub-log | 1112 | 2 | rex_sub_8225E4B0 (0x8225E4B0), rex_sub_8226BAD0 (0x8226BAD0) | b | P1 | — |
| `Hook_NetLinkWhileDown` | stub-log | 1117 | 2 | rex_sub_82500100 (0x82500100), rex_sub_82500F98 (0x82500F98) | a | P0 | sí |
| `Hook_NetLinkWhileUp` | stub-log | 1122 | 2 | rex_sub_82500100 (0x82500100), rex_sub_82500F98 (0x82500F98) | a | P0 | — |
| `Hook_PadBitsFinalize` | placeholder | 1127 | 2 | rex_sub_82614408 (0x82614408), rex_sub_82614D30 (0x82614D30) | b | P1 | — |
| `Hook_PhotoModeCapture` | stub-log | 1142 | 2 | rex_sub_82639FF8 (0x82639FF8), rex_sub_8263CB78 (0x8263CB78) | c | P2 | — |
| `Hook_PlatformVarInit` | stub-log | 1147 | 2 | rex_sub_821FAB68 (0x821FAB68), rex_sub_821FDED8 (0x821FDED8) | a | P0 | sí |
| `Hook_PromptDropped` | stub-log | 1152 | 2 | rex_sub_8227D1B0 (0x8227D1B0), rex_sub_82282C38 (0x82282C38) | c | P2 | — |
| `Hook_PromptEntryGate` | stub-log | 1156 | 2 | rex_sub_8227D1B0 (0x8227D1B0), rex_sub_82282C38 (0x82282C38) | c | P2 | — |
| `Hook_PromptFlowGate` | stub-log | 1161 | 2 | rex_sub_8227D1B0 (0x8227D1B0), rex_sub_82282C38 (0x82282C38) | c | P2 | — |
| `Hook_PromptRaised` | stub-log | 1166 | 2 | rex_sub_8227D1B0 (0x8227D1B0), rex_sub_82282C38 (0x82282C38) | c | P2 | — |
| `Hook_PromptStateIdle` | stub-log | 1170 | 2 | rex_sub_8227D1B0 (0x8227D1B0), rex_sub_82282C38 (0x82282C38) | c | P2 | — |
| `Hook_PromptTableGate` | stub-log | 1175 | 2 | rex_sub_8227D1B0 (0x8227D1B0), rex_sub_82282C38 (0x82282C38) | c | P2 | — |
| `Hook_PromptTimeGate` | stub-log | 1181 | 2 | rex_sub_8227D1B0 (0x8227D1B0), rex_sub_82282C38 (0x82282C38) | c | P2 | — |
| `Hook_PropOwnerCreated` | stub-log | 1186 | 2 | rex_sub_827285D8 (0x827285D8), rex_sub_827289E8 (0x827289E8) | a | P0 | sí |
| `Hook_PropOwnerFreed` | stub-log | 1192 | 2 | rex_sub_82728A68 (0x82728A68), sub_827286F8 (0x827286F8) | a | P0 | — |
| `Hook_PumpWakeMixerDone` | placeholder | 1198 | 2 | rex_sub_823EA4E0 (0x823EA4E0), rex_sub_823EC8C8 (0x823EC8C8) | a | P0 | — |
| `Hook_PumpWakeSlotFreed` | placeholder | 1208 | 2 | rex_sub_8215F558 (0x8215F558), rex_sub_82160088 (0x82160088) | a | P0 | — |
| `Hook_RmrEnter` | stub-log | 1217 | 2 | rex_sub_826AFB70 (0x826AFB70), rex_sub_826B15B8 (0x826B15B8) | a | P0 | — |
| `Hook_RmrPump` | stub-log | 1222 | 2 | rex_sub_826AB3C8 (0x826AB3C8), rex_sub_826B2328 (0x826B2328) | a | P0 | — |
| `Hook_RoadReflCarsEnter` | stub-log | 1227 | 2 | rex_sub_8231E700 (0x8231E700), rex_sub_82360518 (0x82360518) | b | P1 | — |
| `Hook_RoadReflCarsGate` | stub-log | 1234 | 2 | rex_sub_8231E700 (0x8231E700), rex_sub_82360518 (0x82360518) | b | P1 | — |
| `Hook_RoadReflCarsPlane` | stub-log | 1239 | 2 | rex_sub_8231E700 (0x8231E700), rex_sub_82360518 (0x82360518) | b | P1 | — |
| `Hook_ScriptButtonRead` | placeholder | 1244 | 2 | rex_sub_822BF110 (0x822BF110), rex_sub_822C7FC8 (0x822C7FC8) | b | P1 | — |
| `Hook_ScriptButtonRefused` | stub-log | 1257 | 2 | rex_sub_822BF110 (0x822BF110), rex_sub_822C7FC8 (0x822C7FC8) | b | P1 | — |
| `Hook_ScriptHighbeamsAnswer` | stub-log | 1261 | 2 | rex_sub_822A53B0 (0x822A53B0), rex_sub_822A6D48 (0x822A6D48) | b | P1 | — |
| `Hook_ScriptHighbeamsAsk` | stub-log | 1266 | 2 | rex_sub_822A53B0 (0x822A53B0), rex_sub_822A6D48 (0x822A6D48) | b | P1 | — |
| `Hook_ScriptHighbeamsRefused` | stub-log | 1272 | 2 | rex_sub_822A53B0 (0x822A53B0), rex_sub_822A6D48 (0x822A6D48) | b | P1 | — |
| `Hook_ScriptPadRead` | placeholder | 1276 | 2 | sub_822C8930 (0x822C8930), sub_822C8AF8 (0x822C8AF8) | b | P1 | — |
| `Hook_ScriptUiPressedAnswer` | stub-log | 1290 | 2 | rex_sub_82204A60 (0x82204A60), rex_sub_822077F0 (0x822077F0) | b | P1 | — |
| `Hook_ScriptUiPressedAsk` | stub-log | 1295 | 2 | rex_sub_82204A60 (0x82204A60), rex_sub_822077F0 (0x822077F0) | b | P1 | — |
| `Hook_SessionCreateObject` | stub-log | 1301 | 2 | rex_sub_82741078 (0x82741078), rex_sub_8274B440 (0x8274B440) | a | P0 | — |
| `Hook_SquashInjectMatrix` | stub-log | 1306 | 2 | rex_sub_82322DE0 (0x82322DE0), rex_sub_823236C8 (0x823236C8) | b | P1 | — |
| `Hook_SquashSelectVehicle` | stub-log | 1312 | 2 | rex_sub_8231E700 (0x8231E700), rex_sub_82360518 (0x82360518) | b | P1 | — |
| `Hook_SquashWorldMatrix` | stub-log | 1317 | 8 | rex_sub_822F51A0 (0x822F51A0), rex_sub_82322A10 (0x82322A10) | b | P1 | — |
| `Hook_SwfContextEnter` | placeholder | 1322 | 2 | rex_sub_825ED680 (0x825ED680), rex_sub_825EE970 (0x825EE970) | c | P2 | — |
| `Hook_TimeOfDay` | stub-log | 1332 | 2 | rex_sub_822F11C8 (0x822F11C8), rex_sub_822F1DB0 (0x822F1DB0) | b | P1 | sí |
| `Hook_TireOffsetWheels` | stub-log | 1337 | 2 | rex_sub_82348EA0 (0x82348EA0), rex_sub_82354230 (0x82354230) | b | P1 | — |
| `Hook_TournamentPump` | stub-log | 1342 | 2 | rex_sub_82730C88 (0x82730C88), rex_sub_82740958 (0x82740958) | a | P0 | sí |
| `Hook_TriggerLineSweep` | stub-log | 1347 | 2 | rex_sub_82685700 (0x82685700), rex_sub_826881A8 (0x826881A8) | c | P2 | — |
| `Hook_TriggersHud` | stub-log | 1354 | 2 | rex_sub_822112A8 (0x822112A8), sub_8220DF88 (0x8220DF88) | c | P2 | — |
| `Hook_UiCamCtrl` | stub-log | 1359 | 2 | rex_sub_82721948 (0x82721948), rex_sub_827238B0 (0x827238B0) | a | P0 | sí |
| `Hook_UiCamDone` | stub-log | 1365 | 2 | rex_sub_82721948 (0x82721948), rex_sub_827238B0 (0x827238B0) | a | P0 | sí |
| `Hook_UiColor_Edit` | placeholder | 1369 | 2 | rex_sub_825FD898 (0x825FD898), rex_sub_82604548 (0x82604548) | b | P1 | — |
| `Hook_UiColor_Fill` | placeholder | 1381 | 2 | rex_sub_825FE6A0 (0x825FE6A0), rex_sub_82607AF8 (0x82607AF8) | b | P1 | — |
| `Hook_UiColor_TextInit` | placeholder | 1396 | 2 | rex_sub_82603158 (0x82603158), rex_sub_82603BB8 (0x82603BB8) | b | P1 | — |
| `Hook_UiColor_TextRun` | placeholder | 1408 | 2 | rex_sub_82603158 (0x82603158), rex_sub_82603BB8 (0x82603BB8) | b | P1 | — |
| `Hook_UiColor_Line` | placeholder | 1420 | 2 | rex_sub_825C9BD8 (0x825C9BD8), rex_sub_82607CA0 (0x82607CA0) | b | P1 | — |
| `Hook_UiCountdownDt` | stub-log | 1432 | 2 | rex_sub_82206F18 (0x82206F18), rex_sub_82212298 (0x82212298) | c | P2 | — |
| `Hook_UiSceneEnter` | placeholder | 1438 | 2 | rex_sub_8271F0A8 (0x8271F0A8), rex_sub_82724CF0 (0x82724CF0) | b | P1 | — |
| `Hook_UiSceneFloat` | placeholder | 1448 | 2 | rex_sub_8271A070 (0x8271A070), rex_sub_827222F0 (0x827222F0) | b | P1 | — |
| `Hook_UiSceneLeave` | placeholder | 1459 | 2 | rex_sub_8271F0A8 (0x8271F0A8), rex_sub_82724CF0 (0x82724CF0) | b | P1 | — |
| `Hook_UiSceneVec` | placeholder | 1466 | 2 | rex_sub_827212F8 (0x827212F8), rex_sub_82722440 (0x82722440) | b | P1 | — |
| `Hook_UiSmoothDraw` | placeholder | 1477 | 2 | rex_sub_825DCA18 (0x825DCA18), rex_sub_825FB348 (0x825FB348) | b | P1 | — |
| `Hook_VibrationSet` | stub-log | 1494 | 2 | rex_sub_82755790 (0x82755790), rex_sub_8275CB88 (0x8275CB88) | a | P0 | sí |
| `Hook_WheelHudGear` | stub-log | 1500 | 2 | rex_sub_822112A8 (0x822112A8), sub_8220DF88 (0x8220DF88) | b | P1 | — |
| `Hook_WheelSlip` | stub-log | 1506 | 2 | rex_sub_8255E7C8 (0x8255E7C8), rex_sub_825666A0 (0x825666A0) | b | P1 | — |

**A.2 MCLA_*** — 59 funciones

| Símbolo | Tipo | Línea | Sitios | Guest (dirección) | Cat. | Prior. | Obs. |
|---|---|---|---|---:|---:|---|---|
| `MCLA_CarShaderBindDone_823794C8` | stub-log | 644 | 2 | rex_sub_823781C8 (0x823781C8), rex_sub_823793E8 (0x823793E8) | c | P2 | — |
| `MCLA_CarShaderBindDone_82379548` | stub-log | 650 | 2 | rex_sub_82377D48 (0x82377D48), rex_sub_823794E0 (0x823794E0) | c | P2 | — |
| `MCLA_CustomMusic_StartSong` | stub-log | 656 | 2 | rex_sub_821EF0A0 (0x821EF0A0), rex_sub_821EF950 (0x821EF950) | b | P1 | — |
| `MCLA_MapCursorMagnetGuard` | stub-log | 662 | 4 | rex_sub_826247A0 (0x826247A0), rex_sub_82627B48 (0x82627B48) | c | P2 | — |
| `MCLA_MapCursorSweepNullGuard` | stub-log | 667 | 2 | rex_sub_8261ED20 (0x8261ED20), rex_sub_82625368 (0x82625368) | c | P2 | — |
| `MCLA_MenuListNullTableGuard` | stub-log | 675 | 2 | rex_sub_8265C8F8 (0x8265C8F8), rex_sub_82661210 (0x82661210) | c | P2 | — |
| `MCLA_PauseListVtableGuard` | stub-log | 681 | 2 | rex_sub_82656998 (0x82656998), rex_sub_8265F008 (0x8265F008) | c | P2 | — |
| `MCLA_ShaderGroupLookup_82193AF8` | stub-log | 687 | 2 | rex_sub_82190A98 (0x82190A98), rex_sub_82193AF8 (0x82193AF8) | a | P0 | sí |
| `MCLA_TrafficBoundRelease_8259AA40` | stub-log | 693 | 2 | rex_sub_825963B0 (0x825963B0), rex_sub_8259AA28 (0x8259AA28) | b | P1 | — |
| `MCLA_UI_SkipMissingLights` | placeholder | 699 | 2 | rex_sub_82721BE8 (0x82721BE8), rex_sub_827250A8 (0x827250A8) | c | P2 | — |
| `MCLA_LogVoiceFlagStore` | placeholder | 1515 | 2 | rex_sub_823EA888 (0x823EA888), rex_sub_823EDF00 (0x823EDF00) | b | P3 | — |
| `MCLA_Audio_WaitResult` | placeholder | 1598 | 2 | rex_sub_823E0380 (0x823E0380), rex_sub_823ECA40 (0x823ECA40) | b | P3 | — |
| `MCLA_Audio_BankError` | placeholder | 1607 | 2 | rex_sub_82145F28 (0x82145F28), sub_8213FCC8 (0x8213FCC8) | b | P3 | — |
| `MCLA_Audio_BankErrorPost` | placeholder | 1620 | 2 | rex_sub_82145F28 (0x82145F28), sub_8213FCC8 (0x8213FCC8) | b | P3 | — |
| `MCLA_Audio_BankOpened` | placeholder | 1630 | 2 | rex_sub_82145F28 (0x82145F28), sub_8213FCC8 (0x8213FCC8) | b | P3 | — |
| `MCLA_CamEventClip` | stub-log | 1689 | 2 | rex_sub_823C0A98 (0x823C0A98), rex_sub_823C3BA8 (0x823C3BA8) | c | P2 | — |
| `MCLA_CamEventEnter` | stub-log | 1696 | 2 | rex_sub_823C0A98 (0x823C0A98), rex_sub_823C3BA8 (0x823C3BA8) | c | P2 | — |
| `MCLA_CamEventNoPack` | stub-log | 1702 | 2 | rex_sub_823C0A98 (0x823C0A98), rex_sub_823C3BA8 (0x823C3BA8) | c | P2 | — |
| `MCLA_CamEventPool` | stub-log | 1706 | 2 | rex_sub_823C0A98 (0x823C0A98), rex_sub_823C3BA8 (0x823C3BA8) | c | P2 | — |
| `MCLA_CamEventQueued` | stub-log | 1711 | 2 | rex_sub_823C0A98 (0x823C0A98), rex_sub_823C3BA8 (0x823C3BA8) | c | P2 | — |
| `MCLA_CineActorBound` | stub-log | 1733 | 2 | rex_sub_823CF500 (0x823CF500), rex_sub_823D24A8 (0x823D24A8) | b | P1 | — |
| `MCLA_CineActorClip` | stub-log | 1738 | 2 | rex_sub_823BC4E0 (0x823BC4E0), rex_sub_823C41D8 (0x823C41D8) | b | P1 | — |
| `MCLA_CineActorEntity` | stub-log | 1743 | 2 | rex_sub_823CF500 (0x823CF500), rex_sub_823D24A8 (0x823D24A8) | b | P1 | — |
| `MCLA_CineActorName` | stub-log | 1748 | 2 | rex_sub_823CF500 (0x823CF500), rex_sub_823D24A8 (0x823D24A8) | b | P1 | — |
| `MCLA_CineActorStart` | stub-log | 1753 | 2 | rex_sub_823D4610 (0x823D4610), rex_sub_823D7120 (0x823D7120) | b | P1 | — |
| `MCLA_CineCamInstall` | stub-log | 1758 | 2 | rex_sub_823CEE48 (0x823CEE48), sub_823CD740 (0x823CD740) | b | P1 | — |
| `MCLA_CineCamUpdate` | stub-log | 1765 | 2 | rex_sub_82332D30 (0x82332D30), rex_sub_823CEBD8 (0x823CEBD8) | b | P1 | sí |
| `MCLA_CineCharActor` | stub-log | 1770 | 2 | rex_sub_823BC4E0 (0x823BC4E0), rex_sub_823C41D8 (0x823C41D8) | b | P1 | — |
| `MCLA_CineCharAnim` | stub-log | 1775 | 2 | rex_sub_823BC4E0 (0x823BC4E0), rex_sub_823C41D8 (0x823C41D8) | b | P1 | — |
| `MCLA_CineCharLoaded` | stub-log | 1783 | 2 | rex_sub_823C0598 (0x823C0598), sub_823BEB70 (0x823BEB70) | b | P1 | — |
| `MCLA_CineCharLoad` | stub-log | 1788 | 2 | rex_sub_823C9BC0 (0x823C9BC0), rex_sub_823CA198 (0x823CA198) | b | P1 | — |
| `MCLA_CineCharQueued` | stub-log | 1794 | 2 | rex_sub_823BC4E0 (0x823BC4E0), rex_sub_823C41D8 (0x823C41D8) | b | P1 | — |
| `MCLA_CineEventFired` | stub-log | 1799 | 2 | rex_sub_823D48D0 (0x823D48D0), rex_sub_823D76A8 (0x823D76A8) | b | P1 | — |
| `MCLA_CineEventTime` | stub-log | 1804 | 2 | rex_sub_823BE520 (0x823BE520), rex_sub_823BEEB0 (0x823BEEB0) | b | P1 | — |
| `MCLA_CineEventWalk` | stub-log | 1810 | 2 | rex_sub_823BE520 (0x823BE520), rex_sub_823BEEB0 (0x823BEEB0) | b | P1 | — |
| `MCLA_CustomMusic_Announce` | stub-log | 1815 | 2 | rex_sub_821E9C50 (0x821E9C50), rex_sub_821F0600 (0x821F0600) | b | P1 | — |
| `MCLA_CustomMusic_CueGain` | stub-log | 1820 | 4 | rex_sub_821F2B08 (0x821F2B08), rex_sub_821F4E78 (0x821F4E78) | b | P1 | sí |
| `MCLA_CustomMusic_Install` | stub-log | 1826 | 2 | rex_sub_821EE488 (0x821EE488), rex_sub_821EFB98 (0x821EFB98) | a | P0 | sí |
| `MCLA_CustomMusic_Pause` | stub-log | 1831 | 2 | mcMusicManager_Pause, rex_sub_821D7EA0 (0x821D7EA0) | b | P1 | — |
| `MCLA_CustomMusic_SelectSong` | stub-log | 1836 | 2 | rex_sub_821E9C50 (0x821E9C50), rex_sub_821F0600 (0x821F0600) | b | P1 | — |
| `MCLA_CustomMusic_Stop` | stub-log | 1841 | 2 | mcMusicManager_Stop, sub_821EED00 (0x821EED00) | b | P1 | — |
| `MCLA_DriverAnimDict` | stub-log | 1846 | 2 | rex_sub_823B3C80 (0x823B3C80), rex_sub_823B7BD0 (0x823B7BD0) | c | P2 | — |
| `MCLA_DriverAnimName` | stub-log | 1852 | 2 | rex_sub_823B3820 (0x823B3820), rex_sub_823B7E20 (0x823B7E20) | c | P2 | — |
| `MCLA_DriverAnimPack` | stub-log | 1857 | 2 | rex_sub_823CFA68 (0x823CFA68), rex_sub_823D2AB0 (0x823D2AB0) | c | P2 | — |
| `MCLA_FileOpenResult` | stub-log | 1862 | 2 | rex_sub_821C7CC0 (0x821C7CC0), rex_sub_821CA6A8 (0x821CA6A8) | a | P0 | sí |
| `MCLA_GameCamActive` | stub-log | 1972 | 2 | rex_sub_822C0320 (0x822C0320), sub_822BFB90 (0x822BFB90) | b | P1 | sí |
| `MCLA_GameCamInGame` | stub-log | 1977 | 2 | rex_sub_822C0320 (0x822C0320), sub_822BFB90 (0x822BFB90) | b | P1 | sí |
| `MCLA_GuestInterruptProbe` | placeholder | 1982 | 2 | D3DDevice_GraphicsInterruptCallback, rex_sub_8240F340 (0x8240F340) | b | P3 | — |
| `MCLA_InflateStep` | stub-log | 1993 | 2 | rex_sub_821D1F00 (0x821D1F00), rex_sub_821D5E10 (0x821D5E10) | a | P0 | sí |
| `MCLA_RageFatal` | stub-log | 1999 | 2 | rex_sub_821B6E78 (0x821B6E78), rex_sub_821BD618 (0x821BD618) | c | P2 | — |
| `MCLA_ResourceFixupError` | stub-log | 2007 | 2 | rex_sub_821D0648 (0x821D0648), rex_sub_821D2378 (0x821D2378) | c | P2 | — |
| `MCLA_ResourceSegments` | stub-log | 2014 | 2 | rex_sub_821E2DB0 (0x821E2DB0), rex_sub_821E58F0 (0x821E58F0) | a | P0 | sí |
| `MCLA_SkipIntroRenderPassMask` | stub-log | 2019 | 2 | rex_sub_82131508 (0x82131508), rex_sub_827C0C38 (0x827C0C38) | c | P2 | — |
| `MCLA_StreamBufferProbe` | placeholder | 2024 | 2 | rex_sub_821B3DE8 (0x821B3DE8), rex_sub_821BE250 (0x821BE250) | b | P3 | — |
| `MCLA_StreamOpenResult` | stub-log | 2033 | 2 | rex_sub_821E2748 (0x821E2748), rex_sub_821E2940 (0x821E2940) | a | P0 | sí |
| `MCLA_TrafficChassisBound_8232D048` | stub-log | 2049 | 2 | rex_sub_82308F18 (0x82308F18), rex_sub_8232CFF0 (0x8232CFF0) | b | P1 | — |
| `MCLA_TrafficChassisBound_8232D900` | stub-log | 2055 | 2 | rex_sub_82323808 (0x82323808), rex_sub_8232D8C8 (0x8232D8C8) | b | P1 | — |
| `MCLA_TrafficChassisBound_8232E274` | stub-log | 2061 | 2 | rex_sub_82316148 (0x82316148), rex_sub_8232E238 (0x8232E238) | b | P1 | — |
| `MCLA_TuneFieldProbe` | stub-log | 2067 | 2 | rex_sub_824DF200 (0x824DF200), sub_824DF1FC (0x824DF1FC) | a | P3 | sí |

**A.3 Patch_*** — 52 funciones

| Símbolo | Tipo | Línea | Sitios | Guest (dirección) | Cat. | Prior. | Obs. |
|---|---|---|---|---:|---:|---|---|
| `Patch_60FPS_Byte` | stub-log | 721 | 2 | rex_sub_824199B0 (0x824199B0), sub_824156A0 (0x824156A0) | c | P2 | sí |
| `Patch_AspectRatio_82214BB8` | stub-log | 727 | 2 | rex_sub_8220D7C0 (0x8220D7C0), rex_sub_82214AC0 (0x82214AC0) | b | P1 | sí |
| `Patch_AspectRatio_82233EB4` | stub-log | 733 | 2 | rex_sub_82233D10 (0x82233D10), rex_sub_82233E18 (0x82233E18) | b | P1 | — |
| `Patch_AspectRatio_8223E5E0` | stub-log | 740 | 2 | rex_sub_8223A190 (0x8223A190), rex_sub_8223E230 (0x8223E230) | b | P1 | sí |
| `Patch_AspectRatio_822C0918` | stub-log | 746 | 2 | rex_sub_822C0320 (0x822C0320), sub_822BFB90 (0x822BFB90) | b | P1 | — |
| `Patch_AspectRatio_822E5E68` | stub-log | 752 | 2 | rex_sub_822D1D88 (0x822D1D88), rex_sub_822E5E10 (0x822E5E10) | b | P1 | sí |
| `Patch_BypassContentCheck` | stub-log | 759 | 2 | rex_sub_8237E7F0 (0x8237E7F0), rex_sub_823882B8 (0x823882B8) | a | P0 | — |
| `Patch_DebugCamGate` | stub-log | 767 | 2 | rex_sub_822C0320 (0x822C0320), sub_822BFB90 (0x822BFB90) | b | P1 | — |
| `Patch_DisableImposterShadows` | stub-log | 772 | 2 | rex_sub_823082B0 (0x823082B0), rex_sub_8230C860 (0x8230C860) | b | P1 | sí |
| `Patch_DisableMotionBlur` | stub-log | 778 | 4 | rex_sub_8260A8F8 (0x8260A8F8), rex_sub_8260C8E0 (0x8260C8E0) | b | P1 | sí |
| `Patch_DisableMSAA` | stub-log | 784 | 2 | rex_sub_822E4AB0 (0x822E4AB0), sub_822E4438 (0x822E4438) | b | P1 | sí |
| `Patch_DisableRubberBanding` | stub-log | 790 | 6 | rex_sub_8273D560 (0x8273D560), rex_sub_827427E0 (0x827427E0) | c | P2 | — |
| `Patch_EdramLimit` | stub-log | 795 | 2 | rex_sub_82410C40 (0x82410C40), rex_sub_82410D70 (0x82410D70) | a | P0 | sí |
| `Patch_FenceSpinThrottle` | functional | 803 | 2 | rex_sub_82411180 (0x82411180), rex_sub_82412F98 (0x82412F98) | a | P0 | — |
| `Patch_ImpostorShadowGuard` | stub-log | 813 | 2 | rex_sub_82302260 (0x82302260), rex_sub_823120C8 (0x823120C8) | c | P2 | sí |
| `Patch_MapVisibleAspect_82620700` | stub-log | 819 | 2 | rex_sub_825EC870 (0x825EC870), rex_sub_826206B0 (0x826206B0) | b | P1 | — |
| `Patch_PhysicsCollision` | stub-log | 825 | 2 | phCollision_ComputePairwise, rex_sub_825C9018 (0x825C9018) | b | P1 | — |
| `Patch_PlatformPush` | stub-log | 830 | 2 | rex_sub_821F7C90 (0x821F7C90), rex_sub_821F8038 (0x821F8038) | a | P0 | sí |
| `Patch_PropOwnerPoseGuard` | stub-log | 836 | 2 | rex_sub_8248C228 (0x8248C228), sub_8248A818 (0x8248A818) | b | P1 | sí |
| `Patch_PropOwnerSyncGuard` | stub-log | 843 | 2 | rex_sub_82484C50 (0x82484C50), rex_sub_8248CE08 (0x8248CE08) | b | P1 | sí |
| `Patch_RearViewFrameSkip` | stub-log | 850 | 2 | rex_sub_82233D10 (0x82233D10), rex_sub_82233E18 (0x82233E18) | b | P1 | — |
| `Patch_SpeedUnits` | stub-log | 855 | 2 | rex_sub_82388178 (0x82388178), rex_sub_8238DDF0 (0x8238DDF0) | b | P1 | — |
| `Patch_WheelFitBypass` | stub-log | 861 | 2 | rex_sub_82391E78 (0x82391E78), rex_sub_82392F68 (0x82392F68) | b | P1 | — |
| `Patch_AmbientCascadeClient` | stub-log | 2075 | 2 | rex_sub_822E5AE0 (0x822E5AE0), rex_sub_822E6408 (0x822E6408) | c | P2 | sí |
| `Patch_AmbientCascadeDraw` | stub-log | 2082 | 2 | rex_sub_827798F8 (0x827798F8), rex_sub_82793360 (0x82793360) | c | P2 | sí |
| `Patch_ArchiveList` | functional | 2089 | 2 | rex_sub_822AAA18 (0x822AAA18), rex_sub_822C4630 (0x822C4630) | a | P0 | — |
| `Patch_BypassVehicleDLC` | stub-log | 2131 | 2 | rex_sub_82391EE0 (0x82391EE0), rex_sub_823964C0 (0x823964C0) | a | P0 | sí |
| `Patch_CutsceneFovAspect_822C04E8` | stub-log | 2136 | 2 | rex_sub_822C0320 (0x822C0320), sub_822BFB90 (0x822BFB90) | c | P2 | — |
| `Patch_DebugCam` | stub-log | 2141 | 2 | rex_sub_822C0320 (0x822C0320), sub_822BFB90 (0x822BFB90) | b | P1 | sí |
| `Patch_DeltaTime` | stub-log | 2146 | 2 | rex_sub_8229F348 (0x8229F348), rex_sub_822C1FA8 (0x822C1FA8) | a | P0 | sí |
| `Patch_DeltaTimePre` | stub-log | 2151 | 2 | rex_sub_8229F348 (0x8229F348), rex_sub_822C1FA8 (0x822C1FA8) | a | P0 | sí |
| `Patch_DevOptionRegistered` | stub-log | 2155 | 2 | rex_sub_821BD910 (0x821BD910), sub_821C06C8 (0x821C06C8) | a | P0 | sí |
| `Patch_DofComposite` | stub-log | 2160 | 2 | rex_sub_8260AFC8 (0x8260AFC8), rex_sub_8260EBB8 (0x8260EBB8) | b | P1 | sí |
| `Patch_FOVScale` | stub-log | 2165 | 2 | rex_sub_822C0320 (0x822C0320), sub_822BFB90 (0x822BFB90) | b | P1 | sí |
| `Patch_MapVisibleHalfFov_82620708` | stub-log | 2171 | 2 | rex_sub_825EC870 (0x825EC870), rex_sub_826206B0 (0x826206B0) | b | P1 | — |
| `Patch_RearViewCarPhase` | stub-log | 2176 | 2 | rex_sub_8231E700 (0x8231E700), rex_sub_82360518 (0x82360518) | b | P1 | — |
| `Patch_RearViewCullBits` | stub-log | 2182 | 2 | rex_sub_82347D48 (0x82347D48), rex_sub_8235F738 (0x8235F738) | b | P1 | — |
| `Patch_RearViewDiag` | stub-log | 2187 | 2 | rex_sub_82305740 (0x82305740), rex_sub_82308178 (0x82308178) | b | P1 | — |
| `Patch_RearViewDrawAlpha` | stub-log | 2191 | 2 | rex_sub_82234128 (0x82234128), sub_82231128 (0x82231128) | b | P1 | — |
| `Patch_RearViewUpdateActive` | stub-log | 2196 | 2 | rex_sub_8222F238 (0x8222F238), rex_sub_82233C18 (0x82233C18) | b | P1 | — |
| `Patch_RearViewUpdateVisible` | stub-log | 2201 | 2 | rex_sub_8222F238 (0x8222F238), rex_sub_82233C18 (0x82233C18) | b | P1 | — |
| `Patch_RideHeightFit` | stub-log | 2206 | 2 | rex_sub_82391E78 (0x82391E78), rex_sub_82392F68 (0x82392F68) | b | P1 | — |
| `Patch_ScaleTrafficLOD` | stub-log | 2211 | 2 | rex_sub_82789A30 (0x82789A30), rex_sub_827902F0 (0x827902F0) | b | P1 | sí |
| `Patch_SingleTile` | stub-log | 2216 | 2 | grcDevice_BeginTiledRendering, rex_sub_82178A10 (0x82178A10) | b | P1 | sí |
| `Patch_SpeedLimitUnits` | stub-log | 2225 | 2 | rex_sub_822042B0 (0x822042B0), rex_sub_822068F8 (0x822068F8) | b | P1 | — |
| `Patch_TrafficCascadeGate` | stub-log | 2230 | 2 | rex_sub_8231E700 (0x8231E700), rex_sub_82360518 (0x82360518) | b | P1 | — |
| `Patch_UiMarkerX_82289808` | stub-log | 2238 | 2 | rex_sub_8227E5A0 (0x8227E5A0), rex_sub_82289530 (0x82289530) | b | P1 | — |
| `Patch_UiMarkerY_82289810` | stub-log | 2243 | 2 | rex_sub_8227E5A0 (0x8227E5A0), rex_sub_82289530 (0x82289530) | b | P1 | — |
| `Patch_UiPiece_Begin` | stub-log | 2248 | 2 | rex_sub_825DCA18 (0x825DCA18), rex_sub_825FB348 (0x825FB348) | a | P0 | sí |
| `Patch_UiPiece_End` | stub-log | 2253 | 2 | rex_sub_825DCA18 (0x825DCA18), rex_sub_825FB348 (0x825FB348) | a | P0 | sí |
| `Patch_UiWorldIcons_Begin` | stub-log | 2258 | 2 | rex_sub_82233BA0 (0x82233BA0), rex_sub_82236558 (0x82236558) | a | P0 | — |
| `Patch_UiWorldIcons_End` | stub-log | 2262 | 2 | rex_sub_82233BA0 (0x82233BA0), rex_sub_82236558 (0x82236558) | a | P0 | — |

**A.4 VehicleRecords_* (dirección)** — 25 funciones

| Símbolo | Tipo | Línea | Sitios | Guest (dirección) | Cat. | Prior. | Obs. |
|---|---|---|---|---:|---:|---|---|
| `VehicleRecords_8238ACB8` | stub-log | 2281 | 2 | rex_sub_82386000 (0x82386000), rex_sub_8238AC80 (0x8238AC80) | b | P1 | — |
| `VehicleRecords_8238B40C` | stub-log | 2286 | 2 | rex_sub_8238B080 (0x8238B080), rex_sub_8238B3F8 (0x8238B3F8) | b | P1 | — |
| `VehicleRecords_8238C2C0` | stub-log | 2291 | 2 | rex_sub_8238B048 (0x8238B048), rex_sub_8238C278 (0x8238C278) | a | P0 | sí |
| `VehicleRecords_8238C5D4` | stub-log | 2296 | 2 | rex_sub_8238AE58 (0x8238AE58), rex_sub_8238C5A0 (0x8238C5A0) | b | P1 | — |
| `VehicleRecords_8238C5D8` | stub-log | 2301 | 2 | rex_sub_8238AE58 (0x8238AE58), rex_sub_8238C5A0 (0x8238C5A0) | b | P1 | — |
| `VehicleRecords_8238C5FC` | stub-log | 2306 | 2 | rex_sub_8238AE58 (0x8238AE58), rex_sub_8238C5A0 (0x8238C5A0) | b | P1 | — |
| `VehicleRecords_8238C7B4` | stub-log | 2311 | 2 | rex_sub_8238AE58 (0x8238AE58), rex_sub_8238C5A0 (0x8238C5A0) | b | P1 | — |
| `VehicleRecords_8269A2FC` | stub-log | 2316 | 2 | rex_sub_82682970 (0x82682970), rex_sub_8269A290 (0x8269A290) | b | P1 | — |
| `VehicleRecords_8269B724` | stub-log | 2321 | 2 | rex_sub_82692268 (0x82692268), rex_sub_8269B6D8 (0x8269B6D8) | b | P1 | — |
| `VehicleRecords_8269B810` | stub-log | 2326 | 2 | rex_sub_826967B8 (0x826967B8), rex_sub_8269B7C0 (0x8269B7C0) | b | P1 | — |
| `VehicleRecords_8269BE7C` | stub-log | 2331 | 2 | rex_sub_826949B0 (0x826949B0), rex_sub_8269BE00 (0x8269BE00) | b | P1 | — |
| `VehicleRecords_8269DC84` | stub-log | 2336 | 2 | rex_sub_82699C70 (0x82699C70), rex_sub_8269DBF8 (0x8269DBF8) | b | P1 | — |
| `VehicleRecords_8269E438` | stub-log | 2341 | 2 | rex_sub_82696830 (0x82696830), rex_sub_8269E408 (0x8269E408) | b | P1 | — |
| `VehicleRecords_826A7328` | stub-log | 2346 | 2 | rex_sub_826A62D0 (0x826A62D0), rex_sub_826A7170 (0x826A7170) | b | P1 | — |
| `VehicleRecords_826A96A8` | stub-log | 2351 | 2 | rex_sub_826A3B58 (0x826A3B58), rex_sub_826A92E0 (0x826A92E0) | b | P1 | — |
| `VehicleRecords_826A9964` | stub-log | 2356 | 2 | rex_sub_8269B030 (0x8269B030), rex_sub_826A98E0 (0x826A98E0) | b | P1 | — |
| `VehicleRecords_826A9A30` | stub-log | 2361 | 2 | rex_sub_8269B030 (0x8269B030), rex_sub_826A98E0 (0x826A98E0) | b | P1 | — |
| `VehicleRecords_826A9B0C` | stub-log | 2366 | 2 | rex_sub_8269CC70 (0x8269CC70), rex_sub_826A9A88 (0x826A9A88) | b | P1 | — |
| `VehicleRecords_826A9B84` | stub-log | 2371 | 2 | rex_sub_8269CC70 (0x8269CC70), rex_sub_826A9A88 (0x826A9A88) | b | P1 | — |
| `VehicleRecords_826AA490` | stub-log | 2376 | 2 | rex_sub_826A61B0 (0x826A61B0), rex_sub_826AA3C0 (0x826AA3C0) | b | P1 | — |
| `VehicleRecords_826AEE00` | stub-log | 2381 | 2 | rex_sub_82699F38 (0x82699F38), rex_sub_826AB520 (0x826AB520) | b | P1 | — |
| `VehicleRecords_826AEF3C` | stub-log | 2386 | 2 | rex_sub_82699F38 (0x82699F38), rex_sub_826AB520 (0x826AB520) | b | P1 | — |
| `VehicleRecords_826AF6F8` | stub-log | 2391 | 2 | rex_sub_82699F38 (0x82699F38), rex_sub_826AB520 (0x826AB520) | b | P1 | — |
| `VehicleRecords_826B01B0` | stub-log | 2396 | 2 | rex_sub_826A78C8 (0x826A78C8), rex_sub_826AFFD8 (0x826AFFD8) | b | P1 | — |
| `VehicleRecords_8279ABF0` | stub-log | 2401 | 2 | rex_sub_82794E48 (0x82794E48), rex_sub_8279AB90 (0x8279AB90) | b | P1 | — |

**A.5 Otros** — 22 funciones

| Símbolo | Tipo | Línea | Sitios | Guest (dirección) | Cat. | Prior. | Obs. |
|---|---|---|---|---:|---:|---|---|
| `MCLAUseRealDelta` | functional | 711 | 2 | rex_sub_821BC568 (0x821BC568), rex_sub_821BDA90 (0x821BDA90) | a | P0 | — |
| `SkipIntro` | stub-log | 866 | 2 | rex_sub_822C2EA8 (0x822C2EA8), sub_822BE440 (0x822BE440) | a | P0 | sí |
| `MCLAAmbientDensityTuning` | stub-log | 1525 | 2 | rex_sub_826E8BF0 (0x826E8BF0), rex_sub_826F5B18 (0x826F5B18) | a | P0 | sí |
| `MCLABikeGyroPositionFilter` | stub-log | 1640 | 2 | rex_sub_82346C08 (0x82346C08), rex_sub_823688B8 (0x823688B8) | c | P2 | — |
| `MCLABikeGyroVelocityFilter` | stub-log | 1645 | 2 | rex_sub_82346C08 (0x82346C08), rex_sub_823688B8 (0x823688B8) | c | P2 | — |
| `MCLACameraBoomFilters` | stub-log | 1650 | 2 | rex_sub_8231D3A8 (0x8231D3A8), sub_8231D198 (0x8231D198) | b | P1 | — |
| `MCLACameraLookAtSmoothing` | stub-log | 1657 | 2 | rex_sub_82311450 (0x82311450), rex_sub_82320298 (0x82320298) | b | P1 | — |
| `MCLACameraPosSmoothing` | stub-log | 1662 | 2 | rex_sub_82311450 (0x82311450), rex_sub_82320298 (0x82320298) | b | P1 | — |
| `MCLACameraShakeFilter` | stub-log | 1667 | 2 | rex_sub_823083F8 (0x823083F8), rex_sub_82315000 (0x82315000) | b | P1 | — |
| `MCLACameraTransitionComplete` | stub-log | 1676 | 2 | rex_sub_827096C8 (0x827096C8), rex_sub_8271F3B0 (0x8271F3B0) | b | P1 | — |
| `MCLACameraTransitionSmoothing` | stub-log | 1681 | 2 | rex_sub_8271DD80 (0x8271DD80), rex_sub_8271F438 (0x8271F438) | b | P1 | — |
| `MCLAChassisDepthSmoothing` | stub-log | 1717 | 2 | rex_sub_82535470 (0x82535470), rex_sub_82563298 (0x82563298) | c | P2 | — |
| `MCLAChassisGroundPushbackDamper` | stub-log | 1722 | 2 | rex_sub_82535470 (0x82535470), rex_sub_82563298 (0x82563298) | c | P2 | — |
| `MCLAChassisPushbackAccel` | stub-log | 1728 | 2 | rex_sub_82535470 (0x82535470), rex_sub_82563298 (0x82563298) | c | P2 | — |
| `MCLAFixedStepPath` | functional | 1868 | 2 | rex_sub_821BC568 (0x821BC568), rex_sub_821BDA90 (0x821BDA90) | a | P0 | — |
| `MCLAFrameDelta` | functional | 1933 | 2 | rex_sub_821BC568 (0x821BC568), rex_sub_821BDA90 (0x821BDA90) | a | P0 | — |
| `MCLAFrameStart` | placeholder | 1947 | 2 | rex_sub_821BC568 (0x821BC568), rex_sub_821BDA90 (0x821BDA90) | b | P3 | — |
| `MCLATimeScaleOverride` | stub-log | 2039 | 2 | rex_sub_821BC568 (0x821BC568), rex_sub_821BDA90 (0x821BDA90) | a | P0 | sí |
| `MCLATireSlipSmoothing` | stub-log | 2044 | 2 | rex_sub_82346C08 (0x82346C08), rex_sub_823688B8 (0x823688B8) | b | P1 | — |
| `RpcHook_StateActivate` | stub-log | 2266 | 2 | rex_sub_82689200 (0x82689200), rex_sub_8268DD70 (0x8268DD70) | a | P0 | sí |
| `ShowroomNames_826A9EA8` | stub-log | 2271 | 2 | rex_sub_826A6140 (0x826A6140), rex_sub_826A9D58 (0x826A9D58) | c | P2 | — |
| `ShowroomRows_8269381C` | stub-log | 2276 | 2 | rex_sub_8268EC80 (0x8268EC80), rex_sub_82692440 (0x82692440) | a | P0 | sí |
