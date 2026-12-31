# Diagnóstico de rendimiento, segunda pasada — el cuello es la GPU (24 dic 2026, ~19:30 CST)

**Autor:** JARVIS (sesión desktop) sobre `/home/jhon/Proyectos/xbox-recomp`.
**Dispositivo:** Motorola Edge 50 Fusion (`ZY22KLVX6P`), Android 16, kernel 5.10.
**Alcance:** por qué el mundo avanza a un tercio de la velocidad real. Corrige la conclusión del
informe de las 14:55 (`diagnostico-rendimiento-24dic.md`), que situaba el cuello en la CPU y en el
hilo que releía `/proc/self/maps`.

Regla: **[M]** medido hoy con el instrumento indicado; **[H]** hipótesis no verificada.

---

## 1. Resumen

1. **[M] El tick no es trabajo: es una espera.** `823057E8` desciende a `821C90C0` →
   `NtWaitForSingleObjectEx`, y con contadores `thread_local` (los de antes se contaminaban entre
   hilos) sale **una sola espera por frame** (`waits_per_tick=1,0`) que se lleva **el 100 % del
   tick**: `avg_wait ≈ avg_total` en todas las ventanas de 2 s (549,0 ms de 550,0; 113,0 de 113,0).
   El trabajo propio del tick es 0,0–0,5 ms.
2. **[M] Ese `823057E8` es la espera de *render done*** del hand-over: la referencia del mismo
   motor (`LARecomp/src/mc_engine/hooks/frame_pacing.cpp:7-16`) describe `sub_82131508` como el
   bucle principal —actualiza el juego y luego `sub_82305D00` "waits for the render thread to
   finish the frame it was given last (`sub_823057E8`, *render done*), swaps the frame buffers and
   signals the render thread"— y `sub_82305E38` como el hilo de render. Es decir: el tick dura lo
   que tarda el hilo de render, y **el hilo de render tarda lo que tarda la GPU**.
3. **[M] La GPU está saturada y al máximo de reloj.** `gpubusy` marca **1.019.674 / 1.020.091 =
   99,96 %** con el juego en marcha, y `0 0` con la app detenida (el contador es real, no
   decorativo); `gpuclk = 676 MHz = max_gpuclk` con el gobernador `msm-adreno-tz`. La CPU, en
   cambio, usa ~2,6 de 8 núcleos y los dos hilos del frame (`Main XThread` y el de render) están en
   `futex_wait`: nadie quema CPU.
4. **[M] El juego dibuja la escena en dos pasadas.** En `sub_8217A470` (*BeginTiledRendering*) el
   tile sale **1280x512** sobre una pantalla **1280x720** → tiling predicado en **2 pasadas**;
   720p con MSAA no cabe en las 2048 baldosas de EDRAM. Con el juego en 1 muestra el tile pasa a
   **1280x1024** y queda **1 pasada**.
5. **[M] La palanca medida es el MSAA del juego: el tick cae a un cuarto, y el reloj del mundo pasa
   del 34 % al 60–82 %.** A/B con el mismo APK, la misma pantalla (título) y ventanas de 95 s; lo
   único que cambia es `config.json`, y el estado del MSAA se confirma con el tiling:

   | Configuración | tile / pasadas | tick mediano | reloj del mundo |
   |---|---|---|---|
   | MSAA 4x (valor por defecto hasta hoy) | 1280x512 → **2** | **536 ms** | **34 %** |
   | MSAA 1x | 1280x1024 → **1** | **113 ms** | **82 %** |
   | MSAA 1x, segunda ventana | 1280x1024 → **1** | 191 ms | 60 % |
   | MSAA 1x + sin motion blur + sin sombras de impostor | 1280x1024 → **1** | 115 ms | 81 % |

   **Aviso de método:** el vuelo de cámara del título no pesa lo mismo en todos sus tramos (entre
   pasadas ligeras y la autopista hay 3,5x de tick), así que comparar dos corridas cualesquiera no
   vale. La comparación limpia es la de la sección 6, con los contadores de comandos puestos y la
   misma ventana desde el arranque: **541 ms con 4 muestras, 406 ms con 1**. Lo que no depende del
   tramo es el trabajo que se envía: **6.530 draws por frame con 4 muestras contra 2.743 con 1**
   (2,4x menos escena). El motion blur y las sombras de impostor no mueven la aguja; el MSAA, sí.
6. **[M] Mapa productor/consumidor del semáforo** (agregado por hilo y handle cada 2 s): el hilo de
   render señaliza el semáforo de *render done* (`0xF80004C8` en las corridas de hoy) **2–2,5
   veces/s**, exactamente el ritmo del tick; el hilo principal lo espera una vez por frame. El ritmo
   del juego *es* el ritmo con que la GPU termina la escena.

---

## 2. Arreglo aplicado

`Patch_DisableMSAA` (stub hasta hoy) se conecta al interruptor **MSAA** de *Gráficos*: cuando está
apagado fuerza la rama de 1 muestra del juego (`r11 != 0` → `device+384 = 1`), la misma que usa
LARecomp con `disable_msaa`. El valor por defecto pasa a **apagado** en `config.h`, porque con 4
muestras el tiling parte la pantalla en dos pasadas y la escena se paga casi dos veces.

También se conectan, por coherencia con sus casillas de *Gráficos*, `Patch_DisableMotionBlur` y
`Patch_DisableImposterShadows` (los dos siguen encendidos por defecto: no se midió ganancia con
ellos).

---

## 3. Cómo volver a medirlo

```bash
# tick, tiling y tiling del juego
adb logcat | grep -E "MCLA_TickSum|MCLA_Tiling"
# reloj del mundo
adb logcat | grep "world clock advance"
# GPU saturada (0/0 = GPU ociosa; ~1.0 = 100 %)
adb shell su -c 'cat /sys/class/kgsl/kgsl-3d0/gpubusy'
# cambiar el MSAA sin recompilar: config.json del app
adb shell am force-stop com.mcla.recomp
adb shell "run-as com.mcla.recomp sh -c 'cat > files/config.json'" < config.json   # msaa_enabled
```
Criterio: con el tiling en **1 pasada** el tick debe quedar por debajo del recorte de 125 ms
(`frame step capped` deja de aparecer) y el reloj del mundo por encima del 80 %.

---

## 4. Qué queda

- **[M] Con MSAA apagado la GPU sigue al 100 %**: el trabajo por frame ya no es el de una escena
  normal. Ver la sección 6: el backend abre **1.243 pases de render por frame** (uno cada 3,4
  draws) con 3.236 barreras. Eso es el siguiente cuello, y es del port, no del juego.
- Palancas siguientes, por orden de coste/beneficio: resolución interna del juego (hoy 1280x720 la
  fija el propio guest), post-proceso (DoF, bloom), y el resto de `Patch_*` de `graphics.cpp` de
  LARecomp que siguen siendo stub (DoF, LOD de tráfico/ciudad, `Patch_SingleTile` — que aquí ya no
  hace falta: sin MSAA el guest ya pide una sola pasada).
- El informe de las 14:55 sigue siendo válido en lo suyo (el hilo que releía `/proc/self/maps` y el
  mapa-sombra), pero **su conclusión de que el tick está "bloqueado por CPU/espera mutua" no se
  sostiene**: con ese hilo ya dormido, el tick sigue al 100 % en una espera cuyo reloj lo marca la
  GPU.

---

## 5. Instrumentación dejada en el árbol

`m3-android/app/jni/src/game_hooks.cpp`:

- `rex_sub_823057E8` (tick): reparto por tick — total, tiempo y número de esperas de `90C0`, trabajo
  propio, detalle de cada espera (handle y ms) — más un resumen por hilo cada 2 s (`MCLA_TickSum`).
- `rex_sub_821C90C0` (`NtWaitForSingleObject`): contadores `thread_local` y resumen por hilo
  (`MCLA_Wait90`), más el detalle de esperas > 50 ms (`MCLA_LongWait`).
- `rex_sub_821CC800` (camino de señal): señales por hilo cada 2 s (`MCLA_SignalCost`).
- `rex_sub_821C9108` (*Signal* del guest): señales por (hilo, handle) cada 2 s (`MCLA_Signals2s`).
- `Patch_SingleTile`: tiling observado (`MCLA_Tiling`) sin forzarlo.
- `Patch_EdramLimit`: avisa si el guest pide más de 2048 baldosas (`MCLA_Edram`).

`rexglue-sdk`:

- `src/graphics/vulkan/command_processor.cpp`: línea `GPU rate` por segundo (draws del guest, copias,
  CPU de traducción y contadores de submission/fences de espera).
- `src/graphics/vulkan/deferred_command_buffer.cpp`: `g_dcb_counters` — pases de render, binds de
  pipeline, draws del host, barreras y binds de descriptores — que imprime `command_processor.cpp`
  como `GPU cmds`.

---

## 6. Los comandos por frame: el backend trocea la escena

Contadores nuevos en el backend Vulkan, una línea por segundo (`GPU rate` en
`command_processor.cpp`, `GPU cmds` con lo que ejecuta el buffer diferido): draws del guest, copias y,
del buffer diferido, pases de render, binds de pipeline, draws del host, barreras y binds de
descriptores.

**[M]** MSAA apagado, ventana de 85 s desde el arranque, tick mediano **180 ms** (5 ticks/s):

| comando | por segundo | por frame |
|---|---|---|
| pases de render | 6.216 | **1.243** |
| binds de pipeline | 5.726 | 1.145 |
| draws del host | 21.338 | 4.268 |
| barreras | 16.182 | **3.236** |
| binds de descriptores | 36.668 | 7.334 |
| copias (resolves de EDRAM) | ~100 | ~20 |

Lectura: **un pase de render cada 3,4 draws**, 2,6 barreras por pase y 5,9 binds de descriptores por
pase. En un GPU de baldosas como el Adreno 710, cada `vkCmdBeginRenderPass`/`vkCmdEndRendering`
obliga a cargar y guardar el área de render (720p color+depth ≈ 7 MB): 1.243 pases por frame son del
orden de **4–9 GB de ida y vuelta por frame**, que a la velocidad de memoria del teléfono son justo
los 180–400 ms que se miden. La GPU no está llena de sombreado: está llena de aperturas y cierres de
pase.

**[M] El lado CPU tampoco es gratis**: `draw cpu` = 575 ms/s con MSAA apagado (27 % de un núcleo solo
traduciendo draws, ~39 µs por draw) y ~400 ms/s con MSAA encendido. Hoy no es el muro —el hilo que
traduce no es el que espera— pero sí el siguiente cuando se arregle el troceo.

**[H] Por qué se abre un pase cada 3,4 draws**, tres candidatos a medir: (a) el tiling/EDRAM: cada
draw cambia la vista del render target y el backend cierra el pase; (b) el backend cierra al cambiar
de pipeline en vez de mantenerlo abierto; (c) las barreras salen de los binds de descriptores. La
prueba barata: contar el **motivo** de cada apertura (cambio de render target, de rango de EDRAM, de
viewport, primera tras submit) y ver cuál domina.

---

## 7. Opciones de vídeo: resolución interna y distancia de dibujo

**Implementado** (menú *Calidad Gráfica Personalizada*):

- **Resolución interna** (`resolution_width/height`, deslizador «Resolución interna»): el port la
  impone al arrancar el renderer con el hook `Patch_ScreenSize` en `sub_8217AC30`, justo antes de que
  el juego escriba el tamaño en `0x827D4274`/`0x827D4278` (de donde lo leen el tiling, los viewports
  y las superficies). El juego dibuja a ese tamaño y el presenter escala al panel. Verificado por el
  tiling (`screen=960x544`, `screen=640x360`) y por captura: mismo encuadre 16:9 y las mismas bandas
  laterales de 240 px que a 720p, sin recortes ni texto roto.
- **Distancia de dibujo** (`draw_distance`, deslizador 0,5–2,0x): reescribe cada segundo la escala del
  LOD de la ciudad (`0x827E0DE0` = 300 × escala; el juego trae 300,0, comprobado en el registro).
  Efecto **sin medir**: el título no lo muestra; queda para una carrera.

**[M] Resolución interna**, ventanas de 150 s desde el arranque del juego (el vuelo de cámara del
título tarda ~1 min en dar la vuelta; las ventanas cortas dan números que no se sostienen, de ahí el
aviso de método de la sección 1.5):

| resolución interna | tick mediano | ticks/s | reloj del mundo | draws/frame | pases/frame |
|---|---|---|---|---|---|
| 1280x720 (nativa) | 412 ms | 2,5 | **29 %** | 2.728 | 1.580 |
| 960x544 | 382 ms | 2,5 | 31 % | 3.033 | 1.673 |
| 640x360 | **173 ms** | **5,5** | **63 %** | 3.985 | 1.537 |

Lecturas:

- El número de comandos por frame apenas cambia (1.537–1.673 pases) mientras el tiempo sí: **el coste
  de cada pase escala con su área**, así que la resolución interna es una palanca directa. 640x360
  **duplica** el ritmo del mundo (2,5 → 5,5 actualizaciones/s, 29 % → 63 %).
- **960x544 no ayuda** (31 %, igual que la nativa) teniendo 1,8x menos píxeles. **[H] sin explicar**:
  o el juego cambia de camino a ese tamaño (otro formato de superficie, otro número de pases de
  post-proceso) o el tiling cae en un caso peor. Medir antes de recomendar ese punto.
- La resolución por defecto sigue siendo la nativa: a 640x360 el escalado a un panel de 1080p canta,
  así que la elección es del usuario (un deslizador).

**Turnip**: el teléfono solo tiene el driver de Qualcomm (`/vendor/lib64/hw/vulkan.adreno.so`); no hay
Turnip instalado. La app ya guarda `vulkan_driver` y `use_custom_vulkan_driver`, pero
`vulkan_catalog.cpp` sigue siendo stub y el SDK no tiene forma de cargar un ICD en Android (solo el
`VK_ICD_FILENAMES` de MoltenVK en macOS). Probarlo exige una capa de carga al estilo adrenotools
(dlopen del driver + enganche del loader) y un Turnip construido para a7xx: trabajo aparte, con la
duda razonable de que ayude, porque el número de pases y barreras lo pone el port, no el driver.

## 7. Por qué se abre un pase cada tres draws (25 dic, con instrumentación)

El backend ya apunta el **motivo** de cada cierre de pase y clasifica el barrier que lo fuerza.
Medido en free roam (640x360, sin MSAA), una ventana de 65 s con 4,0 actualizaciones/s:

| por frame | valor |
|---|---|
| pases abiertos | 2.224 |
| cierres por **barrera** | 2.142 (98 % de todos los cierres) |
| cierres por cambio de render target | ~50 (2 %) |
| cierres por **consulta de oclusión** | **0** |
| barreras emitidas | 5.745 |
| de ellas, **solo buffers** | **93,7 %** |
| copias emitidas | 3.368 |
| copias por cierre | **1,57** |

**No son las consultas de oclusión** (cero cierres por su causa: el ajuste `occlusion_query_enable`
no es la palanca, como sospechaba la repetición de la sección anterior). El patrón es otro:

> el juego sube datos (buffers e imágenes) al vuelo; cada subida hace *barrier → cerrar el pase →
  copiar → reabrir*, y eso pasa 1,57 copias por cierre.

El barrier en sí no obliga a nada —uno de buffer es legal dentro de un pase—, pero la **copia** sí:
`vkCmdCopyBuffer` y `vkCmdCopyBufferToImage` **no pueden** ejecutarse dentro de un pase de render. Con
las subidas sueltas, el cierre es obligatorio.

### El arreglo

Agrupar las subidas: **una sola salida del pase por frame** —cerrar una vez, insertar todas las
barreras y todas las copias, reabrir— en lugar de 2.142. Puntos a tocar:

- `shared_memory.cpp` `UploadByteRanges` (ya agrupa rangos, pero hace un flush por llamada) y `Use()`.
- `texture_cache.cpp` (509, 1611, 1711, 1743) — subida de texturas al vuelo.
- `render_target_cache.cpp` (1285, 1344, 1364, 4651, 6138).

**Ganancia esperada:** de ~2.200 pases/frame a unas decenas. Con el coste medido por pase
(110–120 µs) el frame bajaría de 160–240 ms a ~30–50 ms: de 5 a **20–30 actualizaciones por segundo**.

**Riesgo:** reordenar transferencias puede romper dependencias de datos (el juego lee lo que acaba de
subir). Se hace con los contadores delante: "cierres por barrera" tiene que caer y "copias/s"
mantenerse; si alguna textura sale corrupta, se ve en la captura.

**Instrumentación dejada puesta** (útil para lo que venga): línea `GPU pases:` con los motivos,
línea `GPU barreras:` con la composición, y el contador de copias en `GPU cmds:`.

## 8. Quién cierra el pase: la subida de páginas de memoria compartida (25 dic)

Etiquetados los puntos de descarga del backend (`VkNoteFlushSite`), una corrida en free roam
(640x360, sin MSAA, 5,5 actualizaciones/s) reparte así **13.842 cierres/s**:

| origen | por segundo | % |
|---|---|---|
| **subida de páginas de memoria compartida** (`UploadRanges`) | **12.218** | **88,3 %** |
| texturas, camino b (carga con conversión) | 717 | 5,2 % |
| texturas, camino d (`LoadTextureData`, copia buffer→imagen) | 397 | 2,9 % |
| volcado de EDRAM | 252 | 1,8 % |
| resolves | 242 | 1,7 % |
| profundidad | 16 | 0,1 % |

Es decir: **~2.400 subidas de páginas por frame**, cada una cerrando el pase. El disparador está en
`texture_cache` (línea 576, `RequestRanges` en lote por draw): MCLA escribe memoria del guest
constantemente (mundo en streaming) y cada página invalidada se vuelve a subir en el siguiente
muestreo de textura. La heurística de "páginas calientes" (`shared_memory_hot_page_faults`) ya está
**a 0**, así que no es eso: son invalidaciones reales.

Y el motivo de que cada subida cierre el pase es la **copia**: `vkCmdCopyBuffer` no puede ejecutarse
dentro de un pase de render. El barrier de buffer sí podría quedarse dentro.

### El arreglo que sale de aquí

Quitar la copia. Dos caminos, en orden de riesgo:

1. **Copia cero por barrera de host**: el buffer de memoria compartida se crea en memoria
   `DEVICE_LOCAL | HOST_VISIBLE` (en este SoC, Adreno, la memoria es unificada, así que existe),
   mapeado de forma persistente. La subida pasa a ser un `memcpy` de host (sin comando) más **un**
   barrier de host→GPU por lote, que sí puede ir dentro del pase. Desaparece el 88 % de los cierres
   y las ~3.400 copias por frame.
2. **Copia cero total**: que el buffer de Vulkan *sea* la memoria del guest (se elimina también el
   `memcpy` y todo el aparato de páginas válidas y watches). Es el camino bonito y el más profundo.

Riesgo del camino 1: los datos escritos por el guest a mitad de frame deben verse antes del draw que
los muestrea; se resuelve vaciando el lote de barreras justo antes de cada draw (una barrera, sin
copia ni cierre), no al principio del envío.

## 9. El camino sin copia funciona, pero el cuello no era el troceo (25 dic)

Implementado `shared_memory_host_writes` (cvar, apagado por defecto): el buffer de memoria compartida
se crea en memoria device-local **visible por el host**, mapeada de forma permanente; las subidas de
páginas se hacen con `memcpy` y se ordenan con **una** barrera de host grabada *dentro* del pase
(para eso `SubmitBarriers` acepta ahora `allow_inside_render_pass`).

| corrida | tick | reloj del mundo | pases/frame | copias/frame | draws/frame | CPU por draw |
|---|---|---|---|---|---|---|
| base, 640x360, con copias | 168 ms | 630 ms/s | **1.517** | 2.290 | 3.924 | 28,3 µs (63 % de un núcleo) |
| sin copia, barrera ancha | 208 ms | 520 ms/s | 191 | 103 | — | — |
| **sin copia, barrera estrecha** | **170 ms** | 588 ms/s | **180** | **100** | 2.837 | **39,6 µs (88 % de un núcleo)** |
| base a **320x180** (4x menos píxeles) | 143 ms | 707 ms/s | 1.441 | — | 3.736 | 28,0 µs |

**Lo que dicen las tres columnas:**

1. El camino sin copia **hace lo que promete**: 1.517 → 180 pases por frame (8,4x menos) y 2.290 → 100
   copias (23x menos). Y **no mejora el frame**: 170 vs 168 ms.
2. Cuatro veces menos píxeles dan solo un **15 %**: el relleno no es el cuello.
3. El coste por draw del backend sube de 28,3 a 39,6 µs porque los `memcpy` corren en el hilo de
   comandos: por eso el camino sin copia sale algo peor. Se queda **apagado** (cvar), como estaba
   previsto: es una herramienta, no una ganancia.

