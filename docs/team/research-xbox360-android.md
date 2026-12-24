# Estado del arte: recompilación y emulación de Xbox 360 en Android

**Fecha:** 24 de diciembre de 2026.
**Autor:** Investigador (`researcher`) para el port MCLA → Android ARM64 (`/home/jhon/Proyectos/xbox-recomp`).
**Alcance:** otros proyectos de recompilación estática (PowerPC/Xenon → ARM64/Android) y emuladores de Xbox 360 en Android; cómo resuelven presentación, audio, input, threading, performance y datos; diferencias y acciones para nuestro port.
**Etiquetas:** **[V]** hecho verificado hoy (código local, API de GitHub, README/docs del repo citado). **[I]** inferencia o juicio propio. Los datos de terceros son lo que sus autores publican; no se han re-ejecutado.

---

## 1. Resumen ejecutivo

- **El ecosistema Android sobre ReXGlue explotó en 2026.** Hay decenas de ports ARM64 (Forza Horizon 2, GTA IV, Borderlands 2, Gears of War 2, Dante's Inferno, NFS Carbon, Dragon Age, Call of Duty, Dark Souls II, FFXIII-LR…). Nuestro MCLA **no es el único**: `gabrielbskk/mcla-recomp-source` (+ APKs en `mcla-recomp-rv`) es otro port Android del mismo juego, **archivado el 25-nov-2026** [V]. Es la referencia más directamente comparable.
- **Nadie usa el SDK "de fábrica" para Android.** Cada port aplica una capa Android (memoria `ASharedMemory`/`memfd`, fibers ARM64, `ANativeWindow`, cadena de manejadores de señal, carga de driver GPU) y **barreras de memoria ARM64 en el codegen**. Nuestro SDK local sigue emitiendo `sync`/`lwsync`/`eieio` como no-op (`rexglue-sdk/src/codegen/builders/system.cpp:34-46`, verificado hoy) [V] — es el fallo de corrección más repetido en todos los ports.
- **Upstream (`rexglue-sdk`) no trae Android en sus releases**; los ports parten de forks (p. ej. el árbol `sdk/` de `Gabrick75/fh2-recompiled`) o de parches serializados [V, README de Borderlands 2]. Nuestro fork ya tiene `surface_android.h`, `main_android.h`, `fiber_android.cpp` [V].
- **Audio:** el patrón común es elevar la prioridad de los hilos "Audio Worker"/"XMA Decoder" con `nice` (SCHED_FIFO está denegado a apps), evitar locks/alocaciones en el callback y elegir entre ruta de baja latencia y ruta "mixer" normal. Nuestro `AAudioDriver` abre 48 kHz estéreo y hace downmix 6→2 con `mutex` + `new float[]` por frame (`m3-android/app/jni/src/audio_output.h`) [V]; LARecomp/gabrielbskk ya pasaron por ahí.
- **Emuladores (Xenia) en Android:** `xenia-android` está archivado (EOL, 5-ago-2026); el ecosistema vivo son forks: **XenDroid** (rebase sobre Xenia Edge, Kotlin, AAudio+OpenSLES), **aX360e**, **Kiwi360** (Xenia Edge), **X360 Mobile** (cerrado). Upstream Canary no publica Android jugable [V según README/wiki]. Son JIT → no compiten en CPU con AOT, pero su capa Android (surface/lifecycle, audio, vblank, thermal) es la misma lección.
- **Thermal es el techo real:** en MCLA Android de gabrielbskk, la GPU se limita a 475–550 MHz de 719 (Turnip) o 295–348 MHz (driver de sistema), con 13–24 FPS presentados y p50 de 33–66 ms [V, `docs/android-status.md`]. En XenDroid-Mali: por encima de ~42.5 °C de batería la GPU cae a ~422 MHz y "FPS entre ejecuciones no es comparable" [V, LAB-NOTEBOOK]. Nuestro 60 FPS de menú no dice nada del gameplay.
- **LARecomp** (mismo juego, PC) tiene implementaciones reales de los hooks que nosotros tenemos en stub (`src/mc_engine/hooks/`: `pump_wake.cpp`, `fence_spin.h`, `job_workers.cpp`, `frame_timing.cpp`, `audio_mixer.cpp`…) [V]. Es GPL-3.0 con términos adicionales de atribución; nuestra `LICENSE` es GPLv3 [V], así que se puede estudiar y, cumpliendo atribución + GPL-3 + fuente, reutilizar.

---

## 2. Recompilación estática Xbox 360 → ARM64/Android

| Proyecto | Juego / base | SDK y estado | Aporte técnico reutilizable |
|---|---|---|---|
| `rexglue/rexglue-sdk` | Runtime+codegen PPC→C++ (BSD-3 tras Xenia) | CI win/linux-amd64, linux-arm64, mac-arm64; **sin preset Android en release** [V] | Xenos Vulkan/D3D12, kernel/XAM, XMA, SDL3. 1.4k★, push 24-dic-2026 |
| `mzzvxm/LARecomp` (+ `LAR-RXSDK`) | **MCLA CE** PC (Win/Linux/Mac) | Activo (push 24-dic-2026), 757★, GPL-3 + atribución [V] | Hooks reales del motor MCLA: `pump_wake`, `job_workers`, `frame_timing/pacing`, `fence_spin`, `audio_mixer`, `inflate_fast`, `lzx_native`…; 30–240 FPS, cámara/física a velocidad correcta [V README] |
| `holdmysocks/mcla-recomp` | MCLA PC/PS5 (base de muchos forks) | Publicado v1.0.14; usa parches SDK + function hints [V] | Punto de partida de gabrielbskk y RenanQueiroz |
| **`gabrielbskk/mcla-recomp-source`** / `mcla-recomp-rv` | **MCLA CE Android ARM64** (mismo Title 545407F8) | **Archivado 25-nov-2026**; v0.1.65; SDK v0.10.0 (`f5337cd`) + **14 parches**; Snapdragon/Adreno 740 [V] | Receta de build (NDK 30/Termux), 14 parches SDK, perfiles de audio/FPS, `%` pedales, logs exportables, mediciones honestas. Ver §5 |
| `GenryTheFox0/rexglue-android` | Fork SDK "port en 3 comandos" + APK | Temprano; Android 11+, arm64, Vulkan 1.3 [V] | `port.ps1`, plantilla APK con gamepad táctil e instalación de juego |
| `deivid22srk/hells-gate-recomp-android` | Dante's Inferno | SDK v0.10.0 + parches; SAF + copia interna [V] | Parches Android: plataforma, **fences de ordenación ARM64**, offset de memoria física dinámico, plugin GPU desde `nativeLibraryDir`, SDL3 sobre driver Android |
| `Gabrick75/fh2-recompiled` | Forza Horizon 2 | GPL-3; 263★; árbol `sdk/` = ReXGlue 0.10 + Android [V] | Base SDK Android reutilizada por Borderlands 2; tiling en un pase, render <1x, cap MSAA, futex en command ring, afinidad de hilos, **vblank adaptativo**, barreras ARM reales, SDL event loop no busy-wait, cache de pipelines |
| `james2doyle/borderlands-2-android-recomp` | Borderlands 2 | SDK de fh2 + parches; **backport de semántica 0.11** (FpToInt64, atomic CAS ordering, shift-carry) [V] | Pines móviles `--no-vulkan_require_geometry_shader`, `--no-vulkan_require_fill_mode_non_solid`; Turnip; A/B por cvar (`ab_test.py`); closure `MISSING_FUNC` |
| `santiquiroz/gears-of-war-2-pc-port` | Gears of War 2 | Android desde oct-2026; renderer nativo por juego [V] | Lista "What breaks in our SDK" (ashmem, barreras, SIGSEGV/SIGBUS, 16 KB), parches 0078–0089 (esperas de 1 ms, descriptores), guía Android |
| `vaduur/LibertyRecompAndroid` | GTA IV (LibertyRecomp) | GPL-3; NP5 Snapdragon 865; `docs/android/PORTING.md` [V] | **Mejor referencia de plataforma**: NDK r29, `armv8.2-a`, `-fno-emulated-tls`, TLS 64 B, ThinLTO `-Bsymbolic-functions`, audio nice −16, vblank por `AChoreographer`, `:game` process, lifecycle de `ANativeWindow` |
| `deivid22srk/Theft4-Android` | GTA IV iOS/ARM64 | GPL-3; activo 2026 [V] | Frame slots, colas por lotes, self-test de rendimiento; validación de memoria/pipelines |
| `mabencs/Dragon-Age-Origins-Recomp-Android-Duo` | Dragon Age Origins (XenonRecomp, no ReXGlue) | Activo dic-2026 [V] | Compila el XEX **en el dispositivo** (LLVM 19) en <9 min; D1: Adreno 740 sin `fragment_shader_interlock` → `kHostRenderTargets`; drivers por proceso |
| Otros activos | NFS Carbon (`codepdbh`), Dark Souls II, FFXIII-LR, Sonic the Fighters, Simpsons, COD (MW2/MW3/BO1-3…, `yassinsolim`), `gtav-recomp`, `skate3-android` | Varios con APK; la mayoría ReXGlue 0.10/0.11 | Patrones repetidos: Turnip + AdrenoTools, overlay táctil, launcher, SAF/copia, preset por defecto "balanced" |
| `hedge-dev/XenonRecomp` | Herramienta PPC→C++ (MIT), sin runtime | Último push ago-2025 (6826★); fork Arkeyan archivado nov-2026 → `arkeyan-forge/forge` | Codegen que ReXGlue hereda; SIMDe para ARM64 |

**Lectura [I]:** la técnica ya no es experimental; lo que diferencia a los ports es (a) cuánto del motor está hookeado con semántica real y (b) la capa Android de audio/hilos/thermal. El "camino genérico Xenos" da 13–30 FPS en móviles; los ports que llegan a 30+ FPS suelen tener **renderer nativo por juego** (Gears, GTA IV, FH2 opcional).

---

## 3. Emuladores de Xbox 360 en Android (familia Xenia)

| Proyecto | Base | Estado (24-dic-2026) | Notas |
|---|---|---|---|
| `xenia-project/xenia` / `xenia-canary` | Xenia/Canary | Upstream solo Windows/Linux x86-64; wiki: "en Android solo render de traces" [V snippet] | No hay APK oficial; avisos de APKs falsos |
| `xenia-android/xenia-android` | Canary | **Archivado 5-ago-2026 (EOL)**; beta 0.5.0; Vulkan 1.0, Android 7+ [V] | Redirige a `libaerto/xeo`, que **devuelve 404 hoy** [V] → sucesor no verificable |
| `rfandango/XenDroid` (+ Xendroid+) | Rebase completo sobre `has207/xenia-edge` | Activo; `xendroid.compose`, arm64 only [V] | Frontend Kotlin/Compose, **AAudio y OpenSLES propios**, driver de input Android, proveedores de teclado/message box/disc swap, Turnip importable, `:game` separado |
| `aenu1/ax360e` (aX360e) | Xenia Canary / `arm64-backend` | Activo, Play Store + GitHub (open source progresivo) [V] | Origen de XenDroid; "más fácil de instalar" |
| `Ghael-V/Kiwi360` | Xenia Edge | Beta; Android 11+, ARMv8.2+, Adreno 830/Mali-G615 [V] | Turnip "Lemon-Ade" por defecto, frame gen, memoria guest zero-copy, control de flujo de shaders, redondeo de vértices exacto; **PolyForm Shield** en código propio |
| `DEGROUCHO/xendroid-mali` | Fork XenDroid para Mali | Activo nov-2026; 65★ [V] | `docs/LAB-NOTEBOOK.md` (104 KB): metodología de medición, thermal, mprotect, passes, bindless |
| X360 Mobile | Xenia Canary, **cerrado** | Activo hasta nov-2026; pausa indefinida [V sitio] | No recomendado: fuente no publicada, dudas de seguridad en prensa |

**Qué aprender [I]:** (1) la inversión real de los forks es **plataforma**: frontend, drivers, audio, input, vblank, thermal, medición; (2) el JIT de Xenia gasta CPU que un AOT no (ventaja estructural nuestra); (3) el código de Xenia/Xenia Edge es BSD-3 y Xenia ya tiene `ui/surface_android`, `window_android`, `base/main_android`, `filesystem_android` — lo mismo que ReXGlue omitió [V, blinx `PORTING_XBOX360.md`].

---

## 4. Cómo resuelven Android, por área

### 4.1 Presentación Vulkan y ciclo de vida de la surface
- **Lifecycle:** LibertyRecompAndroid: el presenter conserva su propia referencia a `ANativeWindow`, se **desacopla** al ir a background y **se reengancha** al volver; Gears (patch 0085) sobrevive a Home/apagado de pantalla; hasta 0.3.18 moría en `vkCreateAndroidSurfaceKHR` con ventana ya liberada [V]. Nuestro `SetPresenter(nullptr)/g_presenter` es una solución equivalente más simple [V].
- **Errores de swapchain:** `VK_ERROR_NATIVE_WINDOW_IN_USE_KHR` tras `VK_ERROR_OUT_OF_DATE_KHR` → swapchain a recrear y frames negros (XenDroid-Mali, cadena `GROUP_ERROR_FATAL` en MediaTek) [V]. Recrear swapchain ante OUT_OF_DATE y no asumir modo.
- **Aspecto/orientación:** gabrielbskk (issue 4) tomó el aspecto de una surface **transitoria en retrato** (1080×2340) y fijó 1280×720 con pillarbox; corrigen tomando el aspecto de la surface apaisada transitoria [V]. LibertyRecomp: elegir landscape aunque la ventana arranque en retrato (0.5.7.5/7.6) [V].
- **Vblank:** LibertyRecomp usa `AChoreographer` (vsync real) en vez de un temporizador libre; FH2 tiene "vblank adaptativo" [V]. Nuestro SDK no usa `AChoreographer` (grep 0 en `src/core`/`xboxkrnl_video.cpp`) [V].
- **Modos de present:** el SDK expone `vulkan_allow_present_mode_immediate/mailbox/fifo_relaxed` y `vsync` (local: `vulkan_presenter.cpp:55-61`) [V]; gabrielbskk fija `mcla_fps=60`, `vsync=false` y cap por debajo del refresh; Gears añade "límite adaptativo" al siguiente divisor del refresh (120/60/40/30) [V].
- **Filtro de present:** parche `rexglue-android-present-filters` compila CAS/FSR1 en Android (`present_effect="cas"|"fsr"`), apagados por defecto porque cuestan una pasada de GPU [V].

### 4.2 Audio
- **Rutas:** gabrielbskk (ReXGlue + SDL3 audio sobre AAudio) comprobó que la **ruta low-latency podía quedar muda** hasta que otra app abría el mixer; el default pasó a la ruta **normal (mixer)** con `requestAudioFocus`, dejando low-latency como opción; perfil "safe" con buffer AAudio de **1024 frames** en Snapdragon 8 Elite [V]. XenDroid implementa **AAudio y OpenSLES** propios [V].
- **Downmix 5.1→estéreo:** el driver SDL del SDK ya trae `downmix.cpp`/`StereoFold`; gabrielbskk añadió `audio_android_force_stereo` y sacó el mutex antes del downmix y de `SDL_PutAudioStreamData` ("Anti-Cut") [V]. Nuestro AAudio hace `sequential_6_BE_to_interleaved_2_LE(..., StereoFold{})` con `mutex_` y `new float[]` en el hilo que llama a `SubmitFrame` (`audio_output.h`) [V].
- **Prioridad de hilos:** todos coinciden: los hilos de audio del guest no heredan prioridad. LibertyRecomp: `nice -16` a "Audio Worker" y "XMA Decoder" (`SCHED_FIFO` denegado) y la solución a crackles bajo carga de CPU [V]; gabrielbskk llegó a `nice -16` en 0.1.65 [V]. Nuestro `game_hooks.cpp` sube a `-5` el hilo mixer `sub_823EC8C8` dentro del trace de las 3 primeras entradas [V].
- **Cola:** `audio_maxqframes` por defecto **8** en nuestro SDK (`src/audio/audio_system.cpp:28`) [V]; LibertyRecomp bajó la cola del guest de 64 a **32 bloques** en Android y la latencia de ~340 a ~170 ms (16 daba stutter) [V]. 8×256 muestras ≈ 43 ms: margen escaso si el mixer se retrasa.
- **Watchdog de underrun:** LARecomp mide el hueco entre "mixer done" (`KeSetEvent` en `sub_823EC8C8`) y si supera 40 ms con el `pump_wake` adelantado, desactiva el adelantamiento 60 s (y para siempre a la segunda) [V `pump_wake.cpp`]. Es exactamente el riesgo que introduce nuestro `Hook_PumpWake`.

### 4.3 Input táctil / gamepad
- Nadie implementa el input táctil "gratis": XenDroid añade *input driver* Android y proveedores de teclado/diálogos; gabrielbskk tiene overlay Xbox 360 con editor de HUD y **pedales analógicos de %** (GAS/BRK) y desactiva el joystick por acelerómetro y los eventos de ratón sintéticos de SDL durante el multitouch [V].
- Estándar de facto: **un gamepad físico validado**; táctil como superposición configurable que se oculta al detectar mando; `XInputGetState` mapeado desde el shell (blinx §3, Borderlands, Gears con giroscopio opcional) [V].
- Fricción conocida: SDL en Android y la rotación (`FULL_USER` vs orientación de la activity, gabrielbskk 0.1.6); botón atrás (`SDL_ANDROID_TRAP_BACK_BUTTON`), teclado virtual que aparece solo (LibertyRecomp lo suprime) [V].

### 4.4 Threading y scheduler
- **Prioridades de guest ignoradas:** el SDK ignora `KeSetBasePriorityThread` (`ignore_thread_priorities` default true); LARecomp baja a "below normal" los hilos del pool de física solo con ≤4 CPUs lógicas [V `job_workers.cpp`]. En Android no hay "nice relativo" desde una app salvo `setpriority` por tid; big.LITTLE importa más [V gtav notes].
- **Spinlocks de guest:** los workers del pool de física hacían spin del 11% al 60–70% de un núcleo cuando el productor iba lento (LARecomp); XenDroid-Mali registra ~8.978 wakeups/s del guest CPU 0 y ~24.000/s totales, con 1,27 hilos trabajando de media [V].
- **Esperas que despiertan cada 1 ms:** Gears (parches 0078–0080) las eliminó y el hilo de audio pasó de ~¾ de núcleo a <1% [V]. Nuestro `threading_posix.cpp` sigue durmiendo en tramos de 1 ms para waits "alertable" (`kAlertablePollSlice`, líneas 421-427, 1196) [V] → candidato directo.
- **Afinidad:** FH2 expone "thread pinning"; LibertyRecomp lo dejó **off** porque cambia el timing y destapa una carrera del motor (`android_stale_object_guard`) [V]; Borderlands mueve solo hilos auxiliares ligeros al clúster little [V]. Pinchar el guest es riesgo, no bala de plata.
- **Hilos bloqueantes vs spinning:** `KeWaitForMultipleObjects` de LibertyRecomp duerme en vez de sondear; `Patch_FenceSpinThrottle` y `Hook_PumpWake` son nuestros dos puntos de control [V].

### 4.5 Performance, fences y thermal
- **Fence del guest:** LARecomp: pausa (`_mm_pause`) cada poll y `yield` cada **16** polls; ~10 millones de polls/s del guest [V `fence_spin.h`]. gabrielbskk: `mcla_fence_yield` cada 64 polls + `mcla_fence_sleep_us` opcional, default 0, rango 0–1000 µs, sin A/B concluyente [V]. Nuestro hook: 32 `yield()` y luego `sleep_for(200 µs)` (≈ cada 33 polls) [V `game_hooks.cpp:891-908`].
- **Coste medido de dormir en esperas GPU:** Gears midió `gow2_gpu_wait_sleep_us=200`: hilo de render de 99% a 43% de núcleo, pero **−7% frames por GHz de GPU** en A/B B A → se queda apagado [V]. Nuestra métrica debería ser trabajo por frame / GHz, no FPS.
- **Cazar el spin no basta:** en MCLA Android el stutter de 150 s (14,2 FPS medios, p95 110 ms) **no** lo explicaba la creación de pipelines (solo 20 tras el arranque) sino los límites térmicos y CPU; `top -H` mostraba SDLThread ~94% y un hilo guest ~91% [V `android-performance-handoff.md`].
- **Thermal:** activar **Sustained Performance Mode** y no usar boosting ADPF (gabrielbskk 0.1.63); XenDroid-Mali midió que ADPF = −2 FPS [V]. Medir con KGSL (`max_clock_mhz`, `thermal_pwrlevel`) y `dumpsys thermalservice`; no comparar FPS con límites térmicos distintos [V].
- **Pipelines/caché:** caché de pipelines por driver (`vulkan_pipeline_cache_file`); 782 pipelines en 13,6 s en frío vs 0,5 s con 15 MB de caché [V]; pak de shaders opcional no empaquetado (riesgo legal) [V]. `VK_EXT_debug_utils` activo en Qualcomm genera `VKDBGUTILWARN003` ×1000/s: desactivarlo salvo validación [V parche de gabrielbskk].
- **GPU:** MSAA 4x eDRAM del juego forzado off en Android; AF off; render height 720; `texture_load_direct_unscaled`; páginas de write-watch de 256 KiB [V changelog gabrielbskk]. Adreno 740 **no tiene `fragment_shader_interlock`** → camino `kHostRenderTargets` (DAO D1) [V].

### 4.6 Datos, assets y arranque
- **SAF no sirve para mmap:** el picker devuelve `content://`; los instaladores necesitan ruta real (LibertyRecomp pide *All files access*; gabrielbskk **copia** ~6,2 GB a almacenamiento privado con el selector de carpeta; Hells Gate copia si no es almacenamiento primario) [V].
- **Tamaño:** APK base + splits (blinx: 3 splits de 1,8 GB con `adb install-multiple`); versión script para `libmcla_main.so` redujo 62,2→52,0 MB y carga de 10–15 a 2–7 ms en Gears [V].
- **Hashes:** gabrielbskk solo comprueba presencia/tamaño (limitación declarada); varios ports validan SHA-256 del XEX y fallan cerrado ante TU distinto [V].
- **Logs y diagnóstico:** exportar log a `Documents/` cada 15 s; overlay FPS nativo Android (`TextView`) para no gastar una pasada Vulkan [V].

---

## 5. Diferencias con nuestro port y errores típicos

| Tema | Estado en los otros ports | Nuestro port (hecho verificado hoy) | Riesgo / acción |
|---|---|---|---|
| Barreras ARM64 en codegen | `sync`/`lwsync`/`eieio` → fences atómicos; `lwarx/stwcx` acquire/release | **No-op** (`system.cpp:34-46`) [V] | **Corrección P0**: locks del motor publican antes de tiempo; raro de ver, difícil de depurar |
| Flags de compilación | `-march=armv8.2-a` (LSE), `-fno-emulated-tls`, TLS 64 B, ThinLTO `-Bsymbolic-functions` | Preset SDK `-march=armv8-a`; app `minSdk 24`; sin `-fno-emulated-tls` [V] | Coste CPU/TLS en el hilo guest; medido ~3–11% en carga en gtav |
| Audio | nice −16 audio/XMA; callback sin lock; ruta mixer por defecto; buffer 1024 en 8 Elite; cola 32 | `nice -5` una vez al mixer; AAudio estéreo 48k con `mutex`+`new` por frame; `setPerformanceMode` definido pero no llamado; `audio_maxqframes=8` [V] | Cortes/underrun bajo carga; latencia; probar mixer vs low-latency y buffer |
| Esperas de 1 ms | Gears 0078–0080: ¾ núcleo → <1% en audio worker | `threading_posix.cpp` duerme en tramos de 1 ms [V] | CPU/energía; revisar qué waits caen ahí |
| Fence spin | 16 polls/yield (LARecomp), 64 + sleep opcional (gabrielbskk) | 32 yields + 200 µs [V] | −7% frames/GHz en Gears al dormir; medir, no asumir |
| `PumpWake` | LARecomp: solo Windows; **en Android devuelve false** (Sleep del juego) + watchdog de mixer a 40 ms | `sleep_for(ms)` y `return true` [V] | Equivalencia dudosa: el juego mide el resto de 7 ms con su clock; vigilar underrun de audio |
| Prioridad de pools | Bajar workers de física si ≤4 CPUs (LARecomp); `KeSetBasePriorityThread` ignorado | Sin tratamiento [V] | Robo de núcleo a render/audio en 8 núcleos big.LITTLE |
| Kernel `Ke*`/eventos | Reales del SDK; no-op solo con causa | Retirados los 4 no-op de `Ke*` (contexto); 123/124 `Hook_*` no-op [V] | Restos de stubs en rutas no ejercitadas; usar logcat de 60 stubs ya capturados |
| Surface lifecycle | Reenganche de `ANativeWindow`, recrear swapchain, aspecto de surface transitoria | `SetPresenter nullptr/g_presenter` [V] | Volver de home/multitarea; rotación; `NATIVE_WINDOW_IN_USE` |
| Vblank | `AChoreographer` (Liberty), adaptativo (FH2) | Temporizador del guest (grep 0) [V] | Pacing y consumo; opcional |
| Memoria guest | `ASharedMemory` + fallback `memfd`; API 29+ no abre `/dev/ashmem` | `memfd` y `ASharedMemory` presentes (`memory_posix.cpp`) [V] | OK; mantener |
| Crash handler | Encadenar SIGSEGV/SIGBUS al anterior (debuggert) | Ya encadena (`original_sig*`) [V] | OK; verificar que no re-ejecuta la instrucción |
| Pipeline/caché/GPU | Caché por driver, debug utils off en Qualcomm, MSAA off, 720p | Perfil propio | Revisar antes de tocar defaults de rendimiento |
| Licencia | LARecomp y gabrielbskk GPL-3 (atribución); LibertyRecomp GPL-3 (no copiar a BSD) | Nuestro repo GPLv3 [V] | Reutilizar con atribución y fuente; no copiar GPL a piezas BSD del SDK |

---

## 6. Acciones recomendadas para nuestro port

| # | Acción | Por qué / fuente | Cómo verificar | Prio |
|---|---|---|---|---|
| 1 | **Emitir fences en el codegen ARM64**: `sync`→`seq_cst`, `lwsync`→`acq_rel`, `eieio`→`release` (+`isync` acquire, `lwarx/stwcx` acquire/release) con macros que en x86 no emitan nada | Todos los ports lo reportan como bloqueante de corrección; nuestro `system.cpp` sigue no-op | Test de reordenación (patrón de pinyon/gtav) y comparar con/sin; regresión de FPS | **P0** |
| 2 | **Flags de compilación**: `-march=armv8.2-a` (LSE), `-fno-emulated-tls`, TLS 64 B, ThinLTO + `-Bsymbolic-functions`, version script que solo exporte JNI | LibertyRecomp (medido), Gears (carga 10→2 ms), gtav (3–11%) | Tamaño/carga de `libmcla_main.so`, FPS y `nm -D` | **P0** |
| 3 | **Auditar waits de 1 ms** del SDK (`threading_posix.cpp`) y el spin del `PumpWake`; considerar semántica de LARecomp en Android (devolver false + watchdog de 40 ms del mixer) | Gears 0078–0080; LARecomp `pump_wake.cpp` | CPU por hilo (`top -H`/simpleperf) y ausencia de underrun en 10 min de juego | **P0** |
| 4 | **Audio**: subir Audio Worker/XMA/mixer a `nice -16` al entrar (por tid), mover downmix/`new` fuera del callback (pool preasignado, sin mutex o lock-free), llamar `setPerformanceMode(LOW_LATENCY)` solo tras probar ambas rutas, exponer buffer (p.ej. 2×burst vs 1024) y cola; pedir audio focus | LibertyRecomp y gabrielbskk 0.1.64/0.1.65 (crackles/cortes resueltos) | A/B con `dumpsys media.audio_flinger`/underflow, latencia y escucha en carga | **P0** |
| 5 | **Medir antes de tunear**: registrar FPS presentados, p50/p95, frecuencia GPU (KGSL), temperatura y trabajo por frame; tratar FPS como no comparable entre ejecuciones | `android-performance-handoff.md`, LAB-NOTEBOOK | Script de 150 s en ruta fija con el mismo perfil térmico | **P1** |
| 6 | **Prioridades de hilos del guest**: bajar `nice` de los pools de física/auxiliares (`job_workers.cpp`), sin pinchar el hilo principal; evaluar `KeSetBasePriorityThread` real | LARecomp; Borderlands (`bl_thread_placement`) | slow-frame sampler / `top -H` por hilo | **P1** |
| 7 | **Lifecycle robusto**: retener `ANativeWindow`, recrear swapchain ante OUT_OF_DATE/NATIVE_WINDOW_IN_USE, aspecto desde surface apaisada, mantener landscape | Gears 0085, gabrielbskk issue 4, LibertyRecomp 0.5.7.5–7.6 | Home/volver ×10, rotación, pantalla apagada, llamada entrante | **P1** |
| 8 | **Térmico**: activar Sustained Performance Mode; no usar ADPF boosting; documentar límites de GPU en el README de pruebas | gabrielbskk 0.1.63; XenDroid-Mali (ADPF −2 FPS) | Comparar 5 min frío vs caliente; registrar `thermal_pwrlevel` | **P1** |
| 9 | **Reutilizar semántica de LARecomp** para hooks MCLA: `pump_wake.cpp`, `fence_spin.h`, `audio_mixer.cpp`, `job_workers.cpp`, `frame_timing.cpp`, `inflate_fast`, `lzx_native`; revisar los 26 placeholders y los stubs observados | Mismo juego, funciones y direcciones; GPL-3 con atribución (nuestra licencia es GPLv3) | Diff conceptual + port mínimo + log de cada hook | **P1** |
| 10 | **Fence/GPU wait configurable** (`mcla_fence_sleep_us` 0–1000, polls por yield 16/32/64) con A/B y watchdog de audio | Evidencia contradictoria de sueño vs rendimiento (Gears −7%) | A/B B A con trabajo por frame | **P1** |
| 11 | **Vulkan móvil**: desactivar `VK_EXT_debug_utils` salvo validación (Qualcomm), no exigir `geometryShader`/`fillModeNonSolid`, MSAA 4x eDRAM off, caché de pipelines en disco por driver, `present_effect` opcional | gabrielbskk; Borderlands; Gears | Logcat (sin `VKDBGUTILWARN003`), tiempo de arranque de pipelines | **P1** |
| 12 | **Datos y empaquetado**: validar SHA-256 del XEX y de los 13 archivos, copia privada documentada, splits si >2 GB, logs exportables y overlay FPS nativo | gabrielbskk, blinx, Gears | Instalación limpia en perfil vacío | **P2** |
| 13 | **Vblank por `AChoreographer`** (opcional, tras medir el temporizador actual) | LibertyRecomp lo reporta como mejora de pacing | pacing p50/p99 | **P2** |

---

## 7. Fuentes

**Recompilación / SDK**
- ReXGlue SDK — https://github.com/rexglue/rexglue-sdk
- LARecomp — https://github.com/mzzvxm/LARecomp ; hooks — https://github.com/mzzvxm/LARecomp/tree/main/src/mc_engine/hooks (p. ej. `pump_wake.cpp`, `job_workers.cpp`, `fence_spin.h`)
- holdmysocks/mcla-recomp — https://github.com/holdmysocks/mcla-recomp
- **gabrielbskk/mcla-recomp-source** — https://github.com/gabrielbskk/mcla-recomp-source (`docs/android-sdk-source.md`, `patches/README.md`, `docs/android-build.md`, `KNOWN-ISSUES.md`, `docs/android-compatibility.md`, `docs/android-performance-handoff.md`)
- gabrielbskk/mcla-recomp-rv — https://github.com/gabrielbskk/mcla-recomp-rv (`docs/android-status.md`, `CHANGELOG.md`)
- GenryTheFox0/rexglue-android — https://github.com/GenryTheFox0/rexglue-android
- Hells Gate Android — https://github.com/deivid22srk/hells-gate-recomp-android
- FH2 Recompiled — https://github.com/Gabrick75/fh2-recompiled
- Borderlands 2 Android — https://github.com/james2doyle/borderlands-2-android-recomp (`android/README.md`)
- Gears of War 2 Android — https://github.com/santiquiroz/gears-of-war-2-pc-port/blob/master/docs/ANDROID.md
- LibertyRecompAndroid — https://github.com/vaduur/LibertyRecompAndroid/blob/main/docs/android/PORTING.md
- Theft4 Android — https://github.com/deivid22srk/Theft4-Android
- Dragon Age Origins Android Duo — https://github.com/mabencs/Dragon-Age-Origins-Recomp-Android-Duo/blob/main/docs/DECISIONS.md
- GTA V recomp (notas ARM64) — https://github.com/andrewnakas/gtav-recomp/blob/main/docs/ARM64_NOTES_FOR_ANDROID.md
- blinx-android (plan Xbox 360) — https://github.com/firetoad72/blinx-android/blob/master/PORTING_XBOX360.md
- XenonRecomp — https://github.com/hedge-dev/XenonRecomp ; fork archivado https://github.com/arkeyan-forge/xenonrecomp

**Emuladores**
- xenia-android (archivado) — https://github.com/xenia-android/xenia-android
- XenDroid — https://github.com/rfandango/XenDroid ; aX360e — https://github.com/aenu1/ax360e ; Kiwi360 — https://github.com/Ghael-V/Kiwi360 ; Xendroid-Mali — https://github.com/DEGROUCHO/xendroid-mali (`docs/LAB-NOTEBOOK.md`)

**Código local verificado (24-dic-2026)**
- `rexglue-sdk/src/codegen/builders/system.cpp:34-46` (barreras no-op), `CMakePresets.json:84-103` (`-march=armv8-a`), `src/audio/audio_system.cpp:28` (`audio_maxqframes=8`), `src/core/threading_posix.cpp:421-427,1196`, `src/core/memory_posix.cpp:525-545` (`memfd`), `src/core/exception_handler_posix.cpp:37-40`
- `m3-android/app/jni/src/audio_output.h` (AAudio 48k/2ch, downmix con mutex), `m3-android/app/jni/src/game_hooks.cpp:241-268,891-908`, `m3-android/app/build.gradle.kts:17-24`
