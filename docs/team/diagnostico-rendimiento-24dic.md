# Diagnóstico de rendimiento — 24 de diciembre de 2026, ~14:55 CST

**Autor:** JARVIS (sesión Telegram) sobre el repo `/home/jhon/Proyectos/xbox-recomp`.
**Dispositivo:** Motorola Edge 50 Fusion (`ZY22KLVX6P`), Android 16, **kernel Linux 5.10.240-android12-9**.
**Alcance:** por qué el juego va en cámara lenta y por qué el audio tiene cortes. Mediciones directas, sin estimaciones.

Regla: **[M]** medido hoy con el instrumento indicado; **[H]** hipótesis no verificada.

---

## 1. Resumen

1. **[M] El bucle de simulación del juego corre a ~0,9–1,6 Hz.** El propio diagnóstico del puerto (`MCLATimeAccumTotal`, `timer_precision.cpp:83`) mide que el reloj del mundo avanza **9–27 % del tiempo real**, y `MCLAFrameDelta` recorta (clamp) un delta de 0,6–1,4 s a 125 ms **en cada frame**. La presentación va a 37–59 FPS, así que el mundo se mueve en cámara lenta con la imagen "fina".
2. **[M] El hilo principal del juego está bloqueado, no falto de CPU.** `Main XThread (tid 24471)` acumula 2,35 s de CPU en ~3,5 min y está en `futex_wait`. El proceso usa ~2,6 de 8 núcleos (537 % de 800 % ocioso).
3. **[M] El hilo más caro del proceso no es de render ni de física: es un hilo guest que se pasa la vida leyendo `/proc/self/maps`.** `XThread (tid 24483)` acumula **119,5 s de CPU** (un núcleo entero en marcha continua) y su perfil es `__svfscanf`, `std::getline`, `strtoumax`, `std::string::push_back` + el lado kernel del formato de mapas (`show_map_vma`, `seq_put_hex_ll`, `prepend_path`, `d_path`).
4. **[M] La vía rápida para consultar mapas nunca se compila en este dispositivo.** `PROCMAP_QUERY` (ioctl de Linux **6.11+**) no existe en el kernel 5.10 del teléfono **ni está definido en las cabeceras del NDK r26b** (`sysroot/.../linux/fs.h`): el `#ifdef` de `memory_posix.cpp:227` está desactivado, así que siempre se usa el camino de texto.
5. **[M] El audio se queda sin cola en el 35–46 % de los callbacks** de AAudio (30,75 s medidos: 1412 de 3450; a las 14:53: 6016 de 17351).

---

## 2. Evidencia (comandos y cifras)

### 2.1 Reloj del mundo y recorte de frame

```
adb logcat | grep MCLA_Timing
12-24 14:53:22.775  frame step capped: 1188.2 ms -> 125.0 ms
12-24 14:53:22.775  world clock advance = 105 ms per 1000 host ms (11%)
12-24 14:53:23.962  guest tick rate = 50.0 MHz (target 50.0); host 1192.0 ms
12-24 14:44:52.452  frame step capped: 637.9 ms -> 125.0 ms
12-24 14:47:07.168  world clock advance = 137 ms per 1000 host ms (14%)
```
- Sobre **HEAD** (APK de 14:47, `audio_maxqframes=16`): 10–11 % a las 14:53.
- Sobre el APK de 14:37 (`audio_maxqframes=32`, no commiteado): 9–27 % entre 14:44 y 14:47.
- El comentario del propio instrumento (`timer_precision.cpp:72-74`) dice: *"If it advances ~1000 ms per host second the world is in real time; much less means the game thread is starved (frame deltas huge, capped)"*. No es interpretación mía: la métrica es del puerto.

### 2.2 Hilo bloqueado

```
PID 24383  TID 24471  Main XThread (F...)   CPU 235 ticks (2,35 s)   futex_wait_queue_me
/proc/24383/task/24471/stack:
  __switch_to → futex_wait_queue_me → futex_wait → do_futex → __arm64_sys_futex
```
Cinco muestras seguidas en `futex_wait_queue_me`. Es una espera de userspace (mutex/condición/evento del guest), no cálculo.