**Conclusión honesta: el troceo de pases no era el cuello.** Ni los pases, ni las barreras, ni el
relleno. Lo que queda es el número de draws: **~3.900-4.000 por frame**, a ~43 µs de GPU cada uno, con
el hilo de comandos al 63 % de un núcleo traduciéndolos. Ahí es donde hay que pelear, y eso no se
arregla en el backend: se arregla **dibujando menos**, con los parches de contenido que LARecomp ya
tiene y que aquí siguen siendo stubs:

- `Patch_AmbientCascadeClient` / `Patch_AmbientCascadeDraw` — cascadas de sombra ambiental.
- `Patch_TrafficCascadeGate` / `Patch_ScaleTrafficLOD` / `Hook_PMLodTrafficClick` — LOD de tráfico.
- `Patch_ImposterShadowGuard` — sombras de impostores.
- Distancia de dibujo (ya expuesta en el menú, sin medir todavía donde hay tráfico).

Cada uno quita draws de la lista; el objetivo medible es bajar de 4.000 a ~2.500 y ver si el tick
acompaña. La instrumentación (`GPU pases:`, `GPU barreras:`, `GPU cierres por origen:`, `copias/s`)
queda puesta para vigilar que el cambio sea de draws y no de otra cosa.

## 10. El protocolo estaba mal: se entra con START, no con A (25 dic)

Durante horas medí el **título**, no el juego. El botón que arranca la partida en MCLA es **START**;
pulsar A cae en el bucle de reclamo y no hace nada. La secuencia buena es:

```
JUGAR (1900,444) -> 110 s de título -> START (1312,204) mantenido 2 s -> 75 s de carga -> medir
```

Con eso, la carga del mundo (la pantalla de LOADING sobre el mapa de la ciudad) dura ~55-75 s a 5 fps.
Comprobación automática de que se está en juego y no en el título: la banda central de la captura
tiene ~12,5 % de píxeles brillantes cuando está el logo del título, y 0 % en juego.

**Corrección de las medidas anteriores:** las tablas 7, 8 y 9 de este documento (pases, barreras,
cierres por origen, camino sin copia) se tomaron sobre el título. Como A/B *entre sí* siguen siendo
válidas — mismo escenario en ambas ramas — pero no son cifras de jugabilidad. Las de aquí sí.

## 11. Sombra apagada: el primer parche de contenido, y funciona (25 dic)

Portado del árbol de LARecomp (`render_phases.cpp`, `ApplyRenderPhaseMask`): se limpian las fases de
sombra en la máscara del renderer (`dword_8287E064 + 448`) desde el tick por frame del juego
(`Patch_DeltaTimePre`), reafirmándose cada frame porque el juego la relee en `sub_822E6408`.
La máscara es `0x65E0` = `0x61E0` (lo que limpia el propio `noshadows` del juego: cascadas del sol,
`0x20 0x40 0x80 0x100 0x2000 0x4000`) más `0x400`, que es la sombra de noche/mezcla y **la que de
verdad se dibuja** — el `noshadows` del juego no la toca.

Interruptor: cvar `mcla_no_shadows` (apagado por defecto), encendible desde `cvar_overrides`.

**Medido en free roam real, 640x360, sin MSAA, mismo protocolo:**

| | tick | act./s | reloj del mundo | pases/frame | draws/frame |
|---|---|---|---|---|---|
| base | 244 ms | 3,5 | 414 ms/s (41 %) | 1.584 | 3.445 |
| **sin sombras** | **119 ms** | **6,0** | **705 ms/s (71 %)** | 991 | **1.834** |

**tick −51 %, reloj del mundo +70 %, draws −47 %.** La simulación pasa del 41 % al 71 % del tiempo
real, o sea casi el doble de velocidad. La captura se ve correcta (coche 2F NZ087 en un cruce, sin
corrupción); lo que se pierde, obviamente, es la sombra proyectada.

Pendiente de este parche: cablearlo al menú de Gráficos como interruptor (hoy es una cvar), y probar
la variante suave `0x61E0` (solo cascadas del sol, conservando la sombra de noche) para ver cuánto
cuesta en draws cada mitad.

## 12. El pad virtual vuelve a dibujarse (25 dic)

El experimento `22c92f6` desregistraba los drawers de UI mientras el juego corría, y con ellos
desaparecían el pad y el HUD: el jugador no veía dónde pulsar. El experimento ya había dado su
veredicto (el *paint* de la UI no era la causa del slow motion), así que se revierte la parte de los
drawers y se deja el pad siempre visible. La captura de juego lo confirma, y de paso valida la
geometría calculada: el botón A aparece en `(2162, 688)`, exactamente donde decía
`gamepad_manager.cpp` (2160, 692).

## 13. Compuertas de aparición ambiental y LOD del tráfico (25 dic)

Portados dos parches más de LAReComp, ambos detrás de cvar y apagados por defecto:

- **`mcla_no_ambient_spawn`** — cierra las tres compuertas de aparición (tráfico, peatones y coches
  aparcados) reescribiéndolas a cero cada frame, con memoria del valor original para restaurarlo
  (`world_tuning.cpp`, `UpdateSpawnGate`). No manda el mensaje de desaparición: los coches que ya
  están en la calle siguen hasta salir de la zona, así no se ven teletransportes.
- **`mcla_traffic_lod_pct`** — escala la distancia de LOD del tráfico (el `f0` que multiplica las
  distancias en `sub_827902F0`). 100 no toca nada; por debajo, los coches pasan antes a su modelo
  pobre. `Patch_ScaleTrafficLOD`, que era stub.

**Medido**, mismo protocolo y mismo escenario:

| | tick | act./s | reloj del mundo | draws/frame |
|---|---|---|---|---|
| base | 244 ms | 3,5 | 414 ms/s (41 %) | 3.445 |
| sombras apagadas | 119 ms | 6,0 | 705 ms/s (70 %) | 1.834 |
| sombras apagadas + sin tráfico | 133 ms | 6,0 | 717 ms/s (72 %) | 1.820 |

**El cierre de aparición no mueve la aguja *en este punto de aparición*** (+1,5 % de reloj, −0,8 % de
draws: dentro del ruido, y el tick incluso sale algo peor). La explicación es la misma que con la
distancia de dibujo: aquí no había tráfico a la vista, y los 1.820 draws que quedan son la ciudad
misma. Para juzgar estos dos parches hay que medir en una calle con coches (y con el coche andando,
que es cuando el LOD del tráfico entra). Quedan puestos y disponibles; el registro del arranque
confirma que las tres compuertas se cierran.

El parche de LOD del tráfico (`mcla_traffic_lod_pct`, 100 por defecto) tampoco se ha medido todavía
por lo mismo: sin coches cerca, la distancia de LOD no cambia nada.

**Lo que sí está claro a estas alturas:** el orden de las palancas. Sombras apagadas: −47 % de draws y
casi el doble de velocidad de simulación. Todo lo demás que queda (tráfico, LOD, distancia de dibujo)
depende de la escena y hay que medirlo donde se note.

## 14. Tráfico medido conduciendo: compuertas sí, LOD no (25 dic)

Paradas en el punto de aparición las tres variantes salían iguales porque la calle está vacía. El
protocolo bueno es medir **con el acelerador pisado** toda la ventana (60 s): el recorrido atraviesa
calles con vida. El RT del pad está en `(2064,57)` (rectángulo x 1999..2129, y 26..88) — un toque en
`x=2160` queda fuera y el coche no se mueve.

Protocolo v5 (`scratch/run_variant5.sh`), tres rondas por variante, mediana de las tres:

| variante (densidad 150 %, sombras ON) | draws/frame | pases/frame | reloj del mundo | tick |
|---|---|---|---|---|
| tráfico ON, LOD 100 % | 3.333 | 1.432 | 487 ms/s (49 %) | 205 ms |
| **compuertas cerradas** | **2.843 (−14,7 %)** | 1.246 | 523 ms/s (52 %) | 209 ms |
| LOD 50 % | 3.208 (−3,7 %) | 1.379 | 482 ms/s (48 %) | 206 ms |

- **Cerrar las compuertas de aparición sí se nota con tráfico a la vista:** las tres rondas del caso
  cerrado (2.781–2.967 draws) quedan por debajo de las tres del caso abierto (3.273–3.575), y el
  reloj del mundo sube 3–5 puntos. Es un −15 % de draws, no el ruido.
- **El LOD del tráfico al 50 % no demuestra nada:** −3,7 % de mediana y se solapa con la ronda más
  baja del caso abierto. Se queda en el port como ajuste disponible, sin esperar ganancia.
- El **tick no se mueve** en ninguna (202–215 ms): lo que cambia es cuantos draws se preparan, no
  el tiempo de un frame de la simulación a esta velocidad.

La densidad ambiental (150 %) es lo que hace aparecer coches: al 100 % de fábrica la ciudad se ve
vacía. Ver el arreglo de la densidad en el commit del 25 dic (el segfault del generador de peatones
era la densidad componiéndose a infinito, no el port).

## 15. Opciones de desarrollo: noimpostors sí (−5 % de draws) (25 dic)

Portado el mecanismo de opciones de desarrollo del juego (tabla de 541 nodos de
LAReComp; el puntero a "1" se escribe en el byte muerto de las stubs). Se aplican
tras Runtime::Setup — las de carga se leen ahí, no en el tick.

Medido conduciendo (densidad 150 %, sombras ON, 3 rondas):

| | draws/frame | pases/frame | reloj | tick |
|---|---|---|---|---|
| base | 3.333 | 1.432 | 49 % | 205 ms |
| noimpostors | 3.166 (−5,0 %) | 1.378 (−3,8 %) | 48 % | 211 ms |

Las tres rondas con la opción (3.160–3.176) quedan por debajo de la más baja de
la base (3.273): es real, aunque pequeño. `notrees` dio −5 % con una sola ronda
y la palmera sigue en pantalla: no se ha demostrado.

`fastVehShadows`, 3 rondas conduciendo: draws 3.283 (−1,5 %), pases 1.450
(+1,3 %), reloj 49 %, tick 204 ms — sus rondas (3.254–3.484) se solapan con la
base (3.273–3.575). Sin efecto demostrable (la opción sí se aplica: el log del
arranque da fastVehShadows=1).

`nofsblur`, 3 rondas conduciendo: draws 3.295 (−1,1 %), pases 1.424 (−0,5 %),
reloj 48 %, tick 214 ms — rondas 3.256–3.374, dentro de la base (3.273–3.575).
Sin efecto demostrable (la opción sí se aplica: nofsblur=1 en el arranque).

Cierre de las opciones de desarrollo, tres rondas conduciendo por caso (base:
draws 3.333, pases 1.432, reloj 49 %):

| opción | draws (mediana) | pases | reloj | veredicto |
|---|---|---|---|---|
| noimpostors | 3.166 (−5,0 %) | 1.378 (−3,8 %) | 48 % | real, pequeño |
| noraceshadows | 3.204 (−3,9 %) | 1.397 | 49 % | ambiguo (rondas 2.751–3.448) |
| fastVehShadows | 3.283 (−1,5 %) | 1.450 | 49 % | nada |
| nofsblur | 3.295 (−1,1 %) | 1.424 | 48 % | nada |
| notrees | 3.323 (−0,3 %) | 1.430 | 49 % | nada (la palmera sigue en pantalla) |

`notrees` con una sola ronda había dado −5,2 %; con tres queda en −0,3 %: era
casualidad. Solo `noimpostors` se sostiene fuera de la dispersión de la base.

## 16. El conjunto: sombras apagadas + sin impostores + compuertas cerradas (25 dic)

Tres rondas conduciendo (config: shadows=false, no_impostors=true,
ambient_traffic=false, densidad 150 %):

| | draws/frame | pases/frame | reloj del mundo | tick |
|---|---|---|---|---|
| base (sombras ON, tráfico ON) | 3.333 | 1.432 | 487 ms/s (49 %) | 205 ms |
| conjunto | 1.796 (r3 1.310) | 892 (−38 %) | 779 ms/s (78 %) | 129 ms |

−46 % de draws, reloj del mundo del 49 % al 78 %, tick de 205 a 129 ms. La
tercera ronda (1.310 draws, 90 % de reloj, 102 ms) apunta a una ruta más
despejada; aun con esa dispersión el conjunto casi multiplica por 1,6 la
velocidad de simulación. `noimpostors` ya está en el menú como SIN IMPOSTORES.

Con el tráfico devuelto (denominador común: densidad 150 %, tráfico ON,
compuertas abiertas, 3 rondas conduciendo):

| | draws/frame | pases/frame | reloj | tick |
|---|---|---|---|---|
| base (sombras ON) | 3.333 | 1.432 | 49 % | 205 ms |
| conjunto (sombras OFF, sin impostores, compuertas cerradas) | 1.796 | 892 | 78 % | 129 ms |
| conjunto + tráfico ON | 1.926 | 1.009 | 73 % | 138 ms |

El tráfico cuesta ~5 puntos de reloj y ~130 draws sobre el conjunto; la ganancia
grande (−42 % de draws, 49 % → 73 % de reloj) se mantiene con la ciudad llena.

Sólo sombras apagadas (tráfico ON, densidad 150 %, 3 rondas conduciendo):
draws 1.569 / 2.152 / 1.646 → mediana 1.646 (−50,6 %), pases 849, reloj 85 %
(85/74/86 %), tick 105 ms (105/128/97).

**Ojo con el ruido a este nivel:** con las sombras apagadas la dispersión entre
rondas sube a ±15 % (1.569–2.152) — en 66 s se recorre más ciudad y cada ronda
ve cosas distintas. Por eso las sombras solas (85 %) salen por encima del
"conjunto" (78 %): las demás palancas (noimpostors, compuertas) quedan dentro
del ruido de la ruta y no se pueden separar con 3 rondas. Para A/B finos a este
nivel harían falta más rondas o una ruta fija.

Resolución con sombras apagadas (tráfico ON, densidad 150 %, 3 rondas):
480x270 → draws 1.965 (2.239/1.740/1.965), pases 983, reloj 79 % (72/85/79 %),
tick 115 ms. 640x360 daba 1.646 draws y 85 %: bajar un 44 % los píxeles no
mejora (los draws no deberían cambiar con la resolución; lo que cambia es la
ruta). Otra vez: el cuello son los draws, no los píxeles.

### Contenido: distancia de dibujo y `noao` (25 dic)

- `draw_distance` 0.5 con sombras OFF (3 rondas, tráfico ON): draws 1.770,
  reloj 80 %, tick 112 ms — dentro del ruido de las sombras solas (1.646 / 85 % /
  105 ms). No demuestra nada.
- `noao` (cvar mcla_no_ao, opción de desarrollo 'noao' @ 0x8288BB64) con sombras
  OFF, 3 rondas: draws 1.997 (1.965–2.012, muy consistente), reloj 74 %, tick
  130 ms → sale PEOR que las sombras solas (+21 % de draws). Apagar AO no debería
  subir los draws: o no hace nada y es la ruta, o algo raro. Queda anotado sin
  veredicto. Otras tres cvars del mismo mecanismo sin medir: noparticles,
  noprops, noambientlayer.

## 17. Banco estacionario (protocolo v6): bajar el ruido de ±15 % a ±0,8 %

Conducir no es comparable: dentro de una corrida los draws/frame van de 1.100 a
3.300 según en qué calle caiga la ventana, y entre rondas la ruta diverge. Para
ajustes de CONTENIDO (partículas, props, capas) construimos un banco
estacionario: mismo arranque, coche quieto en el punto de aparición (misma
cámara, misma escena), medir 40 s tras cargar el mundo. Script: run_bench.sh.

Repetibilidad del banco (sombras OFF, 3 rondas): draws 1.843 / 1.852 / 1.821
(±0,8 %), pases 997/1010/988, reloj 71-72 %, tick 117/118/118. Temperaturas
47-50 °C, sin throttling.

Con el banco, las tres opciones de contenido restantes (1 ronda cada una):

| opción | draws | vs base | imagen |
|---|---|---|---|
| noprops | 1.844 | +0,1 % | idéntica (0,11 % de píxeles) |
| noparticles | 1.847 | +0,2 % | idéntica (0,11 %) |
| noambientlayer | 1.880 | +2,0 % | cambia (2,25 % de píxeles) |

Ninguna da ganancia; con el banco queda claro que lo que el protocolo conduciendo
llamaba "peor" (+16 a +25 %) era la ruta. noambientlayer sí hace algo visual
(2,25 % de píxeles) sin ganancia medible. `notrees` sigue sin efecto.

Con esto, las opciones de desarrollo y de contenido quedan agotadas: la única
palanca grande de contenido son las sombras (ya en el menú) y noimpostors
(−5 %). El banco estacionario queda como método para futuros A/B de contenido.

### A/B de sombras en el banco estacionario (3 rondas cada lado)

| banco (parado, densidad 150) | draws/frame | pases/frame | reloj | tick |
|---|---|---|---|---|
| sombras ON | 3.390 (3.269/3.390/3.467) | 1.563 | 35 % (34/35/35) | 276 ms |
| sombras OFF | 1.843 (1.843/1.852/1.821) | 997 | 71 % (72/71/71) | 118 ms |
| diferencia | −45,6 % | −36,2 % | +366 ms/s (×2,05) | −158 ms |

Ambos lados apretados (±3 % y ±0,8 %): es el número limpio de las sombras.
(Nota: parado el reloj con sombras ON es 35 % frente al 49 % conduciendo — la
vista de aparición pesa más; la comparación válida es dentro del banco.)

## 18. ¿En qué se va la CPU de cada draw? Desglose instrumentado (26 dic)

Con las sombras apagadas el backend se gastaba ~530 ms/s de cada segundo en
traducir draws (12.000 draws/s → ~45 µs por draw). Instrumentamos IssueDraw
con diez cronómetros (línea "GPU draw cpu (ms/s)" del log, junto a "GPU rate"):

| fase | ms/s (banco, sombras OFF) | por draw |
|---|---|---|
| prim (PrimitiveProcessor::Process) | 207–238 | ~18 µs |
| emit (vertex buffers, index buffer, emit) | 193–241 | ~18 µs |
| bindings (UpdateSystemConstantValues + UpdateBindings) | 43–45 | ~3,6 µs |
| tex (RequestTextures) | 41–44 | ~3,5 µs |
| rt (RenderTargetCache::Update) | 14 | ~1,2 µs |
| samplers | 8–9 | 0,7 µs |
| shader (modificación + traducción) | 6–7 | 0,5 µs |
| pipeline (ConfigurePipeline + handle) | 5–6 | 0,5 µs |
| vista (viewport) | 3–4 | 0,3 µs |
| setup (análisis previo + BeginSubmission) | 3 | 0,2 µs |

**Dos cosas que esto descarta:** el pipeline (5–6 ms/s) y la traducción de
shaders (6–7 ms/s) NO son el coste — el cache de Xenia funciona. Y lo caro es
`prim` (procesar índices: cache + conversiones) y `emit` (pedir páginas de
memoria compartida de los vertex buffers y del memexport — el mismo sitio
`mem_comp_pagina` que provoca ~9.300 cierres/s).

Instrumentación en `rexglue-sdk/src/graphics/vulkan/command_processor.cpp`
(`g_draw_phase_us[11]` y marcas `phase_mark(idx)`).

## 19. El coste estaba en RequestRange: la subida sin copia vuelve, y ahora sí gana

Desglose fino (mismas líneas instrumentadas, banco, sombras OFF):
- `GPU prim cpu`: parseo 1 ms/s, indices 1 ms/s, **peticion 169–206 ms/s**
  (casi todo `prim` es `shared_memory_.RequestRange` del índice).
- `vfetch` 180–207 ms/s: el bucle de residencia de vertex buffers, que llama a
  RequestRange por cada fetch constant.
- `GPU request cpu`: merge 2, alloc 2, lock+scan 87–101, **upload 332–334 ms/s**.

O sea: ∼400 de los 530 ms/s del backend son `shared_memory_->RequestRange` →
`UploadRanges` (≈9.300 subidas/s, una por draw).

`shared_memory_host_writes=true` (la subida sin copia implementada en la sección 9,
que con sombras encendidas no daba nada) **con sombras apagadas gana mucho**
(3 rondas, banco):

| banco, sombras OFF | tick | reloj | pases/frame | draws |
|---|---|---|---|---|
| copias (antiguo) | 117/118/118 ms | 71-72 % | ~1.000 | ~1.840 |
| **sin copia (host_writes)** | **77/79/76 ms** | **89-90 %** | **140-153** | ~1.790 |

−34 % de tick, reloj del 71 % al 89 %, pases ÷7. Confirmado también sin cvar
con el nuevo valor por defecto (tick 78, reloj 89 %, 144 pases). El camino cae a
copias si no hay memoria device-local visible por el host.

Nota: con sombras encendidas (sección 9) era neutro porque el frame lo mandaba
la GPU; ahora que las sombras no están, manda la CPU del hilo de comandos.

Commit en rexglue-sdk: 7ab7f69 (instrumentación + default true).

## 20. Conjunto completo con la subida sin copia (26 dic)

