# Opciones gráficas: qué se puede añadir y con qué evidencia (24 dic 2026)

Autor: JARVIS (sesión desktop). Complementa `diagnostico-gpu-24dic.md`.

## 1. Lo que ya funciona (medido o verificado en el registro)

| Opción | Dónde | Cómo se comprobó |
|---|---|---|
| Resolución interna | `Patch_ScreenSize` (sitio manual en `sub_8217AC30`) | tiling a `screen=640x360`; reloj del mundo 29 % → 63 % |
| MSAA del juego | `Patch_DisableMSAA` | tiling de 2 pasadas a 1; 6.530 → 2.743 draws/frame |
| Motion blur | `Patch_DisableMotionBlur` | sin ganancia medida en el título |
| Sombras de impostor | `Patch_DisableImposterShadows` | sin ganancia medida en el título |
| Distancia de dibujo (ciudad) | `UpdateCityLODMemory` (0x827E0DE0 = 300 × escala) | valor nativo 300,0 leído del guest |
| Desenfoque de fondo (DoF) | `Patch_DofComposite` (CoC a cero en `dofObj+0xF0`) | `[MCLA_Dof] DoF apagado`; imagen nítida y correcta |
| FOV | `Patch_FOVScale` (multiplica el FOV del jugador) | `[MCLA_Fov] escala 1.35 (valor 39.200)`; encuadre visiblemente más abierto |
| Ajustes del host (cvars) | `cvar_overrides` en `config.json`, aplicado en `jni_bridge` antes de cargar el plugin | `cvar: occlusion_query_enable=false -> ok` |

## 2. Inventario de lo que queda: sitios ya presentes en el código generado

Comprobado con `grep` sobre `m2-codegen/generated/*.cpp`: **casi todo el juego de hooks de LARecomp
ya está emitido**, así que añadirlos es trabajo de la app (implementar el stub), no del codegen.

| Opción | Función (sitio) | ¿Sitio emitido? | Evidencia en LARecomp | Qué se espera |
|---|---|---|---|---|
| LOD de tráfico | `Patch_ScaleTrafficLOD(f0)` | sí | `lod_traffic_scale` (auto 3 / 2 / 1,5 según clase de GPU) | menos coches de tráfico dibujados |
| Trabajo de sombras del guest | `Patch_AmbientCascadeClient`, `Patch_AmbientCascadeDraw`, `Patch_TrafficCascadeGate` | sí | `mcla_fix_guest_shadow_work` («skip unused traffic-shadow viewport reads») | menos lecturas de viewport por coche |
| Guarda de sombras de impostor | `Patch_ImpostorShadowGuard(r3)` | sí | `disable_imposter_shadows` (por defecto **apagadas** en LARecomp) | menos draws de silueta |
| 30/60 Hz del swap | `Patch_60FPS_Byte(r11)` | sí | `frame_timing.cpp` (intervalo de swap y pacer) | cadencia de presentación |
| Vista trasera económica | `Patch_RearViewDrawAlpha` | sí | `rear_view_cheap.cpp` | espejo retrovisor más barato |
| Gamma | `Hook_DisplayGammaType` | sí | `display_gamma.cpp` | hoy el deslizador Gamma es decorativo |
| Aspecto / ultrapanorámico | `Patch_AspectRatio_82233EB4`, `_82214BB8`, `_822E5E68`, `_8223E5E0`, `_822C0918`, `Patch_UiMarkerX/Y`, `Patch_UiPiece_Begin/End`, `Patch_UiWorldIcons_Begin/End`, `Patch_MapVisibleAspect/HalfFov`, `Patch_CutsceneFovAspect` | **sí, todos** | `ultrawide.cpp` + ajustes `aspect_ratio` y `hud_width` | **hoy sólo usamos el 80 % del ancho del panel** (bandas de 240 px); el encuadre ancho es la ganancia visual grande |
| FOV de cámara de tarjeta | `Patch_CardCameraFov_82725E2C/_82725F28` | **no** (2 sitios) | `ultrawide.cpp` | haría falta insertarlos a mano |

## 3. Ajustes del host (cvars) ahora probables sin recompilar

`cvar_overrides` acepta `nombre=valor`; los nombres desconocidos se registran como
`NO EXISTE (nombre desconocido)`. Candidatos con más sentido para lo medido:

- `swap_post_effect` = `fxaa` o `fxaa_extreme` — post-proceso en el swap: **compensa el MSAA apagado
  con un solo pase a pantalla completa** en vez de 4 muestras por píxel. Es el candidato más
  atractivo de la lista.
