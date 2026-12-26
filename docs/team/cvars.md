# Inventario de cvars (SDK ReXGlue v0.10.0 + MCLA)



> Documento de referencia generado el 26-dic-2026 a partir del clon de `rexglue-sdk` (`v0.10.0`, commit `f5337cd`), `patches/rexglue-v0.10.0-mcla.patch` y el código de `m3-android/app/jni/src/`.

> No confundir con las **opciones de desarrollo del juego** (`debug_options_table.inc`, 540 entradas, §6): ésas son direcciones de memoria del guest, no cvars del SDK.



## 1. Cómo se aplican las cvars en xbox-recomp



1. **Fijas en arranque** (`m3-android/app/jni/src/jni_bridge.cpp`, antes de crear `rex::Runtime`):

   - `gpu_allow_invalid_fetch_constants=true` (l.486): MCLA emite constantes de fetch inválidas en varios draws; sin esto el caché GPU rechaza y lanza >50.000 avisos/min.

   - `vulkan_log_debug_messages=false` (l.494): el driver Vulkan de Android emite un mensaje vacío con severidad inválida cada frame; los errores reales siguen saliendo por `REXLOG_ERROR`.

   - `audio_maxqframes=16` (l.542): la cola del semáforo de audio por defecto es 8 frames (~43 ms); a 16 se eliminan los rellenos de silencio por underrun en AAudio.

2. **`config.json` → `cvar_overrides`** (`jni_bridge.cpp:501-521`, `config.h:122`): lista de `"nombre=valor"` aplicada con `rex::cvar::SetFlagByName` antes de cargar `librexgpu-xenos.so`. Cada entrada se registra en logcat como `cvar: nombre=valor -> ok` o `NO EXISTE (nombre desconocido)`; es la vía para probar cvars sin recompilar.

3. **Lecturas directas**: `REXCVAR_GET(...)` en `jni_bridge.cpp`, `game_hooks.cpp` (cvars `mcla_*`) y en el parche `patches/rexglue-v0.10.0-mcla.patch`.

4. **Equivalentes por API** (no pasan por `SetFlagByName`): `main.cpp:189-198` entrega `game_data_root`, `user_data_root`, `update_data_root`, `cache_root`, `metadata_root` y `headless` como argumentos de `rex::Runtime` / `set_display_window(nullptr)`; `jni_bridge.cpp:525-530` carga `gpu_plugin` con `LoadGpuPluginFromPath`.



**Leyenda de «¿La usamos?»**



| Marcador | Significado |

|---|---|

| `Sí · fijo` | Fijada incondicionalmente en código (`SetFlagByName`). |

| `Sí · lee` | Leída con `REXCVAR_GET` en código o parche. |

| `Sí · A/B` | Probada o propuesta con evidencia en `docs/team/opciones-graficas.md`, `escena-fija.md` o `diagnostico-gpu-24dic.md`. |

| `Sí · documentado` / `Sí · vía …` | Aplicada por otra vía o citada en informes de investigación. |

| `No` | Declarada en el SDK, sin uso en este proyecto. |



## 2. Cvars propias de MCLA (definidas en `m3-android/app/jni/src/game_hooks.cpp`)



Son 14 cvars del juego, no del SDK, declaradas con `REXCVAR_DEFINE_*` en categoría `MCLA`. Todas se leen con `REXCVAR_GET` y pueden activarse desde `cvar_overrides`; varias además tienen equivalente en la UI/config de `config.h`.



| Cvar | Tipo / def. | ¿La usamos? | Función en el juego | Sitio |

|---|---|---|---|---|

| `mcla_no_shadows` | bool / false | Sí · lee | Apaga las fases de sombra del juego (cascadas del sol y sombra de noche/mezcla) limpiando su máscara; una de las mayores ganancias medidas (×2,05 reloj del mundo). | `game_hooks.cpp:38,3053 + config.shadows` |

| `mcla_no_trees` | bool / false | Sí · lee | Salta el parseo de árboles y arbustos: menos geometría y menos draws. | `game_hooks.cpp:43,3292` |

| `mcla_no_impostors` | bool / false | Sí · lee | Elimina objetivos de impostores: ahorra 4 render targets y sus pases; también OR con config.no_impostors. | `game_hooks.cpp:45,3293` |

| `mcla_fast_vehicle_shadows` | bool / false | Sí · lee | Sombra barata de los coches: se consulta en cada draw de sombra de vehículo. | `game_hooks.cpp:47,3294` |

| `mcla_no_race_shadows` | bool / false | Sí · lee | Suprime las sombras de los sistemas de carrera. | `game_hooks.cpp:49,3295` |

| `mcla_no_fs_blur` | bool / false | Sí · lee | Suprime el objeto de desenfoque a pantalla completa (full-screen blur). | `game_hooks.cpp:51,3296` |

| `mcla_no_ao` | bool / false | Sí · lee | Apaga la oclusión ambiental mediante la opción de desarrollo `noao`. | `game_hooks.cpp:53,3297` |

| `mcla_no_particles` | bool / false | Sí · lee | Suprime las partículas mediante la opción de desarrollo `noparticles`. | `game_hooks.cpp:55,3298` |

| `mcla_no_props` | bool / false | Sí · lee | Suprime los props de escena mediante `noprops`. | `game_hooks.cpp:57,3299` |

| `mcla_no_ambient_layer` | bool / false | Sí · lee | Suprime la capa ambiental (opción `noambientlayer`). | `game_hooks.cpp:59,3300` |

| `mcla_no_ambient_spawn` | bool / false | Sí · lee | Cierra las tres compuertas de aparición ambiental: tráfico, peatones y coches aparcados; OR con config.ambient_traffic. | `game_hooks.cpp:64,3118` |

| `mcla_traffic_lod_pct` | uint32 / 100 | Sí · lee | Escala en % la distancia de LOD del tráfico: <100 hace que los coches pasen antes al modelo simple. Manda si != 100; si no usa config.traffic_lod_pct. | `game_hooks.cpp:69,3421` |

| `mcla_ambient_probe` | bool / false | Sí · lee | Diagnóstico: cada ~2 s vuelca al log las zonas ambientales (densidades y compuertas). | `game_hooks.cpp:73,585,3322` |

| `mcla_ambient_density_pct` | uint32 / 100 | Sí · lee | Escala en % las densidades de las zonas ambientales (peatones, aparcados, tráfico). Manda si != 100; si no usa config.ambient_density_pct. | `game_hooks.cpp:79,3148` |



## 3. Cvars del SDK que sí usamos (o hemos probado)



Ordenadas por importancia práctica en MCLA en Android/Vulkan. «Función en el juego» describe el efecto visible o de rendimiento sobre la partida.



| Cvar | Def. | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|

| `gpu_allow_invalid_fetch_constants` | `false` | Sí · fijo (jni_bridge.cpp:486) | Permite constantes de fetch inválidas que MCLA emite en varios draws; evita 50k+ avisos/min |

| `vulkan_log_debug_messages` | `true` | Sí · fijo (jni_bridge.cpp:494) | Registra mensajes de depuración de Vulkan; lo apagamos a false por spam del driver Android |

| `audio_maxqframes` | `8` | Sí · fijo (jni_bridge.cpp:542) | Máximo de frames de audio en cola (4-64); más cola evita cortes, menos reduce latencia |

| `rexcrt_heap_size_mb` | `256` | Sí · lee (jni_bridge.cpp:399) | Tamaño del heap CRT en MB (leído en jni_bridge.cpp:399) |

| `occlusion_query_enable` | `true` | Sí · A/B (cvar_overrides) | Habilita las consultas de oclusión del host (visibilidad de geometría oculta) |

| `swap_post_effect` | `none` | Sí · A/B (cand. documentado) | Post-proceso en el swap del juego: none, fxaa o fxaa_extreme |

| `vulkan_dynamic_rendering` | `true` | Sí · A/B (cvar_overrides) | Usa VK_KHR_dynamic_rendering en vez de render passes cuando el device lo soporta |

| `vulkan_submit_on_primary_buffer_end` | `true` | Sí · A/B (cvar_overrides) | Envía el command buffer al terminar el buffer PM4 primario |

| `vsync` | `true` | Sí · lee (patch MCLA) + menú | Sincronización vertical del juego; en Android se complementa con el techo de FPS del menú |

| `readback_resolve` | `none` | Sí · A/B (cand. documentado) | Controla la lectura en CPU del resolve de render-to-texture: none/fast/some/full |

| `present_render_pass_clear` | `true` | Sí · A/B (cand. documentado) | Limpia el render pass durante la presentación |

| `native_2x_msaa` | `true` | Sí · A/B (cand. documentado) | Activa MSAA 2x nativo (el juego además tiene su propio MSAA parcheado) |

| `gamma_render_target_as_unorm16` | `true` | Sí · A/B (cand. documentado) | Usa R16G16B16A16_UNORM para render targets gamma (más preciso que sRGB) |

| `vulkan_allow_present_mode_immediate` | `true` | Sí · A/B (cand. documentado) | Permite presentación inmediata sin vsync |

| `vulkan_allow_present_mode_mailbox` | `true` | Sí · A/B (cand. documentado) | Permite presentación mailbox (triple buffering) |

| `vulkan_allow_present_mode_fifo_relaxed` | `true` | Sí · A/B (cand. documentado) | Permite el modo de presentación FIFO relaxed |

| `vulkan_async_skip_incomplete_frames` | `true` | Sí · A/B (cand. documentado) | Salta frames con pipelines placeholder mientras compila en fondo (evita flashes) |

| `depth_transfer_not_equal_test` | `true` | Sí · A/B (cand. documentado) | Usa test "not equal" en la transferencia de profundidad |

| `async_shader_compilation` | `true` | Sí · A/B (cand. documentado) | Compila shaders y pipelines en hilos de fondo; menos tirones, puede mostrar artefactos breves |

| `present_effect` | `bilinear` | Sí · documentado (research) | Efecto de salida al presentar: bilinear, cas, fsr, fsr2, fsr3 (o solo bilinear sin FidelityFX) |

| `ignore_thread_priorities` | `true` | Sí · documentado (research) | Ignora las prioridades de hilo que pide el juego (evita inversiones de prioridad) |

| `clock_no_scaling` | `false` | Sí · documentado (PLAN) | Desactiva el escalado del reloj de CPU del emulado (false = escalado activo) |

| `vulkan_require_geometry_shader` | `!REX_PLATFORM_MAC` | Sí · documentado (research) | Exige geometryShader; desactivarlo permite rutas de emulación de primitivas (útil en móvil) |

| `vulkan_require_fill_mode_non_solid` | `!REX_PLATFORM_MAC` | Sí · documentado (research) | Exige fillModeNonSolid; desactivarlo permite fallback para modos line/point |

| `vulkan_device` | `-1` | Sí · patch MCLA | Índice del dispositivo Vulkan (-1 = selección automática) |

| `protect_zero` | `true` | Sí · patch MCLA | Protege la página cero frente a lecturas y escrituras (requiere reinicio) |

| `protect_on_release` | `false` | Sí · patch MCLA | Protege la memoria liberada para detectar accesos después de liberar |

| `fullscreen` | `true` | Sí · vía MainActivity (Android) | Arranca la ventana en pantalla completa (en Android lo decide MainActivity) |

| `monitor` | `0` | Sí · vía MainActivity (Android) | Índice del monitor donde mostrar la ventana (solo escritorio) |

| `headless` | `false` | Sí · vía set_display_window (main.cpp) | Sin interfaz de usuario, usando valores por defecto en los diálogos |

| `gpu_plugin` | `` | Sí · vía LoadGpuPlugin (jni_bridge.cpp) | Plugin de emulación GPU a cargar al arrancar (p. ej. xenos); en Android se carga librexgpu-xenos.so |

| `game_data_root` | `` | Sí · vía Runtime (main.cpp) | Ruta de datos del juego (XEX y assets); en Android se pasa xex_dir al Runtime |

| `user_data_root` | `` | Sí · vía Runtime (main.cpp) | Ruta de datos del usuario; en Android se pasa xex_dir al Runtime |