Banco estacionario, sombras OFF + no_impostors + compuertas cerradas (3 rondas):
reloj 89 % (89/86/89), 15 ticks/ventana, 1.765 draws, 139 pases. El tick mediano
(96 ms) sale mayor que con las sombras solas (78) pero es inofensivo: ambos dan
15 ticks/ventana y 59,4 vs 59,6 ms simulados por tick.

Conduciendo, conjunto + tráfico ON (densidad 150, 3 rondas):

| | tick | reloj | pases/frame | draws/frame |
|---|---|---|---|---|
| conjunto + tráfico, con copias (sección 16) | 138 ms | 73 % | 1.009 | 1.926 |
| conjunto + tráfico, sin copia | 87 ms (88/87/81) | 92 % (92/92/95) | 164 | 1.928 |

**Reloj del mundo 92 %, tick 87 ms, pases ÷6 y los mismos draws.** Del 49 % del
principio (sombras ON, copias) al 92 %.

## 21. Mediciones que faltaban, con la subida sin copia (26 dic)

Escalera completa conduciendo (tráfico ON, densidad 150, 3 rondas):

| configuración | reloj | ticks/ventana | tick | pases | draws |
|---|---|---|---|---|---|
| sombras ON (base) | 64 % (64/61/78) | 10 | 162 ms | 210 | 3.697 |
| sólo sombras OFF | 94 % (88/99/94) | 17 | 81 ms | 175 | 1.828 |
| conjunto + tráfico | 92 % (92/92/95) | 16 | 87 ms | 164 | 1.928 |

Comparado con las mismas filas medidas con copias: base 49 % / 205 ms; sombras
OFF 85 % / 105 ms. La subida sin copia ayuda también con sombras ON (49 → 64 %),
aunque sigue siendo el cuello la GPU (3.700 draws).

Opciones de contenido re-medidas en el banco (1 ronda cada una, base 1.785
draws / 144 pases / 89 %): no_impostors +0,3 % draws, noprops −0,1 %,
noparticles +1,9 %, noambientlayer −0,3 %, noao −0,3 % — todas a cero. Con el
hilo de comandos ya libre, ni no_impostors (que daba −5 % con sombras ON) se
separa del ruido.

## 22. El reparto del tick que queda: es la GPU (26 dic)

Con la subida sin copia y sombras apagadas, el tick son ~78 ms (banco) / ~81 ms
(conduciendo). La línea TickSum con el handle añadido (game_hooks.cpp) lo cierra:

`MCLA_TickSum tid=6953 ticks=14 avg_total=128.0 avg_wait=127.7 waits_per_tick=1.0 handle=0xF80004C8`

- Una sola espera por tick, `waits_per_tick=1.0`, y `avg_wait ≈ avg_total`: el
  tiempo propio del tick es ~0,2 ms.
- El handle es el semáforo de *render done* (ver sección 1.2 y 1.6): el hilo de
  render lo señaliza cuando la GPU da por terminada la escena. **El tick dura lo
  que tarda la GPU.**
- Comprobación por lados: sombras ON conduciendo 3.697 draws → 162 ms (≈44 µs
  por draw); sombras OFF 1.846 → 81 ms (≈44 µs). En el banco parado el arco es
  distinto (3.390 draws → 276 ms, ≈81 µs por draw): la vista fija pesa más por
  píxel. O sea, con todo optimizado, el frame lo manda la GPU y escala con los
  draws (≈44 µs cada uno conduciendo).

**Aviso de método (y de un fallo nuevo):** la corrida de comprobación de hoy
(b_sh_h) acabó en el **menú de PAUSA** (captura) — 2.245 draws y tick 126 ms. El
banco solo es comparable con la misma escena; la pausa (u otro estado) cambia
los draws ±25 %. Antes de cada comparación del banco, mirar la captura.

Instrumentación añadida: handle en la línea TickSum (game_hooks.cpp, APK).

## 23. Con la subida sin copia el cuello pasa a ser el memcpy (26 dic)

Tras host_writes (banco, sombras OFF): draw cpu 680–750 ms/s en el hilo de
comandos para un tick de 78 ms → el cuello es ya la CPU.
`GPU request cpu`: merge 3, alloc 2, lock+scan 129–141, **upload 383–427 ms/s**
(de eso **memcpy 376–420**, barrera 5) copiando **351–645 MB/s**.

La memoria es coherente (`coherente=1`), así que no hay volcados extra: el coste
es copiar decenas de MB por frame de páginas de memoria compartida que el guest
ha vuelto a escribir (invalida → se re-sube). Siguiente ataque: bajar el volumen
del memcpy (¿qué páginas se re-suben y por qué).

Instrumentación: `g_sm_phase_us[4..5]` y `g_sm_hw_bytes` en
vulkan/shared_memory.cpp; línea "GPU request cpu ... (memcpy, barrera; MB/s)".

## 24. El volumen: clear_memory_page_state olvidaba cada frame lo subido (26 dic)

Instrumentado el volumen (líneas "GPU upload volume" y "GPU invalidaciones"):
- 10.465–10.932 subidas/s, ~15 KB de media → 145–169 MB/s (alguna corrida 2,4 GB/s);
- invalidaciones del guest 300–460/s; ensanchadas a 64 páginas = ~29.000 págs/s;
- con invalidación fina (log2=0) el guest solo invalida 860 págs/s pero se suben
  48.700 → algo más marcaba páginas inválidas.

Ese algo es `clear_memory_page_state` (default **true**): al final de cada frame
llama a SetSystemPageBlocksValidWithGpuDataWritten(), que **borra el bit de válido
de todas las páginas subidas por la CPU** → el frame siguiente las re-sube todas.

A/B en el banco (sombras OFF, 3 rondas): con false → tick 67/66/62 ms (mediana
66) y reloj 94/95/96 % contra 78 ms y 89 % de base; con el default cambiado y sin
cvar: tick 67,3 / reloj 95 %. Subidas: 4.140/s de 370 KB (en vez de 11.000 de
15 KB).

Riesgo anotado en la cvar: "may break memory coherency" (las páginas siguen
vigiladas: una escritura del guest las invalida por falta de protección). Si
aparecen artefactos, revertir a true.

## 25. Invalidación fina: reloj del mundo al 100 % (26 dic)

Con clear_memory_page_state=false, cada fallo de escritura seguía invalidando
hasta 64 páginas (256 KB, shared_memory_invalidation_pages_log2=6). Con =0
(solo la página escrita), banco, sombras OFF, 3 rondas:

| | tick | ticks/2 s | reloj | subidas/s |
|---|---|---|---|---|
| clear=false (log2=6) | 66-67 ms | 16 | 94-95 % | 4.140 (370 KB) |
| **+ log2=0** | **40/50/46 → 46 ms** | 20 | **1002/998/1002 → 100 %** | 837 (4 KB) |

memcpy 175 ms/s (antes 362). Verificado con el default cambiado y sin cvar: tick
49 ms, reloj 995 ms/s (100 %), draws 1.909.

El reloj del mundo está **clavado en el 100 %** (tope): la simulación ya corre a
tiempo real; lo que queda es margen (tick 46 ms).

## 26. Perfil del update: 822C1FA8 se lleva 44,7 ms por frame (26 dic)

Los wrappers de la cadena del bucle no logueaban porque 821BD7C0/82131790/82131508
no retornan (la macro mide al volver). Envueltas las llamadas por frame del
bucle (82131508), el perfil por ventana de 2 s da (banco, sombras OFF):

| función | avg |
|---|---|
| **822C1FA8** | **44,7 ms** |
| 82305D00 (espera render + swap) | 34,2 ms |
| 82135DB8 (espera de semáforo) | 9,8 ms |
| 822C52C8 | 5,1 ms |
| 822BF110 | 4,1 ms |
| resto | <1 ms |

El frame son ~105 ms (19 ticks/2 s, reloj 100 %): 44,7 update + 34,2 espera de
GPU + 9,8 espera de semáforo + ~10 de otros. `822C1FA8` es una función
recompilada de 2.109 líneas con ~40 callees (822C4EB8 ×10, 822C52C8 ×5,
822C4EC8 ×5...) y recursión a sí misma. Siguiente: envolver esos callees para
bajar por debajo de ella.

## 27. Callees de 822C1FA8 envueltos: el peso está en su propio cuerpo (26 dic)

Envueltas las 37 callees de 822C1FA8 que faltaban (todas recompiladas). Perfil
(banco, frame 105 ms, reloj 100 %):

| función | avg |
|---|---|
| 822C1FA8 (update) | 51,9 ms |
| 82305D00 (espera render + swap) | 46,4 ms |
| 823C9360 | 8,5 ms |
| 822C52C8 | 4,9 ms |
| 821FC588 | 3,3 ms |
| 822BF110 | 2,4 ms |
| resto de callees | <1 ms |

Los callees suman ~22 ms de los ~52; **los ~30 restantes están en el cuerpo de
822C1FA8** (2.109 líneas recompiladas), no en las llamadas. Siguiente: bajar
dentro de 823C9360 (8,5 ms) o atacar el cuerpo (bucles/flags del propio 822C1FA8).

## 28. Contadores de vueltas en los bucles de 822C1FA8 (26 dic)

`MCLA_LoopHits` (contadores +g_loop_hits[] en las etiquetas de los 9 bucles,
reset cada TickSum de 2 s). Una ventana:

2448=66  24e0=2112  25a4=132  263c=0  2664=66  297c=154  2aa4=0  2b68=0  2c38=154

**El bucle caliente es `loc_822C24E0`: 2.112 vueltas por 2 s ≈ 111 por frame.**
Recorre una lista de objetos (r31++, r30 += 4 sobre el array; limite en obj+132
u obj+260), y por elemento valido llama a 822A3998 (wrapper ya envuelto, avg ~0)
y despues una **llamada virtual** (vtable+104, bctrl). El tiempo de los ~30 ms
del cuerpo de 822C1FA8 esta en esas ~111 llamadas virtuales por frame (update
por actor), no en el bucle en si. Siguiente: muestrear los destinos de bctrl.

Instrumentacion: generated/larecomp_recomp.86.cpp (contadores en etiquetas) +
game_hooks.cpp (definicion y log MCLA_LoopHits).

## 29. Las llamadas virtuales del bucle: todas a 8232C3A0 (26 dic)

Contadores sobre el bctrl de loc_822C24E0 (`MCLA_VirtCalls`: destino, veces, ms
por ventana de 2 s). Una corrida válida (tick 44 ms, 19 ticks/2 s, reloj 100 %,
1.810 draws):

0x8232C3A0  69x 32.4 ms | 66x 40.4 ms | 66x 35.1 ms   (el resto de huecos, 0)

**Un solo destino**: la llamada virtual (vtable+104) del bucle va siempre a
`0x8232C3A0`, ~66 veces por 2 s (~3,5 por frame, de las 111 vueltas del bucle)
y ~0,52 ms por llamada. El resto de las vueltas no llaman (fallan la validez).

Siguiente: envolver 8232C3A0 (MCLA_TIMED_WRAPPER) y sus callees para bajar al
siguiente nivel; es el update por actor que suma ~35 ms de cada ventana.

## 30. 822AA040: el destino virtual real (0,3 ms/llamada) (26 dic)

Corregida la instrumentación (leía ctx.ctr DESPUÉS del bctrl y el llamador lo
machaca → el primer "destino", 0x8232C3A0, no era una función). Leyendo el ctr
ANTES de la llamada, el destino real de la llamada virtual del bucle 24e0 es
**0x822AA040** (69x 40,3 ms / 66x 32,9 ms / 69x 40,4 ms por ventana).

Envuelta 822AA040 y su único callee (822A9930): TickProf da 822AA040
calls=138 avg=0,3 ms max=1,7 (138 = 69 externas + recursión), ~35-40 ms por
ventana; 822A9930 no registra. Cuerpo de 411 líneas en larecomp_recomp.92.cpp,
sin bucles, con recursión y 2 llamadas indirectas. Comprueba obj+656 == 3 y
obj+48 != 0 antes. Siguiente: muestrear esas 2 indirectas.

## 31. Las dos indirectas de 822AA040: 82335AA8 se lleva todo (26 dic)

Muestreadas las dos llamadas indirectas de 822AA040 (lr 0x822AA260 y 0x822AA304)
con MclaNoteIndirect. Ventana de 2 s:

0x822AA040 69x 42.6ms | 0x82335AA8 69x 41.5ms | 0x822AA310 69x 0.3ms

La segunda (0x822AA310) no pesa; **la primera va a 0x82335AA8 y se lleva 35-42
ms por ventana en 69 llamadas (~0,6 ms cada una)**. 82335AA8 existe recompilada
(larecomp_recomp.36.cpp, tabla 0x82335AA8). Siguiente: envolverla y bajar.

## 32. 82335AA8: el coste esta repartido entre varias indirectas (26 dic)

Envuelta 82335AA8 (939 lineas, 5 bucles, 24 indirectas, 16 callees: los 15
envueltos) y muestreadas las 24 indirectas. Ventana de 2 s:

0x82327278 22x 5.8ms | 0x82336128 44x 3.8ms | 0x82568F10 90x 3.4ms |
0x8232EA78 44x 2.5ms | 0x825666A0 180x 2.2ms

Suman ~18 ms de los ~38-40 de la ventana: el coste esta repartido entre varias
llamadas (y el resto entre las demas indirectas/callees/cuerpo). No hay un unico
destino dominante como antes; para seguir habria que atacar los mayores
(82327278, 82336128, 82568F10) o mirar el reparto agregado por destino.

## 33. Reparto agregado por destino (MCLA_VirtCalls top-10 + resto) (26 dic)

Tabla de 256 destinos; por ventana de 2 s se imprime total, numero de destinos y
top-10 con % y resto. Ejemplo (llamadas = 1311, 25 destinos, 91.8 ms):

1) 822AA040 34.8 ms 37.9% | 2) 82335AA8 34.2 ms 37.2% | 3) 82327278 5.7 ms 6.3% |
4) 82336128 3.1 3.3% | 5) 82568F10 2.7 2.9% | 6) 82330378 2.0 2.1% |
7) 8232EA78 1.7 1.8% | 8) 825666A0 1.6 1.7% | 9) 823663D0 1.5 1.7% |
10) 825689D0 1.3 1.4% | resto 3.4 ms 3.7% (570 llamadas)

**Hay anidamiento**: 822AA040 (37.9%) contiene a 82335AA8 (37.2%) — la misma
llamada medida dos veces. Descontado: de los ~34 ms de 82335AA8, ~24 ms estan en
sus indirectas (maximo 82327278 con 6.3%) y ~10 ms en su cuerpo/callees directos.
Ningun destino supera ya el 6%: el update esta repartido entre ~10 funciones.

## 34. 82327278 -> 8232A1B0: el coste esta en su propio cuerpo (26 dic)

`sub_82327278` es un thunk de 52 lineas: copia 64 bytes (4 lvx128/stvx128) y
termina en un bctrl a *(obj+112) con r3 = obj + *(obj+116). Instrumentado el
bctrl: el destino es **0x8232A1B0** (VirtCalls: 22x 4,8 ms).

8232A1B0 (larecomp_recomp.86.cpp): 262 lineas, 0 bucles, 0 indirectas, 16
callees directos. Envueltos todos: 8232A1B0 avg=0,3 ms max=0,5-1,2 (22 llamadas
por ventana ~6,6 ms) y sus 16 callees -> todos 0,0 salvo 8234F9A0 0,1 ms.

Conclusion: el coste esta en el propio cuerpo de 8232A1B0 (operaciones y
memoria); no hay mas llamadas donde bajar sin un perfil a nivel de instruccion.

## 35. 823C9360 es una espera de semaforo, no trabajo (26 dic)

823C9360 (23 llamadas/2 s = 1 por frame, avg 7,3 ms) -> 8246CAF0 (86 lineas):
construye un objeto en pila (821C8FE0), comprueba r31+11364>0, llama a 8246C960
(r31+9260), y luego 821C90C0 con r3 = *(r31+11404) (la espera de semaforo) y
821C9108. 821C8FE0/821C9030 se llaman ~50.600 veces por ventana (global) pero
0,0 ms. Wait90 por hilo: varios hilos con avg 6,5-7 ms por espera.

Conclusion: los ~7 ms de 823C9360 son una espera de semaforo contra otro hilo,
no CPU. No es atacable como el resto; el update real es lo ya cartografiado.

## 36. 822C52C8 -> 822C7870 / 822D3C20 / 822CB350 (26 dic)

822C52C8: 75 lineas, 2 indirectas, 0 callees; calls=136-161, avg 5,4-5,8 ms
(~790 ms por ventana de 2 s). Sus dos indirectas van a (VirtCalls):

822C7870 60-72x 444 ms | 822D3C20 20-24x 274-350 ms | 822CB350 20-24x 72-77 ms

Envuelta la terna y sus callees (TickProf, por llamada):
- 822C7870 72x avg 5,8 ms (cuerpo propio; callees: 82476238 48x 0,8,
  825883C0/82588428 0,0, 822E9B38 0,0)
- 822D3C20 24x avg 12,4 ms -> TODO en 826D75D8 (24x avg 12,4 ms, anidado)
- 822CB350 24x avg 3,6 ms -> 822A43C8 24x 3,2 ms (anidado), 8270AE38 0,3

Siguiente: 826D75D8 (12,4 ms por llamada, el mayor ahora) y 822C7870 (cuerpo).

## 37. 826D75D8: 1.037 lineas, 8 bucles, y dentro 826E8EC8 (26 dic)

826D75D8 (larecomp_recomp.52.cpp): 1037 lineas, 8 bucles, 5 indirectas, 15
callees. 22 llamadas/2 s, avg 12,9-13,9 ms.

Sus 5 indirectas (VirtCalls): 826E8EC8 2078x 106,9 ms | 826ECF58 1395x 37,7 |
826EB3B0 1398x 10,7. Callees directos: 826ED250 22x 2,2 ms, 8257FCE0 22x 0,9,
826F79F0 22x 0,7, 826F05C8 22x 0,5; muy frecuentes a 0,0: 822F10D0 26575x,
82387A18 3026x, 822A3998 2971x.

Siguiente: 826E8EC8 (2078 llamadas, 0,05 ms cada una) o 826ED250 (2,2 ms por
llamada, 48 ms por ventana).

## 38. 826E8EC8: 2.282 llamadas por ventana, 33 us cada una (26 dic)

826E8EC8 (larecomp_recomp.3.cpp): 373 lineas, 0 bucles, 1 indirecta, 7 callees.
Envuelta con sus callees e instrumentada la indirecta (VirtCalls):

- 826E8EC8: 2282 llamadas/2 s (~114 por frame), 0,0 ms avg (33 us cada una),
  75,3 ms por ventana (6,8% del reparto).
- Callees: 826E5950 3920x, 826E5AB8 2282x, 826E8BF0/826E7BA8/826E6D90/826E8A88
  2260x cada uno — todos 0,0 ms.

Todo el coste esta en su cuerpo (373 lineas, sin bucles) y en callees triviales.
El update es ya un mosaico de miles de llamadas pequenas: no hay una bala de
plata. Atacarlo mas alla pide perfil a nivel de instruccion (muestreo de PC),
no envolver funciones.

## 39. 826ED250 -> 826E0438 y 826DF260 (26 dic)

826ED250 (88 lineas, 1 bucle sobre hasta 256 entradas de 848 bytes, estado==2)
llama a 826E0438 (261 lineas) y este reparte entre sus callees. Medido (banco):

- 826ED250 23x avg 2,8 ms
- 826E0438 56x avg 1,3 ms  <- el mayor
- 826DF260 56x avg 1,0 ms
- 826DED18 56x avg 0,3 ms
- resto (826DE5E0..826E0390, 13 mas) 0,0 ms

Siguiente nivel: 826E0438 (1,3 ms por llamada) y 826DF260 (1,0 ms).

## 40. PC sampling: el CPU se va en syscalls de libc (26 dic)

Con el mapa de modulos se vio que los PC sin nombre caen en libc.so (via root
su: /proc/<pid>/maps). Traducidos con nm -D (base 7a14af7000, off 58000):

- 0x7a14b35ba4 (10-12%) -> syscall+0x24
- 0x7a14b760cc (3.6-3.8%) -> sched_yield+0xc
- 0x7a14b7544c (2.2%) -> nanosleep+0xc
- 0x7a14b7428c (1.8%) -> mprotect+0xc
- 0x7a14b7588c (1.2%) -> clock_adjtime (stub de syscall)
- librexruntime.so+0x4748cc 4.6-5.3% (runtime)

O sea: a nivel de instruccion el CPU esta en syscalls (espera: sched_yield /
nanosleep / futex) y en mprotect (cambios de proteccion de paginas de memoria
compartida), no en el cuerpo de funciones recompiladas.

## 41. mprotect: granularidad de peticion no ayuda (26 dic)