- `occlusion_query_enable` (por defecto `true`) — consultas de oclusión del host.
- `vulkan_dynamic_rendering` (por defecto `true`), `vulkan_submit_on_primary_buffer_end` (por defecto
  `true`) — granularidad de pases y envíos, que es justo el coste medido (1.243 pases/frame).
- `readback_resolve`, `present_render_pass_clear`, `native_2x_msaa`, `gamma_render_target_as_unorm16`,
  `vulkan_allow_present_mode_immediate/mailbox/fifo_relaxed`, `vulkan_async_skip_incomplete_frames`,
  `depth_transfer_not_equal_test`, `async_shader_compilation`.

## 4. Aviso de método (y por qué las primeras lecturas de los cvars no valen)

En el título, **dos corridas de la misma configuración** dan tick mediano 114, 188 y 218 ms según el
tramo del vuelo de cámara. Con secuencias alternas por el mismo protocolo: base 218/114/188 y
`occlusion_query_enable=false` 226/208/133 — el ruido es mayor que cualquier efecto de cvar. Las
lecturas sueltas que apuntaban a 1,8x (408 → 229 ms) eran el tramo, no el ajuste.

Para A/B fiables hace falta **escena fija**: una carrera pausada, o entrar al garaje (cámara quieta),
o repetir N corridas alternas y comparar medianas por tramo. La métrica estable que sí sirve de
referencia es el coste por comando: 100–160 µs por pase de render, con el número de pases/frame que
pone la escena (1.540–1.670 en el título, 2.100+ en otros tramos).

---

## 5. Encuadre ancho (20:9): investigado, y por qué NO se ofrece todavía

Se probó a fondo para aprovechar el panel (hoy el juego llena 1920 de los 2400 px de ancho; 240 px de
banda a cada lado). Resultado de la investigación, con dos hallazgos que cierran el camino corto:

1. **[M] El juego no admite un objetivo más ancho que 1280.** `sub_8217AC30` se topa él mismo
   (`cmplwi r11,1280` / `cmplwi r10,720`): forzando 1600x720 el guest se cae con un acceso a
   `0x14` (lectura de un objeto nulo) dentro de `sub_82305230+0x6BC`, llamada desde
   `sub_822C79A0` → `sub_822C54D8` → `sub_82C7568` → … La cadena es de la cámara/escena. Con
   1280x576 (20:9 **dentro** del tope) no se cae: el tiling lo confirma (`screen=1280x576`, 1 pasada)
   y los cinco sitios del 16:9 reciben el aspecto pedido (`[MCLA_Aspect] encuadre 2.2222:1`).
   El port ahora **recorta el tamaño al tope del juego** (1280x720) en `Patch_ScreenSize`: antes,
   subir el deslizador de resolución por encima de 1280 podía reventar la partida.
2. **[M] El frontbuffer del guest sigue naciendo a 16:9.** Con el log nuevo del swap en el SDK:
   `swap del guest: packet 1280x720`, `frontbuffer real 1280x720`. Es decir: la escena se dibuja a
   1280x576 con el encuadre ancho, pero el guest la presenta en una superficie de 1280x720 y el
   presenter la escala a 16:9 dentro del panel. Resultado: **ni se llena el panel (siguen las bandas
   de 240 px) ni la imagen es correcta** (el 20:9 acaba metido en un marco 16:9). El combo del menú
   queda retirado; el andamiaje (campo `screen_aspect`, los cinco hooks) se queda en el código,
   documentado y sin efecto por defecto.

Lo que hace falta para ofrecerlo de verdad, por orden:

- Que el **frontbuffer siga al tamaño de pantalla**: cazar dónde crea el guest su superficie de
  presentación (parámetros de present del dispositivo, no las globales que ya parchea
  `Patch_ScreenSize`) y darle 1280x576.
- El **HUD**: la etapa del HUD es la pantalla, así que con 20:9 se estira; LARecomp lo compensa con
  los sitios ya emitidos en nuestro código generado (`Patch_UiPiece_Begin/End`, `Patch_UiMarkerX/Y`,
  `Patch_UiWorldIcons_Begin/End`) y el mapa (`Patch_MapVisibleAspect/HalfFov`).
- Sólo entonces el panel se llena sin recortar nada: 1280x576 es 20:9 exacto y además tiene 20 %
  menos píxeles que 720p, o sea que también ayuda al coste por pase.