| `update_data_root` | `` | Sí · vía Runtime (main.cpp) | Ruta de datos de actualizaciones; en Android se pasa vacío al Runtime |

| `cache_root` | `` | Sí · vía Runtime (main.cpp) | Ruta de la caché de shaders; en Android se pasa xex_dir/cache al Runtime |

| `metadata_root` | `` | Sí · vía Runtime (main.cpp) | Ruta de metadatos; en Android se pasa xex_dir/metadata al Runtime |



## 4. Inventario completo del SDK v0.10.0 (193 cvars + 2 comandos)



Extraídas de los 196 `REXCVAR_DEFINE_*` en `rexglue-sdk/src` (`v0.10.0`): 195 nombres únicos (`present_effect` aparece dos veces bajo `#if defined(REX_HAS_FIDELITYFX_SDK)`, se lista una sola vez con la variante completa), de los cuales 193 son cvars y 2 son comandos de consola (`echo`, `find`). Las secciones `GPU/D3D12`, `UI/D3D12` y `Codegen` **no se compilan/ejecutan en el build Android Vulkan** pero se documentan para completitud.



### Audio (3)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `audio_maxqframes` | INT32 | `8` | Sí · fijo (jni_bridge.cpp:542) | Máximo de frames de audio en cola (4-64); más cola evita cortes, menos reduce latencia |

| `audio_mute` | BOOL | `false` | No | Silencia la salida de audio del juego |

| `ffmpeg_verbose` | BOOL | `false` | No | Muestra salida verbosa de FFmpeg al decodificar audio XMA |



### Clock (2)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `clock_no_scaling` | BOOL | `false` | Sí · documentado (PLAN) | Desactiva el escalado del reloj de CPU del emulado (false = escalado activo) |

| `clock_source_raw` | BOOL | `false` | No | Usa la fuente de reloj sin escalar |



### Codegen (12)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `backward_scan_limit` | UINT32 | `64` | No · no aplica (Windows/codegen) | Límite de instrucciones hacia atrás al detectar tablas de salto (solo codegen) |

| `max_blocks_per_function` | UINT32 | `10000` | No · no aplica (Windows/codegen) | Tope de bloques por función (solo codegen) |

| `max_discovery_iterations` | UINT32 | `1000` | No · no aplica (Windows/codegen) | Tope de iteraciones de descubrimiento de funciones (solo codegen) |

| `max_eh_ip_map_entries` | UINT32 | `200` | No · no aplica (Windows/codegen) | Tope de entradas del mapa IP→estado de excepciones (solo codegen) |

| `max_eh_states` | UINT32 | `100` | No · no aplica (Windows/codegen) | Tope de estados de excepciones C++ (solo codegen) |

| `max_eh_try_blocks` | UINT32 | `50` | No · no aplica (Windows/codegen) | Tope de bloques try (solo codegen) |

| `max_file_size_bytes` | UINT32 | `1048576` | No · no aplica (Windows/codegen) | Tamaño objetivo de cada archivo fuente generado (solo codegen) |

| `max_jump_table_entries` | UINT32 | `512` | No · no aplica (Windows/codegen) | Tope de entradas por tabla de saltos detectada (solo codegen) |

| `max_resolve_iterations` | UINT32 | `100` | No · no aplica (Windows/codegen) | Tope de iteraciones de resolución de destinos de llamada (solo codegen) |

| `max_seh_scope_entries` | UINT32 | `100` | No · no aplica (Windows/codegen) | Tope de entradas de tabla SEH (solo codegen) |

| `max_vtable_iterations` | UINT32 | `100` | No · no aplica (Windows/codegen) | Tope de iteraciones de descubrimiento de vtables (solo codegen) |

| `progress_log_frequency` | UINT32 | `100` | No · no aplica (Windows/codegen) | Frecuencia de log de progreso del codegen (cada N funciones) |



### Console (2)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `echo` | COMMAND_ARGS | `ConsoleEcho` | No | Comando de consola: repite sus argumentos en la consola |

| `find` | COMMAND_ARGS | `ConsoleFind` | No | Comando de consola: lista nombres de cvars/comandos que contienen un substrato |



### crt (2)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `rexcrt_heap_enable` | BOOL | `false` | No | Activa el heap CRT basado en o1heap para RtlAllocateHeap/Free/Size/ReAlloc |

| `rexcrt_heap_size_mb` | UINT32 | `256` | Sí · lee (jni_bridge.cpp:399) | Tamaño del heap CRT en MB (leído en jni_bridge.cpp:399) |



### Display (4)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `resolution` | STRING | `` | No | Preset de resolución común para modo de vídeo del juego y ventana |

| `video_mode_height` | INT32 | `720` | No | Altura del modo de vídeo del juego en píxeles |

| `video_mode_refresh_rate` | DOUBLE | `60.0` | No | Frecuencia de refresco del modo de vídeo del juego (Hz) |

| `video_mode_width` | INT32 | `1280` | No | Ancho del modo de vídeo del juego en píxeles |



### Filesystem (3)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `allow_game_relative_writes` | BOOL | `false` | No | Permite al juego escribir rutas relativas (solo desarrollo, para comparar con hardware original) |

| `dump_path` | STRING | `` | No | Directorio donde volcar archivos de depuración del VFS |

| `dump_source` | STRING | `` | No | Archivo concreto a volcar desde el VFS |



### GPU (45)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `anisotropic_override` | INT32 | `3` | No | Fuerza filtrado anisótropo de texturas (0 apagado, 3=4x por defecto, 5=16x); más nitidez oblicua, más coste |

| `async_shader_compilation` | BOOL | `true` | Sí · A/B (cand. documentado) | Compila shaders y pipelines en hilos de fondo; menos tirones, puede mostrar artefactos breves |

| `clear_memory_page_state` | BOOL | `true` | No | Refresca al final del frame qué páginas escribió la GPU; apagarlo ahorra CPU pero puede romper coherencia |

| `depth_float24_convert_in_pixel_shader` | BOOL | `false` | No | Convierte profundidad float24 en el pixel shader (paridad con Xenos) |

| `depth_float24_round` | BOOL | `false` | No | Redondea los valores de profundidad float24 (paridad con Xenos) |

| `depth_transfer_not_equal_test` | BOOL | `true` | Sí · A/B (cand. documentado) | Usa test "not equal" en la transferencia de profundidad |

| `direct_host_resolve` | BOOL | `true` | No | Resuelve render targets del host directamente a memoria compartida cuando es posible |

| `draw_resolution_scale_x` | INT32 | `1` | No | Escala horizontal de la resolución de dibujo (1 = sin escalar) |

| `draw_resolution_scale_y` | INT32 | `1` | No | Escala vertical de la resolución de dibujo (1 = sin escalar) |

| `dump_shaders` | STRING | `` | No | Ruta para volcar los shaders generados |

| `execute_unclipped_draw_vs_on_cpu` | BOOL | `false` | No | Ejecuta el vertex shader de draws sin recorte en CPU |

| `execute_unclipped_draw_vs_on_cpu_for_psi_render_backend` | BOOL | `true` | No | Lo mismo para el backend PSI |

| `execute_unclipped_draw_vs_on_cpu_with_scissor` | BOOL | `false` | No | Ejecuta el VS sin recorte en CPU aplicando scissor |

| `force_convert_line_loops_to_strips` | BOOL | `false` | No | Fuerza conversión de line loops a triangle strips |

| `force_convert_quad_lists_to_triangle_lists` | BOOL | `false` | No | Fuerza conversión de quad lists a triangle lists |

| `force_convert_triangle_fans_to_lists` | BOOL | `false` | No | Fuerza conversión de triangle fans a triangle lists |

| `gamma_render_target_as_unorm16` | BOOL | `true` | Sí · A/B (cand. documentado) | Usa R16G16B16A16_UNORM para render targets gamma (más preciso que sRGB) |

| `gpu_3d_to_2d_texture` | BOOL | `true` | No | Muestrea texturas 3D problemáticas mediante envoltorios 2D |

| `gpu_allow_invalid_fetch_constants` | BOOL | `false` | Sí · fijo (jni_bridge.cpp:486) | Permite constantes de fetch inválidas que MCLA emite en varios draws; evita 50k+ avisos/min |

| `gpu_debug_markers` | BOOL | `false` | No | Inserta marcadores de depuración GPU para PIX/RenderDoc |

| `gpu_plugin` | STRING | `` | Sí · vía LoadGpuPlugin (jni_bridge.cpp) | Plugin de emulación GPU a cargar al arrancar (p. ej. xenos); en Android se carga librexgpu-xenos.so |

| `half_pixel_offset` | BOOL | `true` | No | Activa el desplazamiento de medio píxel en la rasterización |

| `mrt_edram_used_range_clamp_to_min` | BOOL | `true` | No | Recorta al mínimo el rango usado de EDRAM en render targets múltiples |

| `native_2x_msaa` | BOOL | `true` | Sí · A/B (cand. documentado) | Activa MSAA 2x nativo (el juego además tiene su propio MSAA parcheado) |

| `native_stencil_value_output` | BOOL | `true` | No | Activa salida nativa de valor de stencil |

| `non_seamless_cube_map` | BOOL | `false` | No | Usa muestreo de cubemap no seamless (paridad con Xenos) |

| `occlusion_query_enable` | BOOL | `true` | Sí · A/B (cvar_overrides) | Habilita las consultas de oclusión del host (visibilidad de geometría oculta) |

| `pre_mask_resolve_l2_block` | BOOL | `true` | No | Pre-enmascara bloques L2 del resolve escalado al rango de escritura |

| `primitive_processor_cache_min_indices` | INT32 | `0` | No | Mínimo de índices para activar la caché del procesador de primitivas |

| `query_occlusion_fake_sample_count` | INT32 | `1000` | No | Recuento falso de muestras para consultas de oclusión |

| `readback_memexport` | BOOL | `true` | No | Lee en CPU los writes de memexport de los shaders (coherencia de memoria del juego) |

| `readback_memexport_fast` | BOOL | `true` | No | Usa lectura doble-buffered rápida de memexport con fallback síncrono |

| `readback_resolve` | STRING | `none` | Sí · A/B (cand. documentado) | Controla la lectura en CPU del resolve de render-to-texture: none/fast/some/full |

| `readback_resolve_half_pixel_offset` | BOOL | `false` | No | Muestrea desde el centro de cada bloque escalado al bajar la resolución |

| `resolution_scale` | INT32 | `1` | No | Escala de resolución de dibujo en ambos ejes (atajo de draw_resolution_scale_x/y) |

| `resolve_resolution_scale_fill_half_pixel_offset` | BOOL | `true` | No | Rellena el offset de medio píxel durante el resolve escalado |

| `snorm16_render_target_full_range` | BOOL | `true` | No | Usa rango completo en render targets SNORM16 |

| `store_shaders` | BOOL | `true` | No | Guarda los shaders en disco y los carga en arranques posteriores para evitar tirones |

| `swap_post_effect` | STRING | `none` | Sí · A/B (cand. documentado) | Post-proceso en el swap del juego: none, fxaa o fxaa_extreme |

| `texture_cache_memory_limit_hard` | INT32 | `768` | No | Límite duro de caché de texturas (MB) |

| `texture_cache_memory_limit_render_to_texture` | INT32 | `24` | No | Límite de caché de texturas render-to-texture (MB) |

| `texture_cache_memory_limit_soft` | INT32 | `384` | No | Límite blando de caché de texturas (MB) |

| `texture_cache_memory_limit_soft_lifetime` | INT32 | `30` | No | Tiempo de vida del límite blando de caché de texturas (s) |

| `use_fuzzy_alpha_epsilon` | BOOL | `false` | No | Comparación aproximada en alpha test para evitar parpadeo en NVIDIA |

| `vsync` | BOOL | `true` | Sí · lee (patch MCLA) + menú | Sincronización vertical del juego; en Android se complementa con el techo de FPS del menú |



### GPU/D3D12 (11)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `d3d12_bindless` | BOOL | `true` | No · no aplica (Windows/codegen) | Usa recursos bindless en D3D12; solo Windows |

