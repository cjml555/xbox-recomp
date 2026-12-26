# Documento de arquitectura del renderizador Vulkan en xbox-recomp



**Proyecto:** `xbox-recomp` — recompilación estática de Midnight Club: LA (Xbox 360, PowerPC) a Android ARM64.

**SDK:** `rexglue-sdk` en tag **v0.10.0** (commit `f5337cd`), clonado gitignorado, con `patches/rexglue-v0.10.0-mcla.patch` aplicado.

**Plugin de GPU:** `librexgpu-xenos.so`, backend **Vulkan-only** en Android (sin D3D12 en este build).



---



## 1. Arriba abajo: cómo el guest llega al GPU Vulkan



```

guest PowerPC (PM4 packets) → shared-memory ring buffer

      ↓ CommandProcessor (worker thread) / packet dispatch

      ↓ VulkanCommandProcessor

      ↓ DeferredCommandBuffer (CmdVkDraw, CmdVkCopyBuffer, barreras...)

      ↓ VulkanPipelineCache (DXBC → SPIR-V, pipelines)

      ↓ vkQueueSubmit (kMaxFramesInFlight = 3)

      ↓ VulkanPresenter → vkQueuePresentKHR (surface Android)

```



Etapas clave, con archivo:línea verificables en `rexglue-sdk/src/graphics/vulkan/`:



| Etapa | Componente | Archivo:línea | Qué hace |

|-------|------------|---------------|----------|

| Recepción de paquetes del guest | `CommandProcessor::ExecutePacket`, `ExecutePacketType3Draw` y variantes | `src/graphics/command_processor.cpp` (base) | Lee PM4 del ring buffer; tipo 3 = draw/copy/swap; `VulkanCommandProcessor` sobree escribe `IssueDraw` (l.3590), `IssueCopy` (l.4384), `IssueSwap` (l.2272) |

| Dibujos | `VulkanCommandProcessor::IssueDraw` | l.3590 | Rellena `deferred_command_buffer_` con `CmdVkDraw` / `CmdVkDrawIndexed` (l.4122/4153), binder de pipeline (l.3534/3544), viewport/scissor (l.3559/3573) |

| Copia a memoria compartida | `VulkanSharedMemory::UploadRanges` | `shared_memory.cpp` l.271 | `memcpy` desde `memory().TranslatePhysical()` (l.305) a buffer de upload, luego `vkCmdCopyBuffer` (l.309-311) al buffer guest-GPU |

| Barreras / sincronización | `PushBufferMemoryBarrier` / `PushImageMemoryBarrier` / `SubmitBarriers` | l.2932 / l.2982 / l.3054 | Sincroniza accesos host-GPU; `Use()` (l.200) dispara la barrera al cambiar el uso de la página |

| Pipelines y shaders | `VulkanPipelineCache` | `pipeline_cache.cpp` | `LoadShader` l.882/889, `EnsureShadersTranslated` l.1013, `ConfigurePipeline` l.1048, creación asíncrona (`CreationThread` l.3520, `CreateQueuedPipelinesOnProcessorThread` l.3563) |

| Render targets / EDRAM | `VulkanRenderTargetCache::Resolve` | `render_target_cache.cpp` l.1127 | Resolve/copia de render targets; `copy_dest_committed = shared_memory.RequestRange(...)` l.1219 |

| Texturas | `VulkanTextureCache` | `texture_cache.cpp` | Crea `VkImage` a direcciones guest; `anisotropic_override` l.744, `gpu_3d_to_2d_texture` l.561 |

| Occlusión | `BeginGuestOcclusionQuery` / `EndGuestOcclusionQuery` | `command_processor.cpp` l.4832 / l.4863 | `occlusion_query_enable` (l.651, 4833); readback de resultados en CPU (`ReadbackBuffer` l.446) |

| Memexport readback | `IssueDraw_MemexportReadback*` / `IssueCopy_ReadbackResolvePath` | l.4187/4264/4403 | Lectura en CPU de resultados del shader; modos `none/fast/some/full` (`vulkan_readback_resolve` l.4393/4422) |