`shared_memory_request_granularity_log2=14` (bloques de 16 KB) con la
invalidacion fina: invalidaciones 1321/s (suben de 846), subidas 636/s de 8,7 KB,
lock+scan 271 ms/s, tick 53 ms (peor que 46-49), reloj 99 %. Sin ganancia: subir
la granularidad tambien sube los fallos. El coste de mprotect queda donde
esta (cambios de proteccion por fallo de pagina), no se arregla por cvar.

## 42. Coalescencia de mprotect: un solo EPMC por tramo subido (26 dic)

En `host_writes` se llamaba a `MakeRangeValid` (y su
`EnablePhysicalMemoryAccessCallbacks` -> mprotect) por cada rango subido
(~836 Protect/s de ~110 us). Ahora el camino `host_writes` de
`UploadRanges` (`vulkan/shared_memory.cpp`) llama a
`MakeRangeValid(range_start, range_length, false, false)` (marca valida SIN
vigilar), acumula `touched_start`/`touched_end` en el bucle de memcpy y tras
el bucle hace UN `EnablePhysicalMemoryAccessCallbacks(touched_start,
touched_end - touched_start, true, false)`. Commit del SDK `9f4dd69`.

Banco (sombras OFF, 640x360): tick 46-49 -> **37 ms**, 22 ticks/2 s (frame
105 -> 91 ms), reloj 100 %. Con MaybeYield despues, 35 ms.

## 43. WaitMultiple sin yield activo: sin cambio medible (26 dic)

En threading_posix.cpp el bucle de espera multiple hacia yield+continue cuando
fallaba el try_lock (sin dormir). Cambiado a dormir hasta 200 us (o el timeout
restante). Banco: tick 37 ms, 22 ticks/2 s, reloj 1002 (igual que antes). MCLA_PC
sin cambio claro (syscall 7.8%, sched_yield 5.7%, nanosleep 5.0%). La espera
activa no era el camino critico en el banco.

## 44. MaybeYield con YIELD de ARM64: tick 37 -> 35 ms (26 dic)

MaybeYield hacia sched_yield() (syscall) en cada vuelta de los bucles de espera
del procesador de comandos (command_processor.cpp:231,1044,1056). Ahora en 63
de cada 64 vueltas usa la instruccion YIELD de ARM64 (sin syscall) y solo una
de cada 64 hace sched_yield de verdad.

Banco: tick 35 ms (antes 37), 22 ticks/2 s, reloj 1002. MCLA_PC: syscall 6.6%
(antes 7.8), sched_yield 4.0% (antes 5.7), nanosleep 3.1% (antes 5.0).

## 45. Sleep <50 us sin nanosleep: sin ganancia (26 dic)

Sleep(duration<50us) (p. ej. XAudio...VolumeChangeMask, Sleep(1 us)) ahora cede
con MaybeYield en vez de nanosleep. Banco: tick 39 ms (vs 35), 21 ticks/2 s (vs
22), reloj 1000; MCLA_PC nanosleep 2.8% (vs 3.1), syscall 7.6% (vs 6.6). Neutro
o algo peor: el nanosleep no venia de ahi (o el giro calienta). Candidato a
revertir si no se quiere mantener.

## 46. Revertido el cambio de Sleep (26 dic)

Revertido el Sleep <50 us (quedaba neutro/peor); se mantiene MaybeYield con
YIELD de ARM64. Banco tras revertir: tick 35 ms, 22,5 ticks/2 s, reloj 1002.

## 47. NtAllocateVirtualMemory sin Protect intermedio (26 dic)

AllocFixed ya va unico por rango; el commit con protect sin escritura hacia
AllocFixed(protect) -> Protect(RW) -> Zero -> Protect(protect). Ahora AllocFixed
nace RW cuando hay que zeroar y solo queda el Protect final: un mprotect menos
por commit. Banco: tick 40 ms (vs 35; telefono a 59 C), 21 ticks/2 s, reloj
1002. MCLA_PC AllocFixed+0x4748cc 2.0%. Sin ganancia medible.

## 48. ShadowSet con fast-path y buffer reutilizado (26 dic)

Revertido el cambio de NtAllocateVirtualMemory (sin ganancia). ShadowSet/Remove
reconstruian un vector nuevo con malloc en cada llamada: ahora fast-path si el
rango ya esta cubierto con la misma proteccion y vector estatico reutilizado.
Banco: tick 40 ms, 21 ticks/2 s, reloj 998; MCLA_PC sin cambio apreciable.

## 49. Conduciendo con todo lo nuevo: reloj 100 %, 23 ticks/2 s (26 dic)

v5, sombras OFF, tráfico ON, densidad 150, 1 ronda (sh2 r4): tick 50 ms,
23 ticks/2 s, reloj 100 %, 126 pases, 1.721 draws. Antes de la coalescencia de
mprotect y MaybeYield (sh2 r1-r3): tick 81 ms, 17 ticks/2 s, reloj 94 %,
175 pases, 1.828 draws.

## 50. Conduciendo, 3 rondas (r4-r6): mediana reloj 100 %, 24 ticks/2 s (26 dic)

sh2 (sombras OFF, tráfico ON, densidad 150), v5:
r4: tick 50, ticks/2s 23, reloj 100 %, pases 126, draws 1721
r5: tick 48, ticks/2s 24, reloj 100 %, pases 119, draws 1600
r6: tick 45, ticks/2s 24, reloj 100 %, pases 129, draws 1436
MEDIANA: tick 48 ms, 24 ticks/2 s, reloj 100 %, 126 pases, 1.600 draws.


## 51. El «barrera» de la subida es casi todo EPMC (mprotect), no la barrera (26 dic)

Split añadido a `UploadRanges` (banco, sombras OFF, 640x360, telefono a 52-54 C):

- `GPU sm upload split (ms/s): epmc 98, barrera 99, submit 1, memcpy 4`
- ventana siguiente: `epmc 65, barrera 66, submit 0, memcpy 5`

O sea: de los 66-99 ms/s que costaba la subida, ~98 % es
`memory().EnablePhysicalMemoryAccessCallbacks(...)` (los 3 heaps: candado global,
barrido de paginas y `mprotect` para volver a vigilar lo subido);
`PushBufferMemoryBarrier` + `SubmitBarriers` cuesta 0-1 ms/s. El coste real por
subida (~730/s) es ~90-135 us de re-vigilancia, no de barrera.

## 52. El candado global: ~31.000 adquisiciones/s y 70-140 ms/s de espera (26 dic)

Contador `GPU sm lock` (en RequestRanges, alrededor de `Acquire()`): el hilo de
comandos toma el `global_critical_region_` 30.000-34.000 veces/s (unos 2.600 por
frame a 12 fps). Espera media 2-6 us por adquisicion; total **70-165 ms/s**
(17-30 % del `draw cpu` de 413-560 ms/s). El barrido real bajo el candado
(scan = lock+scan - wait) es ~30-45 ms/s: lo que pesa es la espera.

Probado portar el giro de PS5 (`AcquireGlobalLockSpinning`) a Android: 512
intentos de `try_lock` con 4 YIELD de ARM64 antes de dormir. Resultado en banco
(2 rondas consecutivas, telefono a 52-55 C): espera igual (mediana ~140 ms/s en
ambos, media 4.3-4.5 us), draw cpu 559 -> 548 ms/s (ruido), tick 42 -> 38 ms y
fps 10.5 -> 10.75 (+2.4 %, dentro de la dispersion). **Sin ganancia medible: se
revierte** (mutex.h vuelve al unique_lock normal). Lectura: la espera no es
latencia de despertar, es tiempo real que otro hilo (principal, VFS, audio...)
tiene el mismo recursive_mutex global; girar no adelanta al que lo sujeta.

## 53. La cadena del update: 822C7870 -> 8258D1A0 -> 8258E4D0 -> 8258D9F0 (26 dic)

Con la virtual de `822C7870` (bctrl a vtable+4 sobre *(obj+20)) instrumentada:

- `822C7870` (5,0 ms por llamada, 2-3 por frame) se va casi entero en su
  virtual: destino **0x8258D1A0** (6,4-7,6 ms/llamada, ~2/frame; 306-382 ms por
  ventana de 2 s). Las llamadas restantes de `822C7870` (la rama del else) son
  pequenas.
- `8258D1A0` (100 lineas): virtual vtable+12 -> **0x8258E4D0** (6,1 ms); el
  vtable+16 -> 0x82741810 (0,34 ms); callees directos 8258B388 / 8258A788 /
  8258D0E8 = 0,0 ms.
- `8258E4D0` (38 lineas) -> **0x8258D9F0** (1381 lineas, 9 indirectas, 11
  callees, 94 gotos) 6,0 ms/call; 82588278 y 82588220 = 0,0 ms.
- Envoltorios y 9 indirectas de 8258D9F0 instrumentadas para la siguiente ronda
  (`deep2`).

## 54. Release: es viable tal cual, pero falta firma (26 dic)

- `./gradlew assembleRelease` -> **BUILD SUCCESSFUL en 3m13s**. Sale
  `m3-android/app/build/outputs/apk/release/app-release-unsigned.apk` (37,4 MB;
  `libmcla_main.so` 34,9 MB, `librexruntime.so` 10,3, `librexgpu-xenos.so` 4,9,
  `libc++_shared.so` 1,3; solo arm64-v8a). Mismo `-O2` que el debug (AGP usa
  RelWithDebInfo + `-DNDEBUG`).
- **No hay `signingConfig` ni keystore en el repo** -> el APK sale *unsigned*
  (`apksigner verify`: DOES NOT VERIFY, falta META-INF/MANIFEST.MF): no se puede
  instalar ni publicar asi. Para un release honesto: crear keystore fuera del
  repo, leer ruta y claves de entorno/`~/.secrets` en `build.gradle.kts`, subir
  `versionCode`/`versionName` (hoy 1 / 1.0.0).
- No hay workflows de CI (`.github/workflows` no existe): el release se hace a
  mano con `gh release create` subiendo el APK.
- Legal: el APK no lleva datos del juego; el usuario copia XEX + RPFs (README
  §Como jugar). Repartir el APK pelado no reparte obra derivada del juego.
- Pendiente antes de publicar: firmar, probar en el telefono el APK de release
  (smoke test: arranca/entra al mundo), etiqueta y notas.

## 55. 8258D9F0: 4,0 ms en 8258D5F0 y 2,5 ms en la virtual 825BFD20 (26 dic, deep2)

Banco, sombras OFF, 640x360, telefono a 51,9-52,9 C: tick 27,7-31,4 ms,
24-25 ticks/2 s (12-12,5 fps) — la mejor marca del banco hasta ahora (antes
32-41 ms con el telefono a 52-59 C).

`8258D9F0` (7,2 ms/llamada, 49 llamadas por ventana = ~2/frame, ~350 ms/2 s):

- `8258D5F0` **4,0 ms** (49x) y `8258B210` 0,6 ms (49x); `8244D150` 5.363x 0,0 ms;
  `82587E60`/`8258D388`/`8256CC60`/`8261E890`/`8261E810`/`825D80E0` 0,0 ms.
  `8258D3F8` y `825D9B60`: **nunca llamadas** en la ventana.
- Su virtual de 9 sitios: aparece **0x825BFD20** (531 lineas, 0 indirectas,
  29 gotos) 50x, 124 ms/2 s (~2,5 ms/llamada). El resto de sitios, nada.
- `8258D5F0` (88 lineas) llama siempre a `821C4338` (r3 = objeto global,
  r4 = tabla, r5 = 1) y luego recorre un contador global sacando elementos: si
  el campo +4 vale 1 llama a `8258D3F8`. Esa rama no se tomo en la corrida
  (por eso 8258D3F8 no tiene linea), asi que los 4,0 ms de 8258D5F0 estan en
  **821C4338** (170 lineas; llama a 8244EDF8 x2 y 821C4278).
- Callees de `825BFD20`: 821C8F70 x3, 821C8F08 x2, 82130528 x2, sub_82130000 x2,
  8261E890, 8261E810, 825BF438, 825BF040, 8256F958, 8256CCB0, 8244D150,
  82203388, 821C4B00.
- Instrumentados unos y otros para la ronda `deep3`.

## 56. 8258D9F0 (deep3): 8258D5F0 es una espera y 825BFD20 un mosaico (26 dic)

Banco, sombras OFF, 640x360, telefono a 55-56 C: tick 25,3-28,6 ms, 24-25
ticks/2 s. Update `822C1FA8` 53,3 ms por frame.

- `8258D9F0` 7,1 ms x 50 (~2/frame, 355 ms/2 s):
  - `8258D5F0` **3,8 ms** x 50 (190 ms/2 s):
    - `821C4338` 1,9 ms x 125 en total (50 vienen de aqui = 95 ms/2 s) y
      `821C4278` 7.598 llamadas a 0,0.
    - `821C4338` -> `8244EDF8` 1,8 ms x 125 (225 ms/2 s): es un **thunk**
      (`r7=0; b 0x8244ed48`) -> `8244ED48` -> **`NtWaitForMultipleObjectsEx`**
      con timeout infinito (r6=-1). Es una ESPERA a objetos del kernel (los
      trabajadores de la cola del juego), no CPU: ~3,8 ms por frame del hilo
      principal.
    - El otro ~1,9 ms/frame de `8258D5F0` esta en su propio bucle (drena un
      contador global; la rama que llama a `8258D3F8` no se tomo: 8258D3F8
      nunca aparece en el log).
  - `825BFD20` 2,3 ms x 50 (115 ms/2 s; 531 lineas, 0 indirectas):
    `825BF438` 0,2 ms x 301 (60 ms/2 s), `821C4B00` 0,1 ms x 800 (80 ms/2 s),
    `82203388` 1.090x 0,0; `821C8F70` 15.787x y `821C8F08` 13.473x a 0,0;
    el resto (82130528, 8261E890, 8261E810, 825BF040, 8256F958, 8256CCB0) 0,0.
  - `8258B210` 0,9 ms x 50 (45 ms/2 s).

## 57. Memo de RequestRange por epoca: acierta poco y no se demuestra (26 dic)

Idea probada: guardar por hilo las ultimas 16 peticiones (inicio, longitud)
que salieron limpias y devolver `true` sin tomar el candado si no ha cambiado
la validez (contador epoca que suben MakeRangeValid, la invalidacion,
InvalidateAllPages y SetSystemPageBlocksValidWithGpuDataWritten).

Medido en banco (sombras OFF, 640x360): **memo hits 1.258-1.376 por ventana**
frente a ~29.000 peticiones: solo el ~4,5 % acierta, porque la epoca sube
~1.400 veces/s (subidas + fallos) y la vida media de una entrada (~0,7 ms) da
para ~20 peticiones. Adquisiciones 33.029 -> 29.090 (-12 %, confundido con la
escena), espera 147 -> 124 ms/s, draw cpu 563 -> 529 ms/s; tick 34 -> 49 ms y
21-22 ticks/2 s (la escena de esa corrida tenia ~1.825 draws/frame frente a
~1.500). Sin ganancia clara: **revertido** y build reinstalado sin memo.

Lectura: la repeticion exacta de una misma peticion dentro de la misma epoca es
rara; el cuello del candado no se arregla por ahi sino por frecuencia o por
diseno (mover el candado o reducir las peticiones por draw).

## 58. Vueltas de bucle y estado real de GPU/CPU en el banco (26 dic, loops)

- Durante el banco, telefono a 50-51 C: **gpubusy 561.015 / 1.011.987 = 55 %**,
  `gpuclk` 500 MHz (max 676), y `top`: `com.mcla.recomp` 141 % (1,4 de 8
  nucleos), 500 % en idle. Ni la GPU ni la CPU estan saturadas: el frame de
  ~80 ms es una cadena de esperas/latencias (hilo principal 41-44 ms de update
  con 4-6 ms dentro de esperas, mas 36-39 ms de espera render-done).
- Contador de vueltas metido en el bucle `loc_8258D630` de `8258D5F0`
  (`g_loop_hits[9]`, log `d5f0=` en `MCLA_LoopHits`): **0** en todas las
  ventanas — el bucle nunca se ejecuta (el contador global de la cola esta a 0).
  Lo que costaba `8258D5F0` (2,8-3,1 ms) es la espera de `821C4338` ->
  `8244EDF8` -> `NtWaitForMultipleObjectsEx` (1,8-2,1 ms), no un barrido.
- Bucle de busqueda de hueco de `821C4B00` (`loc_821C4B80`, `g_loop_hits[10]`,
  log `l10=`): 2.880-3.120 vueltas por ventana sobre ~760 llamadas = ~4
  entradas por llamada; barato. Sus 0,1 ms x 32/frame vienen de
  `821C4278` (lock con backoff), `823DA950` (memcpy 148 B) y `821C4488`
  (cola + senal), no del barrido.
- `82576978` (13 lineas) llama directo a `821C4338`: 1,0 ms/frame de espera.

## 59. deep4: 826E8EC8 -> 826E5AB8 es otro mosaico (26 dic)

Banco a 49,5-50,2 C: 24-25 ticks/2 s; update 40,8 ms; espera render 38,9 ms.

- `826E8EC8`: 2.213 llamadas x ~0,06 ms = 128,7 ms/2 s (VirtCalls).
  `826E5AB8` (71 lineas) reparte en `826EA968` (491 lineas, 8 indirectas,
  3.918 llamadas), `826E4DB0` (2.213x) y `826F9EA8` (no llega a llamarse en la
  ventana); todos por debajo de 0,05 ms; `82796BA8` 3.184x, `826EDF18` 1.093x,
  `826E94E8` 9.609x, el resto 3.918x a 0,0. El coste de `826E8EC8` queda en su
  cuerpo (373 lineas) y en el mosaico.
- Update por frame a 12 fps: 822C52C8 30 ms (822C7870 14,1: 8258D9F0 11,6
  [8258D5F0 5,6 casi todo espera, 825BFD20 4,2, 8258B210 1,4]; 826D75D8 13,0
  [826E8EC8 5,2, 826ECF58 2,7, 826ED250 1,4]; 822CB350 2,4), 822BF110 3,4,
  821FC588 2,1, 822A43C8 2,0, 821C4B00 3,2 (dentro de 825BFD20).
- Sonda siguiente (deep5): envueltas las funciones del hilo de render
  (82305E38): 82178950, 82178990, 8217C658, 821C3048, 821C91B8, 8218A4E8,
  8217BE78, 8217BDE8, 82179950 — para ver cuanto de la espera render-done es
  trabajo de ese hilo y cuanto es parada.

## 60. El hilo de render: 821C3048 se lleva 68,8 ms por frame (26 dic, deep5)

Banco a 51-53 C, 20-22 ticks/2 s (10-11 fps). Update 49,9 ms; espera render
40,9-45 ms.

- `821C3048` (42.cpp, 129 lineas): **29 llamadas x 68,8 ms (max 150) = 1995
  ms/2 s** = ~1 llamada por frame y es TODO el trabajo del frame del hilo de
  render. Es un despachador generico: switch sobre `[obj+16]` (valores 0..4) y
  `bctr` a `[obj+4]` en 8 ramas (con y sin r3).
- `821C91B8` (38.cpp) es un thunk de `mc_Sleep`: 4.902 llamadas x 0,6 ms =
  2.941 ms/2 s sumados (varios hilos del guest durmiendo; tiempo de pared
  agregado, no CPU).
- `8217C658` 1.647x 0,0 ms; `8218A4E8` 23x 0,0; `8217BE78` 1.710x 0,0;
  `8217BDE8` 9.237x 0,0; `82179950` 1.698x 0,0; `82178950`/`82178990` sin
  llamadas en la ventana.
- Sonda siguiente (deep6): las 8 `bctr` de `821C3048` instrumentadas para ver
  el destino real (el que se lleva los 68,8 ms por frame).

## 61. El destino de 821C3048 es 82131008: el frame de render entero (deep6)

Banco a 54-55 C: 25-26 ticks/2 s; tick 20-26 ms; update 51,1 ms; espera render
20,6 ms.

- `821C3048` 51 llamadas x 38,5 ms en la ventana; la mitad de sus llamadas van
  a **0x82131008**: 26 llamadas x 78,5 ms = **2.041,8 ms/2 s** (46,8 % del
  reparto de VirtCalls). Es TODO el frame de render del hilo de render.
- `82131008` (31.cpp, 142 lineas) reparte en `823043F8`, `82304398`, `82304348`,
  `822C0980`, `822BF208`, `821FC008`, `821C0750` x2 (ya envuelta) y
  `sub_82130000` x2 (ya envuelto). Envueltos todos (y 82131008) para deep7.

## 62. El frame de render se parte en dos: 822C0980 (41,7) y 82304398 (39,9) (deep7)

Banco a 52,6-54 C, 24-25 ticks/2 s, tick 20,8-24,1 ms.

- `82131008`: 24 llamadas x **82,1 ms** (max 153,5) = el frame de render.
  - `822C0980` **41,7 ms** (346 lineas, 24x).
  - `82304398` **39,9 ms** (59 lineas, 24x; se llama al final del frame).
  - `82304348` 0,2 ms; `822BF208` 0,1; `823043F8` 0,0; `sub_82130000` 116.616
    llamadas a 0,0 (bucle del guest); `821C0750` 57x 0,0; `821FC008` sin linea.