| `d3d12_dxbc_disasm` | BOOL | `false` | No · no aplica (Windows/codegen) | Vuelca el desensamblado DXBC; solo Windows |

| `d3d12_dxbc_disasm_dxilconv` | BOOL | `false` | No · no aplica (Windows/codegen) | Vuelca el desensamblado de conversión DXIL; solo Windows |

| `d3d12_pipeline_creation_threads` | INT32 | `-1` | No · no aplica (Windows/codegen) | Hilos de creación de pipelines D3D12 (-1 auto); solo Windows |

| `d3d12_readback_memexport` | BOOL | `false` | No · no aplica (Windows/codegen) | Lee en CPU los datos escritos por memexport en D3D12; solo Windows |

| `d3d12_readback_resolve` | BOOL | `false` | No · no aplica (Windows/codegen) | Lee en CPU resultados de render-to-texture en D3D12; solo Windows |

| `d3d12_submit_on_primary_buffer_end` | BOOL | `true` | No · no aplica (Windows/codegen) | Envía la lista de comandos al terminar el buffer PM4 primario en D3D12 |

| `d3d12_tessellation_wireframe` | BOOL | `false` | No · no aplica (Windows/codegen) | Dibuja teselación como wireframe en D3D12; solo Windows |

| `d3d12_tiled_shared_memory` | BOOL | `true` | No · no aplica (Windows/codegen) | Usa memoria compartida con tiles en D3D12; solo Windows |

| `native_stencil_value_output_d3d12_intel` | BOOL | `false` | No · no aplica (Windows/codegen) | Salida nativa de stencil para Intel D3D12; solo Windows |

| `render_target_path_d3d12` | STRING | `` | No · no aplica (Windows/codegen) | Ruta de implementación de render targets en D3D12; solo Windows |



### GPU/Shader (3)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `draw_resolution_scaled_texture_offsets` | BOOL | `true` | No | Escala los offsets de textura con la resolución de dibujo |

| `dxbc_source_map` | BOOL | `false` | No | Genera mapas de fuente para DXBC; solo D3D12/Windows |

| `dxbc_switch` | BOOL | `true` | No | Usa instrucciones switch en DXBC; solo D3D12/Windows |



### GPU/Vulkan (12)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `render_target_path_vulkan` | STRING | `` | No | Ruta de implementación de render targets en Vulkan |

| `vulkan_async_skip_incomplete_frames` | BOOL | `true` | Sí · A/B (cand. documentado) | Salta frames con pipelines placeholder mientras compila en fondo (evita flashes) |

| `vulkan_dynamic_rendering` | BOOL | `true` | Sí · A/B (cvar_overrides) | Usa VK_KHR_dynamic_rendering en vez de render passes cuando el device lo soporta |

| `vulkan_force_convert_quad_lists_to_triangle_lists` | BOOL | `false` | No | Fuerza conversión de quad lists a triangle lists en el procesador de primitivas |

| `vulkan_force_expand_point_sprites_in_vs` | BOOL | `false` | No | Fuerza expansión de point sprites en el vertex shader |

| `vulkan_force_expand_rectangle_lists_in_vs` | BOOL | `false` | No | Fuerza expansión de rectangle lists en el vertex shader |

| `vulkan_pipeline_creation_threads` | INT32 | `-1` | No | Hilos de creación asíncrona de pipelines Vulkan (-1 auto) |

| `vulkan_readback_memexport` | BOOL | `false` | No | Lee en CPU datos de memexport en Vulkan |

| `vulkan_readback_resolve` | BOOL | `false` | No | Lee en CPU resultados de render-to-texture en Vulkan |

| `vulkan_sparse_shared_memory` | BOOL | `true` | No | Usa memoria compartida dispersa (sparse) en Vulkan |

| `vulkan_submit_on_primary_buffer_end` | BOOL | `true` | Sí · A/B (cvar_overrides) | Envía el command buffer al terminar el buffer PM4 primario |

| `vulkan_tessellation_wireframe` | BOOL | `false` | No | Dibuja teselación como wireframe en Vulkan |



### Input (6)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `guide_button` | BOOL | `false` | No | Habilita el paso del botón Guide del mando al juego |

| `hid_mappings_file` | STRING | `gamecontrollerdb.txt` | No | Ruta al archivo gamecontrollerdb.txt de mappings SDL |

| `input_backend` | STRING | `sdl` | No | Backend de entrada: sdl o xinput; en Android se usa sdl |

| `mnk_mode` | BOOL | `false` | No | Activa la emulación de mando con teclado/ratón |

| `mnk_mouse` | BOOL | `false` | No | Usa el ratón para el stick derecho (off = solo teclas keybind_rstick_*) |

| `mnk_sensitivity` | DOUBLE | `1.0` | No | Sensibilidad del ratón para el stick derecho |



### Input/Keybinds/Controller (25)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `keybind_a` | STRING | `Semicolon,Space` | No | Teclas asignadas al botón A (emulación teclado/ratón) |

| `keybind_b` | STRING | `Quote,Backspace` | No | Teclas asignadas al botón B |

| `keybind_back` | STRING | `Z,Tab` | No | Teclas asignadas al botón Back |

| `keybind_dpad_down` | STRING | `Shift+Down` | No | Teclas asignadas a cruceta abajo |

| `keybind_dpad_left` | STRING | `Shift+Left` | No | Teclas asignadas a cruceta izquierda |

| `keybind_dpad_right` | STRING | `Shift+Right` | No | Teclas asignadas a cruceta derecha |

| `keybind_dpad_up` | STRING | `Shift+Up` | No | Teclas asignadas a cruceta arriba |

| `keybind_guide` | STRING | `` | No | Teclas asignadas al botón Guide |

| `keybind_left_shoulder` | STRING | `1` | No | Teclas asignadas al hombro izquierdo (LB) |

| `keybind_left_trigger` | STRING | `Q,I` | No | Teclas asignadas al gatillo izquierdo (LT) |

| `keybind_lstick_down` | STRING | `S` | No | Teclas asignadas al stick izquierdo abajo |

| `keybind_lstick_left` | STRING | `A` | No | Teclas asignadas al stick izquierdo izquierda |

| `keybind_lstick_press` | STRING | `F` | No | Teclas asignadas a pulsar el stick izquierdo (L3) |

| `keybind_lstick_right` | STRING | `D` | No | Teclas asignadas al stick izquierdo derecha |

| `keybind_lstick_up` | STRING | `W` | No | Teclas asignadas al stick izquierdo arriba |

| `keybind_right_shoulder` | STRING | `3` | No | Teclas asignadas al hombro derecho (RB) |

| `keybind_right_trigger` | STRING | `E,O` | No | Teclas asignadas al gatillo derecho (RT) |

| `keybind_rstick_down` | STRING | `Down` | No | Teclas asignadas al stick derecho abajo |

| `keybind_rstick_left` | STRING | `Left` | No | Teclas asignadas al stick derecho izquierda |

| `keybind_rstick_press` | STRING | `K` | No | Teclas asignadas a pulsar el stick derecho (R3) |

| `keybind_rstick_right` | STRING | `Right` | No | Teclas asignadas al stick derecho derecha |

| `keybind_rstick_up` | STRING | `Up` | No | Teclas asignadas al stick derecho arriba |

| `keybind_start` | STRING | `X,Return` | No | Teclas asignadas al botón Start |

| `keybind_x` | STRING | `L` | No | Teclas asignadas al botón X |

| `keybind_y` | STRING | `P` | No | Teclas asignadas al botón Y |



### Kernel (11)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `cl` | STRING | `` | No | Línea de comandos adicional para el invitado (argumentos de arranque del juego) |

| `headless` | BOOL | `false` | Sí · vía set_display_window (main.cpp) | Sin interfaz de usuario, usando valores por defecto en los diálogos |

| `ignore_thread_affinities` | BOOL | `true` | No | Ignora las afinidades de hilo que pide el juego (mejor en big.LITTLE) |

| `ignore_thread_priorities` | BOOL | `true` | Sí · documentado (research) | Ignora las prioridades de hilo que pide el juego (evita inversiones de prioridad) |

| `kernel_cert_monitor` | BOOL | `false` | No | Registra eventos del monitor de certificados del kernel |

| `kernel_debug_monitor` | BOOL | `false` | No | Habilita el monitor de depuración del kernel |

| `kernel_pix` | BOOL | `false` | No | Activa soporte de depuración PIX en el kernel |

| `license_mask` | UINT32 | `0` | No | Máscara de licencias de contenido activado del kernel |

| `log_high_frequency_kernel_calls` | BOOL | `false` | No | Registra llamadas al kernel marcadas de alta frecuencia |

| `user_country` | UINT32 | `103` | No | ID de país del usuario del kernel |

| `user_language` | UINT32 | `1` | No | ID de idioma del usuario del kernel |



### Log (7)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `log_file` | STRING | `` | No | Ruta del archivo de log (vacío = numeración automática) |

| `log_flush_interval` | INT32 | `0` | No | Intervalo de volcado periódico del log en segundos (0 = off) |

| `log_level` | STRING | `info` | No | Nivel global de log: trace, debug, info, warn, error, critical, off |

| `log_max_file_size_mb` | INT32 | `5` | No | Tamaño máximo del log antes de rotar (MB) |

| `log_max_files` | INT32 | `20` | No | Número máximo de archivos de log rotados |

| `log_noisy` | BOOL | `false` | No | Activa macros de log de alta frecuencia |

| `log_verbose` | BOOL | `false` | No | Activa loggingverbose (pone nivel trace) |



### Memory (4)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `protect_on_release` | BOOL | `false` | Sí · patch MCLA | Protege la memoria liberada para detectar accesos después de liberar |

| `protect_zero` | BOOL | `true` | Sí · patch MCLA | Protege la página cero frente a lecturas y escrituras (requiere reinicio) |

| `scribble_heap` | BOOL | `false` | No | Rellena con 0xCD toda memoria de heap asignada (detección de uso sin inicializar) |

| `writable_executable_memory` | BOOL | `true` | No | Permite que la memoria ejecutable sea escribible (requiere reinicio) |



### Perf (1)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `perf_log_csv` | STRING | `` | No | Ruta para escribir un CSV por frame con métricas de rendimiento |



### Runtime (5)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `cache_root` | STRING | `` | Sí · vía Runtime (main.cpp) | Ruta de la caché de shaders; en Android se pasa xex_dir/cache al Runtime |

| `game_data_root` | STRING | `` | Sí · vía Runtime (main.cpp) | Ruta de datos del juego (XEX y assets); en Android se pasa xex_dir al Runtime |

| `metadata_root` | STRING | `` | Sí · vía Runtime (main.cpp) | Ruta de metadatos; en Android se pasa xex_dir/metadata al Runtime |

| `update_data_root` | STRING | `` | Sí · vía Runtime (main.cpp) | Ruta de datos de actualizaciones; en Android se pasa vacío al Runtime |

| `user_data_root` | STRING | `` | Sí · vía Runtime (main.cpp) | Ruta de datos del usuario; en Android se pasa xex_dir al Runtime |



### UI/D3D12 (6)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `d3d12_adapter` | INT32 | `-1` | No · no aplica (Windows/codegen) | Índice del adaptador DXGI (-1 físico, -2 WARP); solo D3D12/Windows |

| `d3d12_allow_variable_refresh_rate_and_tearing` | BOOL | `true` | No · no aplica (Windows/codegen) | Permite VRR y tearing en D3D12; solo Windows |

| `d3d12_break_on_error` | BOOL | `false` | No · no aplica (Windows/codegen) | Rompe al encontrar errores de validación D3D12; solo Windows |

| `d3d12_break_on_warning` | BOOL | `false` | No · no aplica (Windows/codegen) | Rompe al encontrar avisos de validación D3D12; solo Windows |

| `d3d12_debug` | BOOL | `false` | No · no aplica (Windows/codegen) | Activa la capa de depuración D3D12/DXGI; solo Windows |