| Present | `VulkanPresenter` | `src/ui/vulkan/vulkan_presenter.cpp` | Imágenes de salida del guest (mailbox), pases de pintura por efecto (`guest_output_bilinear_ps`, `ffx_cas`, `ffx_fsr_*`), `vkQueuePresentKHR` (ref. l.194-200); selección de modo l.1384-1396 |



El hilo de comandos es uno por GPU (worker thread). Los frames se delimitan con `BeginSubmission(true)` (l.5094) y `EndSubmission(true)` (l.5232), con `kMaxFramesInFlight = 3` (l.533) y `vkQueueSubmit` (l.2024-2028 en el parche, donde el parche mide tiempos de submit y espera de fences).



---



## 2. Flujo por frame (tipo)



1. `BeginSubmission(is_guest_command=true)`: abre frame nuevo.

2. El worker ejecuta PM4 del ring buffer (registros, constantes, draw packets…).

3. Cada draw que toca memoria de textura/índice llama `SharedMemory::RequestRanges` → `UploadRanges`: **memcpy en CPU + `vkCmdCopyBuffer`**. Es donde ocurre la mayor parte del memcpy medido (~400 ms/s, `docs/team/diagnostico-gpu-24dic.md §9`).

4. `IssueSwap` cierra el swap: pass de gamma aplicada, posible FXAA y submit final al `VkQueue`.

5. `CheckSubmissionFenceAndDeviceLoss` (l.4946): `vkWaitForFences` (l.4999-5002).

6. Present por `VulkanPresenter` (mailbox de imágenes de guest output, `vkQueuePresentKHR`).

7. Limpieza transitoria de descriptor pools (`ClearTransientDescriptorPools`, l.5491) al fin del frame.



---



## 3. Cvars del renderizador que toca este proyecto (v0.10.0 + parche)



Los que realmente gobiernan el camino Vulkan en Android, con sitio de uso:



| Cvar | Default | Uso | Archivo:línea |

|------|---------|-----|---------------|

| `gpu_allow_invalid_fetch_constants=true` | fijada en arranque (evita >50.000 avisos/min del caché GPU en MCLA) | `jni_bridge.cpp:486` |

| `vulkan_log_debug_messages=false` | fijada en arranque (driver Android emite mensaje vacío cada frame) | `jni_bridge.cpp:494`; definida `src/ui/vulkan/vulkan_instance.cpp:27` |

| `audio_maxqframes=16` | fijada en arranque (cola AAudio) | `jni_bridge.cpp:542`; definida `src/audio/audio_system.cpp:57` |

| `occlusion_query_enable` | `true` | leída en `VulkanCommandProcessor` | `command_processor.cpp:651` |

| `query_occlusion_fake_sample_count` | `0` | fallback de muestras de oclusión | `command_processor.cpp:669` |

| `async_shader_compilation` | `true` | shaders/pipelines en hilos de fondo | `pipeline_cache.cpp:1114`; `command_processor.cpp:2292` |

| `vulkan_pipeline_creation_threads` | `0` | hilos para crear pipelines (negativo = auto) | `pipeline_cache.cpp:371-376` |

| `vulkan_dynamic_rendering` | `true` | `VK_KHR_dynamic_rendering` cuando el device lo soporta | `pipeline_cache.cpp:2966,3427` |

| `native_2x_msaa` | `false` | MSAA 2x nativo (además del parcheado del juego) | `render_target_cache.cpp:373` |

| `gamma_render_target_as_unorm16` | `false` | R16G16B16A16_UNORM para RT gamma | `render_target_cache.cpp:247` |

| `depth_transfer_not_equal_test` | `false` | test "not equal" en transferencia de profundidad | `render_target_cache.cpp:4414` |

| `direct_host_resolve` | `false` | resuelve RT directamente a memoria compartida | `render_target_cache.cpp:1167` |

| `vulkan_readback_memexport` / `readback_memexport_fast` | `-` | lectura CPU de memexport en Vulkan | `command_processor.cpp:4169,4176` |

| `vulkan_readback_resolve` | `-` | modo de readback de render-to-texture | `command_processor.cpp:4393,4422` |

| `readback_resolve_half_pixel_offset` | `false` | muestra desde centro de bloque al bajar resolución | `command_processor.cpp:4605` |

