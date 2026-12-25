# Optimización del port Android — bitácora (24-dic-2026)

Objetivo: pasar de «arranca a ~60 FPS de contador» a entender por qué el juego va lento
(reloj al 21 %, tirones de 350 ms) y arreglarlo con medición, no a ojo.

## 1. Punto de partida y hallazgos falsos

- El contador `FPS:` del bucle de UI marcaba 59,5 pero **SurfaceFlinger** daba mediana 16,7 ms y
  p99 150 ms (media ~46 fps): el número era el ritmo del bucle, no lo presentado.
- Se sospechó clipping de audio y «frames a cero» (22 % en el dump). Se instrumentó
  `SubmitFrame` (`[aaudio] zero-frame`) y se vio que los ceros eran **solo el silencio inicial**
  (frames #1..#2174). Ni saturación (pico 0,08–0,36, 0 muestras ≥ 0,99) ni cortes. El
  «clipping» no se reproduce en el dump digital.

## 2. Frametime: qué lo medía mal y qué lo medía bien

- `[perf]` por segundo en `jni_bridge.cpp`: p50/p95/max del frame y de `PaintFromUIThread`.
  En menú: 16,8 ms estables; en título/carga: p95 350–570 ms, todo dentro de `PaintFromUIThread`.
- El reloj del juego (`MCLA_Timing`): tick del invitado a 50,0 MHz (sin deriva), pero
  `frame step capped: 590 ms -> 125 ms` y `world clock advance = 20–21 %` → el tick del invitado
  tarda ~590 ms de pared por frame.

## 3. Contención de UI/presentación (descartada como causa raíz)

- Se quitó `force_paint` (commit `2cecd0a`): sin efecto, porque `do_paint = force_paint || draw_ui`
  y los drawers de menú/HUD nunca están vacíos.
- Se **desregistraron los drawers** mientras el juego corre (`22c92f6`): `PaintFromUIThread` pasa a
  0,0 ms y el bucle de UI queda a 60 fps planos, pero el reloj del juego sigue al 21 %.
  → La contención de la UI no era la causa (coste: HUD/pad virtual dejan de dibujarse).

## 4. El verdadero cuello de botella: `QueryProtect` leyendo `/proc/self/maps`

- Backtraces (`debuggerd -b`): el hilo más caliente (55 %) estaba en `sscanf` →
  `ParseProcMapsLine` ← `QueryProtect` ← handler de excepciones MMIO.
- Causa: `FindEntryForAddress` releía y parseaba `/proc/self/maps` en cada fallo MMIO, y el caché
  de 250 ms se invalidaba porque `Protect()` incrementaba la generación en cada flip write-watch.
- **Arreglo** (`015b2d6` en `rexglue-sdk`): mapa-sombra propio de protecciones en
  `memory_posix.cpp` (`allocs/dealloc/protect/MapFileView` lo mantienen; `QueryProtect` consulta
  primero la sombra). Verificado: el hilo caliente desaparece (pasa a `Patch_FenceSpinThrottle`).

## 5. Fences ARM64 en el codegen

- `sync`/`lwsync`/`eieio` eran no-op en el codegen (comentario de x86). Ahora emiten
  `__atomic_thread_fence(SEQ_CST / ACQ_REL / RELEASE)`; codegen regenerado (54 ficheros, 81
  fences en 53 `.cpp`) y parches de audio reaplicados a mano en `.117` y `.79`.
- Host `rexglue` reconstruido arreglando antes `fiber.h` (`!defined(REX_PLATFORM_ANDROID)` →
  `!REX_PLATFORM_ANDROID`) y configurando con `-DPYTHON_EXECUTABLE=/usr/bin/python3`.

## 6. Flags del SDK Android

- `REXGLUE_ANDROID_ARMV82` (ON) → `-march=armv8.2-a` (atomics LSE, 419 instrucciones LSE
  verificadas) + `-fno-emulated-tls`. SDK + APK reconstruidos; 59,5 fps de bucle sin regresiones.

## 7. Presentación: no bloquea

- Instrumentado `vkQueuePresentKHR` (`10e660a`): avg 0,3 ms, max 1–5 ms; intervalo entre presents
  16,9 ms en menú y ~34 ms en título.
- Tras 34 ms el present no es el problema; el tick del juego va a ~590 ms.

## 8. El tick: espera en semáforo y pump wake

- Perfil inclusivo por segundo (`MCLA_TIMED_WRAPPER` en `game_hooks.cpp`) de la cadena
  `821BD7C0 → 82131790 → 82131508 → 82305D00 → 823057E8 → 821C90C0`:
  `823057E8` ~520–580 ms por llamada (4–7 cada 2 s); todos los callees envueltos suman ~0 ms.
- Cuerpo de `823057E8` (74 líneas): si `[obj+7]`, `[obj+8]`, dos globales, y `821C9078(obj+24)==0`
  → llama `821C90C0(obj+24)`.
- `821C90C0` → `82135DB8` (tail-call a `82135DC0`) → `NtWaitForSingleObjectEx(handle, 1, 0, timeout)`.
- Traza de esperas (`MCLA_WaitTrace`): el handle de las esperas largas (50–80 ms) es
  **0xF8000498** → slot 294 de `ObjectTable` → **tipo `Semaphore`** (log añadido en `AddHandle`,
  `0d7fcd8`).
- `NtReleaseSemaphore` instrumentado (`99a7f4e`): el semáforo lo libera sobre todo el hilo nativo
  `0xE4389500` (handle de hilo `0xF8000508`, start `821C91C8`, ctx `0x8285FEA8`, xapi `0x82460F08`)
  y el hilo principal (`0x003DD500`); `count 1, prev 0` cada vez.
- **Port del `pump_wake_on_demand` de LARecomp** (`10978d3`): el `Sleep(ms)` del hilo de pacing
  pasa a `condition_variable::wait_for` señalado por el ring wait del hilo principal
  (`PumpWakeIfWaiting`), con watchdog de audio (40 ms → pausa 60 s; 2.º aviso → off) y guarda de
  <4 CPUs.
- Resultado: reloj **21 % → 35–36 %**, `frame step` 590 → **348 ms**. Sigue a la mitad.

## 9. Instrumentación dejada en el árbol

- `game_hooks.cpp`: `MCLA_TIMED_WRAPPER` para la cadena del tick y callees, `rex_sub_821C90C0`
  (log de esperas > 50 ms con handle), `MCLA_WaitTrace` en `82135DC0`, hook `Hook_PumpWake*`.
- `rexglue-sdk`: mapa-sombra de memoria, log de `ObjectTable::AddHandle`, log de
  `NtReleaseSemaphore`, log de `XThread::Execute` y `ExCreateThread`.

## 10. Próximos pasos

1. Leer la dirección real del hilo dentro de la trampolín `XapiThreadStartup` (`0x82460F08`,
   ctx `0x8285FEA8`) para nombrar al hilo que libera `0xF8000498`.
2. Atacar los ~348 ms restantes del tick (`823057E8` / `821C90C0`).
3. Decidir el futuro de la prueba de drawers (`22c92f6`): el HUD y el pad virtual dejan de
   dibujarse mientras el juego corre.
4. Comparar con LARecomp el resto de hooks (`job_workers`, `frame_pacing`, `fence_spin`) y portar
   el *frame pacing* (paso planificado) y las métricas de hitch.

### Hallazgos nuevos (cierre de jornada)

- El semáforo `0xF8000498` es el **slot 294** de `ObjectTable`, tipo
  `XObject::Type::Semaphore`. Lo libera `NtReleaseSemaphore` desde un **único call-site del
  guest**: `rex_sub_821CC800` (`larecomp_recomp.102.cpp:3218`) → `821C9108` (*Signal* genérico:
  `if obj == 0 return`, `NtReleaseSemaphore(obj, 1)`) → `8244ED10` →
  `__imp__NtReleaseSemaphore`. `821C9108` tiene **97 call-sites**.
- El hilo que espera lo identifica: es `0x821BC910` (handle `0xF8000508`, vía trampolín
  `XapiThreadStartup` `0x82460F08`, `ctx->[r4]=821BC910`). Espera en `821C90C0` dentro de
  `RtlEnterCriticalSection`/`LeaveCriticalSection` (`821C8F08`/`821C8F70`) y libera desde
  `821CC800`. Esto responde al paso 1 anterior.
- El hilo principal `0x003DD500` también libera el semáforo: **28 veces** en la medición.
- La campana de espera medida es de **50–80 ms**.

## Commits (repo principal)

`7542617` README FPS · `9ee353e` instrumentación perf/zero-frame · `015b2d6` (sdk) mapa-sombra ·
`771caf2` VK_PAD · `c88ff2b` D-pad latch · `2cecd0a` force_paint off · `22c92f6` drawers ·
`5ee390d`/`fcde75f` perfil del tick · `10978d3` pump_wake_on_demand · `c9d2116` handle de espera.