| `d3d12_queue_priority` | INT32 | `1` | No · no aplica (Windows/codegen) | Prioridad de la cola gráfica D3D12 (0 normal, 1 alta, 2 tiempo real); solo Windows |



### UI/Presenter (12)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `host_present_from_non_ui_thread` | BOOL | `true` | No | Permite presentar desde un hilo distinto al de UI |

| `present_allow_overscan_cutoff` | BOOL | `false` | No | Permite recorte por overscan según el área segura |

| `present_cas_additional_sharpness` | DOUBLE | `const SDK` | No | Nitidez adicional de CAS en [0,1] (solo si FidelityFX está compilado) |

| `present_dither` | BOOL | `false` | No | Activa dithering en el pase final de presentación |

| `present_effect` | STRING | `bilinear` | Sí · documentado (research) | Efecto de salida al presentar: bilinear, cas, fsr, fsr2, fsr3 (o solo bilinear sin FidelityFX) |

| `present_fsr_max_upsampling_passes` | INT32 | `const SDK` | No | Máximo de pasadas EASU encadenadas de FSR |

| `present_fsr_quality_mode` | STRING | `auto` | No | Modo de calidad de FSR temporal: auto, nativeaa, quality, balanced, performance, ultra_performance |

| `present_fsr_sharpness_reduction` | DOUBLE | `const SDK` | No | Reducción de nitidez RCAS de FSR en stops |

| `present_letterbox` | BOOL | `true` | No | Activa letterboxing cuando el aspecto no coincide con el nativo |

| `present_render_pass_clear` | BOOL | `true` | Sí · A/B (cand. documentado) | Limpia el render pass durante la presentación |

| `present_safe_area_x` | INT32 | `90` | No | Porcentaje de área segura horizontal (0-100) |

| `present_safe_area_y` | INT32 | `90` | No | Porcentaje de área segura vertical (0-100) |



### UI/Vulkan (14)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `vulkan_allow_present_mode_fifo_relaxed` | BOOL | `true` | Sí · A/B (cand. documentado) | Permite el modo de presentación FIFO relaxed |

| `vulkan_allow_present_mode_immediate` | BOOL | `true` | Sí · A/B (cand. documentado) | Permite presentación inmediata sin vsync |

| `vulkan_allow_present_mode_mailbox` | BOOL | `true` | Sí · A/B (cand. documentado) | Permite presentación mailbox (triple buffering) |

| `vulkan_device` | INT32 | `-1` | Sí · patch MCLA | Índice del dispositivo Vulkan (-1 = selección automática) |

| `vulkan_log_debug_messages` | BOOL | `true` | Sí · fijo (jni_bridge.cpp:494) | Registra mensajes de depuración de Vulkan; lo apagamos a false por spam del driver Android |

| `vulkan_prefer_fill_mode_non_solid` | BOOL | `true` | No | Prefiere dispositivos con fillModeNonSolid al elegir GPU |

| `vulkan_prefer_fragment_stores_and_atomics` | BOOL | `true` | No | Prefiere dispositivos con fragmentStoresAndAtomics |

| `vulkan_prefer_geometry_shader` | BOOL | `true` | No | Prefiere dispositivos con geometryShader |

| `vulkan_prefer_vertex_pipeline_stores_and_atomics` | BOOL | `true` | No | Prefiere dispositivos con vertexPipelineStoresAndAtomics |

| `vulkan_require_fill_mode_non_solid` | BOOL | `!REX_PLATFORM_MAC` | Sí · documentado (research) | Exige fillModeNonSolid; desactivarlo permite fallback para modos line/point |

| `vulkan_require_fragment_stores_and_atomics` | BOOL | `true` | No | Obsoleto y ignorado: siempre se exige para Vulkan |

| `vulkan_require_geometry_shader` | BOOL | `!REX_PLATFORM_MAC` | Sí · documentado (research) | Exige geometryShader; desactivarlo permite rutas de emulación de primitivas (útil en móvil) |

| `vulkan_require_vertex_pipeline_stores_and_atomics` | BOOL | `true` | No | Obsoleto y ignorado: siempre se exige para Vulkan |

| `vulkan_validation_enabled` | BOOL | `false` | No | Activa las capas de validación de Vulkan |



### UI/Window (5)



| Cvar | Tipo | Defecto | ¿La usamos? | Función en el juego / emulación |

|---|---|---|---|---|

| `fullscreen` | BOOL | `true` | Sí · vía MainActivity (Android) | Arranca la ventana en pantalla completa (en Android lo decide MainActivity) |

| `monitor` | INT32 | `0` | Sí · vía MainActivity (Android) | Índice del monitor donde mostrar la ventana (solo escritorio) |

| `video_driver` | STRING | `` | No · solo escritorio | Driver de vídeo SDL (wayland/x11); vacío = automático, solo escritorio |

| `window_height` | INT32 | `0` | No · solo escritorio | Altura inicial de la ventana en píxeles lógicos (0 = defecto); no aplica a Android |

| `window_width` | INT32 | `0` | No · solo escritorio | Ancho inicial de la ventana en píxeles lógicos (0 = defecto); no aplica a Android |



## 5. Cvars añadidos por el parche MCLA y por el build remoto



No existen en el SDK v0.10.0 vanilla: se añaden al aplicar `patches/rexglue-v0.10.0-mcla.patch` (y una más en el árbol de build remoto). Todas son de instrumentación/optimización de memoria compartida GPU.



| Cvar | Tipo / def. | ¿La usamos? | Función en el juego / emulación | Origen |

|---|---|---|---|---|

| `shared_memory_request_granularity_log2` | uint32 / 0 | Sí · lee (patch) | log2 del tamaño del bloque al que se amplían las peticiones de memoria del guest antes de subirla y vigilarla; 0 = sin ampliación. | `patches/rexglue-v0.10.0-mcla.patch:1552` |

| `shared_memory_invalidation_pages_log2` | uint32 / 6 | Sí · lee (patch) | Una escritura del guest invalida hasta 2^n páginas alrededor (6 = bloque de 64, comportamiento original). | `patches/rexglue-v0.10.0-mcla.patch:1558` |

| `shared_memory_hot_page_faults` | uint32 / 0 | Sí · lee (patch) | Número de fallos de escritura en una página en ~1 s para marcarla «caliente»: deja de vigilarse y se sube en cada draw. | `patches/rexglue-v0.10.0-mcla.patch:1561` |

| `shared_memory_hot_page_exact` | uint32 / 1 | Sí · lee (patch) | En una página caliente subir solo los bytes que pide el draw (1) o la página entera (0). | `patches/rexglue-v0.10.0-mcla.patch:1566` |

| `shared_memory_hot_page_ms` | uint32 / 2000 | Sí · lee (patch) | Cuánto tiempo permanece caliente una página antes de volver a vigilarse (ms). | `patches/rexglue-v0.10.0-mcla.patch:1569` |

| `physical_watch_granularity` | uint32 / 0 | Sí · lee (patch) | Tamaño en bytes de la unidad de vigilancia de escrituras a memoria física del guest (0 = automática ≥ página host). | `patches/rexglue-v0.10.0-mcla.patch:2197` |

| `shared_memory_host_writes` | bool / false | Sí · A/B (remoto) | Subida sin copia: memoria device-local visible por el host mapeada de forma permanente, subidas por memcpy con una barrera dentro del pase. Apagado por defecto; sin sombras reduce ~400 ms/s de memcpy, con sombras no daba ganancia. | `docs/team/diagnostico-gpu-24dic.md §9 + d2c1a90 (árbol de build remoto; no en el patch de este repo)` |



## 6. Opciones de desarrollo del juego (no son cvars)



`m3-android/app/jni/src/debug_options_table.inc` (generado por `tools/debug_options/gen_native_table.py`) cataloga **540** opciones de línea de comandos del juego MCLA mapeadas a su dirección de valor en memoria guest (`node+4`, cadena ASCII; `MclaApplyDebugOptions()` escribe un puntero a `"1"`). La lista completa de las 540, con dirección, categoría y marcador de candidato de rendimiento, está en **§8**. Ejemplos: `drawdistance`, `nolod`, `noocclusion`, `fastdraw`, `frametime`, `framerate`, `framelock`, `notraffic`, `nopeds`, `globalroaddensity`, `noaudio`, `nomusic`, `nocutscenes`, `noaa`, etc.



Hoy están **cableadas a nuestras cvars/config** solo 9 de esas opciones, dentro de `MclaApplyDebugOptions()` (`game_hooks.cpp:3272-3315`), reafirmadas por frame:



| Opción del juego | Cvar / config que la activa | Efecto |

|---|---|---|

| `notrees` | `mcla_no_trees` | Sin árboles/arbustos |

| `noimpostors` | `mcla_no_impostors` o `config.no_impostors` | Sin impostores |

| `fastVehShadows` | `mcla_fast_vehicle_shadows` | Sombras baratas de vehículos |

| `noraceshadows` | `mcla_no_race_shadows` | Sin sombras de carrera |

| `nofsblur` | `mcla_no_fs_blur` | Sin desenfoque a pantalla completa |

| `noao` | `mcla_no_ao` | Sin oclusión ambiental |

| `noparticles` | `mcla_no_particles` | Sin partículas |

| `noprops` | `mcla_no_props` | Sin props |

| `noambientlayer` | `mcla_no_ambient_layer` | Sin capa ambiental |



Además `noshadows` se activa indirectamente por `mcla_no_shadows` vía máscara de fases del renderer (`game_hooks.cpp:3053`), y `mcla_ambient_density_pct` / `mcla_traffic_lod_pct` escriben los campos de densidad/LOD de las zonas ambientales (`game_hooks.cpp:3148,3421`). Las ~531 opciones restantes están catalogadas pero **no expuestas** como toggles.



## 7. Nota de versión del SDK



Este inventario corresponde a **ReXGlue v0.10.0 + parche MCLA**, que es la versión documentada y usada por el proyecto (`CHANGELOG.md`, `patches/rexglue-v0.10.0-mcla.patch`, `#include <rex/cvar.h>`). El `HEAD` actual del repositorio remoto de ReXGlue es **v0.16.1** y ya no usa `rex/cvar.h`: migró a `rex::Setting` / `rex/settings_registry.h` (p. ej. `audio_maxqframes` pasó a alias `apu.max_queued_frames`). No mezclar nombres de ambas versiones en `cvar_overrides`.



## 8. Catálogo completo de opciones de desarrollo del juego (540)



Extraídas de `m3-android/app/jni/src/debug_options_table.inc` (generado por `tools/debug_options/gen_native_table.py` desde 541 stubs de registro en `0x827A76E0..0x827B8598`). **No son cvars del SDK**: cada nombre mapea a la dirección del valor del nodo en memoria guest (`node+4`, puntero a cadena ASCII que el getter `sub_821C0750` convierte con `atoi`). «★ Candidato» marca nombres con potencial de rendimiento por reducir trabajo de render o de mundo; **no implica que estén probados ni cableados**.



**Lo que ya sabemos por medición (`docs/team/diagnostico-gpu-24dic.md`, `opciones-graficas.md`)** antes de probar más candidatos:



- **Palancas grandes ya medidas:** sombras (`mcla_no_shadows` — −45,6 % draws, −36,2 % pases, ×2,05 reloj), resolución interna (`640x360` — 29 % → 63 % reloj), MSAA del juego (`6.530 → 2.743 draws/frame`), `noimpostors` (−5 % draws).

- **Candidatos de contenido ya descartados en banco estacionario:** `noprops` (+0,1 % draws), `noparticles` (+0,2 %), `noambientlayer` (+2,0 % y cambia imagen), `notrees` (sin efecto), `noao` (+21 % draws, sin veredicto claro), `drawdistance 0.5` (dentro del ruido). Con las sombras apagadas, el coste restante no está en esos contenidos sino en la traducción CPU de cada draw (`~45 µs/draw`) y la subida de páginas de memoria compartida.

- **Por dónde seguir:** lo que falta medir es el lado del **renderizador** (pases, envíos, resolve, barreras y upload de memoria compartida), no más interruptores de contenido; ver `docs/team/renderizador.md`.