- Sonda deep8: callees de los dos y su indirecta.

## 63. deep8: 82304398 -> 821775D8 -> grcDevice_EndFrame; 822C0980 -> 822E6408 (26 dic)

Banco a 55-57 C, 24-25 ticks/2 s, tick 26,6-29,4 ms. `82131008` 82,5 ms.

- `822C0980` 40,6 ms -> **`822E6408` 36,3 ms** (25x); `822C5348` 1,0 ms (96x);
  el resto de callees (82371368, 8236FCE8, 8236F910, 823061D0, 82305A00,
  82304620, 82304610, 823045E0, 822CC8C8, 822CC5E0, 821FD640, 821F7D68,
  8217FFF8, 82189E80) a 0,0.
- `82304398` 41,9 ms -> su `bctrl` (vtable+20) va a **0x821775D8** (24x,
  41,9 ms/frame; antes del bctrl: 82189E80 41.153x, 8217F768 36.662x,
  822F24B0 75x, todos 0,0). `821775D8` (0.cpp, 133 lineas) es un bucle de
  timebase (`mftb` hasta que la parte baja no sea 0) y termina en
  **`grcDevice_EndFrame`** (0x8217B7B0, 40.cpp, 528 lineas) — el cierre de
  frame del guest (nombre de simbolo conocido).
- Sonda deep9: `grcDevice_EndFrame` + sus 11 callees y su unica indirecta
  (vtable+72 de un objeto +4).

## 64. deep10: 822E6408 (41,5 ms) es cuerpo propio o sus 5 indirectas (26 dic)

Banco a 53,6-54,3 C, 24-25 ticks/2 s. `822E6408` (79.cpp, 750 lineas, 5
indirectas, 52 gotos): **41,5 ms** por llamada. Envueltos sus callees:

- 82612348 49x, 822F0F38 24x, 8241E428 73x, 822E60E0 24x (285 lineas: llama a
  8217F768 x14, 82189E20 x2, 82189EE0, 82177DF0), 8218AEF8 24.875x,
  82189E20 3.100x, 82177DF0 192x, 8217F768 38.120x — **todos por debajo de
  0,05 ms** (el log redondea a 0,1). El coste esta en su propio cuerpo o en sus
  5 indirectas.
- `grcDevice_EndFrame`: el bucle `loc_8217B89C` (slot 11) da 480 vueltas por
  ventana / 24 llamadas = **20 por frame** — bucle pequeno; las ~1.900
  llamadas/frame de 82415DC8 y ~1.700 de 82410F88 vienen de otros llamadores.
- Sonda deep11: log con 3 decimales (`avg=%.3f`) para deshacer el redondeo,
  las 5 indirectas de 822E6408 instrumentadas y sus 7 callees restantes
  (8241CB08, 8241C7C0, 822F7570, 822F7550, 822E5ED8, 822E55D0, 8217C088).

## 65. deep11: 822E6408 -> virtuales 822DABE8 (21 ms/frame) y 8230F8E0 (4,3 ms) (26 dic)

Banco a 52,9-54,3 C, 24-25 ticks/2 s. `822E6408` 40,6 ms.

- Con 3 decimales sus callees siguen siendo diminutos: 8218AEF8 23.705x 0,000;
  8217F768 36.414x 0,001; 8217C088 8.006x 0,001; 8217C658 1.881x 0,003;
  822E55D0 821x 0,016 (13 ms/2 s); 822E5ED8 24x 0,056; 822E60E0 24x 0,034;
  822F7570 753x 0,000; 822F7550 818x 0,000; 82612348 49x 0,005; 822F0F38 24x
  0,005; 8241E428 75x 0,001; 82177DF0 192x 0,000. Suma ~3 ms/frame.
- Las 5 indirectas de 822E6408 (216 llamadas en total): **0x822DABE8** 216x
  **506,1 ms/2 s** (2,34 ms x 9/frame = **21 ms/frame**) y **0x8230F8E0** 24x
  **104,2 ms/2 s** (4,3 ms/frame).
- `822DABE8` (66.cpp, 47 lineas) llama a `822D5468` y `822DAAC8`;
  `8230F8E0` (117.cpp, 646 lineas) llama a 823112C0 x3, 8218AEF8 x3,
  8217FED0 x3, 82311450 x2, 8230F3A0 x2, 8230AC20 x2, 822F3BA8 x2,
  821CE490 x2, 8230F608, 822F1678, 822F1098, 8217F768 x6.
- Envueltos todos para deep12.

## 66. deep12: 822DABE8 -> 822D5468 (1,90 ms) y 8230F8E0 -> 8230F3A0 (0,08 ms) (26 dic)

Banco a 54,6-55,7 C, 24-25 ticks/2 s. `822E6408` 31,0 ms (con el telefono caliente
baja; la cifra de referencia es la de deep11).

- `822DABE8` 217x **1,938 ms**; `822D5468` 217x **1,897 ms** (casi todo);
  `822DAAC8` 2.659x 0,103 ms (=274 ms/2 s, lo llama tambien 822D8E50).
- `8230F8E0` 25x **4,337 ms**; callees: `8230F3A0` 1.325x 0,080 ms (=106 ms/2 s),
  82311450 1.428x 0,004; 823112C0 1.660x 0,000; 8217FED0 11.798x 0,000;
  822F3BA8 25x 0,003; 82205248 8.787x 0,001; el resto sin linea (no llamados).
- `822D5468` (103.cpp, 76 lineas) -> 82205248 (0,001 ms) y `822D9078`
  (7 lineas, thunk) -> `822D8E50` (59.cpp, 177 lineas) -> 822F10D0 x2,
  82190890 x2, 822DAAC8, 822D87B8, 822D66E8, 8218F8D0.
- `8230F3A0` (60.cpp, 381 lineas) -> 823DBF10 x4, 8230E598, 8230CF50,
  8230BAF0, 8230AFC8, 8230AF18, 822E5B30, 8218AEF8.
- Envueltos para deep13.

## 67. deep13: la rama 822DABE8 va a 822D87B8 (19 ms/frame) y 8230F8E0 a 8230E598 (14 ms) (26 dic)

Banco a 55 C, 24-25 ticks/2 s. `822E6408` 36,6 ms.

- `822DABE8` 216x **2,714 ms** (=24,4 ms/frame) -> `822D5468` 209x 2,702 ->
  `822D9078` 186x 3,034 -> `822D8E50` 186x 3,032. Sus callees:
  **`822D87B8` 2.834x 0,161 ms (=456 ms/2 s = 19 ms/frame)**,
  822DAAC8 2.768x 0,150 (=415 ms/2 s, compartido con otras ramas),
  8218F8D0 1.083x 0,015; 82190890 9.438x 0,000; 822D66E8 186x 0,001;
  822F10D0 28.336x 0,000.
- `822D87B8` (89.cpp, 597 lineas, 45 gotos) -> 822E5AD0 x2, 822E62C0,
  822E59E8, 822D8350, 82205248, 82190BD8, 82187BE0 x2, 82187BF0, 8217F768 x2.
- `8230F8E0` 24x 4,041 -> **`8230E598` 20.064x 0,017 ms (=341 ms/2 s =
  14 ms/frame)** (65.cpp, 457 lineas -> 8230E880, 8230D2C0, 8230B190),
  `8230F3A0` 1.272x 0,077 (=98 ms/2 s = 4 ms/frame) -> 823DBF10 x4,
  8230CF50 1.176x 0,007, 8230BAF0 1.824x 0,012, 8230AFC8 3.216x 0,000,
  8230AF18 1.824x 0,015, 822E5B30 1.295x 0,000.
- Faltan por abrir: el cuerpo de `822D87B8` (597 lineas) y el de `8230E598`
  (457) — sus callees directos aun no estan envueltos.

## 68. deep14: 822D87B8 -> 822D8350 y 8230E598 -> 8230E880 (26 dic)

Banco a 52,6-54,6 C, 21-24 ticks/2 s. `822E6408` 50,0 ms (con el telefono
alternando; usar como referencia las medias de cada funcion).

- `822D87B8` 2.015x 0,213 ms (=429 ms/2 s): **`822D8350` 1.204x 0,347 ms
  (=418 ms/2 s = 17 ms/frame)** lo copa; 82190BD8 3.569x 0,029 (=103 ms/2 s);
  82187BE0 5.564x 0,000; 8217C088 5.797x 0,001; 822E5AD0 42x 0,002; 822E62C0
  27x 0,004; 822E59E8 27x 0,005; 82187BF0 2.266x 0,000.
- `8230E598` 15.708x 0,021 ms (=330 ms/2 s): **`8230E880` 4.242x 0,069 ms
  (=293 ms/2 s = 12 ms/frame)** lo copa; 8230D2C0 294x 0,119; 8230B190
  5.124x 0,000. `8230E880` (76 lineas) llama a `8230E598` (recursion) y a
  `8230BF50`.
- `822D8350` (656 lineas): 822D7338 x7, 82190890 x7, 82190870 x4, 822F7338 x3,
  822D69F0 x3, 8233A5A0 x2, 823112C0 x2, 822F74F0 x2, 822F3918 x2, 822F10D0 x2,
  82190880 x2, 8218F8D0 x2, 822F7480, 822DACF0, 822DACC8, 822DAAC8, 821908A8,
  sub_82130000.
- Envueltos para deep15.

## 69. deep15: 822D8350 sin bucles y 8230E598<->8230E880 es recursion (26 dic)

Banco a 55-55,7 C, 24-25 ticks/2 s.

- `822D8350` 1.589x 0,277 ms (=440 ms/2 s = 18 ms/frame). **No tiene ningun
  bucle** (656 lineas rectas). Callees: `822D7338` 2.670x 0,046 (=123 ms/2 s =
  5 ms/frame), 822F3918 1.016x 0,008, 822F74F0 816x 0,005, 822F7480 3.487x
  0,000, 8233A5A0 1.312x 0,001, 822F7338 865x 0,001, 822D69F0 5.220x 0,000,
  82190870 2.281x 0,000, 82190880 4.092x 0,000, 821908A8 3.520x 0,000. Los
  ~12 ms/frame restantes estan en su propio cuerpo.
- `8230E598` 20.064x 0,019 (=381 ms/2 s): `8230E880` 5.496x 0,062 (=341 ms/2 s
  = 14 ms/frame); `8230E880` llama a `8230E598` (recursion) y a `8230BF50`
  5.496x 0,001. La recursion es la iteracion: ~836 visitas/frame x 0,02 ms.
- `822D87B8` 2.956x 0,154 (=455 ms/2 s = 19 ms/frame) confirma la cadena.

Lectura: en el guest no queda un bucle gordo que contar — son funciones de
estado grandes llamadas muchas veces (rectas) y una recursion. El otro bloque
(grcDevice_EndFrame, 48 ms/frame) sigue sin abrir: miles de llamadas D3D
(82415DC8 / 82410F88) repartidas.

## 70. grcDevice_EndFrame = D3DDevice_Swap -> BlockOnFence -> sondeo de la valla (26 dic, deep16)

Banco a 58,4 C (caliente), 23 ticks/2 s; tick 28,5-33,5 ms.

- `grcDevice_EndFrame` 39,07 ms (23x) y **`D3DDevice_Swap` 39,04 ms (23x)** →
  Swap es todo el cierre de frame.
- `D3DDevice_Swap` (848 lineas) llama a: 823DA950 x4 (0,002), KickCommandBuffer
  x3 (94x 0,008), 824294E0, 8242EAB0 0,001, 8242C570 0,002, 8242C540,
  8242A6E8 0,001, 824296E8 0,015, 82426360, `__imp__VdSwap`, 82412928,
  D3DDevice_BlockOnFence.
- **`D3DDevice_BlockOnFence` 316x 3,328 ms (max 116,91)** = 13,7 llamadas/frame
  → ~45 ms/frame. Llama a `82412F98` **86.412x 0,010 ms** (=3.757/frame; 273
  por BlockOnFence), 82412ED0 23x 0,004, 82412EA0 23x 0,001.
- `82412F98` (115.cpp, 123 lineas) es el sondeo: `Patch_FenceSpinThrottle()`
  (que ya hace yield y sleep de 200 µs), lee `[dev+10896]->[0]` (valor de
  valla), 8244FEC8 (devuelve `[r13+256]+332`), y si pasaron >=5000 →
  82425C18; devuelve 1 cuando la valla llego.
- `D3DDevice_BlockUntilIdle` 0 llamadas (rama no tomada); `D3DDevice_Resolve`
  930x 0,008; WriteRegisterBlock 28.330x 0,000; SubmitCommandBuffer 94x 0,002;
  RingBufferAlloc 3.455x 0,000; BlockOnFenceGlobal y BlockUntilNotBusy sin
  llamadas.
- GPU en la misma ventana: draw cpu 471 ms/s; lock+scan 153 ms/s (wait 123 ms/s
  en 33.613 adquisiciones, 3,7 µs); upload 95 ms/s (barrera 87); draw: prim 129,
  vfetch 136, bindings 54, tex 42; gpubusy ~55 %.

**Lectura**: el hilo de render emite (~41 ms) y luego espera a que el worker de
GPU vacie el anillo (~39-45 ms en el sondeo de valla). Las dos fases estan
serializadas: frame ~82 ms con la GPU al 55 %. Palancas: bajar el draw cpu del
worker (lock+scan ~13 ms/frame, upload ~8 ms/frame, prim/vfetch) o solapar
emision y GPU.

## 71. Draw cpu del worker: ruta rapida sin candado en RequestRanges (26 dic, deep17)

De los 471-531 ms/s de `draw cpu` del worker, la mayor parte se iba en
`RequestRanges`: 33.000 adquisiciones/s del `global_critical_region_` con espera
~127 ms/s (~11 ms/frame) y scan 177 ms/s, cuando solo ~1.100 llamadas/s hacian
subida.

Cambio en `rexglue-sdk/src/graphics/shared_memory.cpp` (`RequestRanges`): ruta
rapida antes del candado — un `atomic_thread_fence(acquire)`, y si no hay
paginas calientes y todos los bits de valido de los rangos fusionados estan
puestos (`__atomic_load_n` relajadas), no hay nada que subir → `return true` sin
candado ni scan. Contadores `g_sm_fast_ok`/`g_sm_fast_slow` + log
`GPU sm fast: X sin candado / Y con candado`.

Medido (mediana de ~20 ventanas; deep17 a 52,9-54 C, deep16 a 58,4):
- `GPU sm fast`: **32.033 sin candado / 829 con candado** (97,5 % ruta rapida).
- adquisiciones 32.803 → **829/s**; espera 127 → **26 ms/s**; scan 177 → 42 ms/s.
- `vfetch` 145 → 68 ms/s; `prim` 147 → 132; **`draw cpu` 531 → 455 ms/s**
  (por frame 48,3 → 39,6 ms).
- frame (2000/ticks) 90,9 → 87,0 ms; ticks 22 → 23 por ventana (+4,5 %).
- subidas 1.093 → 753-829/s; invalidaciones ~807/s.
- lo que queda del request: **upload ~135 ms/s, casi todo EPMC (~127)**.
- Escena verificada en la captura (coche, calle, HUD): sin artefactos.

## 72. EPMC desglosado: un mprotect por subida (~100 us) (26 dic, deep19/20)

Marcas nuevas: en `xmemory.cpp` (`EnableAccessCallbacks`: calls, paginas, wait, loop,
protect + Protect calls + origen) y en `command_processor.cpp` (`GPU epmc ... | src
upload X prim Y mrv Z`) mas el desglose `GPU bind cpu` (sysconst, consts, imginfo,
writes+upd, bind).

deep19 (55 C): 3.246-4.317 llamadas/s, 150k-1,2M paginas/s, wait 14-41 ms/s, loop
2-6, protect 55-85 ms/s en 664-954 Protect (58-97 us cada uno).

deep20 (53,6 C), con origen: llamadas ~3.945/s = 3 heaps x (upload 831 + mrv 480);
`prim 0` (la cache de primitivas acierta siempre). **Protect: 836/s, 93 ms/s,
~110 us cada uno, y 836 == upload 831 → un mprotect por subida.** loop 2,8 ms/s,
wait 8,5 ms/s. Las llamadas de `MakeRangeValid(watch_after=true)` (~480/s) no
protegen (paginas ya vigiladas).

Lectura: el coste de EPMC es esencialmente `mprotect` (volver a vigilar en RO) una
vez por subida (~800-830/s). Palancas sin tocar: reducir ciclos de subida
(paginas calientes, hoy `shared_memory_hot_page_faults=0` y la ruta rapida
aborta con cualquier pagina caliente por `AnyPageHot` global) o agrupar mprotects.

Deep20 de referencia para bindings: draw cpu 452 ms/s; bindings 80 ms/s
(sysconst 5,8 / consts 15,9 / imginfo 5,0 / writes+upd 45,4 / bind 3,8).

## 73. Bindings: reutilizar los descriptor sets de texturas si no cambian (deep21)

`UpdateBindings` reescribia cada draw los descriptor sets de texturas/samplers
(«writes+upd» 45 ms/s, el 57 % de la fase bindings): la marca de validez se
borraba siempre (TODO de Triang3l). Cambio: se rellenan siempre los
`VkDescriptorImageInfo` (con `memset` para comparar bytes estables y
`last_texture_set_counts_` para exigir el mismo par texturas/samplers) y si
coinciden con lo escrito en este frame (`values_up_to_date` con el bit puesto)
se conserva el set y su enlace sin `vkUpdateDescriptorSets`. `tex sets writes X
reuse Y` en `GPU bind cpu`.

Medido (deep21 a 56,3 C vs deep20 a 53,6 C): reuse 9.227 de 21.152 set-writes
por ventana (44 %); `writes+upd` 45,4 → **38,9 ms/s**; `bindings` 80 → 76;
`draw cpu` 452 → 425 ms/s; ticks 23 (igual). Captura sin artefactos.
El resto de la fase: consts 15,8 (uniform buffers), imginfo 6,9, sysconst 5,8,
bind 3,2.

## 74. Cache multi-entrada de descriptor sets: sin ganancia, revertida (deep22)

Prueba: cache de 8 entradas por escenario (vertex/pixel) con el contenido de
cada set escrito en el frame; si el contenido coincide con cualquier entrada se
reutiliza su set (y se re-enlaza si hace falta). Medido: reuso 44 → 50 %
(9.657 de 19.457), escrituras 11.925 → 9.800, pero `writes+upd` 38,9 → 41,5 y
`bindings` 76 → 79 ms/s (draw cpu 425 en ambos). Las texturas cambian casi en
cada draw: +6 puntos de reuso no compensan el coste de la comparacion y de las
asignaciones en cada escritura. **Revertido** (se conserva la reutilizacion
simple de 1 set de la seccion 73).

## 75. Ruta de upload: validez en bloque (un solo candado) — sin ganancia, revertida (deep23)

Cambio probado: `MakeRangesValidForUpload` en `SharedMemory` marca todos los
rangos subidos como validos y no-GPU-written bajo **una** adquisicion del
candado global, antes de los memcpy (antes: `MakeRangeValid` con candado por
rango). Medido deep23 (54-55 C) vs deep21 (56 C): fase `memcpy` 8 → 9 ms/s
(ruido), espera del candado 23,9 → 27,6 ms/s (680 vs 876 adquisiciones),
protect 77 → 101 ms/s (699 vs 876 Protect, 145 vs 88 us cada uno: dispersion del
mprotect), upload 114 → 140, draw cpu 425 → 462. El candado por rango no era el
coste: el memcpy real son ~2 us por pagina de 4 KB y lo que queda en upload es
el mprotect de EPMC. **Revertido**; estado del telefono = build de deep21
(SDK 3a951ef).

Resumen de la ruta de upload (banco): request cpu ~155-180 ms/s = lock+scan
~40 (espera ~25) + upload ~115-140, y el upload es **EPMC ~77-101 (un mprotect
por subida, 88-145 us) + memcpy 8-9 + submit 1**; ~700-880 subidas/s de 1
pagina. Sin cambiar la semantica de vigilancia (mprotect al subir + fault al
escribir el guest), no queda palanca barata ahi.

## 76. Ruta de upload: pagina de validez de 64 KB (cvar shared_memory_page_size_log2) — gana (deep24/25 vs 21/26)

La ruta de upload es un mprotect por subida (~900-1.000/s, 90-130 us cada uno) +
memcpy. Idea: si la unidad de validez/vigilancia es mayor que la pagina del host
(4 KB), cada fallo/invalidacion/mprotect cubre un bloque entero (16 paginas de
4 KB): sube el memcpy por subida pero se juntan fallos y protecciones vecinas.

Cambio: cvar `shared_memory_page_size_log2` (0 = pagina del host; se aplica solo
si es mayor, tope 20), leida en el constructor de `SharedMemory`. Todo el
codigo usa el accesorio `page_size_log2()` (vulkan/d3d12 shared memory, watchers,
texturas), sin asunciones de 4 KB.