### 2.3 Reparto de CPU del proceso (top -H y ticks de /proc)

| Hilo | CPU (ticks=10 ms) | Estado / wchan |
|---|---|---|
| 24483 (guest `XThread…`) | 11951 (119,5 s) | **R (corriendo)** |
| 24496 (guest) | 3217 | futex |
| 24433, 24500, 24435 | 2240 / 2096 / 1314 | nanosleep |
| 24452–24457 (Vulkan Pipeline ×6) | ~800 cada uno | futex |
| 24471 **Main XThread** | **235** | futex |
| 23650/23647 (Audio Worker, XMA) | bajos | — |

Total del sistema: `800 %cpu 144 %user 78 %sys 537 %idle` → **no hay saturación de CPU**; sobran dos tercios de los núcleos.

### 2.4 Perfil (simpleperf 12 s, 19910 muestras, `-f 1000 -g`)

```
27,84 %  [kernel.kallsyms]
27,35 %  librexruntime.so
15,45 %  libc.so
13,07 %  libmcla_main.so
 7,75 %  libllvm-qgl.so

Por símbolo (los cinco primeros):
 5,98 %  libc.so          __svfscanf          }  parseo de líneas de mapas
 5,70 %  librexruntime.so std::string::push_back
 5,11 %  librexruntime.so +0x4186a8  → std::getline(...)
 4,04 %  [kernel]         __schedule
 3,46 %  librexruntime.so +0x418680  → std::getline(...)

Por hilo: **todo eso es el hilo 24483**, 2,64 % más en `strtoumax`, y ~7 % kernel en
show_map_vma / m_next / seq_put_hex_ll / prepend_path / seq_path / d_path /
show_vma_header_prefix → generación del texto de /proc/<pid>/maps.
```

*(Los símbolos `+0x4186xx` se resolvieron con `llvm-nm` sobre `rexglue-sdk/out/android-arm64/librexruntime.so`, el mismo binario de 88.126.088 bytes que va en el APK.)*

### 2.5 Audio

```
14:46:02  callback #54301 frames=46841 underruns=23955
14:46:33  callback #57751 frames=50004 underruns=25367   → 1412/3450 = 41 % en 30,75 s
14:53:25  callback #17351 frames=18059 underruns=6016    → 35 % acumulado
```
`underrun_callbacks_` cuenta callbacks que entran con la cola vacía (`audio_output.h:329`) y entonces se rellena con silencio. El productor guest (mezclador a 187,5 Hz nominal, `/kChannelSamples = 256`) entrega ~103 bloques/s.

---

## 3. Causa concreta localizada en el código

`rexglue-sdk/src/core/memory_posix.cpp` (idéntico al que enlaza el APK):

1. **`IsRangeFullyMapped()` (líneas 311-340) no tiene caché ninguna.** Abre `/proc/self/maps`, recorre todas las líneas y las parsea **en cada llamada**; se llama desde `AllocFixed` (línea 426), el camino de "commit sobre reserva" que el guest usa al reservar/confirmar memoria.
2. **`FindEntryForAddress()` (274-308) sí tiene snapshot, pero se invalida en cada `Protect`**: `g_maps_generation.fetch_add(1)` en la línea **494**, sin filtrar si el rango protegido afecta a lo consultado. Si el guest llama a `Protect` con frecuencia, cada consulta siguiente reconstruye la tabla entera. El comentario de las líneas 255-258 dice que este camino *"was the hottest thread on Android"*: la caché no está cumpliendo su función.
3. **La vía rápida de 6.11 no existe aquí** (kernel 5.10 del teléfono + cabeceras del NDK r26), así que `#ifdef PROCMAP_QUERY` nunca se activa: en este dispositivo no hay atajo posible por ioctl.
4. El coste por parseo es además el peor posible: `std::ifstream` + `std::getline` por línea + `std::sscanf("%llx-%llx %4s")`, que es exactamente lo que aparece primero en el perfil.