| Opción | Dirección guest | Categoría | ¿La usamos? | Candidato perf. |

|---|---|---|---|---|

| `addplayerwidgets` | `0x8287437C` | Juego/UI | No · catálogo |  |

| `aimodvalue` | `0x828CCC54` | Otros | No · catálogo |  |

| `aimodvalue1` | `0x8288E7F4` | Otros | No · catálogo |  |

| `aimodvalue2` | `0x8288E718` | Otros | No · catálogo |  |

| `aimodvalue3` | `0x8288E664` | Otros | No · catálogo |  |

| `aimodvalue4` | `0x828CCE0C` | Otros | No · catálogo |  |

| `aimodvalue5` | `0x828CCB50` | Otros | No · catálogo |  |

| `aimodvalue6` | `0x828CCC7C` | Otros | No · catálogo |  |

| `aimodvalue7` | `0x828CCD94` | Otros | No · catálogo |  |

| `aimodvalue8` | `0x8288E8D0` | Otros | No · catálogo |  |

| `AIOverrideTuning` | `0x8290A0A0` | Otros | No · catálogo |  |

| `aivperf` | `0x828D814C` | Debug/Perf | No · catálogo |  |

| `allagro` | `0x828CD02C` | Juego/UI | No · catálogo |  |

| `allambientcars` | `0x828CCBB4` | Mundo/tráfico | No · catálogo | ★ |

| `allambientpeds` | `0x8288E81C` | Mundo/tráfico | No · catálogo | ★ |

| `allgrip` | `0x828CD098` | Juego/UI | No · catálogo |  |

| `allroar` | `0x828CD084` | Juego/UI | No · catálogo |  |

| `allsignalsgreen` | `0x8286E7B0` | Juego/UI | No · catálogo |  |

| `allvirtual` | `0x8286CE88` | Juego/UI | No · catálogo |  |

| `allzone` | `0x828CD040` | Mundo/tráfico | No · catálogo |  |

| `ambientcarspawncenter` | `0x828CCC18` | Mundo/tráfico | No · catálogo | ★ |

| `ambientlayerthread` | `0x8288E8F8` | Mundo/tráfico | No · catálogo | ★ |

| `ambientpedspawncenter` | `0x828CCB8C` | Mundo/tráfico | No · catálogo | ★ |

| `ambienttype` | `0x828CC998` | Mundo/tráfico | No · catálogo | ★ |

| `animmachineprint` | `0x828CD244` | Otros | No · catálogo |  |

| `animplayerasopponent` | `0x82874458` | Juego/UI | No · catálogo |  |

| `ao` | `0x8288BB8C` | Render | No · catálogo | ★ |

| `appname` | `0x8283910C` | Otros | No · catálogo |  |

| `archive` | `0x8288BA44` | Otros | No · catálogo |  |

| `assumelosonspawning` | `0x8288E77C` | Mundo/tráfico | No · catálogo | ★ |

| `assumelosonunspawning` | `0x828CCBDC` | Mundo/tráfico | No · catálogo | ★ |

| `assumenolosonspawning` | `0x828CCC40` | Mundo/tráfico | No · catálogo | ★ |

| `assumenolosonunspawning` | `0x8288E6DC` | Mundo/tráfico | No · catálogo | ★ |

| `ati` | `0x828395F4` | Otros | No · catálogo |  |

| `audio` | `0x82834D58` | Audio | No · catálogo |  |

| `audioocclusion` | `0x828369D4` | Render | No · catálogo | ★ |

| `audiooutputchannels` | `0x82831630` | Audio | No · catálogo |  |

| `audiorpfdir` | `0x82831770` | Audio | No · catálogo |  |

| `audiotestslot` | `0x82831748` | Audio | No · catálogo |  |

| `autokick` | `0x828CD510` | Otros | No · catálogo |  |

| `autoprogress` | `0x828CCA80` | Otros | No · catálogo |  |

| `autorunpasses` | `0x828CCDBC` | Otros | No · catálogo |  |

| `bikefakehispeed` | `0x828CD2A8` | Mundo/tráfico | No · catálogo |  |

| `bikeforcelowturnsweep` | `0x828CD2D0` | Mundo/tráfico | No · catálogo |  |

| `blockuntilidle` | `0x828394C4` | Otros | No · catálogo |  |

| `bootscript` | `0x82874778` | Debug/Perf | No · catálogo |  |

| `breakonaddr` | `0x82855920` | Otros | No · catálogo |  |

| `breakonalloc` | `0x8285595C` | Juego/UI | No · catálogo |  |

| `breakonbucket` | `0x8286CE9C` | Otros | No · catálogo |  |

| `bypasscutscenecam` | `0x828CD55C` | Juego/UI | No · catálogo |  |

| `camfocus` | `0x828D7F0C` | Juego/UI | No · catálogo |  |

| `campos` | `0x828D7F20` | Juego/UI | No · catálogo |  |

| `capturestart` | `0x82830A74` | Otros | No · catálogo |  |

| `capturestop` | `0x828309FC` | Otros | No · catálogo |  |

| `car` | `0x828CCEF4` | Mundo/tráfico | No · catálogo |  |

| `car1` | `0x828CCF08` | Mundo/tráfico | No · catálogo |  |

| `careerDebugLvl` | `0x829094CC` | Mundo/tráfico | No · catálogo |  |

| `carName` | `0x828793F4` | Mundo/tráfico | No · catálogo |  |

| `carname` | `0x828CC9C0` | Mundo/tráfico | No · catálogo |  |

| `carname1` | `0x828CCECC` | Mundo/tráfico | No · catálogo |  |

| `cheapaudioeffects` | `0x828367E4` | Audio | No · catálogo |  |

| `cinefixedframe` | `0x828CD4FC` | Render | No · catálogo |  |

| `cinerealtime` | `0x828CD470` | Otros | No · catálogo |  |

| `city` | `0x828CCBC8` | Otros | No · catálogo |  |

| `cleardiskcache` | `0x82855E1C` | Debug/Perf | No · catálogo |  |

| `clearhddcache` | `0x828748DC` | Debug/Perf | No · catálogo |  |

| `collapsechild` | `0x828DA46C` | Otros | No · catálogo |  |

| `colorexpbias` | `0x8283944C` | Otros | No · catálogo |  |

| `commandbuffer` | `0x828309C0` | Otros | No · catálogo |  |

| `controlcfg1` | `0x828CCEB8` | Otros | No · catálogo |  |

| `controlcfg2` | `0x828CCF1C` | Otros | No · catálogo |  |

| `cop` | `0x828CCA58` | Mundo/tráfico | No · catálogo |  |

| `countscriptthreads` | `0x8290AA00` | Debug/Perf | No · catálogo |  |

| `createchild` | `0x828DA480` | Otros | No · catálogo |  |

| `ctfAllBombs` | `0x8286EC4C` | Juego/UI | No · catálogo |  |

| `ctfFlagLimit` | `0x828CD0B4` | Otros | No · catálogo |  |

| `ctfTimeLimit` | `0x828CD0DC` | Otros | No · catálogo |  |

| `cutsceneindex` | `0x828CCE20` | Juego/UI | No · catálogo |  |

| `cutsceneshadows` | `0x8287E0D4` | Render | No · catálogo | ★ |

| `cyclegamefe` | `0x8288E7CC` | Otros | No · catálogo |  |

| `cyclelods` | `0x8287C754` | Render | No · catálogo | ★ |

| `d3dsinglestep` | `0x82839500` | Otros | No · catálogo |  |

| `damagespew` | `0x8288DD98` | Juego/UI | No · catálogo |  |

| `debugcamcuts` | `0x828CD548` | Debug/Perf | No · catálogo |  |

| `debugcharactercuts` | `0x828CD158` | Debug/Perf | No · catálogo |  |

| `debugcruisingroutes` | `0x82909618` | Debug/Perf | No · catálogo |  |

| `debugoccluders` | `0x8283873C` | Render | No · catálogo | ★ |

| `debugrailnet` | `0x8286E7D8` | Debug/Perf | No · catálogo |  |

| `debugshaders` | `0x82839514` | Render | No · catálogo |  |

| `deletesave` | `0x8286D83C` | Otros | No · catálogo |  |

| `demo` | `0x828CCA44` | Otros | No · catálogo |  |

| `devautotrans` | `0x82874344` | Otros | No · catálogo |  |

| `devmanualtrans` | `0x82874330` | Otros | No · catálogo |  |

| `devmenus` | `0x828CC9AC` | Juego/UI | No · catálogo |  |

| `devonlycars` | `0x828CD018` | Mundo/tráfico | No · catálogo |  |

| `devonlyraces` | `0x8288E768` | Juego/UI | No · catálogo |  |

| `disablebreakingimpulses` | `0x828FF7A4` | Otros | No · catálogo | ★ |

| `disablecarcommandbuffers` | `0x8288D5F8` | Mundo/tráfico | No · catálogo | ★ |

| `disablefemdriveranim` | `0x82874430` | Otros | No · catálogo | ★ |

| `disableopponenthires` | `0x82874558` | Otros | No · catálogo | ★ |

| `disablepreracetaunt` | `0x828CD4D4` | Juego/UI | No · catálogo | ★ |

| `disablereadahead` | `0x82860854` | Otros | No · catálogo | ★ |

| `disablesave` | `0x8286D850` | Otros | No · catálogo | ★ |

| `disableStatUpload` | `0x82879428` | Debug/Perf | No · catálogo | ★ |

| `displaystreamingqueue` | `0x8286CE58` | Otros | No · catálogo |  |

| `dongle` | `0x8286D864` | Otros | No · catálogo |  |

| `drawablecontainersize` | `0x829054F4` | Render | No · catálogo | ★ |

| `drawcheckpoints` | `0x828746E0` | Render | No · catálogo | ★ |

| `drawcorridor` | `0x8287473C` | Render | No · catálogo | ★ |

| `drawdistance` | `0x8287952C` | Render | No · catálogo | ★ |

| `drawfollow` | `0x8290AC3C` | Render | No · catálogo | ★ |

| `drawobstacles` | `0x828746CC` | Render | No · catálogo | ★ |

| `drawraceline` | `0x828746B8` | Render | No · catálogo | ★ |

| `drawwindowclipplane` | `0x8288DD20` | Render | No · catálogo | ★ |

| `dumpleaks` | `0x8286CEB0` | Debug/Perf | No · catálogo |  |

| `dynmixerwidgets` | `0x8286D02C` | Otros | No · catálogo |  |

| `ekg` | `0x8287478C` | Otros | No · catálogo |  |

| `emulatevehvis` | `0x828745C8` | Otros | No · catálogo |  |

| `enablehqrender` | `0x8287E070` | Render | No · catálogo |  |

| `eventdebuginfo` | `0x82908774` | Debug/Perf | No · catálogo |  |

| `extracarname` | `0x8288E5C4` | Mundo/tráfico | No · catálogo |  |

| `extrad3dmem` | `0x82830A88` | Debug/Perf | No · catálogo |  |

| `extraheapmem` | `0x82830A38` | Debug/Perf | No · catálogo |  |

| `extraoversample` | `0x82874810` | Render | No · catálogo |  |

| `ezdamage` | `0x8288E114` | Juego/UI | No · catálogo |  |

| `fakedlcreboot` | `0x828CC9D4` | Otros | No · catálogo |  |

| `fakerez` | `0x8287E098` | Juego/UI | No · catálogo |  |

| `fastdraw` | `0x8287E110` | Render | No · catálogo | ★ |

| `fastrez` | `0x8287E0C0` | Juego/UI | No · catálogo | ★ |

| `fastVehShadows` | `0x8288DD34` | Render | Sí · cableada → `mcla_fast_vehicle_shadows` | ★ |

| `fixedSizeCarConfigExport` | `0x828CD004` | Mundo/tráfico | No · catálogo |  |

| `fixedtrafficboxlength` | `0x8288E6B4` | Mundo/tráfico | No · catálogo | ★ |

| `fixedtrafficboxwidth` | `0x8288E830` | Mundo/tráfico | No · catálogo | ★ |