Medido en banco (medianas de ~40 ventanas):
- con 16 (64 KB): deep24 (49,5-51,2 C) y deep25 (50,6-52,6 C) → **draw cpu 393
  y 388 ms/s**; protect **36,9 y 36,4 ms/s (~900-1.000 Protect, 36-38 us c/u)**;
  upload 91/95; memcpy 26/27 (64 KB/subida, 50-60 MB/s); lock+scan 24/25; lock
  wait 13; prim 91/87; vfetch 42/42.
- base 4 KB: deep21 (56,3 C) draw cpu 425, protect 77 (88 us/u), upload 114;
  deep26 (54-55 C) draw cpu 455, protect 91 (130 us/u), upload 126, lock+scan
  43, wait 28.
- ticks: 23/23 vs 23/23,5/24,5 — sin cambio claro (el frame lo marca el guest).
- Captura de deep24 correcta (sin artefactos).
- Ojo: el protect por llamada baja de 88-130 us a 36-38 us (no es solo
  temperatura) y el memcpy sube 10 → 27 ms/s. Se activa con
  `cvar_overrides: ["shared_memory_page_size_log2=16"]`.

## 77. Barrido de granularidad de pagina (12-16): optimo 16 KB (14) — deep24-31

Barrido en banco (medianas de ~40 ventanas; temp 50-56 C; 1-2 rondas por valor):

| log2 | pagina | draw cpu (ms/s) | protect (ms/s, us/u) | upload (memcpy) | ticks |
|---|---|---|---|---|---|
| 12 (host) | 4 KB | 425-455 (5 rondas) | 77-91 (88-130) | 114-126 (8-10) | 23-24,5 |
| 13 | 8 KB | 330,9 (56 C) | 38,8 (853; 45,5) | 57 (3) | 25 |
| **14** | **16 KB** | **293,0 / 294,8** | **34-38 (689-743; 50-52)** | **55-64 (5-7)** | **25 (26 en 6 ventanas)** |
| 15 | 32 KB | 321,2 / 323,4 | 32 (863-876; 37) | 66-68 (12-13) | 24 |
| 16 | 64 KB | 388,3 / 393,0 | 36,4-36,9 (925-1000; 36-38) | 91-95 (26-27) | 23 |

Lectura: con 4 KB el coste es el mprotect de cada subida (88-130 us); con
paginas mayores baja a 37-52 us. A partir de 32-64 KB el memcpy y el trafico
subido por subida (32-64 KB, 50-60 MB/s) pasan factura y el draw cpu vuelve a
subir. **Optimo 16 KB (log2 14)**: draw cpu ~-35 % frente a 4 KB y ticks 25
frente a 23-24,5. Capturas de deep24 (64 KB), deep27 (32 KB) y deep29 (16 KB)
correctas. Ademas, con 14 el `lock+scan` baja a 17-19 ms/s y la espera del
candado a ~10 (base 24-28). El default del cvar pasa a **14** (0 o 12 =
pagina del host); verificado con deep32 sin override.

## 78. Push descriptors (VK_KHR_push_descriptor): el driver Adreno 710 revienta — revertido

Sonda al crear el device: `Adreno (TM) 710`: `VK_KHR_push_descriptor=true`,
`VK_EXT_descriptor_buffer=false`, `maxPushDescriptors=32` (extensiones del
dispositivo: 89).

Se implemento la ruta completa: extension pedida y `vkCmdPushDescriptorSetKHR`
cargado (device.h + `functions/device_khr_push_descriptor.inc`), layouts de
texturas con `VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR`, nuevo
comando `kVkPushDescriptorSetKHR` en el DeferredCommandBuffer (copia profunda de
los writes + buffer reutilizado en Execute), y en `UpdateBindings` un
`PushTextureBindings` por escenario (sin set transitorio ni
`vkUpdateDescriptorSets`; el push enlaza el set a la vez, los bits de
valido/enlazado se marcan juntos). Tambien se anadio el vaciado de bits de
enlazado cuando cambia el pipeline layout (`descriptor_sets_kept`).

Resultado: el juego arranca, el menu funciona, pero al cargar el mundo el
proceso muere con SIGSEGV **dentro del driver**:
`qglinternal::vkCmdPushDescriptorSetKHR` (stack de libsigchain, App SIGSEGV).
Probado y descartado:
- dstSet = handle valido en vez de VK_NULL_HANDLE: igual.
- Una escritura por binding (descriptorCount=1) en vez de una por tipo: igual.
- Limitar a <=6 descriptores por push (layouts de mas quedan sin push): aguanta
  mas (la muerte pasa de ~12 s a ~80 s tras START) pero vuelve a caer en el
  driver; con 12 descriptores (8 texturas + 4 samplers) cae a la primera.
Conclusion: es un fallo del driver Adreno 710 en push descriptors, no de la
puesta en marcha; **revertida** la ruta (command_processor/deferred back to
b0a7dbb) y se conserva solo la sonda informativa. Verificado que tras el revert
la carga del mundo termina y entra en el mundo (9954 draws/s de 9954).

## 79. Envio intermedio de submission (`vulkan_mid_frame_submit_us`): hipotesis y estado (27 dic, deep39)

**Que se midio antes de tocar nada.** El log de `submits` dice que el frame
entero viaja en **una sola submission**: 25 subidas/s a 12,5 ticks/s (deep32,
dos por frame) y 10,5/s a 5,5 ticks/s (27 dic, una por frame). Como el trabajo
de Vulkan no llega a la GPU hasta `vkQueueSubmit` (que ocurre al cerrar la
submission, en `D3DDevice_Swap`), la GPU se queda quieta durante toda la fase de
emision del guest (~41 ms) y luego el hilo de render espera la valla (~39-45 ms);
con `gpubusy` al 55 % y la CPU a 1,4/8, el frame es serializacion, no saturacion.

**Cambio (cvar, sin tocar la ruta por defecto).**
`vulkan_mid_frame_submit_us` (default **0** = comportamiento de siempre) en
`rexglue-sdk/src/graphics/vulkan/command_processor.cpp`: al principio de
`IssueDraw`, si han pasado N us desde el ultimo cierre y
`CanEndSubmissionImmediately()`, se cierra la submission con `EndSubmission(false)`
(el frame sigue abierto) y se reabre con `BeginSubmission(true)`. Contadores
nuevos en la linea `GPU rate`: `envios intermedios N/s de M/s intentos` (M cuenta
tambien los que no se pudieron cerrar por scratch/pipeline en curso).

**Que se espera.** Que la GPU empiece con lo ya traducido mientras la CPU sigue
emitiendo: el frame pasaria de (emision + espera) a max(emision, GPU) + cola, y
la espera de la valla bajaría. Si los `intentos/s` salen a 0, la palanca no
existe (no hay submission abierta en el punto de comprobacion) y se revierte.

**Estado.** Implementado, compilado (`librexgpu-xenos.so` con la cadena nueva
verificada con `strings`) y **medido (27 dic, 22:11-22:21, banco estacionario
tras reiniciar el telefono)**:

| corrida | cvar | ventanas | ticks/2 s | tick | draws/s | draw cpu | submits/s | envios intermedios/s |
|---|---|---|---|---|---|---|---|---|
| `ms0` (control) | 0 | 11 | **23** | **45-47 ms** | 21.000 | 330-370 ms/s | 25 | 0 |
| `ms6` | 6.000 us | 11 | **23-24** | **45-52 ms** | 18.300 | **738 ms/s** | 111 | 86 (100 % de intentos) |
| `ms20` | 20.000 us | 12 | 20 | 62 ms | 15.100 | 636 ms/s | 45 | 25 |

**Resultado: no gana, y cuesta.** El troceo funciona (los `intentos` salen al
100 %; el frame pasa de 1 a ~9 submissions), pero:
- El frame **no baja**: mismo tick (45-52 ms) con 6 ms de umbral y peor (62 ms,
  20 ticks/2 s) con 20 ms.
- El `draw cpu` del hilo de comandos **se dobla** (350 → 738 ms/s): cada
  `EndSubmission`/`BeginSubmission` intermedio cierra el pase de render, rehace
  las barreras y vuelve a emitir el estado dinamico (`BeginSubmission` marca
  viewport/scissor/descriptores como sucios), asi que el coste fijo se multiplica
  por el numero de cierres. Con 20 ms de umbral baja a 636 ms/s y sigue sin ganar.
- Lectura: la espera de la valla **no es tiempo de empaquetado**, es la cadena
  *traduccion del worker + GPU*; adelantar la submission no adelanta el final
  porque el grueso del trabajo del frame sigue llegando a la GPU en la ultima
  submission. El reparto de draws/frame entre las submissions seria la siguiente
  cosa que medir si alguien quiere insistir por aqui.

La cvar se queda con **default 0** (ruta de siempre) como instrumento: los
contadores `submits`/`envios intermedios` de la linea `GPU rate` son utiles para
ver la granularidad real del frame en cualquier corrida futura.

**Aviso de estado del telefono (27 dic).** Con el telefono recien reiniciado
(`ms0`, 22:14) el banco vuelve a su estado sano: 23 ticks/2 s, tick 45-47 ms,
~21.000 draws/s, 330-370 ms/s de draw cpu y reloj 100 %, contra los 5,5 ticks/s,
tick 120 ms y 35,7 us/draw de la corrida de las 21:35 (misma escena, MemFree
~125 MB con 1,1 GB de swap, 4 dias y 21 h de uptime). **Reiniciar el telefono,
pues, si recupera el rendimiento** — pero se pierde el ADB: tras el reinicio el
movil no volvio a enumerar en USB hasta que se desperto la pantalla y se
desbloqueo (`input keyevent 224` + `82`), y hubo una corrida perdida con la
pantalla apagada (0 ventanas, captura en negro). Antes de lanzar el banco:
`adb shell svc power stayon true`.

## 80. Tormenta de pases de render: ~115 por frame, y media subida de textura es repetida (27 dic, tx1)

Corrida `tx1` (banco estacionario, telefono sano tras el reinicio, 46-47 C, 22
ticks/2 s = 11 fps, tick 47-48 ms, 16.721 draws host/s, 294 ms/s de draw cpu):

| contador | por segundo | por frame (~11 fps) |
|---|---|---|
| pases abiertos / cerrados | 1.262 / 1.262 (1,00 cierres por pase) | ~115 |
| cierres por barrera / por render targets | 862 / 389 | 78 / 35 |
| subidas de textura via compute (`tex_b`, site 4) | ~660 | 60 |
| copia buffer->imagen de textura (`tex_d`, site 6) | ~510 | 46 |
| resolves (site 7) | ~420 | 38 |
| volcados de EDRAM (site 9) | ~440 | 40 |
| barreras: solo buffers / imagen RT / otra imagen | 1.747 / 510 / 1.144 | — |

**Los pases se abren y cierran uno a uno** (1,00 cierres por pase) y con solo
~12,8 draws host por pase: el frame esta troceado por las subidas de textura
(106/frame), los resolves (38) y los volcados (40). En un Adreno (GPU de
mosaicos) cada cierre de pase es guardar y recargar tiles, asi que este es el
sospechoso principal del ~50 % del frame que se va en GPU.

**Instrumentado y medido (contador nuevo `GPU texturas`):** ~500 subidas/s de
~230 **direcciones distintas**/s, es decir **~54 % de las subidas repiten una
direccion ya subida en el mismo segundo**. Hay por tanto dos vias:
1. Menos subidas: ver que invalida esas texturas dos veces por segundo (si es
   la invalidacion por pagina de memoria compartida o una re-subida del guest) y
   afinar la invalidacion.
2. Menos cierres con las mismas subidas: agruparlas y cerrar el pase una vez por
   tanda. Ojo: las subidas por compute (`vkCmdDispatch`) y los resolves **no**
   pueden ejecutarse dentro de un pase (ni con dynamic rendering), asi que la
   unica via es reducir el *numero* de operaciones o de cierres, no moverlas
   dentro del pase. Como el 100 % de los cierres deja un pase abierto detras, el
   techo de esta via es pasar de ~115 pases/frame a un puñado.

Los contadores `GPU pases`, `GPU barreras`, `GPU cierres por origen` y
`GPU texturas` (nuevo) quedan en el log para seguir esta linea.


## 81. Invalidacion de texturas: los watches saltaban por pagina de 16 KB aunque la escritura pisara otros bytes (28 dic)

Punto de partida (tx1): ~500 subidas de textura/s sobre ~230 direcciones
distintas/s, con 426 resolves/s y ~800-1150 invalidaciones por escritura de la
CPU/s. Las texturas se marcan obsoletas por watches de `SharedMemory`: cada
`Texture` vigila su rango base y el de mips (`WatchMemoryRange`), y
`TextureCache::WatchCallback` lo pasa a obsoleto cuando salta el watch.

**Lo que marcaba de mas.** `FireWatches` comparaba rangos de *pagina* (16 KB con
`shared_memory_page_size_log2=14`), no de bytes: una escritura de 4 KB del guest
invalidaba toda textura que compartiera esa pagina de 16 KB aunque sus bytes
cayeran fuera de lo escrito. Con ~826 invalidaciones/s de ~4 KB de media
(`GPU invalidaciones: 3.2 MB/s / 826`), es hasta 4x de pagina por escritura. Lo
mismo en los resolves: `RangeWrittenByGpu(start, length)` conoce los bytes
exactos que escribe y se perdian al redondear a pagina.

**Cambio.**
- `WatchRange` guarda `range_start`/`range_end` (bytes exactos del rango
  vigilado, que ya son los que lee la carga: `level_data_extent_bytes` /
  `mips_total_extent_bytes`).
- `FireWatches(address_first, address_last, ...)` recibe bytes inclusivos; el
  watch por rango solo salta si los bytes se solapan
  (`address_first <= range_end && address_last >= range_start`). Los watches
  globales siguen recibiendo los limites alineados a pagina, como antes.
- Llamadas: `RangeWrittenByGpu` pasa los bytes exactos que escribe; la
  invalidacion por fallo de escritura del guest pasa la interseccion de lo
  escrito (`physical_address_start..last`, 4 KB) con las paginas invalidadas
  (16 KB, ya ensanchadas por la logica de siempre); `ClearCache`/`ShutdownCommon`
  pasan el buffer entero.
- Cvar `shared_memory_watch_exact_bytes` (1 por defecto; 0 = comparacion por
  pagina de antes, para el A/B).

**Contadores nuevos (linea `GPU watches`):** `P paginas / B bytes | texturas
obsoletas: G por GPU / C por CPU`. `P` es lo que saltaba con la comparacion
vieja y `B` lo que salta con la nueva: `P - B` es lo que se deja de marcar. `G`
(resolve/volcado) y `C` (escritura del guest) dicen de que lado viene la
invalidacion, que es lo que decidira si la palanca es esta o el agrupamiento de
pases.

**Estado.** Compilado (`librexgpu-xenos.so` con `GPU watches` y la cvar en
`strings`), APK debug construido y verificado con `unzip -p ... | strings`. Falta
la corrida: la maquina se reinicio a las 12:55 y quedo en la pantalla de inicio
de sesion de lightdm, asi que el ACL de udev del nodo USB del movil quedo para
`lightdm` y `adb devices` no lista el telefono (no es el movil: `lsusb` lo ve,
22b8:2e81 con interfaz ADB 255/66). Hay que iniciar sesion en la pantalla fisica
o reconectar el cable con la sesion de jhon activa.
## 82. Watches en bytes exactos: gana, pero solo quita el 20 % de las subidas (28 dic)

A/B del §81 en el banco estacionario, mismo punto de aparicion (vista del muro
con el cartel en las tres), `shared_memory_watch_exact_bytes` 0 (control) contra
1 (nuevo). Medianas de las ventanas de cada corrida (12 ventanas):

| corrida | cvar | temp | tick ms | draws/frame | pases/s | draw cpu ms/s | subidas tex/s | dir. distintas/s | tex_b | tex_d | obsoletas GPU/CPU |
|---|---|---|---|---|---|---|---|---|---|---|---|
| ex0m | 0 | 41-42 | 32.3 | 1537 | 1522 | 384.6 | 560 | 230 | 694 | 560 | 550 / 34 |
| ex0m2 | 0 | 46-47 | 34.3 | 1533 | 1466 | 379.5 | 546 | 223 | 675 | 546 | 533 / 32 |
| ex1m2 | 1 | 48.5-49.2 | 31.3 | 1527 | 1438 | 383.5 | 439 | 153 | 487 | 439 | 452 / 0 |

Lectura:
- **La comparacion por bytes poda el 20 % de las invalidaciones de textura**
  (565 -> 452/s), y **todas las que venian de escritura de la CPU eran falsas**
  (32-34/s -> 0). Subidas 546 -> 439/s, direcciones distintas 223 -> 153/s,
  `tex_b` 675 -> 487 y `tex_d` 546 -> 439.
- En el frame, ganancia pequena: tick 34.3 -> 31.3 ms (contra los 32.3 de ex0m,
  con 6-7 grados mas aqui), pases 1466 -> 1438, `draw cpu` igual (383 vs 379),
  25 ticks/2 s en vez de 24. Sin artefactos en la captura.
- Lo que queda ya no es invalidacion falsa: 452 disparos/s frente a ~472
  resolves/s es aproximadamente un disparo por resolve (el resolve escribe de
  verdad en la memoria de la textura y hay que releerla). Para bajar de ahi ya
  haria falta actualizacion parcial de textura o agrupar los cierres de pase.
- `GPU watches` con la cvar en 1: ~950 coincidencias de pagina contra ~452 de
  byte, porque ahora los watches sobreviven a escrituras que no los pisan y se
  vuelven a comprobar.
- **Trampa del banco: la vista tarda ~1 min en asentarse tras cargar el mundo.**
  La primera corrida con cvar 1 (ex1m, muestra tomada 10-20 s despues de
  `world_ready`) salio con otra camara y 1340 draws/frame (contra 1530); repetida
  con ~70 s de margen (ex1m2) coincidio con el control. Esperar un minuto en el
  mundo antes de la ventana.
- **El arranque en frio tras reiniciar el movil** (bateria a 20 C, CPU baja,
  `loadavg` ~4.6) alarga la carga del mundo a ~2,5 min y ademas hace que el
  criterio `world_ready` de `run_bench.sh` (ticks >= 20, draws >= 6000,
  draw cpu < 600) de un falso positivo durante la pantalla LOADING (se vio tick
  21-24 y 30-40k draws/s con 3000-4000 draws/frame). Con la app ya en el mundo
  no pasa: ex0m/ex0m2/ex1m2 dieron 1527-1537 draws/frame.
## 83. Cuanto cuesta un cierre de pase y cuanto margen tiene agrupar (28 dic)

Para saber el techo de «agrupar las subidas en un solo cierre» se midio antes el
precio de un cierre. Sonda nueva: cvar `vulkan_debug_pass_break_draws` (0 por
defecto): tras cada draw, si el contador de dibujos es multiplo de N, hace
`NotePassBreak(kPassBreakOther)` + `EndRenderPass()`; el draw siguiente reabre el
pase. Con N=1 queda un pase por dibujo.

| corrida | sonda | temp | pases/frame | tick ms | fps | frame ms | draws/frame |
|---|---|---|---|---|---|---|---|
| pb0 | 0 | 48.5-49.5 | 117 | 29.5 | 12.5 | 80.0 | 1543 |
| pb1 | 1 | 45.1-45.5 | 1368 | 98.5 | 7.0 | 142.9 | 1344 |

En pb1 `GPU pases` da ~9.500 abiertos y cerrados/s con `otro` ~9.100-9.400/s
(los de la sonda) frente a 1.462/s de pb0. La vista es la de siempre y la
corrida es valida (el polleo de `run_manual.sh` no la reconocio como lista
porque con la GPU cargada los draws/s bajan de 12.000; se muestreo a los 300 s
igualmente).

- **Coste marginal de un cierre: (98.5 - 29.5) / (1368 - 117) = 55 us.**
- Los 117 cierres actuales por frame son ~6,5 ms de los 29,5 ms de tick (22 % de
  la espera de GPU).
- **Margen de agrupar las subidas de textura (35 cierres/frame): 1,9 ms** = 2,4 %
  del frame de 80 ms, 6,6 % del tick. Aunque se agrupara *todo* (subidas,
  resolves y volcados, 117 cierres) el techo seria 6,5 ms.
- Conclusion: el agrupamiento **no compensa** el mirar hacia delante en el flujo
  de comandos (que es lo que exige, porque cada draw pide su textura antes de
  abrir su pase). La via queda descartada con numero propio; el tick que queda
  (29,5 ms de GPU y ~50 ms de CPU) hay que buscarlo en otro sitio.
- La sonda `vulkan_debug_pass_break_draws` se queda como instrumento (0 por
  defecto).
## 84. Perfil del lado CPU con el build de hoy (pf0, 28 dic)