**[H]** Que el hilo principal espere en `futex_wait` ~1,15 s por frame *porque* compite por `snap.mutex` con el hilo que reconstruye la tabla está sin verificar. Es compatible con lo medido (un hilo acapara el mutex y lo re-adquiere en cuanto lo suelta; el juego se queda fuera), pero falta una prueba directa. La prueba barata: instrumentar `FindEntryForAddress` con contador + tiempo dentro del mutex y volver a medir la espera del hilo de juego.

---

## 4. Arreglo propuesto (orden de menor a mayor esfuerzo)

1. **`IsRangeFullyMapped` sobre el snapshot** en vez de parsear el fichero: reutilizar `MapsSnapshot` (una sola reconstrucción compartida con `FindEntryForAddress`).
2. **No invalidar la tabla entera en cada `Protect`**: o se actualiza la entrada afectada in situ, o se deja solo la caducidad de 250 ms. Con el snapshot vigente, el hilo 24483 debería dejar de quemar un núcleo.
3. **Parseador propio**: un `read()` completo del fichero a un buffer + recorrido manual de líneas (hex a mano) en lugar de `ifstream`/`getline`/`sscanf`. El perfil dice que ahí está el 14 % del proceso.
4. (Opcional) Backport de la definición de `struct procmap_query`/`PROCMAP_QUERY` **no sirve en este teléfono** (kernel 5.10: el ioctl devolvería error). Solo tendría sentido para dispositivos con kernel ≥ 6.11; útil de todos modos como mejora a futuro con guarda de versión.

**Cómo medir antes/después** (mismo protocolo, para que el resultado sea comparable):
```bash
# 1) CPU del hilo culpable y del hilo de juego
su -c "sh /data/local/tmp/threads.sh $(pidof com.mcla.recomp)"   # script de muestreo por hilo
# 2) reloj del mundo y recortes
adb logcat | grep MCLA_Timing
# 3) audio
adb logcat | grep "callback #" | tail -2
# 4) perfil
simpleperf record -p <pid> -g -f 1000 --duration 12 -o /data/local/tmp/perf.data
python3 $NDK/simpleperf/report.py -i perf.data --sort tid,dso,symbol
```
Criterios: el hilo culpable deja de estar en `R` con ~1 núcleo; `world clock advance` sube hacia ~1000 ms/1000 ms; y el hilo de juego deja `futex_wait` de >1 s. Si el reloj del mundo sigue al 10 % con el hilo culpable ya dormido, la causa es otra y hay que atacar la espera del hilo principal (punto 3 de la sección 5).

---

## 5. Otros huecos abiertos (no tocados hoy)

- **Hooks**: 123 de 124 `Hook_*` siguen siendo no-op. Al entrar en partida aparecen en logcat `Patch_PhysicsCollision`, `Hook_WheelSlip`, `Hook_TireOffsetWheels`, `MCLA_DriverAnimPack` como `[Stub] … (no-op on Android)`: física y animación de ruedas van sin parche.
- **Stubs de app**: `updater.cpp` (parseo JSON), `shader_generator.cpp` (binario de shader), `vulkan_catalog.cpp` (drivers Turnip).
- **Deuda documental**: `PROGRESS.md` sigue fechado el 20-nov con M4 "0 %/próximo" y "283 stubs"; `CHANGELOG.md` no tiene entrada de M4; `BUILD_LOG.md` dice que el APK está pendiente; `ISSUES.md` mantiene abiertas #010–#012, ya corregidas en el árbol (`estado.md` §5, propuestas nunca aplicadas).
- **Concurrencia**: mientras se hacía esta medición, otra sesión del repo commiteaba (`7542617` a las 14:47:23), recompilaba el APK (14:47:04) y lo reinstalaba (14:47:08). Las cifras de §2 sobre HEAD son de ese APK.