| `flashdesignertraffic` | `0x828CCDD0` | Mundo/tráfico | No · catálogo | ★ |

| `force_aclass` | `0x828CCFAC` | Otros | No · catálogo | ★ |

| `force_bclass` | `0x828CCF84` | Otros | No · catálogo | ★ |

| `force_cclass` | `0x828CCF70` | Otros | No · catálogo | ★ |

| `force_dclass` | `0x828CCF98` | Otros | No · catálogo | ★ |

| `forcebigsession` | `0x8288DD48` | Otros | No · catálogo | ★ |

| `forcebootcd` | `0x82860C08` | Otros | No · catálogo | ★ |

| `forcecaminterest` | `0x8287458C` | Juego/UI | No · catálogo | ★ |

| `forcediskcache` | `0x82874864` | Debug/Perf | No · catálogo | ★ |

| `forcefemdriver` | `0x828744E0` | Otros | No · catálogo | ★ |

| `forceheadless` | `0x828CD144` | Otros | No · catálogo | ★ |

| `forceidentityface` | `0x828CD1D0` | Otros | No · catálogo | ★ |

| `forceidentitypose` | `0x828CD1A8` | Otros | No · catálogo | ★ |

| `forceplayeraudioocclusion` | `0x8288D74C` | Render | No · catálogo | ★ |

| `forcePowerupsOn` | `0x828CD0C8` | Otros | No · catálogo | ★ |

| `forcepreracetaunt` | `0x828CD4E8` | Juego/UI | No · catálogo | ★ |

| `forcereadahead` | `0x82860868` | Otros | No · catálogo | ★ |

| `forcesubtitles` | `0x8286D7D8` | Otros | No · catálogo | ★ |

| `forcezeropose` | `0x828CD1BC` | Juego/UI | No · catálogo | ★ |

| `fpz` | `0x828395CC` | Otros | No · catálogo |  |

| `fragcachewarn` | `0x828D4F74` | Debug/Perf | No · catálogo |  |

| `fragdebug` | `0x8290AD64` | Debug/Perf | No · catálogo |  |

| `fragdebug2` | `0x8290AD50` | Debug/Perf | No · catálogo |  |

| `fraggeo` | `0x828D7514` | Otros | No · catálogo |  |

| `fragresdir` | `0x828D510C` | Otros | No · catálogo |  |

| `fragtune` | `0x8290AA40` | Otros | No · catálogo |  |

| `framelock` | `0x8287948C` | Render | No · catálogo | ★ |

| `framerate` | `0x82879450` | Render | No · catálogo | ★ |

| `frametime` | `0x82839134` | Render | No · catálogo | ★ |

| `fullscreen` | `0x828390A8` | Otros | No · catálogo |  |

| `fullsoundhierarchy` | `0x82831D24` | Audio | No · catálogo |  |

| `fullstreamingspew` | `0x8286CE6C` | Otros | No · catálogo |  |

| `gfxcapturestart` | `0x82830AD0` | Otros | No · catálogo |  |

| `gfxcapturestop` | `0x82830ABC` | Otros | No · catálogo |  |

| `globalroaddensity` | `0x8288E7B8` | Mundo/tráfico | No · catálogo | ★ |

| `hdr` | `0x82839550` | Otros | No · catálogo |  |

| `height` | `0x828394EC` | Otros | No · catálogo |  |

| `hidewindow` | `0x82839F24` | Otros | No · catálogo |  |

| `hudflash` | `0x8286E6E8` | Juego/UI | No · catálogo |  |

| `hydraulics` | `0x82874408` | Otros | No · catálogo |  |

| `ignoreazimuth` | `0x8288D5B4` | Otros | No · catálogo |  |

| `keepTelem` | `0x828743F4` | Otros | No · catálogo |  |

| `lang` | `0x828CCF44` | Otros | No · catálogo |  |

| `latestaudio` | `0x8286CFA4` | Audio | No · catálogo |  |

| `layerDebug` | `0x82874908` | Mundo/tráfico | No · catálogo |  |

| `layerHeapSanity` | `0x828748F4` | Mundo/tráfico | No · catálogo |  |

| `layout` | `0x828CCAF8` | Otros | No · catálogo |  |

| `layoutmode` | `0x8288E8A8` | Otros | No · catálogo |  |

| `leaktest` | `0x82879300` | Debug/Perf | No · catálogo |  |

| `level` | `0x828CCD30` | Otros | No · catálogo |  |

| `LoadAllCityPages` | `0x82879540` | Juego/UI | No · catálogo |  |

| `loadcustomcontrols` | `0x828CCFE0` | Otros | No · catálogo |  |

| `loadmaterials` | `0x8283A578` | Render | No · catálogo |  |

| `loadreplay` | `0x8286EC78` | Juego/UI | No · catálogo |  |

| `localbank` | `0x828391AC` | Otros | No · catálogo |  |

| `localCtfTune` | `0x8286EC60` | Otros | No · catálogo |  |

| `localexplosiontuning` | `0x8287E17C` | Otros | No · catálogo |  |

| `localhost` | `0x8285590C` | Otros | No · catálogo |  |

| `locallighttuning` | `0x8287E294` | Render | No · catálogo |  |

| `localMcNetTune` | `0x8286F350` | Debug/Perf | No · catálogo |  |

| `localpoweruptuning` | `0x8290ABF0` | Otros | No · catálogo |  |

| `localshaders` | `0x8288B9B4` | Render | No · catálogo |  |

| `localsubtitles` | `0x8286D7C4` | Otros | No · catálogo |  |

| `localuimeshes` | `0x8290A9E8` | Juego/UI | No · catálogo |  |

| `localuitune` | `0x829061C0` | Juego/UI | No · catálogo |  |

| `logallocstack` | `0x82855934` | Debug/Perf | No · catálogo |  |

| `logmemory` | `0x82855948` | Debug/Perf | No · catálogo |  |

| `logopen` | `0x82830A9C` | Debug/Perf | No · catálogo |  |

| `logstart` | `0x82830AF8` | Debug/Perf | No · catálogo |  |

| `logstop` | `0x82830A10` | Debug/Perf | No · catálogo |  |

| `lowrescity` | `0x8287C83C` | Otros | No · catálogo | ★ |

| `makeswf` | `0x8290A580` | Otros | No · catálogo |  |

| `manualtrans` | `0x82874358` | Otros | No · catálogo |  |

| `marketing` | `0x828745A0` | Otros | No · catálogo |  |

| `maskneck` | `0x828CD280` | Otros | No · catálogo |  |

| `maxarcadeopponents` | `0x828CCE5C` | Otros | No · catálogo |  |

| `maxtexturesize` | `0x828390BC` | Render | No · catálogo |  |

| `measure` | `0x8286CDFC` | Otros | No · catálogo |  |

| `memtunearchive` | `0x828748C8` | Debug/Perf | No · catálogo |  |

| `minimach` | `0x828CD2F8` | Otros | No · catálogo |  |

| `missingfilesarefatal` | `0x82855988` | Otros | No · catálogo |  |

| `mission` | `0x82909544` | Juego/UI | No · catálogo |  |

| `modvalue` | `0x828743CC` | Otros | No · catálogo |  |

| `money` | `0x82909498` | Otros | No · catálogo |  |

| `multisample` | `0x828394D8` | Otros | No · catálogo |  |

| `musicmanager` | `0x8286D104` | Audio | No · catálogo |  |

| `netAllowOneRacerRaces` | `0x82872348` | Debug/Perf | No · catálogo |  |

| `netAutoConnect` | `0x8286F3B0` | Debug/Perf | No · catálogo |  |

| `netCxnMgrWarning` | `0x828D76F4` | Debug/Perf | No · catálogo |  |

| `netDebug` | `0x828D7DE0` | Debug/Perf | No · catálogo |  |

| `netDebugPolicies` | `0x8286F2A4` | Debug/Perf | No · catálogo |  |

| `netdemo` | `0x8288E5EC` | Debug/Perf | No · catálogo |  |

| `netDisableAutoJoinOwnRace` | `0x82872318` | Debug/Perf | No · catálogo |  |

| `netFakeDrop` | `0x8286F33C` | Debug/Perf | No · catálogo |  |

| `netFakeLatency` | `0x8286F290` | Debug/Perf | No · catálogo |  |

| `nethost` | `0x82874824` | Debug/Perf | No · catálogo |  |

| `netjoin` | `0x82874764` | Debug/Perf | No · catálogo |  |

| `netLog` | `0x8286F1F8` | Debug/Perf | No · catálogo |  |

| `netLogHDD` | `0x8286F3D8` | Debug/Perf | No · catálogo |  |

| `netmaxpeers` | `0x82874838` | Debug/Perf | No · catálogo |  |

| `netMaxPlayers` | `0x82872304` | Debug/Perf | No · catálogo |  |

| `netNoDeltaComp` | `0x8286F39C` | Debug/Perf | No · catálogo |  |

| `netPort` | `0x8286F20C` | Debug/Perf | No · catálogo |  |

| `netPowerupsInRaces` | `0x8287235C` | Debug/Perf | No · catálogo |  |

| `netRandomHostMigrations` | `0x828741F0` | Debug/Perf | No · catálogo |  |

| `netRequestRaceDelay` | `0x82872334` | Debug/Perf | No · catálogo |  |

| `netShowDebug` | `0x8286F3C4` | Debug/Perf | No · catálogo |  |

| `netTightLogon` | `0x8286F1E4` | Debug/Perf | No · catálogo |  |

| `netVersion` | `0x8286F328` | Debug/Perf | No · catálogo |  |

| `netwait` | `0x828747FC` | Debug/Perf | No · catálogo |  |

| `netWaitTimeForLoad` | `0x8286EC00` | Debug/Perf | No · catálogo |  |

| `noaa` | `0x8287E0FC` | Render | No · catálogo | ★ |

| `noai` | `0x828CCB3C` | Otros | No · catálogo | ★ |

| `noaiburnout` | `0x828CCBF0` | Otros | No · catálogo | ★ |

| `noainitro` | `0x828746F4` | Otros | No · catálogo | ★ |

| `noairevving` | `0x82874690` | Otros | No · catálogo | ★ |

| `noalloccharinstondemand` | `0x828CD5C0` | Juego/UI | No · catálogo | ★ |

| `noambientdamage` | `0x8290F434` | Mundo/tráfico | No · catálogo | ★ |

| `noambientlayer` | `0x828CCCE0` | Mundo/tráfico | Sí · cableada → `mcla_no_ambient_layer` | ★ |

| `noambientspawn` | `0x8288E808` | Mundo/tráfico | Sí · indirecta → `mcla_no_ambient_spawn (cierra compuertas, no escribe este nodo)` | ★ |

| `noambientunspawn` | `0x828CCC2C` | Mundo/tráfico | No · catálogo | ★ |

| `noao` | `0x8288BB64` | Render | Sí · cableada → `mcla_no_ao` | ★ |

| `noaudio` | `0x82834D6C` | Audio | No · catálogo | ★ |

| `noaudioocclusion` | `0x828369E8` | Render | No · catálogo | ★ |

| `noaudiorpfs` | `0x82831784` | Audio | No · catálogo | ★ |

| `noaudiothread` | `0x82834D80` | Audio | No · catálogo | ★ |

| `noautomatictraffic` | `0x828CC984` | Mundo/tráfico | No · catálogo | ★ |

| `nobasecategory` | `0x8283682C` | Otros | No · catálogo | ★ |

| `nobikeshifting` | `0x828CD294` | Mundo/tráfico | No · catálogo | ★ |

| `noblendshapes` | `0x828CD1F8` | Otros | No · catálogo | ★ |

| `noburnout` | `0x8288E614` | Otros | No · catálogo | ★ |

| `nocamwidgets` | `0x82874578` | Juego/UI | No · catálogo | ★ |

| `nocardrivers` | `0x82874530` | Mundo/tráfico | No · catálogo | ★ |

| `nocareer` | `0x829094F4` | Mundo/tráfico | No · catálogo | ★ |

| `nocarparts` | `0x8288E000` | Mundo/tráfico | No · catálogo | ★ |