Corrida `pf0` (config normal, `cvar_overrides` vacio, banco estacionario):
12.5 fps, frame 80 ms, tick 30.9 ms, draw cpu 382 ms/s, reloj 100 %, 50-49 C.
Herramientas: `MCLA_TickProf` (296 funciones envueltas), muestreo `MCLA_PC` a
1 kHz y, ademas, CPU por hilo leyendo `/proc/<pid>/task/*/stat` en dos volcados
separados 10 s (`thr_stat.sh`, `parse_thr.py` en scratch) y `top -H`. Los
numeros de hilo se identifican por el TID que acompana a cada linea
`MCLA_TickProf` (30770 = pid; 30850 = Main XThread, 30861 = render,
30874/30878 = audio).

**CPU por hilo (10 s, suma del proceso 394 % = ~4 de 8 nucleos):**

| hilo | % CPU | user/sys | que hace |
|---|---|---|---|
| XThreadE578C500 (30861) | 78.7 | 72/28 | render: 82131008 81.9 ms/frame (822C0980 37.1 + 82304398 41.9 -> EndFrame -> Swap -> BlockOnFence 46.4, 4.276 sondeos de valla/frame) |
| GPU Commands (30806) | 67.7 | 89/11 | draw cpu 382 ms/s (30.6 ms/frame) |
| XThreadCCA09500 (30874) | 60.9 | 88/12 | audio/XAudio: `ctx_setup` (823EDF00) ~4.500/s; sin envolver en TickProf |
| Main XThread (30850) | 53.2 | 91/9 | update 822C1FA8 47.3 ms/frame + 82305D00 32.2 (espera render) |
| XThreadC9A03500 (30878) | 36.0 | 91/9 | audio (mismo bloque, mixer) |
| com.mcla.recomp (30793) | 21.9 | 21/79 | hilo SDL/Android (sys) |
| XThreadB29C1500 (30890) | 17.0 | 99/1 | sin envolver |
| Audio Worker / XMA Decoder | 8.0 / 5.7 | | rex audio |

**Reparto por frame (TickProf, ms/frame, 25 frames/2 s):**
- Main: 822C1FA8 47.3 = 822C52C8 30.8 (822C7870 13.9 -> 8258D9F0 11.4; 822D3C20
  12.9 -> 826D75D8 12.9 -> 826E8EC8 5.0 + 826EA968 6.2) + 823C9360 8.7 (espera de
  semaforo) + 822BF110 4.5 + cuerpo. Luego 82305D00 32.2 de espera del render.
- Render: 82131008 81.9 = 822C0980 37.1 (822E6408 31.3: 822DABE8 15.5 -> 822D5468
  15.1 -> ... -> 822D8350 11.2; 8230E598 10.9 (recursion) ...) + 82304398 41.9
  (grcDevice_EndFrame -> D3DDevice_Swap -> BlockOnFence 46.4, casi todo espera).
- GPU Commands (ms/s): prim 83 (peticion 75), bindings 82 (upd 44, de el
  vkUpdateDescriptorSets 33), upload 83 (barrera 65-74), tex 42, vfetch 50,
  emit 22, rt 23, samplers 15, shader 8, pipeline 10, vista 7, setup 5.

**Muestreo de PC (top-8 por ventana = 23 % de las muestras):** syscall+0x24
30.7 %, sched_yield 21.8 %, nanosleep 12.2 %, [vdso] ~19 %, clock_adjtime 5.8
%, mprotect 3.7 %, ShadowSet (rex::memory) 3.2 %. Ojo: ~19 % en vdso es en
buena parte nuestro: 509.017 llamadas envueltas/s x 2 `steady_clock::now()`
(1 M de `clock_gettime`/s) del propio TickProf; y el resto lo dominan los
bucles de espera (sondeo de valla, giros con MaybeYield), no el codigo
recompilado.

**Lectura.**
- El camino critico sigue siendo el hilo de render: 37 ms de emision + ~30-42 ms
  esperando a la GPU; el main cabe en el frame (update 47 ms + espera 32 ms).
- Los dos hilos de audio se comen ~1 nucleo (61 + 36 %) haciendo mezcla de
  voces: no esta en TickProf (823EDF00 va con wrapper solo de log) y no se ha
  medido cuanto es carga real del guest y cuanto instrumentacion; queda como
  frente abierto.
- El hilo GPU Commands (68 % de un nucleo) es el coste propio del emulador:
  barrera de EPMC 65-74 ms/s, `vkUpdateDescriptorSets` 33 ms/s, copias y
  peticiones.
- La instrumentacion pesa: 1 M de clock_gettime/s (~30 ms/s de CPU) y sigue
  habiendo log de trazas de audio (91 lineas/s en la ventana).
## 85. Audio y trazas: ni el log de audio ni el mapa de senales son el nucleo (28 dic)

Sospecha del §84: dos hilos de audio ~1 nucleo y la instrumentacion (logs de
`MCLA_AudioTrace`/`VoiceTrace` ~90 lineas/s; wrapper de senales `821C9108` con
`TicTid()` = `syscall(SYS_gettid)` + mutex global + `std::map` por llamada).

Cambios en `m3-android/app/jni/src/game_hooks.cpp`:
- `mcla_audio_trace` (bool, default false): gatea todos los logs AudioTrace /
  VoiceTrace / WaitTrace (antes siempre encendidos).
- `mcla_signal_trace` (bool, default false): el mapa `MCLA_Signals2s` que hacia
  `TicTid()`+mutex+mapa **en cada senal** (aunque dejaba de imprimir a los 50 s)
  queda detras de la cvar; con ella en 0 el wrapper solo llama y vuelve.
- Muestreador de PC: `tid` por muestra, linea `MCLA_PCtid` con el reparto por
  hilo, top-12 por ventana y `lr=` (quien llamo a ese PC) por entrada.

Corridas (banco, las tres a 12,5 fps = 25 ticks/2 s):

| corrida | overrides | temp | tick ms | draw cpu | draws/frame | audio1 %CPU | audio2 %CPU |
|---|---|---|---|---|---|---|---|
| au0 | audio_trace=0 | 46.5/49.2 | 36.9 | 380 | 1387 | (solo reparto) | (solo reparto) |
| au1 | audio_trace=1 | 46.8/49.5 | 38.8 | 386 | 1354 | 58.0 | 27.8 |
| au2 | ambas 0 | 49.5/50.9 | 30.1 | 373 | 1356 | 63.7 | 36.6 |

- **Trazas de audio:** au1 escribio 3436 lineas de trace en la ventana y au0
  ninguna; ni el frame ni los hilos se movieron. No son el coste.
- **Mapa de senales:** en au2 (apagado) los hilos de audio siguen ~100 % de un
  nucleo (63.7 + 36.6): tampoco era el.
- **De donde sale el nucleo de audio:** CPU por hilo en au2 -> audio1 user 87 % /
  sys 13 %, audio2 user 87 / sys 13. El grueso es tiempo de USUARIO: el codigo
  recompilado del motor XAudio del juego, repartido en miles de funciones (por
  eso no sale en el top-12). El 13 % de sys es el futex wake: el PC caliente del
  hilo es `libc __futex_wake_ex` -> `syscall` (LR en `__futex_wake_ex+0x50`), lo
  que hace `std::condition_variable::notify_all` dentro de
  `rex::thread::Event::Signal` (`PosixCondition<Event>::Signal`, tras
  `XEvent::Set`) cada vez que el guest senaliza.
- La caida de tick de au2 (30.1, el mejor de los tres con 5 grados mas) no se
  atribuye con una sola corrida: los ticks/2 s son 25 en las tres y los
  draws/frame de au1/au2 son iguales; queda como duda a repetir.
- Conclusion: el nucleo de audio es la mezcla del propio juego; la
  instrumentacion no pesaba. Las dos cvars se quedan en 0 por defecto.

**Repeticion de au2 (au2b, misma configuracion, 28 dic).** Tick 29.4 ms y
24,35 ticks por ventana (12,18 fps), frente a 30.1 ms / 25,1 ticks de au2: el
descenso del tick respecto a au0/au1 (36.9-38.8 ms) se repite, pero **no cambia
el fps**: 12,2-12,6 fps en las cuatro corridas y frame 79-82 ms en todas.
Reparto del frame (TickProf): el render sigue en ~80 ms (82131008); lo que cambia
es el update del hilo principal, 822C1FA8 39.4-39.5 ms en au0/au1 -> 44.5 en au2
y 46.1 en au2b (822C52C8 28.4 -> 32.3, 822C7870 10.6 -> 13.0, 8258D9F0 8.7 ->
10.5), y por eso la espera 82305D00 baja de 36.4-37.4 a 29.8-33.6 ms. Es un
desplazamiento dentro del mismo frame de 80 ms, con funciones del update ~15-20 %
mas lentas en au2/au2b que huele a frecuencia/temperatura (au2 corrio a 49.5-50.9
C), no a una ganancia. Por hilo, au2b repite lo de au2: render 74.7 %,
audio1 67.2 % (user 88/sys 12), GPU Commands 64.9 %, main 50.7 %, audio2 39.8 %.
Conclusion: las dos cvars (audio_trace, signal_trace) se quedan, pero no por
rendimiento; el fps de este banco no se mueve con ellas.
## 86. El envio intermedio no es caro por el estado: espera al mutex de la cola del presentador (28 dic)

Rehecho el experimento del §79 con desglose. Cambios solo de sonda en
`rexglue-sdk/src/graphics/vulkan/command_processor.cpp`: contadores `g_sub_us[8]`
con el tiempo (us) por tramo de `EndSubmission`/`BeginSubmission` (prep, endpass,
caches, barreras, reset+begin, execute, acq, begin_sub) y `g_mid_frame_submit_us`
(total del bloque intermedio). Se imprimen en `GPU envio desglose (ms/s)` y el
total en la linea `GPU rate`.

Corridas (build con `shared_memory_watch_exact_bytes=1`, trazas apagadas,
banco estacionario):

| corrida | cvar | temp | tick | draws/frame | draw cpu | submits/s | intermedios/s | acq ms/s |
|---|---|---|---|---|---|---|---|---|
| au3 (control) | 0 | 48.5-49.9 | 27.9 | 1543 | 378 | 27 | 0 | **379-479** |
| mf6d | 6.000 us | 47.8-49.2 | 35.0 | 1347 | 705 | 110 | 84 | **393-465** |

Desglose de `mf6d` (ms/s): acq 393-465 | reset+begin 19 | execute 74-80 | caches 0.4 | begin_sub 0.9
(el resto: prep 0, endpass 0, barreras 0, vkQueueSubmit 10-13).

**Hallazgo.** El sobrecoste del troceo es **`AcquireQueue`**: el mutex de la cola
de graficos/computo. El presentador (`VulkanPresenter`, hilo `Thread-2`) hace
`vkQueuePresentKHR` con ese mutex tomado, y en Android esa llamada se bloquea en
`Surface::queueBuffer` (present avg 11 ms, max 54, ~49-55 presents/s = ~550 ms/s
con el mutex en la mano). Resultado: cada `vkQueueSubmit` espera ~5 ms (mf6d,
84/s) o **~15-19 ms** (au3, 27/s) solo por coger el mutex. En el control sin
trocear la misma espera es 379-479 ms/s, o sea **30-38 ms por frame**: no es un
defecto del envio intermedio, es una contencion que ya paga la ruta normal en el
`vkQueueSubmit` del swap. El `draw cpu` no la incluye porque ocurre en el camino
de swap, no en `IssueDraw`.

**Siguiente frente (no es solapar la submission, es el present).** Con el mutex
ocupado ~55 % del tiempo, adelantar la submission no puede ganar. Habria que
mirar (1) por que el presentador presenta ~50 veces/s con el juego a 12,5 fps
(quizas EXPOSED/force_paint en el bucle SDL; si se presentara solo cuando hay
cuadro nuevo, la ocupacion del mutex caeria ~4x) y (2) si el swapchain en
Android admite MAILBOX/IMMEDIATE (`vulkan_allow_present_mode_*` ya estan a 1;
el modo elegido se ve en el log `Created WxH swapchain ... presentation mode`).

Estado: sonda en `command_processor.cpp`; cvars `vulkan_mid_frame_submit_us=0`
por defecto; el hilo de audio (guest) y las trazas ya apagadas (§85).
## 87. Por que se presentaba a 33/s con el juego a 12,5 fps: el bucle de la app pinta en cada vuelta (28 dic)

Sonda anadida (solo contadores): `g_pres_*` en `src/ui/presenter.cpp` (refresh, req,
paint, forced, uireq), `g_img_dlg_*` en `imgui_drawer.cpp`, `g_wpaint_*` en
`window_sdl.cpp` (push, handle, exposed) y el modo de presentacion del swapchain
(`mode`, `avail`) en `vulkan_presenter.cpp`. Todo sale en la linea
`VulkanPresenter: present stats ...`.

Corridas (control = config normal del banco):

| corrida | present/s | present avg | refresh / vent | paint / vent | forced | uireq | wpush | whandle | acq ms/s | fps | tick |
|---|---|---|---|---|---|---|---|---|---|---|---|
| au4 | ~33 | 25-28 ms | 45-48 | 120 | 0 | - | - | - | 398-554 | 12.5 | 30-36 |
| au5 | ~33 | 27-30 ms | 46-49 | 120 | 0 | 0 | - | - | - | - | - |
| au6 | ~33 | 25-31 ms | 44-51 | 120 | 0 | 0 | 0 | 0 | - | 12.5 | 34.0 |
| au7 (arreglo) | **12.6** | 51 ms | 120 | 120 | 0 | 0 | 0 | 0 | 297-471 | **13.0** | 36.1 |

**Causa.** El camino de eventos de pintado de la ventana no se usa en Android:
`WindowSDL::CreateSurfaceImpl` no obtiene `ANativeWindow` -> `presenter_surface_`
nulo -> `RequestPaint()` no empuja nada (wpush 0) y `OnPaint` no hace nada
(whandle 0). Todo el pintado lo dispara el bucle propio de la app en
`m3-android/app/jni/src/jni_bridge.cpp` (~linea 818), que llamaba a
`Presenter::PaintFromUIThread(force_paint = menu_visible)` en **cada vuelta**.
Con el juego corriendo `force_paint = false`, pero `do_paint = force_paint ||
draw_ui` y `draw_ui = !ui_drawers_.empty()` es verdadero siempre (MenuSystem y
ImGuiDrawer registrados) -> pintaba y presentaba en cada vuelta (~33/s) aunque el
guest solo produce 12,5 cuadros/s. Los 48 `req` son los avisos de cuadro nuevo
(RefreshGuestOutput) pero, al ser nulo `presenter_surface_`, el aviso se pierde
en `RequestPaint()` y la app pintaba igualmente. `ImGuiDrawer` no participa
(uireq 0, dlgrepaint 0).

**Modo de presentacion (punto 2).** `avail 10` = MAILBOX + FIFO (sin IMMEDIATE ni
FIFO_RELAXED); elegido MAILBOX (enum 1). Ya es el mejor disponible; el bloqueo de
25-30 ms (ahora 51) es `Surface::queueBuffer` del compositor de Android.

**Arreglo (au7).** `Presenter::HasPendingUIPaintRequest()` (expone
`ui_thread_paint_requested_`); el bucle de la app ahora pinta solo si
`menu_visible || HasPendingUIPaintRequest()`. Resultado: paint = req = refresh
= 120 por ventana (1:1, 12,6 presentaciones/s), y el fps 12,5 -> 13,0.

**Por que casi no se nota.** Al presentar solo cuando hay cuadro nuevo, el
`vkQueuePresentKHR` de cada cuadro se bloquea ~51 ms (antes ~25 ms) esperando a
que la GPU termine de pintar ese mismo cuadro, y lo hace con el mutex de la cola
tomado; la ocupacion del mutex pasa de ~82 % (33/s x 25 ms) a ~64 % (12,6/s x
51 ms) y `acq` sigue en 297-471 ms/s (11-18 ms por submit, 2 submits/frame).
El cuello ya no es cuantos presents hay, sino que el present bloquee el mutex de
la cola mientras la GPU trabaja. Frente siguiente: sacar el present del mutex
compartido (otra cola si existe, o esperar la valla del cuadro antes de
presentar, o aceptar el riesgo de presentar sin el mutex tras medirlo).
## 88. Punto (a): esperar la valla antes de presentar (28 dic, au8)

Cambio: en `VulkanPresenter::PaintAndPresentImpl`, antes de `AcquireQueue` +
`vkQueuePresentKHR`, se espera la valla del envio recien hecho
(`paint_context_.submission_tracker.AwaitSubmissionCompletion(just_submitted - 1)`),
fuera del mutex. Queda como cvar `vulkan_present_await_fence`, **apagada por
defecto**.

| | au7 | au8 (a) |
|---|---|---|
| acq ms/s | 297-471 | **0.0** |
| present avg | 51 ms | **0.8 ms** |
| present/s | 12.6 | **6.5** (gap 154 ms) |
| refresh / req / paint por 120 presents | 120 / 120 / 120 | 240 / 120 / 120 |
| fence waits (procesador) | 9/s, 0.1 ms/s | **13/s, 656 ms/s** |
| fase `prim` (incluye BeginSubmission) | 78 ms/s | **685 ms/s** |
| draw cpu | 421 ms/s | 777-833 ms/s |
| fps / tick | 13.0 / 36.1 ms | 13.0 / 35.3 ms |

Lo que consigue: la espera del mutex de la cola desaparece (`acq` 0) y el
`vkQueuePresentKHR` baja de 51 ms a 0,8 ms.

Lo que no: **el fps no cambia** (13,0). La espera reaparece en el procesador de
comandos: al abrir cuadro, `CheckSubmissionFenceAndDeviceLoss` espera la valla del
envio del cuadro 3 atras (kMaxFramesInFlight) y se le van 656 ms/s (~50 ms por
cuadro); va dentro de `BeginSubmission`, que cae en la fase `prim` del perfil de
dibujo (de ahi el salto 78 -> 685). Sin el mutex de por medio, la CPU se adelanta
hasta el limite de 3 cuadros en vuelo y ahi choca: el muro es la GPU.

Efecto lateral: las presentaciones bajan a 6,5/s (una cada dos cuadros del guest)
porque el await del cuadro recien enviado tarda ~2 cuadros con la GPU ~3 cuadros
por detras y las peticiones intermedias se funden (`req 120` de `refresh 240`).
Para la vista es peor que au7.

Conclusion: (a) se queda como opcion apagada. El frente que queda es reducir el
trabajo de la GPU por cuadro (o el limite de 3 cuadros en vuelo, que ahora es lo
que frena: 50 ms de espera por cuadro).
## 89. Cuadros en vuelo 3 -> 4 (28 dic, au9/au10): el fps esta clavado en 13,0

`kMaxFramesInFlight` 3 -> 4 en `command_processor.h` (el resto ya se dimensiona
con la constante). au9 = ruta normal (await apagado); au10 = await + 4.

| | au7 | au8 (await, 3) | au9 (4, sin await) | au10 (await + 4) |
|---|---|---|---|---|
| fps | 13.0 | 13.0 | 13.0 | 13.0 |
| tick | 36.1 | 35.3 | 34.6 | 41.5 |
| fence waits | 0.1 ms/s | 656 ms/s | 0 | 471-658 ms/s |
| present avg | 51 ms | 0.8 | 48.9 | 0.6 |
| present/s (gap) | 12.6 (79) | 6.5 (154) | 12.9 (77) | 5.1 (235) |
| refresh/present | 120 | 240 | 120 | 360 |

Con la ruta normal (au9) no hay diferencia: la espera de valla ya era ~0 y el
fps sigue en 13,0. Con await activo (au10) la espera de valla del procesador
sigue en ~50 ms por cuadro (13/s) y las presentaciones bajan a una de cada tres
(el await del cuadro recien enviado espera a que la GPU acabe, y la GPU va ~4
cuadros por detras porque el procesador se le adelanta). En las cuatro corridas
el fps esta en 13,0: el muro es la serializacion emision (draw cpu ~30-34 ms) +
GPU (~48 ms de present bloqueado en au9; present avg = tiempo hasta que la GPU
termina el cuadro enviado).

Siguiente intento: envío intermedio (`vulkan_mid_frame_submit_us`) ahora que con
await el mutex de la cola no estorba (`acq` 0): que la GPU empiece durante la
emision. au11 = await + mid_frame_submit_us=6000 (+4 en vuelo).

## 90. au11 (await + envio intermedio) y la GPU al 99 %: el muro es la GPU

au11 = `vulkan_present_await_fence=1` + `vulkan_mid_frame_submit_us=6000` (con
4 en vuelo): submits 73-79/s, envios intermedios 47-54/s que cuestan 45-47 ms/s
(`acq` 0.1, `execute` 67, `reset+begin` 14-16), present 0.6 ms, presentaciones
5,0/s (refresh 360 por 120 presents; gap 238 ms). fps **13,0**, tick 42,3,
fence waits 13/s 517-552 ms/s (~40 ms por cuadro), draw cpu 836-845 ms/s.