| `vulkan_sparse_shared_memory` | `true` | buffer compartido sparse si el device lo soporta | `graphics/vulkan/shared_memory.cpp:64` |

| `vulkan_require_fill_mode_non_solid` | `-` | permite fallback sin fillModeNonSolid (útil en móvil) | `vulkan_device.cpp:133` |

| `vulkan_allow_present_mode_immediate/mailbox/fifo_relaxed` | `true` | modos de presentación en Android | `vulkan_presenter.cpp:1384-1396` |

| `present_effect` | `bilinear` | salida al presentar: `bilinear, cas, fsr, fsr2, fsr3` (solo con FidelityFX) | `src/ui/presenter.cpp:256` |

| `present_cas_additional_sharpness` / `present_fsr_sharpness_reduction` / `present_fsr_max_upsampling_passes` | `-` | nitidez FSR/CAS/FSR | `src/ui/presenter.cpp:265-269` |

| `present_render_pass_clear` | `true` | limpia render pass durante presentación | `vulkan_presenter.cpp:903` |

| `clear_memory_page_state` | `-` | refresca páginas escritas por GPU al fin de frame | `command_processor.cpp:5448` |

| `shared_memory_request_granularity_log2` | `0` (patch) | amplia solicitudes de guest antes de subir/vigilar | `patch:1552` |

| `shared_memory_invalidation_pages_log2` | `6` (patch) | invalida hasta 2^n páginas (64 con default) | `patch:1558` |

| `shared_memory_hot_page_faults` | `0` (patch) | umbral de fallos para marcar página "caliente" | `patch:1561` |

| `shared_memory_hot_page_exact` | `1` (patch) | sube solo los bytes que pide el draw en página caliente | `patch:1566` |

| `shared_memory_hot_page_ms` | `2000` (patch) | tiempo de calidez | `patch:1569` |

| `physical_watch_granularity` | `0` (patch) | unidad de vigilancia de escrituras a memoria física | `patch:2197` |

| `vulkan_validation_enabled` | `false` | capas de validación Vulkan | `vulkan_provider.cpp:52` |

| `vulkan_device` | `-1` | índice de dispositivo Vulkan (-1 auto) | `vulkan_provider.cpp:78` |

| `vsync` | `-` | sync vertical del juego (complementa techo FPS del menú) | usado por MCLA |

| `headless` | `-` | `set_display_window(nullptr)` | `jni_bridge.cpp:550` |

| `game_data_root` / `user_data_root` / `cache_root` / `metadata_root` | `-` | pasados al ctor de `rex::Runtime` | `jni_bridge.cpp:545-549` |

| `gpu_plugin` | `-` | `LoadGpuPluginFromPath("librexgpu-xenos.so","vulkan")` | `jni_bridge.cpp:525-530` |



Nota: `gpu_plugin`, `fullscreen`, `monitor`, `headless` y las rutas `*_root` se aplican por API/parámetros del `Runtime`, no por `SetFlagByName` (`main.cpp:189-198`, `jni_bridge.cpp:525-530`). Los cvars `d3d12_*` y los de `Codegen` **no aplican a Android Vulkan**; no mezclarlos con v0.16.1 (`rex::Setting`/`rex::settings_registry.h`).



---



## 4. Costes identificables del renderizador actual



Estos son los que mejor explican los **~1.243–2.100 pases/frame** y los **~400 ms/s de memcpy** medidos en diagnóstico remoto (`docs/team/diagnostico-gpu-24dic.md`, `d2c1a90`):



| Coste | Evidencia en código | Impacto |

|-------|---------------------|---------|

| **Memcpy CPU + copia GPU de memoria compartida** | `UploadRanges`: `std::memcpy(..., memory().TranslatePhysical(...), ...)` l.304-306; luego `vkCmdCopyBuffer` l.309-311 | Principal: ~400 ms/s de memcpy medido; cada draw que toca guest memory paga un memcpy y una copia de buffer |

| **Barreras de memoria compartida** | `Use` → `PushBufferMemoryBarrier` l.223-226; `SubmitBarriers(true)` l.283 | Una barrera por cambio de uso de página (watch/invalidation) |