| `noCharCloth` | `0x828D5134` | Otros | No · catálogo | ★ |

| `nocineanimpacks` | `0x828CD498` | Otros | No · catálogo | ★ |

| `nocinematics` | `0x828CCEE0` | Otros | No · catálogo | ★ |

| `nocitypaging` | `0x8287C850` | Otros | No · catálogo | ★ |

| `nocommandbuffers` | `0x82830A24` | Otros | No · catálogo | ★ |

| `nocpv` | `0x8283CBB4` | Otros | No · catálogo | ★ |

| `nocpvs` | `0x8288E8E4` | Otros | No · catálogo | ★ |

| `nocsprobeslope` | `0x828CD1E4` | Otros | No · catálogo | ★ |

| `nocutscenes` | `0x828CD45C` | Juego/UI | No · catálogo | ★ |

| `nodamage` | `0x8288E68C` | Juego/UI | No · catálogo | ★ |

| `nodevmenus` | `0x82907368` | Juego/UI | No · catálogo | ★ |

| `nodownloadablecontent` | `0x82874878` | Otros | No · catálogo | ★ |

| `nodrawablecontainer` | `0x829054E0` | Render | No · catálogo | ★ |

| `noeclecticmusic` | `0x8286D08C` | Audio | No · catálogo | ★ |

| `noelectronicmusic` | `0x8286D050` | Audio | No · catálogo | ★ |

| `noEnvCloth` | `0x828D5148` | Otros | No · catálogo | ★ |

| `nofeedback` | `0x828CCF58` | Otros | No · catálogo | ★ |

| `nofragarticulation` | `0x828D5120` | Otros | No · catálogo | ★ |

| `nofragbreak` | `0x828D4F88` | Otros | No · catálogo | ★ |

| `nofreewayoptimization` | `0x828CCB20` | Otros | No · catálogo | ★ |

| `nofsblur` | `0x8288BA84` | Render | Sí · cableada → `mcla_no_fs_blur` | ★ |

| `nogaragewidgets` | `0x82908D70` | Otros | No · catálogo | ★ |

| `nogfxonly` | `0x8288D134` | Otros | No · catálogo | ★ |

| `nographics` | `0x82839198` | Otros | No · catálogo | ★ |

| `nohangoutpeds` | `0x828CD484` | Mundo/tráfico | No · catálogo | ★ |

| `nohardrockmusic` | `0x8286D0DC` | Audio | No · catálogo | ★ |

| `nohdcaching` | `0x82849504` | Otros | No · catálogo | ★ |

| `nohddcache` | `0x828748A0` | Debug/Perf | No · catálogo | ★ |

| `noheadless` | `0x828CD180` | Otros | No · catálogo | ★ |

| `nohiphopmusic` | `0x8286D078` | Audio | No · catálogo | ★ |

| `nohwtnl` | `0x8283953C` | Otros | No · catálogo | ★ |

| `noimpostors` | `0x8288D0DC` | Render | Sí · cableada → `mcla_no_impostors / config.no_impostors` | ★ |

| `noloadaudio` | `0x8286CF90` | Audio | No · catálogo | ★ |

| `noloadmovie` | `0x828747A0` | Otros | No · catálogo | ★ |

| `nolod` | `0x8287CD14` | Render | No · catálogo | ★ |

| `nolookatoverlay` | `0x828CD258` | Otros | No · catálogo | ★ |

| `nomaskcameratrans` | `0x828745B4` | Juego/UI | No · catálogo | ★ |

| `nomenutocam` | `0x828CD620` | Juego/UI | No · catálogo | ★ |

| `nomixface` | `0x828CD26C` | Otros | No · catálogo | ★ |

| `nomotionblur` | `0x8288BA98` | Render | No · catálogo | ★ |

| `nomousepointer` | `0x8283915C` | Otros | No · catálogo | ★ |

| `nomtstreamingqueue` | `0x8288BA1C` | Otros | No · catálogo | ★ |

| `nomusic` | `0x8286D0B4` | Audio | No · catálogo | ★ |

| `noocclusion` | `0x8288BBA0` | Render | No · catálogo | ★ |

| `noparkedcars` | `0x828CCA10` | Mundo/tráfico | No · catálogo | ★ |

| `noparticles` | `0x8287E1C8` | Render | Sí · cableada → `mcla_no_particles` | ★ |

| `nopeds` | `0x828CCDF8` | Mundo/tráfico | No · catálogo | ★ |

| `nopoliceradio` | `0x8290A0CC` | Otros | No · catálogo | ★ |

| `nopowerup` | `0x828CCD58` | Otros | No · catálogo | ★ |

| `noprops` | `0x828CCB0C` | Render | Sí · cableada → `mcla_no_props` | ★ |

| `nopvs` | `0x8288BBB4` | Otros | No · catálogo | ★ |

| `noraceshadows` | `0x8288B9C8` | Render | Sí · cableada → `mcla_no_race_shadows` | ★ |

| `noracestarter` | `0x828CD4C0` | Juego/UI | No · catálogo | ★ |

| `noragdoll` | `0x828744A8` | Otros | No · catálogo | ★ |

| `norockmusic` | `0x8286D0C8` | Audio | No · catálogo | ★ |

| `nort` | `0x8288BA30` | Otros | No · catálogo | ★ |

| `norubberband` | `0x8290AC28` | Otros | No · catálogo | ★ |

| `nosave` | `0x8286D878` | Otros | No · catálogo | ★ |

| `noscripts` | `0x828CCAA8` | Debug/Perf | No · catálogo | ★ |

| `noshaderpatching` | `0x82839528` | Render | No · catálogo | ★ |

| `noshadows` | `0x8287E084` | Render | Sí · cableada → `mcla_no_shadows (máscara de fases, no escribe este nodo)` | ★ |

| `nosharingrendertargetmem` | `0x8287E0E8` | Render | No · catálogo | ★ |

| `nospecialabilities` | `0x828CD054` | Otros | No · catálogo | ★ |

| `nospeechmissingasset` | `0x8286D11C` | Otros | No · catálogo | ★ |

| `nospuaudio` | `0x82831654` | Audio | No · catálogo | ★ |

| `nospucollide` | `0x828FF750` | Audio | No · catálogo | ★ |

| `nossttrail` | `0x8288DD5C` | Otros | No · catálogo | ★ |

| `nostringBAM` | `0x8286E454` | Otros | No · catálogo | ★ |

| `noswapearly` | `0x82879464` | Otros | No · catálogo | ★ |

| `notechnomusic` | `0x8286D0A0` | Audio | No · catálogo | ★ |

| `nothreadai` | `0x8290A08C` | Debug/Perf | No · catálogo | ★ |

| `notitlestorage` | `0x8287488C` | Otros | No · catálogo | ★ |

| `notraffic` | `0x828CCA24` | Mundo/tráfico | No · catálogo | ★ |

| `notrafficaudio` | `0x8288E790` | Mundo/tráfico | No · catálogo | ★ |

| `notrafficclearing` | `0x828CCAD0` | Mundo/tráfico | No · catálogo | ★ |

| `notrafficssd` | `0x8288E8BC` | Mundo/tráfico | No · catálogo | ★ |

| `notrees` | `0x8288D0F0` | Render | Sí · cableada → `mcla_no_trees` | ★ |

| `notreeshadows` | `0x8288D0C8` | Render | No · catálogo | ★ |

| `notriggeredintersections` | `0x828CCD08` | Otros | No · catálogo | ★ |

| `notriggeredroaddensity` | `0x828CCE34` | Mundo/tráfico | No · catálogo | ★ |

| `notriggeredtraffic` | `0x828CCABC` | Mundo/tráfico | No · catálogo | ★ |

| `notuneparticles` | `0x828D4D74` | Render | No · catálogo | ★ |

| `notutorials` | `0x82909558` | Otros | No · catálogo | ★ |

| `noumbra` | `0x8288BB50` | Otros | No · catálogo | ★ |

| `novblank` | `0x82839424` | Otros | No · catálogo | ★ |

| `nowaveslots` | `0x828316E8` | Otros | No · catálogo | ★ |

| `nowestrapmusic` | `0x8286D0F0` | Audio | No · catálogo | ★ |

| `nowind` | `0x828CD5AC` | Otros | No · catálogo | ★ |

| `nullhardware` | `0x828390E4` | Otros | No · catálogo |  |

| `numcontactgroups` | `0x828FF790` | Otros | No · catálogo |  |

| `numcontacts` | `0x828FF7B8` | Otros | No · catálogo |  |

| `numcontactspergroup` | `0x828FF7CC` | Otros | No · catálogo |  |

| `numlaps` | `0x828CCD6C` | Otros | No · catálogo |  |

| `numopponents` | `0x8288E63C` | Otros | No · catálogo |  |

| `numviews` | `0x828CCB64` | Otros | No · catálogo |  |

| `oneambient` | `0x8288E894` | Mundo/tráfico | No · catálogo | ★ |

| `oneofeachambient` | `0x828CCCCC` | Mundo/tráfico | No · catálogo | ★ |

| `oneprop` | `0x8290ABB4` | Render | No · catálogo | ★ |

| `onlyproxyambients` | `0x8288E7A4` | Mundo/tráfico | No · catálogo | ★ |

| `oppcarname` | `0x8288E6C8` | Mundo/tráfico | No · catálogo |  |

| `oppcarname1` | `0x8288E880` | Mundo/tráfico | No · catálogo |  |

| `oppcarname2` | `0x828CCA6C` | Mundo/tráfico | No · catálogo |  |

| `oppcarname3` | `0x8288E844` | Mundo/tráfico | No · catálogo |  |

| `oppcarname4` | `0x828CCCB8` | Mundo/tráfico | No · catálogo |  |

| `oppcarname5` | `0x8288E858` | Mundo/tráfico | No · catálogo |  |

| `oppcarname6` | `0x8288E72C` | Mundo/tráfico | No · catálogo |  |

| `oppdifficulty` | `0x8288E6A0` | Otros | No · catálogo |  |

| `opponent` | `0x8288E600` | Otros | No · catálogo |  |

| `opponentaudio` | `0x828745EC` | Audio | No · catálogo |  |

| `opponentcharname1` | `0x82874654` | Otros | No · catálogo |  |

| `opponentcharname2` | `0x82874640` | Otros | No · catálogo |  |

| `opponentcharname3` | `0x82874604` | Otros | No · catálogo |  |

| `opponentcharname4` | `0x8287462C` | Otros | No · catálogo |  |

| `opponentcharname5` | `0x82874618` | Otros | No · catálogo |  |

| `opponentcharname6` | `0x82874668` | Otros | No · catálogo |  |

| `opponentdamage` | `0x828CCA94` | Juego/UI | No · catálogo |  |

| `opponentmod` | `0x8288E90C` | Otros | No · catálogo |  |

| `orthoheight` | `0x828747E8` | Otros | No · catálogo |  |

| `outputLogFile` | `0x82830AE4` | Debug/Perf | No · catálogo |  |

| `particleaudiospew` | `0x8287E1A0` | Render | No · catálogo | ★ |

| `partLoadWait` | `0x8288DD70` | Otros | No · catálogo |  |

| `path` | `0x82860704` | Otros | No · catálogo |  |

| `pedaudioname` | `0x82909F8C` | Mundo/tráfico | No · catálogo | ★ |

| `peds` | `0x8288E678` | Mundo/tráfico | No · catálogo | ★ |

| `pedsonline` | `0x828CCAE4` | Mundo/tráfico | No · catálogo | ★ |

| `physicsupdates` | `0x82879478` | Otros | No · catálogo |  |

| `pixannotation` | `0x828395E0` | Otros | No · catálogo |  |

| `playercharname1` | `0x8287446C` | Juego/UI | No · catálogo |  |

| `playercharname2` | `0x8287451C` | Juego/UI | No · catálogo |  |

| `playercharname3` | `0x828744F4` | Juego/UI | No · catálogo |  |

| `playercharname4` | `0x82874444` | Juego/UI | No · catálogo |  |