Y la lectura directa de la GPU (app en marcha, `su -c`):

- `/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage` = **99 %**
- `gpubusy` = 1013504 1014093 (casi todos los ciclos ocupados)
- `clock_mhz` = 676 = `max_clock_mhz` (frecuencia maxima), temp 48,2 C

Conclusion: el fps esta clavado en 13,0 en todas las corridas (au7-au11) porque
**la GPU esta al 99 % a frecuencia maxima**. Todo lo que se ha tocado del lado
CPU/presentacion (menos presentaciones, quitar el mutex de la cola, esperar la
valla, 4 cuadros en vuelo, envios intermedios) quita espera pero no sube el fps:
la GPU es el cuello. Para subir el fps hay que **reducir el trabajo de GPU por
cuadro** (draws, pases, resolves, volcados, subidas de textura, ancho de banda),
no la emision ni la presentacion.

kMaxFramesInFlight vuelve a 3 (el 4 no dio nada en la ruta normal).

## 91. Sonda de tiempos de GPU por categoria (28 dic, gp1-gp5): barreras host de subidas

Sonda `gpu_prof_timestamps` (default false): `GpuProfStamp` en
`DeferredCommandBuffer::Execute` escribe `vkCmdWriteTimestamp`
(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE) tras cada EndRenderPass/EndRendering (0),
Dispatch (1), copia buffer/imagen (2), barrera de buffers (3/6/7), limpieza (4)
y barrera con imagen (5); tipo 6 = barrera de buffers con src exactamente HOST,
7 = HOST mezclada. Pool de 16384 consultas TIMESTAMP creado al activarse (se
anadio vkCmdWriteTimestamp y vkGetQueryPoolResults a la tabla de funciones y
timestampPeriod a Properties). GpuRateTick lee con disponibilidad, normaliza al
tramo cubierto por las marcas (el periodo que da el dispositivo, 52,08 ns, daba
un total 2,1x el reloj; los porcentajes no dependen de el) y reinicia el pool
via vkCmdResetQueryPool al inicio del siguiente command buffer.

Reparto (ms/s normalizados, total 1000 = tiempo de GPU; 12,5 fps, 80 ms/cuadro):

| categoria | gp1 | gp2 | gp3 | gp4 | gp5 (diferido) |
|---|---|---|---|---|---|
| pase (draws) | 738 (35 %) | 423 (42 %) | 355 | 421 | **756 (76 %)** |
| compute (EDRAM) | 405 (19 %) | 201 (20 %) | 191 | 201 | 198 (20 %) |
| copia | 62 (3 %) | 31 | 30 | 31 | 30 (3 %) |
| barrera buffers | 924 (43 %) | 331 (33 %) | buf-host 409 | **host-puro 331 (33 %)** | **0** |
| barrera imagen | - | 11 | 11 | 11 | 11 (1 %) |
| limpieza | 8 | 4 | 4 | 4 | 4 |

**Hallazgo**: el tiempo de barreras es de las subidas host de memoria compartida
(`VulkanSharedMemory::UploadRanges`, camino `host_writes_`: memcpy al buffer
mapeado + `PushBufferMemoryBarrier(HOST -> shader|transfer)` +
`SubmitBarriers(false, true)` inmediato, ~792/s). La barrera con src HOST puro se
lleva ~331 ms/s: un tercio del tiempo de GPU.

**Diferir la barrera** (cvar `vulkan_defer_upload_barriers`, default false):
`UploadRanges` ya no llama a `SubmitBarriers`; la barrera queda pendiente y se
funde con la siguiente / se cierra en el siguiente punto natural. gp5:
`buf-host-puro` pasa a 0, la captura sale bien (sin artefactos), pero el tiempo
NO baja: se va al cubo `pase` (42 % -> 76 %) y los pases/s suben 1606 -> 2208;
fps 12,5 igual, tick 32,5 -> 31,3. La GPU sigue al 99 % a 676 MHz.

Conclusion: el coste no es de donde se emite la barrera sino la dependencia en si
(visibilidad de lo escrito por el host / limpieza de cache del driver). Frentes:
comparar con el camino de copia (`shared_memory_host_writes=0`), estrechar las
mascaras src/dst de esa barrera, o agrupar subidas para emitir una sola por lote.
.

## 92. Una barrera HOST por envio (ub1) solo mueve el coste al pase; 480x270 sube 16 % (ub2); no hay memoria sin cache (ub3)

**Agrupar la barrera HOST en una sola por envio (ub1).** Cvar
`vulkan_upload_barrier_once` (default false, hot-reload, `shared_memory.cpp`): en la ruta
`host_writes_`, la primera subida del envio emite UNA barrera HOST de buffer entero
(`VK_WHOLE_SIZE`) y las siguientes subidas del mismo envio ya no emiten barrera ni
`SubmitBarriers`; el flag se reinicia en `VulkanSharedMemory::EndSubmission`. Es correcto
porque el deferred command buffer se graba entero en `EndSubmission`, despues de todos los
memcpy del envio.

ub1 (mismas condiciones que gp4: sonda `gpu_prof_timestamps=1`, 640x360, sombras OFF,
`gpu_busy_percentage` 99 % a 676 MHz; medianas de ~13 ventanas de GPU / 21 TickSum):

| | gp4 (control) | ub1 |
|---|---|---|
| buf-host-puro | 331 ms/s | 20 |
| pase | 420 ms/s | 734 |
| compute | 201 | 199 |
| ticks/2s (mediana) | 25 | 26 |
| draws/s | 17.5k | 19.6k |
| pases/s | 1615 | 1487 |

La suma pase + buf-host no cambia (751 vs 754 ms/s) y el fps tampoco: el tiempo de la
barrera no es la barrera en si, es el trabajo de cache/lectura que la GPU paga para ver lo
escrito por el host; con una sola barrera se contabiliza en el cubo pase. Captura sin
artefactos (b_ub1.png). La cvar queda apagada como sonda inerte.

**Memoria host-visible sin cache (ub3).** Cvar `shared_memory_host_writes_nocache` (default
false, RequiresRestart) intenta elegir un tipo host-visible+coherente sin `HOST_CACHED`.
En el Edge 50 Fusion no existe: el tipo elegido es siempre 6 (el log nuevo dice
`coherente=1, tipo=6, cache=1`) con la cvar a 0 y a 1, y los numeros de ub3 son identicos a
gp4 (pase 421, host 331, ticks 25). Cvar apagada; la linea `tipo=N, cache=N` se queda en el
log de "subida sin copia activa".

**Resolucion 480x270 (ub2).** Solo cambio de config (`resolution_width/height`), build de
gp4, sonda puesta:

| | gp4 640x360 | ub2 480x270 |
|---|---|---|
| ticks/2s (mediana) | 25 | 29 |
| fps (= ticks/2) | 12.5 | 14.5 |
| overlay de la app | 25 FPS / 40,0 ms | 33 FPS / 30,1 ms |
| pase | 420 ms/s | 314 |
| buf-host-puro | 331 | 449 |
| pases/s | 1615 | 1628 |
| reloj del mundo | 100 % | 100 % |

+16 % de fps con la misma escena, sin artefactos: el frame escala con los pixeles (por
cuadro, con 80 ms -> 69 ms: pase 33,6 -> 21,7 ms; compute 16,1 -> 13,0; buf-host 26,5 -> 31,0
porque hay mas cuadros que suben lo mismo). La GPU sigue al 99 %; bajar resolucion es palanca
real pero pequena (640x360 -> 480x270 compra ~2 fps).

Lectura para el siguiente ataque (GPU al 99 % en todo): el coste por cuadro es la suma de
pase (draws + cierres de pase), lo que cuesta hacer visible lo escrito por el host (~25-31 ms
de GPU por cuadro) y el compute de EDRAM (~13-16 ms). Nada de eso se arregla en la
presentacion ni en el numero de barreras; lo que queda es **bajar el numero de pases por
cuadro** (~146: tex_b ~60, tex_d ~50, resolves ~42, volcado ~44) o el volumen de lo que se
sube (934-1022 subidas/s).

## 93. La barrera HOST al principio del command buffer (ub4): mismo cuadro; el coste es la visibilidad, no la barrera

Cvar `vulkan_upload_barrier_start` (default false, hot-reload): una sola barrera HOST por
envio, pero emitida al **principio del command buffer** del envio (antes de cualquier pase)
por `DeferredCommandBuffer::Execute` -> `VulkanCommandProcessor::EmitDeferredHostUploadBarrier`
-> `VulkanSharedMemory::EmitHostUploadBarrier` (VkBufferMemoryBarrier de buffer entero,
HOST -> shader|transfer). En ub1 la barrera unica se emitia a mitad de un pase (dentro de
`UploadRanges`); esta variante prueba si el coste venia de partir el pase.

| | gp4 (control) | ub1 (1, a mitad de pase) | ub4 (1, al principio del cb) |
|---|---|---|---|
| buf-host-puro | 331 ms/s | 20 | 0 |
| pase | 420 ms/s | 734 | 755 |
| compute | 201 | 199 | 199 |
| ticks/2s (mediana) | 25 | 26 | 26 |
| draws/s | 17.5k | 19.6k | 19.7k |
| pases/s | 1615 | 1487 | 1487 |

ub4 da exactamente lo mismo que ub1 (y que el control 1-2 % arriba): el coste de la
visibilidad de lo escrito por el host (~0,4 ms de GPU por subida, ~26 ms/cuadro con ~63
subidas) **no es el numero de barreras (ub1), ni su posicion (ub4), ni el tipo de memoria
(ub3, no hay sin `HOST_CACHED` en este SoC)**: es el trabajo de GPU de invalidar/releer
caches que provoca la memoria compartida escrita por el host. Captura sin artefactos
(overlay 31 FPS / 32,0 ms). Las tres cvars quedan apagadas como sondas inertes.

Frente que queda (doc 92): bajar el numero de subidas por cuadro (~63 de memoria compartida
+ ~36 de textura: 934-1022 y 473/s a 13 fps) y los cierres de pase/EDRAM (resolves ~38 y
volcados ~40 por cuadro, ~16 ms/cuadro de compute).

## 94. Subida por copias GPU diferidas al inicio del command buffer (ud1): funciona, mismo fps

**Implementado** (cvar `vulkan_upload_copy_deferred`, default false, RequiresRestart,
`shared_memory.cpp` / `shared_memory.h` / `command_processor.*` / `deferred_command_buffer.cpp`):
- El buffer de memoria compartida se asigna en memoria **solo-GPU** (se anula la peticion
  de host-visible de `shared_memory_host_writes`).
- Cada subida copia al pool de staging y guarda su region (`DeferredUploadCopy`) en vez de
  grabar `vkCmdCopyBuffer` en el acto; `DeferredCommandBuffer::Execute` llama a
  `VulkanCommandProcessor::EmitDeferredUploads` -> `VulkanSharedMemory::EmitDeferredUploads`,
  que emite TODAS las copias del envio al **principio del command buffer** (fuera de pase,
  agrupadas por buffer de staging) y una sola barrera `TRANSFER_WRITE -> vertex input |
  shader | compute | transfer` al final del lote. Sin `Use()` ni `SubmitBarriers` por subida:
  a diferencia de `shared_memory_host_writes=0`, no rompe ni un pase.
- Vigilancia como en la ruta host: `MakeRangeValid(..., false, false)` por rango y un solo
  `EnablePhysicalMemoryAccessCallbacks` del tramo unido al final de la llamada.
- Las copias pendientes se limpian en `BeginSubmission` (un envio abortado no arrastra las
  suyas al siguiente).

| | gp4 (host, control) | sc0 (`host_writes=0`) | ud1 (copia diferida) |
|---|---|---|---|
| buf-host-puro | 331 ms/s | 0 | 0 |
| pase | 420 | 760 | 758 |
| compute | 201 | 189 | 193 |
| copia | 31 | 35 | 30 |
| pases/s | 1615 | 2149 | **1440** |
| ticks/2s (mediana) | 25 | 24 | 25 |
| fps | 12.5 | 12 | 12.5 |

El mundo se ve correcto (b_ud1.png: coche, farolas y edificios bien; overlay 38 FPS / 26,4 ms),
sin una sola linea de error en el log y con el reloj al 100 % (998-1003 ms/s). La ruta
diferida quita los ~2400 cierres de pase de sc0 (pases/s 2149 -> 1440, 111 por cuadro contra
129 de gp4) y aun asi **el fps es el mismo**.

**Conclusion de la linea de la subida de memoria compartida**: da igual como se suba —memcpy
del host con barrera por subida (gp4), una barrera por envio (ub1/ub4), o copias GPU diferidas
a memoria solo-GPU (ud1)—: todas caen en 75-80 ms/cuadro (~12,5 fps) con la GPU al 99 %. El
coste que la sonda cargaba a la "subida" es atribucion de los sellos de tiempo: lo que manda es
el trabajo de los pases (~56 ms/cuadro: ~1800 draws y 111-129 pases por cuadro, ~31 us por
draw). `vulkan_upload_copy_deferred` queda apagada como sonda inerte (funciona; no gana).

## 95. Contadores del render target cache (rtc1): 42 resolves y 42 volcados por cuadro; FSI no existe en Adreno; de donde salen los 130 pases

Instrumentacion nueva: linea `GPU rtc: resolves N | directos ok N fallo N | dump llamadas N
rectangulos N invocaciones N dispatches N` (contadores `g_rtc_*` en `render_target_cache.cpp`,
impresos y puestos a cero en `GpuRateTick`) y linea de arranque `Render target path: ... |
fsi soportado=... (interlock sample=... pixel=... ...)`.

Medido (rtc1 = config de gp4: 640x360, sombras OFF, sonda `gpu_prof_timestamps=1`, 12,5 fps):

- resolves 526/s (**42 por cuadro**), directos ok 526, fallo 0.
- volcados: 526 llamadas/s, 550 rectangulos/s, 550 invocaciones, 552 dispatches -> **~1
  rectangulo y 1 dispatch por volcado**.
- "directo" no es directo: `TryResolveCopyDirectly` hace el preflight y termina llamando a
  `DumpRenderTargets` (comentario del codigo: "keep using the existing dump path until
  source-image direct shaders land"). Cada resolve = 1 dispatch de volcado + 1 dispatch de
  resolve.
- **fsi soportado = false** (fragment shader interlock sample=0 pixel=0; storesAtomics=1,
  sampleRateShading=1, standardSampleLocations=1): la ruta nativa EDRAM
  (`render_target_path_vulkan=fsi`) no existe en el Adreno 710; se queda `host-render-targets`
  (volcado + resolve) siempre.
- pases: 1626 abiertos/s = **130 por cuadro**: `barrera` 1095/s (88/cuadro), `render_targets`
  518/s (41), `fin_envio` 13/s (1). Cierres por origen: tex_b 527, tex_d 475, resolves 528,
  volcado 552, profundidad 24 /s.
- compute 202 ms/s = **16,2 ms/cuadro** para 84 dispatches (42 volcado + 42 resolve) ->
  ~0,19 ms por dispatch.

Lectura:

- Los volcados son 1:1 con los resolves del guest y cubren ~1 rectangulo: no hay volcados "de
  mas" que borrar; cada resolve necesita el contenido actual del render target en el buffer
  EDRAM.
- Quitar el volcado = resolve directo leyendo la imagen del render target (los "source-image
  direct shaders" que upstream dejo pendientes): harian falta shaders SPIR-V nuevos y aqui los
  del cache solo estan como cabeceras ya compiladas (`vulkan_spirv/*.h`), sin fuente ni
  compilador. No es abordable desde este repo.
- La ruta FSI queda descartada por hardware (sin fragment shader interlock).
- Pases: 130/cuadro; el bloque gordo son los cierres por barrera (88/cuadro), que son la
  alternancia pase de dibujo <-> dispatch compute (42 resolves+volcados y ~40 subidas de
  textura). Para bajar pases hay que atacar esa alternancia (p. ej. subidas de textura que no
  rompan el pase), no el render target cache.

## 96. Subidas de textura: 1:1 con resolves del GPU, sin invalidaciones falsas; diferirlas seria incorrecto

Datos de rtc1 (config de gp4, 640x360, sombras OFF, sonda, 12,5 fps):

- `GPU cierres por origen`: tex_b 527/s y tex_d 475/s -> **~38 subidas de textura por cuadro**
  (la mitad por compute para formatos con tile, la mitad por `vkCmdCopyBufferToImage`).
- `GPU texturas`: 475 subidas/s de 195 direcciones distintas/s (~2,4 subidas por direccion/s).
- `GPU watches`: 505 bytes / 1015 paginas por ventana; **texturas obsoletas 505/s por GPU, 0 por
  CPU** -> subidas (475/s) ≈ invalidaciones (505/s), 1:1, y todas nacen de escrituras de GPU.

Lectura: ya no queda invalidacion falsa (los watches por bytes exactos del doc 82 quitaron las
de CPU). Cada resolve escribe memoria que una textura ocupa y la textura se vuelve a subir al
usarse: es el bucle resolve -> memoria -> textura, trabajo de verdad (render a textura).

Por que no se puede aplicar aqui el truco de diferir al inicio del command buffer (doc 94): el
contenido de la textura lo ha escrito un resolve *anterior en el mismo envio*; subirla al
principio del command buffer leeria la memoria vieja y se veria la textura de antes (parpadeo
en todo lo que es render a textura). Solo se podria diferir lo invalidado por CPU (0/s hoy).

La via para quitar estas subidas es muestrear directamente la imagen del render target en vez de
releerla de memoria como textura (shader nuevo, fuera del repo: shaders ya compilados sin
fuente) — mismo muro que el resolve directo del doc 95.

Pases (130/cuadro = barrera 88 + render_targets 41 + fin_envio 1): las rafagas compute que
rompen el pase son los resolves+volcados (~42 rafagas/cuadro) y las subidas de textura (~40
rafagas/cuadro); ninguna de las dos se puede diferir sin cambiar la semantica.

## 97. Perfil de ajustes medido en banco (31 dic, cur vs perf)

- **cur** (config limpia del movil: 640x360, sombras OFF, densidad 100, trafico 100,
  distancia 1,0, calidad ALTO sin MSAA): 26 ticks/2 s = **13,0 fps**, 19,8k draws/s,
  1496 pases/s (~115/cuadro), reloj 100 %, GPU 99 %.
- **perf** (480x270, calidad BAJO: sin MSAA/motion blur/imposter shadows, densidad 50,
  trafico LOD 50, distancia 0,75, sombras OFF): 31 ticks/2 s = **15,5 fps (+19 %)**,
  21,2k draws/s, 1924 pases/s, reloj 100 %, GPU 99 %.

Lectura: bajar todos los ajustes suma poco (+2,5 fps): con la GPU al 99 % casi todo es
trabajo fijo por cuadro (pases/draws y EDRAM). La resolucion sola ya daba +16 % (doc 92,
480x270 = 14,5 fps); el resto de ajustes apenas anade. Perfil recomendado: sombras OFF a
640x360 (13,0) si se quiere imagen; 480x270 (14,5) para algo mas; todo el perfil bajo (15,5).

## 98. Release firmado y smoke test (31 dic, rel1)

- **Firma**: no habia signingConfig. Keystore local `/home/jhon/keystores/mcla-release.jks`
  (RSA 2048, alias `mcla`, 10000 dias), contrasena en `m3-android/key.properties` (chmod 600,
  en `.gitignore` junto con `*.jks`), y `signingConfigs.create("release")` en
  `m3-android/app/build.gradle.kts` leyendo ese archivo. Certificado:
  `CN=Jonathan Martinez, OU=MCLA, O=xbox-recomp, L=Mexico, C=MX`.
  APK: `m3-android/app/build/outputs/apk/release/app-release.apk` (37,4 MB), `apksigner verify`
  OK, sin flag DEBUGGABLE.
- **Build release roto**: `virtual_gamepad_auto_hide_enabled` se usaba en gamepad_manager.cpp y
  menu.cpp pero no existia en `Config`; se anadio a `config.h` y a `config.cpp` (serializar y
  leer). Commit `4baf064`.
- **Instalacion**: la firma nueva no instala encima de la debug (UPDATE_INCOMPATIBLE). Respaldo
  de `/data/user/0/com.mcla.recomp/files` en `~/mcla-data-backup/files.tar` (5,7 GB), uninstall,
  install release, restaurar con `tar` + `chown 10375:10375` + `restorecon -R`.
- **Smoke test** (rel1, config base 640x360 sombras OFF): mundo listo en 40 s de polleo, 20
  ventanas TickSum, 40 GPU rate, **0 crashes/CrashTrace**, reloj 100 % (952-1003 ms/s), 24
  ticks/2 s = **12,0 fps** (el debug daba 26 = 13,0 en la misma config: posible varianza de
  escena), draws 21,9k/s, pases 1594/s, resolves 522/s. Captura b_rel1.png: coche, ciudad, HUD
  y gamepad virtual correctos; overlay 31 FPS.