| **Invalidación en bloque de páginas** | `MemoryInvalidationCallback` (patch): widen hasta `shared_memory_invalidation_pages_log2` = 64 páginas | Más datos subidos de nuevo por cada write al watched range |

| **Páginas "hot" desactivadas** | `shared_memory_hot_page_faults=0` (default del parche) | Cada draw sube toda su página aunque use pocos bytes |

| **Compilación de pipelines en caliente** | `VulkanPipelineCache` async creation threads l.3520, `EnsurePipelineCreated` l.3009; `async_shader_compilation` l.1114 | First-run stutters; `pipeline_storage_file_` persistente evita recompilar |

| **Pasos de presentación** | `VulkanPresenter`: paint flow por efecto (`guest_output_paint_pipelines` l.231, `GetGuestOutputPaintFlow` l.1651) | `present_effect` distinto de `bilinear` añade pases de GPU (CAS/FSR) |

| **Readback resolve / memexport** | `IssueDraw_MemexportReadback*` l.4187/4264; `IssueCopy_ReadbackResolvePath` l.4403 | Lecturas CPU de resultados GPU (sync points) |



**Qué se ha ganado ya (medido, `docs/team/`):**

- `mcla_no_shadows`: −45,6 % draws, −36,2 % pases, ×2,05 reloj del mundo (`diagnostico-gpu-24dic.md §16`).

- Resolución interna `640×360`: reloj del mundo 29 % → 63 % (`opciones-graficas.md:9`).

- MSAA del juego `6.530 → 2.743` draws/frame (`diagnostico-gpu-24dic.md:50`).

- `noimpostors`: −5 % draws (`diagnostico-gpu-24dic.md:669`).

- CVARs fijas en `jni_bridge.cpp`: `gpu_allow_invalid_fetch_constants=true`, `vulkan_log_debug_messages=false`, `audio_maxqframes=16` eliminan spam de log y dropouts de AAudio.



**Candidatos de mejora por coste (no medidos aún):**

1. Subir `shared_memory_hot_page_faults` (>0) para reducir validaciones de memoria.

2. Ajustar `shared_memory_request_granularity_log2` (>0) para reducir solicitudes de memoria.

3. `shared_memory_host_writes` (solo árbol remoto, `diagnostico-gpu-24dic.md §9`): subida sin copia, reduciría el memcpy ~400 ms/s; **no está en este repo**.

4. `vulkan_dynamic_rendering` (ya `true` por defecto) y `vulkan_async_skip_incomplete_frames` para evitar flashes mientras compilan pipelines.



---



## 5. Dependencias de plataforma y qué NO aplica a Android



- `src/graphics/d3d12/` (DXBC, RTV/ROV, bindless, DXGI, VRR): **Windows/D3D12 only**, no compila en Android.

- `Codegen` (límites de funciones, vtables, SEH): solo recompilación estática, no el renderer de runtime.

- `vulkan_require_vertex_pipeline_stores_and_atomics` / `vulkan_require_fragment_stores_and_atomics`: obsoletas/ignoradas (siempre exigidas en Vulkan).

- `window_width/height`, `monitor`, `video_driver`: solo escritorio; en Android `MainActivity` decide.

- Present con FidelityFX (`present_effect=cas|fsr|fsr2|fsr3`): requiere `REX_HAS_FIDELITYFX_SDK/RUNTIME` (compilado opcional); por defecto solo `bilinear`.



---



## 6. Conclusión



El cuello de render más crítico hoy es la **subida de memoria compartida**: `memcpy` desde la memoria física del guest en CPU + `vkCmdCopyBuffer` en `VulkanSharedMemory::UploadRanges` (`rexglue-sdk/src/graphics/vulkan/shared_memory.cpp:271`), repetido por cada draw que usa memoria de textura/índice. El parche MCLA ya añade las herramientas para atacar eso (`shared_memory_hot_page_faults`, `shared_memory_hot_page_exact`, `shared_memory_request_granularity_log2`, `shared_memory_invalidation_pages_log2`) y contadores de diagnóstico, pero todavía desactivados por defecto. El siguiente paso de rendimiento es activar/ajustar esas cvars por pares en el banco estacionario y medir el descenso de memcpy antes de seguir con el renderizador (resolve, pases de presentación, shaders asíncronos).