| `playercharname5` | `0x82874508` | Juego/UI | No · catálogo |  |

| `playercharname6` | `0x82874544` | Juego/UI | No · catálogo |  |

| `playercharname7` | `0x82874480` | Juego/UI | No · catálogo |  |

| `playercharname8` | `0x82874494` | Juego/UI | No · catálogo |  |

| `players` | `0x828CCC68` | Juego/UI | No · catálogo |  |

| `pneumatics` | `0x828743B8` | Otros | No · catálogo |  |

| `policespeechfullroadspew` | `0x8290A0B8` | Mundo/tráfico | No · catálogo |  |

| `powerconsole` | `0x82839184` | Otros | No · catálogo |  |

| `preracecutscene` | `0x828CD4AC` | Juego/UI | No · catálogo |  |

| `presentflags` | `0x828CC9FC` | Otros | No · catálogo |  |

| `pretendwheel` | `0x82874398` | Otros | No · catálogo |  |

| `printmissioninfo` | `0x8290958C` | Juego/UI | No · catálogo |  |

| `printracenames` | `0x828CCE70` | Debug/Perf | No · catálogo |  |

| `prop` | `0x8290AA2C` | Render | No · catálogo | ★ |

| `propaudiospew` | `0x8290AB74` | Render | No · catálogo | ★ |

| `props` | `0x828D4CC0` | Render | No · catálogo | ★ |

| `ptxtexdict` | `0x8287E1DC` | Render | No · catálogo |  |

| `purchasedflags` | `0x8288E5D8` | Otros | No · catálogo |  |

| `pvs` | `0x8288BBC8` | Otros | No · catálogo |  |

| `quitonleak` | `0x828794B4` | Juego/UI | No · catálogo |  |

| `quitonload` | `0x82879314` | Juego/UI | No · catálogo |  |

| `racecopchase` | `0x8288E754` | Mundo/tráfico | No · catálogo |  |

| `raceeditor` | `0x8286EBD4` | Juego/UI | No · catálogo |  |

| `racename` | `0x828CCC90` | Juego/UI | No · catálogo |  |

| `rag` | `0x82839120` | Otros | No · catálogo |  |

| `ragAddr` | `0x82839148` | Otros | No · catálogo |  |

| `ragviewer` | `0x828390D0` | Otros | No · catálogo |  |

| `randomseed` | `0x828608A4` | Otros | No · catálogo |  |

| `rawanimpack` | `0x828CD5D4` | Otros | No · catálogo |  |

| `rawcartype` | `0x8288DFEC` | Mundo/tráfico | No · catálogo |  |

| `rawlayout` | `0x82909604` | Otros | No · catálogo |  |

| `rawlighting` | `0x8287E2FC` | Render | No · catálogo |  |

| `rawMcUiClassTune` | `0x8286E5EC` | Juego/UI | No · catálogo |  |

| `rawparticles` | `0x8287E1F0` | Render | No · catálogo | ★ |

| `rawprops` | `0x82879338` | Render | No · catálogo | ★ |

| `rawrailnet` | `0x8286E7C4` | Debug/Perf | No · catálogo |  |

| `realtime` | `0x8287943C` | Otros | No · catálogo |  |

| `rearview` | `0x8287E0AC` | Otros | No · catálogo |  |

| `recordrace` | `0x828746A4` | Juego/UI | No · catálogo |  |

| `recordracedir` | `0x82874728` | Juego/UI | No · catálogo |  |

| `recordracetimes` | `0x82874714` | Juego/UI | No · catálogo |  |

| `redeliver` | `0x82907354` | Otros | No · catálogo |  |

| `regenfragdistricts` | `0x828D4CAC` | Otros | No · catálogo |  |

| `regenfrags` | `0x828D4CD4` | Otros | No · catálogo |  |

| `remotebank` | `0x82839170` | Otros | No · catálogo |  |

| `rlDebug` | `0x828D7E1C` | Debug/Perf | No · catálogo |  |

| `rmptfxpath` | `0x828D4D50` | Otros | No · catálogo |  |

| `rtspew` | `0x8288BA08` | Otros | No · catálogo |  |

| `rubberband` | `0x8290AC14` | Otros | No · catálogo |  |

| `savereplay` | `0x8286EC8C` | Juego/UI | No · catálogo |  |

| `savevinyls` | `0x8288DFCC` | Otros | No · catálogo |  |

| `script` | `0x828CCD1C` | Debug/Perf | No · catálogo |  |

| `separatedevcams` | `0x828D7EF8` | Juego/UI | No · catálogo |  |

| `shadows` | `0x828309D4` | Render | No · catálogo | ★ |

| `shortreplay` | `0x828CCFCC` | Juego/UI | No · catálogo |  |

| `showframerate` | `0x8287C800` | Render | No · catálogo | ★ |

| `showmemory` | `0x8287CD3C` | Debug/Perf | No · catálogo |  |

| `showpickups` | `0x828743E0` | Debug/Perf | No · catálogo |  |

| `showstreammem` | `0x8287CD28` | Debug/Perf | No · catálogo |  |

| `showstreamq` | `0x8287C828` | Debug/Perf | No · catálogo |  |

| `simplesimonly` | `0x8288E6F0` | Otros | No · catálogo |  |

| `snuCpu` | `0x828721BC` | Otros | No · catálogo |  |

| `spawnaroundcamera` | `0x828CCBA0` | Mundo/tráfico | No · catálogo | ★ |

| `spewhandlebardebug` | `0x828CD230` | Debug/Perf | No · catálogo |  |

| `spewsongnames` | `0x8286D064` | Otros | No · catálogo |  |

| `spuCityCull` | `0x8287C768` | Audio | No · catálogo |  |

| `spucollide` | `0x828FF764` | Audio | No · catálogo |  |

| `srgb` | `0x82839E1C` | Otros | No · catálogo |  |

| `startPos` | `0x828CCE88` | Otros | No · catálogo |  |

| `stateLoadEcho` | `0x82908CB4` | Debug/Perf | No · catálogo |  |

| `staticTOD` | `0x8287E2BC` | Debug/Perf | No · catálogo |  |

| `stoponclosedroads` | `0x828CCCF4` | Mundo/tráfico | No · catálogo |  |

| `stringid` | `0x8286E440` | Otros | No · catálogo |  |

| `stringspew` | `0x8286E468` | Otros | No · catálogo |  |

| `subtitles` | `0x828CCF30` | Otros | No · catálogo |  |

| `swapearly` | `0x828794A0` | Otros | No · catálogo |  |

| `synchronous` | `0x8283D208` | Otros | No · catálogo |  |

| `teammode` | `0x8288E740` | Otros | No · catálogo |  |

| `test16` | `0x828309E8` | Debug/Perf | No · catálogo |  |

| `test4xAA` | `0x82830A4C` | Render | No · catálogo | ★ |

| `testprop` | `0x8290ABA0` | Render | No · catálogo | ★ |

| `testragdoll` | `0x828CD2BC` | Debug/Perf | No · catálogo |  |

| `testroute` | `0x828CCD44` | Debug/Perf | No · catálogo |  |

| `testspeedculldriveranim` | `0x828CD21C` | Debug/Perf | No · catálogo |  |

| `testtrailers` | `0x8288E86C` | Debug/Perf | No · catálogo |  |

| `timeofday` | `0x8287E2A8` | Otros | No · catálogo |  |

| `topmost` | `0x828390F8` | Otros | No · catálogo |  |

| `tracesize` | `0x828559C4` | Debug/Perf | No · catálogo |  |

| `tuneagro` | `0x8288D978` | Otros | No · catálogo |  |

| `tunecharshaders` | `0x828CD598` | Render | No · catálogo |  |

| `tunecheckpointcolors` | `0x8286ED00` | Otros | No · catálogo |  |

| `tunegrip` | `0x8288D964` | Otros | No · catálogo |  |

| `tunelicenseplates` | `0x8288DD0C` | Otros | No · catálogo |  |

| `tunelocalcheckpoints` | `0x8286EF98` | Otros | No · catálogo |  |

| `tuneprops` | `0x8290AA54` | Render | No · catálogo | ★ |

| `tunepulse` | `0x8288DC04` | Otros | No · catálogo |  |

| `tunerims` | `0x8288DD84` | Otros | No · catálogo |  |

| `tuneroar` | `0x8288D878` | Otros | No · catálogo |  |

| `tunexml` | `0x8290AA18` | Otros | No · catálogo |  |

| `tunezone` | `0x8288D864` | Mundo/tráfico | No · catálogo |  |

| `twenty` | `0x82830A60` | Otros | No · catálogo |  |

| `uispew` | `0x8286D7EC` | Juego/UI | No · catálogo |  |

| `umbra` | `0x8288BB78` | Otros | No · catálogo |  |

| `unlimitedainitrous` | `0x8287467C` | Otros | No · catálogo |  |

| `unlimiteddamage` | `0x828CCE48` | Juego/UI | No · catálogo |  |

| `UnlimitedNitrous` | `0x8288DCCC` | Otros | No · catálogo |  |

| `unlimitednitrous` | `0x8288E704` | Otros | No · catálogo |  |

| `unlimitedspecial` | `0x828CCCA4` | Otros | No · catálogo |  |

| `unlockabilities` | `0x828CC9E8` | Juego/UI | No · catálogo |  |

| `unlockall` | `0x8288E7E0` | Juego/UI | No · catálogo |  |

| `unlockcareer` | `0x82909530` | Mundo/tráfico | No · catálogo |  |

| `unlockcities` | `0x828CCC04` | Juego/UI | No · catálogo |  |

| `unlockcustomization` | `0x828CCDA8` | Juego/UI | No · catálogo |  |

| `unlockdifficulty` | `0x8288E650` | Juego/UI | No · catálogo |  |

| `unlockgarage` | `0x82908E14` | Juego/UI | No · catálogo |  |

| `unlockinsanity` | `0x828CCDE4` | Juego/UI | No · catálogo |  |

| `unlockparts` | `0x829094B8` | Juego/UI | No · catálogo |  |

| `unlockperformance` | `0x829094E0` | Debug/Perf | No · catálogo |  |

| `unlockperfupgrades` | `0x8288E628` | Debug/Perf | No · catálogo |  |

| `unlockraces` | `0x8290951C` | Juego/UI | No · catálogo |  |

| `unlockspecialabilities` | `0x82909508` | Juego/UI | No · catálogo |  |

| `unlockvehicles` | `0x828CCD80` | Mundo/tráfico | No · catálogo |  |

| `usenightlod` | `0x8287C814` | Render | No · catálogo | ★ |

| `useoldstreaming` | `0x82879510` | Otros | No · catálogo |  |

| `useragecache` | `0x828748B4` | Debug/Perf | No · catálogo |  |

| `validatephysics` | `0x828742E8` | Otros | No · catálogo |  |

| `verifyallanimtracks` | `0x828CD194` | Juego/UI | No · catálogo |  |

| `verifyanim` | `0x828CD30C` | Otros | No · catálogo |  |

| `verifyblendshapes` | `0x828CD16C` | Otros | No · catálogo |  |

| `verifyfaceanimtracks` | `0x828CD130` | Otros | No · catálogo |  |

| `vhsmspew` | `0x82908C98` | Otros | No · catálogo |  |

| `voicecapture` | `0x82831668` | Audio | No · catálogo |  |

| `warnonbadrefs` | `0x8283684C` | Otros | No · catálogo |  |

| `weather` | `0x828CCB78` | Otros | No · catálogo |  |

| `width` | `0x82839438` | Otros | No · catálogo |  |

| `windowed` | `0x82839094` | Otros | No · catálogo |  |

| `xaudiothreads` | `0x82831878` | Audio | No · catálogo |  |

| `xlspenumbaseattempts` | `0x828D80A8` | Otros | No · catálogo |  |

| `xlspenumdelayms` | `0x828D8080` | Otros | No · catálogo |  |

| `xlspenumgrowattempts` | `0x828D8094` | Otros | No · catálogo |  |

| `xlspsgfilter` | `0x828D80BC` | Otros | No · catálogo |  |





