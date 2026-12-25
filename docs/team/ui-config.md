# UI/UX y configuración — MCLA Android (ARM64)

> **📌 Borrador histórico (snapshot · 24 dic 2026):** especificación propuesta para decisión del administrador; contradicciones y cifras en ella ya fueron resueltas en `HEAD`. **Estado vigente:** `README.md`, `PROGRESS.md`, `ISSUES.md`, `TEAM.md`.

| Campo | Valor |
|---|---|
| Documento | Especificación de interfaz, experiencia de usuario y configuración |
| Proyecto | Recompilación estática de *Midnight Club: Los Angeles Complete Edition* (Xbox 360) a Android ARM64 |
| Fase | M3 (≈80 %) → M4 (arranque en dispositivo) |
| Estado | Borrador para decisión del administrador |
| Alcance | Diseño y comportamiento esperado. **No incluye implementación de código.** |
| Fecha | 24 de diciembre de 2026 |
| Autoría | Rol Diseñador (con evidencia de Coder/QA) |

**Leyenda usada en este documento**

- `[Actual]` — lo que hace hoy el código o el manifiesto, con ruta y línea.
- `[Propuesta]` — decisión de diseño que propone este documento para M4.
- `[Gap]` — funcionalidad no implementada o incompleta en el estado actual.
- `[Requiere decisión]` — el administrador debe elegir antes de codificar.

Este documento es la especificación de referencia para la UI y la configuración. No sustituye al README ni al manifiesto: cuando haya conflicto, prevalece el orden de la sección 2.

---

## 1. Resumen ejecutivo

- El puerto es **Vulkan-only**. El menú se dibuja con Dear ImGui sobre el `ImmediateDrawer` de ReXGlue en Vulkan, y la superficie es una `SurfaceView` (`MCLASurface`), no un `GLSurfaceView`. El README sigue diciendo “OpenGL ES 3.0 (GLSurfaceView)”: esa frase está obsoleta y debe corregirse.
- La UI actual es un menú ImGui en español, con panel inferior derecho, mando virtual táctil, HUD estilo MangoHUD y ajustes de gráficos. Existe un flujo real de “JUGAR” que lanza el runtime y del que se sale con `SALIR`.
- **No existe hoy una pantalla de pausa ni un flujo de salida confirmado.** `ESC` cierra la app, la pausa solo detiene el bucle de presentación y el final usa `_Exit(0)` sin limpieza. Esto es el principal hueco de UX y funcional antes de M4.
- **No existe ninguna UI de audio.** `config.h` guarda volúmenes de master/música/SFX/voz, pero `menu.cpp` no tiene un menú de audio. El self-test AAudio solo escribe en logcat; el usuario no ve si hay audio o si se está usando la alternativa silenciosa.
- **No existe control de “escala de renderizado”**. La configuración guarda resolución absoluta (por defecto 1280×720) y el menú permite un slider de 720–3840 px. El README pide 50–75 % para evitar throttling; con resolución absoluta no se cumple una política de porcentaje.
- **El límite de FPS está fijo en 120** en `jni_bridge.cpp` y la nota del código dice “Target 60 FPS”. No hay ajuste de FPS en la UI ni en la config. Para un objetivo de 30+ estables, un techo de 120 en una pantalla de 120 Hz es innecesariamente agresivo térmicamente.
- **El selector de renderizador ofrece opciones que no existen** (Xenia recompilado, Vulkan nativo, OpenGL fallback) aunque el backend es Vulkan. Debe ocultarse o limitarse a Vulkan/driver.
- Varias entradas del menú son placeholders visibles como si funcionaran: “ACTUALIZAR” (stub), “Instalar Mod” (sin diálogo), LAN (sin descubrimiento), “Enviar Log”/“Borrar Logs” (sin implementación), generador de shaders (sin efecto). La UI no debe prometer funciones inexistentes.
- **Decisiones propuestas:** Vulkan-only; 30 FPS como suelo de aceptación y 60 como objetivo opcional en Adreno 8xx; escala de renderizado 50–75 % con ajuste automático por temperatura/batería; audio AAudio 48 kHz con self-test visible y fallback explícito; pausa real con guardado y salida confirmada; configuración de resolución en porcentaje, no en píxeles absolutos.

---

## 2. Fuentes de verdad y reglas de coherencia

| Fuente | Qué define | Vigencia / observación |
|---|---|---|
| `README.md` | Objetivo de producto, requisitos, cómo jugar, salida de video/audio | Parcialmente obsoleto: declara OpenGL ES 3.0/GLSurfaceView y lista de dispositivos que no incluye el Edge 50 Fusion |
| `m3-android/app/src/main/AndroidManifest.xml` | Capacidades, permisos, actividad, orientación | Fuente real para Vulkan/GLES y permisos; el manifiesto mezclado en `app/build/...` confirma el contenido actual |
| `m3-android/app/jni/src/*.cpp/h` | Comportamiento real: menú, audio, input, bucle, config | Fuente de verdad para “qué hace hoy” |
| `docs/AUDIO.md` y `m3-android/docs/AAUDIO_SELFTEST.md` | Cadena de audio y self-test | Correctos en el fondo, con referencias de línea desactualizadas y un enlace roto |
| `m3-android/AUDITORIA_M3.md` | Auditoría de M3 (20-nov-2026) | Describe un manifiesto con GLES3 requerido; el manifiesto actual ya no lo requiere. Documento parcialmente obsoleto |
| `ISSUES.md`, `TEAM.md`, `PROGRESS.md` | Estado y historial | Tienen items abiertos que el código actual ya resolvió (#010, #011, #012) o que describen un manifiesto distinto |

**Reglas de conflicto**

1. Código compilado y manifiesto ganan sobre README y notas de equipo.
2. Si README y manifiesto chocan, se corrige README (no se añade un backend que no existe).
3. Un item de `ISSUES.md` abierto no es prueba de que el problema siga abierto; hay que verificar el archivo actual.
4. Sin dispositivo, no se declara verde un criterio de rendimiento, audio o arranque. Solo se declaran verificaciones estáticas, de build y de empaquetado.

**Consecuencia inmediata:** el README debe actualizar su apartado “Salida de video” a Vulkan/`SurfaceView`, y su lista de hardware para incluir el Snapdragon 7s Gen 2 / Adreno 710 del Edge 50 Fusion. Este documento asume Vulkan-only y no propone un fallback GLES.

### 2.1 Coherencia con el README

| Afirmación del README | Decisión en esta especificación | Estado |
|---|---|---|
| 30+ FPS estables en Adreno 7xx/8xx | Suelo de aceptación 30; 60 opcional; validar en 710 y 8xx; “estable” con p95 | Coherent con validación pendiente (AC-13/14) |
| Resolución 50–75 % por defecto | Escala 50–100 %, default 65 %, auto 50–75 % | Coherent; hoy no existe el control (C2) |
| OpenGL ES 3.0 / GLSurfaceView | Vulkan-only + SurfaceView; corregir README | Contradictorio (C1) |
| AAudio 48 kHz, 256 muestras, self-test, quirk Edge 50 Fusion | Mantener cadena y self-test; añadir estado visible y fallback explícito | Coherent; falta UI (C17/C18) |
| Android 7+, 8 GB RAM, 10 GB libres | minSdk 24; 8 GB/10 GB como objetivo; 6 GB no soportado salvo decisión | Coherent como requisito, no como garantía |
| Gamepad SDL3/XInput, táctil configurable, volante experimental | Sección de controles; volante fuera del alcance de M4 salvo soporte del driver | Coherent; ampliar mapping pendiente |
| GPL-3.0 y copia legal del juego | Sin XEX empaquetado; aviso legal; no distribuir contenido | Coherent |

No se introduce ninguna promesa de 60/120 FPS como garantía: el README dice 30+, y la especificación mantiene ese suelo.

---

## 3. Arquitectura UI actual (evidencia)

| Componente | Implementación actual | Evidencia | Implicación de UX |
|---|---|---|---|
| Motor de UI | Dear ImGui + `ImmediateDrawer` Vulkan; estilo dark, esquinas 7 px, padding 12 px | `menu.cpp:1-3`, `84-144`, `599-744` | Rapidísimo de desarrollar, pero no es una UI nativa Android; sin material, sin dinámica, sin TalkBack nativo |
| Superficie | `SurfaceView` custom (`MCLASurface` extends `SDLSurface`), no `GLSurfaceView` | `MCLASurface.java:22`, `jni_bridge.cpp:535-561` | El README debe decir SurfaceView/Vulkan; un `GLSurfaceView` no se usa |
| Actividad | `MainActivity` (extends `SDLActivity`), landscape fijo, `singleTask`, no redimensionable | `AndroidManifest.xml:27-39` | Sin rotación ni ventana libre; correcto para un juego, limita multitarea/split screen |
| Hilo de juego | `nativeInit` lanza `gameThreadMain`; SDL se inicializa ahí; el hilo Java solo entrega touch/teclas por cola | `jni_bridge.cpp:132-157`, `735-757` | El input de UI se synthesiza a eventos SDL; necesita mapeo de coordenadas coherente |
| Menú principal | Panel dark en la esquina inferior derecha, 7 entradas, título “MIDNIGHT CLUB: LOS ANGELES”, versión | `menu.cpp:599-744` | Buen punto de partida para táctil; los iconos cargados no se usan en el dibujo (solo texto) |
| Navegación | `SwitchToState`, `NavigateBack`; ESC ataja “atrás” en ImGui, pero el bucle nativo también trata ESC como salida | `menu.cpp:325-339`, `jni_bridge.cpp:629-632` | En juego y en menú, ESC puede salir de la app en vez de ir atrás; requiere decisión |
| Partida | “JUGAR” o “CONTROL” establece `m_game_start_requested`; el hilo lanza el runtime y `SetGameRunning(true)` | `menu.cpp:665`, `jni_bridge.cpp:638-644` | No hay pantalla de carga propia ni progreso; la carga ocurre sin feedback visual |
| Pausa | `nativeOnPause` pone `g_paused`; el bucle duerme 100 ms y no pinta | `jni_bridge.cpp:595-600`, `778-788` | No se ve pausa del invitado ni guardado; probablemente sigue ejecutándose en su hilo |
| Salida | `SALIR` → `SetShouldExit(true)` → fin de bucle → `_Exit(0)`; sin confirmación ni guardado explícito | `menu.cpp:545-548`, `1106-1123` no aplica; `jni_bridge.cpp:700-708` | Riesgo de perder partida y de cerrar sin limpiar contexto Vulkan |
| HUD | FPS, frametime, gráfica de 64 muestras y RAM; esquina, escala y márgenes configurables | `menu.cpp:1177-1199`, `1306-1424` | Útil para diagnóstico; en retail debería ir desactivado por defecto |
| Mando virtual | Pad Xbox dibujado con geometría compartida; oculto si hay mando físico; ajustes por deslizamiento desde el borde izquierdo | `menu.cpp:1247-1304`, `1426-1560`, `jni_bridge.cpp:816-841` | Buen punto de partida táctil; la config de mando no está en el menú principal |
| Audio | AAudio → SDL → Null; self-test AAudio tras `Runtime::Setup`; volúmenes en config | `jni_bridge.cpp:496-519`, `config.h:87-90`, `docs/AUDIO.md` | Sin UI, sin estado visible, sin selección de backend |
| Configuración | JSON guardado con gráficos, audio, input, idioma, HUD, pad, dev | `config.h`, `config.cpp` | Los volúmenes y el idioma se guardan, pero no se editan desde la UI |

**Diagrama simplificado**

```
Android (Activity/SurfaceView)
   │ surfaceCreated/Changed, touch, key
   ▼
MainActivity / MCLASurface  ──JNI──▶  hilo C++ (gameThreadMain)
   │                                     │  SDL init, XEX, Runtime::Setup
   │                                     │  AAudio self-test (probe)
   │                                     ▼
   │                              rex::Runtime + GPU plugin Vulkan
   │                                     │
   │                                     ├── Presenter/ImmediateDrawer ──▶ swapchain Vulkan
   │                                     └── MenuSystem (ImGui) ──────────┘
   │                                          │ touch/key → cola → SDL events
   └── onPause/onResume ─────────────────────┴── g_paused / g_running
```

**Gap principal de arquitectura:** no hay una capa de “pausa/salir” ni una pantalla de carga que separe “menú” de “arranque de invitado”. El menú y el runtime comparten el mismo bucle; al lanzar, el menú deja de recibir eventos de forma explícita y el runtime toma el control. Cualquier cambio de foco, pérdida de superficie o crash debe tener un estado definido.

**Nota sobre `main.cpp`:** es el entry point de escritorio/standalone, no de Android (CMakeLists:134-146). Usa `SDL_WINDOW_OPENGL` y `SDL_GL_SwapWindow`, y `GetMenus().Initialize(window)` no coincide con `menu.h` (`Initialize(ImmediateDrawer*)`). No debe usarse para Android; conviene aislarlo o eliminarlo para no confundir al equipo. No bloquea el build Android.

---

## 4. Principios de diseño

1. **Horizontal, 16:9 como referencia, 20:9 con letterbox.** La actividad es landscape fija. El juego se presenta con la relación de aspecto nativa; la UI usa un área segura para no quedar bajo la barra de estado/gestos.
2. **Táctil y mando son equivalentes.** Toda acción del táctil debe tener atajo de mando (A confirmar, B atrás, Start pausa, stick/D-pad navegar). Ningún menú solo responde a toque.
3. **Vulkan-only.** No mostrar “OpenGL fallback” ni “Xenia” como opciones utilizables. El selector de renderizador, si se conserva, solo ofrece Vulkan (driver por defecto/Turnip) y avisa si el driver no soporta una feature.
4. **Rendimiento por defecto, no “ultra”.** El usuario recibe una configuración que debe sostener 30 FPS estables; las opciones de máximo están disponibles pero con advertencia térmica.
5. **Una sola pantalla de opciones, secciones claras, cambios en vivo con guardado.** No distinguir “gráficos” de “audio” en apps separadas; usar secciones con pestañas/acordeón y un botón “Volver”.
6. **Errores humanos y recuperables.** Mensajes en español, sin trazas en la UI normal; “Detalles” solo en modo desarrollador. Acciones destructivas con confirmación.
7. **Sin red por defecto.** LAN/mods/actualizaciones solo si el usuario los activa y se explica la conexión. La partida debe funcionar offline.
8. **Idioma español por defecto.** El catálogo declarado tiene 6 idiomas, pero la UI está hardcodeada en español; o se implementa traducción real o se ocultan idiomas no soportados. `[Requiere decisión]`

---

## 5. Flujos principales

### 5.1 Arranque

**Objetivo:** de lanzar la app a ver el menú principal con el juego detectable, en un tiempo acotado y con estados claros.

| Paso | Estado UI | Comportamiento esperado | Tiempo de referencia |
|---|---|---|---|
| 1. Proceso y superficie | Pantalla de arranque (splash) con nombre/logo | `MainActivity` crea `SurfaceView`; se espera `surfaceCreated` | < 1 s |
| 2. Inicialización nativa | Splash con indicador de progreso indeterminado | SDL, localización de XEX, `Runtime::Setup`, carga de GPU | 1–3 s en referencia |
| 3. Self-test de audio | Sin bloqueo; badge “Audio: probado/no probado” después | AAudio probe; si falla, se continuará con SDL/Null | < 500 ms |
| 4. Menú | Menú principal | Se cargan texturas/imágenes y config; se muestra estado de datos | < 1 s |
| 5. Interactivo | Menú usable | Se acepta toque/mando; se muestra versión y estado de juego | — |

- `[Actual]` No hay splash ni pantalla de carga: el menú aparece cuando `Initialize` y `LoadTextures` terminan; la carga del runtime ocurre al pulsar JUGAR, dentro del bucle, sin pantalla de progreso.
- `[Propuesta]` Splash breve (≤ 2 s) y luego pantalla de “Preparando” con texto de estado y barra indeterminada. Solo usar porcentajes si hay contabilización real de archivos; si no, indeterminado.
- `[Propuesta]` Si no hay datos de juego: pantalla vacía “Sin datos de juego” con “Elegir carpeta” y una nota de licencia/Origen del XEX. No intentar buscar en rutas absolutas del host.
- `[Propuesta]` Si la carpeta configurada es inválida: “No se encontró el juego en <ruta>” con “Elegir otra carpeta” y “Usar otra”. No mostrar rutas internas salvo modo desarrollador.
- `[Gap]` No existe manejo de “surface no lista” en UI: `jni_bridge` espera con sleep y no registra error; si la superficie nunca queda lista, la app se queda en silencio.

**Wireframe de arranque**

```
┌────────────────────────────────────────────┐
│                                            │
│              [logo MCLA]                   │
│           Preparando el juego…              │
│            ▓▓▓▓▓▓▓▓▓▓▓▓▓                   │
│                                            │
│   Audio: probado · Vulkan: activo           │
└────────────────────────────────────────────┘
```

### 5.2 Selección de juego / carpeta

**Objetivo:** que el usuario apunte la app a una instalación legal y completa, con validación comprensible.

- `[Actual]` Diálogo “Seleccionar Carpeta de Juego” con navegación por `std::filesystem`, lista de directorios y archivos `default.xex`/`xarchive_*.rpf`. Valida `default.xex` y **al menos 6** archivos `xarchive_*.rpf`; si no, muestra “falta default.xex o un xarchive” y deshabilita “Usar esta carpeta”. `menu.cpp:747-871`.
- `[Propuesta]` Usar el picker de árbol de documentos (SAF) para datos del usuario, o directorios internos de la app, según la decisión de almacenamiento. Evitar pedir permisos amplios de almacenamiento que en Android 11+ no sirven para esto.
- `[Propuesta]` Validación por etapas: (a) existe `default.xex`; (b) hay al menos un `xarchive_*.rpf`; (c) conteo de archivos; (d) advertencia si faltan archivos esperados. Bloquear solo si falta el XEX o ningún archive; advertir si el conteo es menor al esperado.
- `[Gap]` El umbral de 6 archives es una constante mágica (`kRequiredArchives`). Puede rechazar instalaciones legítimas con otro número de archives. Debe verificarse contra la instalación real y documentarse.
- `[Propuesta]` Mostrar “Carpeta válida: N archivos” y, si no, “Falta: default.xex” / “Faltan archives” / “Ruta inaccesible”. Permitir “Elegir otra” sin perder el contexto.
- `[Propuesta]` Recientes: 3 rutas usadas; un toque para reintentar. Guardar la última ruta válida en config.
- `[Gap]` El cambio de carpeta de partidas es un `SmallButton` que alterna entre “/” y una ruta fija; no es un selector real. El guardado/carga de slots no se observa en `menu.cpp`.

**Estados de esta pantalla**

| Estado | Texto/acción |
|---|---|
| Vacío (sin carpetas) | “No hay carpetas disponibles” + “Actualizar” |
| Sin permiso | “No tienes permiso para acceder a esta carpeta” + “Conceder” / elegir otra |
| Ruta inválida | “La ruta no es válida o no es accesible” + “Cambiar” |
| Inválida para juego | “No parece una instalación de MCLA: falta default.xex o archives” + detalles opcionales |
| Cargando el listado | Indicador breve; no bloquear la navegación |

### 5.3 Menú principal

**Objetivo:** iniciar la partida, ajustar y salir con la menor fricción posible.

- `[Actual]` Panel inferior derecho, 7 entradas: JUGAR, CONFIGURACIÓN, CONTROLES, DESARROLLO, CRÉDITOS, ACTUALIZAR, SALIR. Título “MIDNIGHT CLUB: LOS ANGELES”, versión “v0.1.0 — MCLA Android Recompilation”. `menu.cpp:659-744`.
- `[Propuesta]` Orden: **CONTINUAR** (si hay partida guardada), **JUGAR**, **CONFIGURACIÓN**, **CONTROLES**, **CRÉDITOS**, **SALIR**. “ACTUALIZAR” y “DESARROLLO” fuera de la vista retail (ocultos o deshabilitados con explicación). Si no hay guardado, “CONTINUAR” no aparece y “JUGAR” inicia nueva.
- `[Gap]` “CONTROLES” abre hoy `RenderLanguageMenu` (Idioma), no ajustes de controles. `menu.cpp:667-668`. El mando virtual solo se configura con deslizamiento desde el borde durante la partida. Esto contradice el README (“Configurar controles”).
- `[Gap]` “ACTUALIZAR” es un TODO `/* TODO */`; `updater.cpp` está stub. `menu.cpp:670`; `AUDITORIA_M3.md:2.3`. Debe ocultarse hasta que funcione o mostrar “No disponible en esta versión”.
- `[Propuesta]` Atajo de mando: A = entrada resaltada/principal; B = atrás; Start = pausa/salir según contexto. En el menú principal, A sobre JUGAR arranca. El código ya sintetiza clic con A en JUGAR `menu.cpp:210-239`.
- `[Propuesta]` Toca/áreas de 88 dp para las entradas principales, 48 dp mínimo para secundarias; texto grande (1.6× en drawers táctiles). El panel debe adaptarse a 1600×720 y 2400×1080 sin recortes.
- `[Gap]` El panel usa alturas y posiciones en píxeles fijos (`btnH` clamp 36–74, panel 640 ancho). En pantallas muy bajas puede comprimir; en pantallas grandes no aprovecha. Hay que probar ambos.
- `[Propuesta]` “SALIR” con confirmación si hay partida sin guardar; si no, salida directa. Después de salir, cierre limpio (runtime, superficie, proceso), no `_Exit(0)` abrupto.

**Wireframe**

```
┌──────────────────────────────────────────────┐
│                                              │
│         [backdrop / arte del juego]           │
│                                              │
│                                     ┌─────────┐│
│                                     │ CONTINUAR││
│                                     │ JUGAR    ││
│                                     │ CONFIG.  ││
│                                     │ CONTROLES││
│                                     │ CRÉDITOS ││
│                                     │ SALIR    ││
│                                     └─────────┘│
│                          v0.1.0 — MCLA Android│
└──────────────────────────────────────────────┘
```

### 5.4 Partida

**Objetivo:** pasar del menú al juego con carga visible, sin perder estado y con recuperación ante fallos.

| Fase | Estado UI | Comportamiento |
|---|---|---|
| Preparación | “Cargando juego…” + barra/progreso | Contar archivos/assets si es posible; deshabilitar entrada; permitir cancelar solo antes de iniciar el invitado |
| Arranque del runtime | “Iniciando…” | Cargar XEX, inicializar kernel/audio/GPU; logcat |
| Intro | Intro del juego + botón “Omitir” si `skip_intro`/config | Omitir intro según preferencia; no bloquear más de lo necesario |
| Juego | HUD opcional, mando virtual o físico, controles táctiles | Entrada al invitado; simulación y presentación |
| Pausa | Overlay de pausa | Pausa real, guardado opcional, opciones, salir |
| Fin/crash | Diálogo de error/reintento | Preservar guardados; reintentar o volver al menú |

- `[Actual]` Al pulsar JUGAR, `LaunchGame()` carga la imagen y resume el módulo; `SetGameRunning(true)`. No hay pantalla de carga. `jni_bridge.cpp:320-359`, `638-644`.
- `[Actual]` `frame_step_cap_ms` existe (125 ms) para evitar slow-motion; no está expuesto en la UI. `config.h:106-110`.
- `[Propuesta]` Pantalla de carga con estado (“Cargando datos…”, “Iniciando motor…”) y progreso si se puede contar. Máximo ~5 s sin texto; si más, mensaje con “Continúa en segundo plano” no aplica a una partida: mejor indicar que espera.
- `[Propuesta]` Si falla la carga: “No se pudo iniciar la partida” con causa genérica y acciones “Reintentar”/“Volver al menú”; detalle técnico en logcat/modo dev. No dejar la app congelada sin feedback.
- `[Propuesta]` Guardado: manual desde pausa y autosave periódico o por checkpoint (decidir). Guardar antes de salir y al pausar si hay partida activa. Mostrar “Partida guardada”/“No se pudo guardar”.
- `[Gap]` No se observa implementación de guardado/carga de slot en `menu.cpp`; el menú “Cargar Juego” lista `.sav/.dat` pero no carga nada. Este es un bloqueo funcional para “Continuar”.
- `[Propuesta]` Si el invitado se cuelga o se cae: detector de watchdog, diálogo “El juego se detuvo”, reintento/volver, preservar saves. Crash logs ya existen como stub.

### 5.5 Pausa y salida

**Objetivo:** pausar sin perder la partida, salir con confirmación y cerrar limpio.

- `[Propuesta]` Pausa con Start, botón de pausa en la HUD o botón atrás (según decisión). Overlay con: **Reanudar**, **Opciones**, **Guardar y salir al menú**, **Salir del juego** (confirmación), y control de volumen rápido si aplica.
- `[Propuesta]` Al pausar: pausar el invitado (audio/video/simulación), detener la presentación o congelar el último frame, silenciar/mutar audio según política, guardar si es necesario y no entregar entrada al juego. Al reanudar: reanudar, restablecer grafica de FPS y reencuadrar si la superficie cambió.
- `[Propuesta]` Botón atrás de Android = pausa en partida, no salida. En menú, atrás = salir de la pantalla/pantalla anterior; en menú principal, atrás = salida con confirmación (o no-op si el admin prefiere). Home = pausa + lifecycle. Deslizar desde el borde = ajustes de mando (actual) o accesible desde pausa; evitar gestos accidentales.
- `[Propuesta]` Salida: si hay partida sin guardar, confirmación “¿Salir sin guardar?” con “Seguir jugando”/“Guardar y salir”/“Salir sin guardar”. Si no, salida directa. Cierre ordenado: runtime shutdown, liberar superficie, detener hilo, `exit` normal.
- `[Actual]` No hay pantalla de pausa. `g_paused` solo duerme el bucle de presentación; no se ve una llamada para pausar el invitado ni guardar. `jni_bridge.cpp:595-600`, `778-788`.
- `[Actual]` ESC en el bucle nativo pone `g_running=false` y sale de la app, incluso si el menú intentaba “atrás”. `jni_bridge.cpp:629-632`.
- `[Actual]` Salida con `_Exit(0)` tras `ShouldExit`, saltando limpieza de runtime/superficie. `jni_bridge.cpp:700-708`. No hay confirmación ni guardado.
- `[Gap]` No se maneja `onDestroy`/kill de proceso para guardado; depende de autosave o de que la app se pause. Definir política con el administrador.

### 5.6 Ciclo de vida Android

- `onPause`: pausar juego, guardar si procede, liberar audio/energía; no cerrar.
- `onResume`: reanudar si había partida; recargar superficie/swapchain si cambió; restaurar estado de UI.
- `onStop`/`onDestroy`: guardado final, cierre ordenado; si el sistema mata el proceso, el autosave debe haber persistido.
- Pérdida de superficie (`surfaceDestroyed`/recreación): detener presentación, reconstruir swapchain/UI al volver, no reiniciar la partida sin confirmación.
- `[Actual]` `MCLASurface` reenvía creación/destrucción/cambio a JNI; `nativeOnSurfaceChanged` actualiza tamaño y touch. `jni_bridge.cpp:791-813`. No hay reconstrucción explícita de presenter/UI documentada; requiere verificación en M4.

---

## 6. Estados vacío, cargando y error

### 6.1 Taxonomía

- **Recuperable sin pérdida:** reintentar, cambiar carpeta, reanudar.
- **Recuperable con degradación:** audio alternativo, calidad gráfica baja, driver alternativo.
- **Fatal para la sesión:** no se puede iniciar el runtime/GPU; volver al menú o salir.
- **Fatal para el proceso:** crash/ANR; diálogo si es posible, logs y reintento.

### 6.2 Comportamiento por escenario

| # | Escenario | Disparador | UI / copy | Acción principal | Secundaria / recuperación |
|---|---|---|---|---|---|
| 1 | Sin datos de juego | Primer arranque o path vacío | “Sin datos de juego. Elige la carpeta de tu instalación.” + nota legal | Elegir carpeta | Cambiar configuración |
| 2 | Carpeta sin `default.xex` | Validación | “No se encuentra default.xex en esta carpeta.” | Elegir otra | Subir/carpeta padre |
| 3 | Faltan archives | Validación | “Faltan archivos de datos (xarchive_*.rpf).” + contador | Elegir otra | “Usar igualmente” solo si el runtime lo permite [decidir] |
| 4 | Ruta inaccesible / permiso | E/S | “No tienes permiso para acceder a esta carpeta.” | Conceder/elegir otra | Actualizar |
| 5 | Almacenamiento insuficiente | Comprobación previa | “No hay espacio suficiente. Necesitas N MB.” | Liberar espacio / elegir otro destino | Salir |
| 6 | Cargando partida | Antes de lanzar invitado | “Cargando juego…” + barra/progreso | Cancelar (solo aquí) | Esperar |
| 7 | Fallo de carga del XEX | `LoadXexImage` falla | “No se pudo cargar el juego. Revisa la instalación.” | Reintentar | Volver al menú |
| 8 | Fallo de setup del runtime | `Runtime::Setup` falla | “El motor no pudo inicializarse.” | Reintentar | Salir / detalles |
| 9 | Fallo de GPU/driver | Sin plugin Vulkan o device lost | “No se pudo iniciar la gráfica (Vulkan).” | Reintentar / cambiar driver si existe | Salir |
| 10 | Audio no disponible | Self-test o cadena falla | Badge “Audio: alternativa en uso (posible retraso)”; no bloquea | Revisar audio (avanzado) | Seguir sin audio nativo |
| 11 | Audio silencioso (Null) | Solo Null activo | “Audio no disponible; el juego sigue.” | Revisar audio | Seguir |
| 12 | 0 FPS / cuelguito | FPS bajo sostenido | “El juego está lento o se ha detenido.” + diagnóstico | Esperar / reanudar | Volver al menú / reiniciar |
| 13 | Perdida de superficie | `surfaceDestroyed`/recreate | “La pantalla se reinició. Reanudando…” | Reanudar automáticamente | Volver al menú si no se reconstruye |
| 14 | Crash del invitado | Señal/crash logger | “El juego se detuvo inesperadamente.” | Reintentar | Menú / detalles |
| 15 | Guardado fallido | Escritura de save | “No se pudo guardar la partida.” | Reintentar | Salir sin guardar (advertencia) |
| 16 | Save corrupto | Lectura de slot | “Esta partida no se puede cargar.” | Elegir otra | Borrar solo en dev |
| 17 | Actualización sin red | Comprobación | “No hay conexión para actualizar.” | Reintentar más tarde | Seguir usando la versión actual |
| 18 | Mod/LAN no disponible | Acción a placeholder | “Esta función no está disponible en esta versión.” | Volver | — |
| 19 | Config inválida | JSON corrupto/valores fuera de rango | Usar defaults + aviso “Configuración restablecida” | Reintentar cargar | Restaurar defaults |
| 20 | Desarrollo: error interno | Modo dev | Diálogo con traza acortada y “Copiar” | Copiar | Cerrar |

**Reglas de copia**

- Español neutro, frases cortas, voz activa: “No se pudo cargar el juego”, no “Error: 0x…”.
- Nunca prometer una función que no existe; si es placeholder, decir “no disponible”.
- Mostrar la acción inmediata primero; el diagnóstico al final o en “Detalles”.
- Errores de audio no deben bloquear la partida; deben ser visibles y accionables.
- Los errores fatales deben ofrecer una salida concreta (reintentar/menú/salir), no solo un texto.

### 6.3 Cargando

- Indicador determinista si hay contabilidad; si no, indeterminado con texto.
- No bloquear la interfaz de forma indefinida: tras N segundos, ofrecer “Esperar”/“Cancelar” según la fase.
- Evitar bucles de reintento silenciosos: máximo 1 reintento automático en carga de runtime, luego mensajería.

---

## 7. Pantalla de opciones

### 7.0 Estructura y comportamiento

- `[Propuesta]` Drawer lateral/panel grande (1.6× de fuente en táctil), con secciones: **Gráficos**, **Rendimiento**, **Audio**, **Controles**, **Interfaz**, **Avanzado** (solo dev). Cada sección con “Volver” y “Guardar” (o guardado automático con indicación).
- `[Propuesta]` Los cambios de resolución/escala o driver pueden requerir reinicio de presentación; indicarlo y aplicar al volver a jugar, no a mitad de partida sin aviso.
- `[Propuesta]` Configuración persistente en JSON; valores inválidos se acotan y se informa. “Restablecer” por sección y “Restablecer todo”.
- `[Actual]` El menú de gráficos existe (`menu.cpp:928-974`), pero no hay pantalla de audio ni de controles accesible desde el menú; el ajuste de mando es un drawer por deslizamiento (`1247-1304`). No hay validación ni aviso de reinicio.
- `[Gap]` “Calidad” combina preset y opciones; Medium/Custom no siempre recalculan MSAA (el `switch` solo modifica Low/High/Ultra). Los presets deben ser deterministas.

### 7.1 Resolución y escala

| Opción | Valores | Default | Efecto | Cuándo aplica |
|---|---|---|---|---|
| Escala de renderizado | 50–100 % (step 5) | 65 % | Porcentaje del área de presentación; mantiene aspect ratio | Inmediato/reinicio de presentación |
| Resolución fija (avanzado) | Ancho 720–3840, altura derivada 16:9 | Auto | Resolución absoluta, útil para diagnóstico | Solo avanzado; requiere reinicio |
| Modo de presentación | “Mantener aspecto” / “Cuadre a pantalla” | Mantener aspecto | Letterbox vs crop | Inmediato |
| Limpieza de caché de resolución | Acción | — | Reconstruye swapchain/texts | Al cambiar escala si hay fallos |

- `[Actual]` Config: `resolution_width=1280`, `resolution_height=720`, `renderer=NativeVulkan`, `quality=High`, `vsync=true`, `msaa=4`, `motion_blur=true`, `imposter_shadows=true` (`config.h:68-80`). El menú “Calidad Gráfica Personalizada” tiene slider de resolución 720–3840 y altura = ancho×0.5625 (`menu.cpp:1076-1088`). No hay opción de porcentaje.
- `[Propuesta]` La escala se calcula sobre la superficie física (o sobre el viewport del juego, no sobre la pantalla con letterbox). Documentar la referencia exacta para evitar cambios de tamaño al rotar/resize.
- `[Propuesta]` Migración desde config legacy: si hay 1280×720, interpretar como 65 % en pantallas 1080p y recalcular; si no, default 65 %. `[Requiere decisión]`
- `[Gap]` Forzar 16:9 puede recortar/letterbox en 20:9; el usuario debe ver qué se pierde. El actual no muestra vista previa ni consecuencia.

### 7.2 FPS y rendimiento

| Opción | Valores | Default | Efecto | Notas |
|---|---|---|---|---|
| Límite de FPS | 30 / 60 / 120 / Sin límite / Automático | 60 | Techo de presentación | ≤ refresco; con vsync, evitar cap irregular |
| Sincronización | VSync on/off | On | Estabilidad vs latencia | Off puede implicar tearing; no recomendado en TV |
| Modo automático | On/Off | On | Baja calidad/escala/FPS por temperatura/batería | Ver sección 8.3 |
| HUD FPS | On/Off | Off (retail) | Diagnóstico | No afecta simulación |
| Presupuesto de paso | 50–500 ms (dev) | 125 | Evita slow-motion si el recompiler no alcanza | Avanzado/dev; no expuesto hoy |

- `[Actual]` `g_target_fps = 120` (`jni_bridge.cpp:114`) y la nota dice “Target 60 FPS” (`687-688`). No hay opción ni config. El bucle duerme el resto para alcanzar el techo (`689-697`).
- `[Propuesta]` Default 60, no 120. En pantallas de 120 Hz, 60 reduce calor/energía y suele ser indistinguible para juego; 120 solo si el usuario lo elige y el dispositivo lo sostiene. “Sin límite” solo avanzado/dev.
- `[Propuesta]` “Automático” no debe bajar de 30 salvo thermal extremo; si no puede sostener 30, mostrar aviso y ofrecer bajar calidad/escala, no silenciosamente <30.
- `[Gap]` No hay métrica de “estable” ni umbral; añadir registro de FPS p50/p95 y disparar degradación.

### 7.3 Calidad gráfica

| Preset | MSAA | Motion blur | Impostor shadows | Escala sugerida | Uso |
|---|---|---|---|---|---|
| Bajo | 0 | Off | Off | 50 % | térmico/batería, 710 |
| Medio | 0/2 (según soporte) | Off | On | 60 % | equilibrado 30–60 |
| Alto | 4 | On | On | 70–75 % | referencia Adreno 8xx |
| Ultra | 8 | On | On | 75 % | efectos máximos, sin pasar de 75 salvo avanzado |
| Personalizado | 0–16 | On/Off | On/Off | 50–100 % | control manual |

- `[Actual]` Presets en `menu.cpp:928-974`: Low desactiva MSAA/blur/shadows; High MSAA 4; Ultra MSAA 8; Medium y Custom no tocan MSAA (bug de estado). También hay toggles sueltos (VSync, Motion Blur, Impostor Shadows, Rubber Banding), FOV/gamma, selector de renderizador y catálogo Vulkan.
- `[Propuesta]` Presets deterministas e idempotentes: al seleccionar, aplicar todos los valores, no acumular. “Personalizado” se activa cuando el usuario toca un toggle.
- `[Gap]` “Rubber Banding” no tiene definición gráfica evidente; parece un ajuste de motor/timing. Debe renombrarse o moverse a “Avanzado/motor” y documentarse. `[Requiere decisión]`
- `[Propuesta]` Advertencia si MSAA 8 o escala >75 % en dispositivo de gama media: “Puede caer de FPS; sugerencia: Medio/65 %”.
- `[Propuesta]` Catálogo Vulkan/driver: solo para dev/soporte; no exponer “Agregar driver custom” en retail. Si se expone, validar ruta y ABI.

### 7.4 Audio

| Opción | Valores | Default | Efecto | Notas |
|---|---|---|---|---|
| Volumen master | 0–100 % | 100 % | Salida | Respeta volumen del sistema? Decidir |
| Música | 0–100 % | 80 % | Buscador musical | — |
| SFX | 0–100 % | 90 % | Efectos | — |
| Voz | 0–100 % | 80 % | Diálogo | — |
| Backend | Automático / AAudio / SDL / Null | Automático | Salida | Null = silencio; solo avanzado/dev |
| Latencia/modo | Automático / Bajo / Normal | Automático | Retardo/estabilidad | Edge 50 Fusion rechaza LOW_LATENCY; usar NONE |
| Self-test | Acción / estado | Se ejecuta al arrancar | Verifica stream 48 kHz | Mostrar OK/fallo y backend usado |
| Mute al pausar | On/Off | On | Ahorro/privacidad | — |

- `[Actual]` Config tiene master/music/sfx/voice (`config.h:87-90`), pero **no hay UI de audio** en `menu.cpp`. El self-test solo loguea (`jni_bridge.cpp:496-519`). No hay selección de backend ni indicación de fallback.
- `[Propuesta]` Sección de audio con volúmenes, estado del self-test y backend efectivo (no el solicitado). Si el backend efectivo es SDL/Null, mostrar “Audio nativo no disponible; se usa alternativa” y permitir reintentar el self-test.
- `[Propuesta]` No prometer 5.1/7.1: la cadena downmixa 6 canales del invitado a estéreo. Documentarlo.
- `[Propuesta]` Al pausar, mutar/suspender audio según política; al reanudar, verificar stream y mostrar si se cae.
- `[Gap]` No se observa conexión de los volúmenes a la cadena de audio; verificar en M4. Si no se aplican, la UI no debe mostrarlos como funcionales.

### 7.5 Controles

| Opción | Valores | Default | Efecto | Notas |
|---|---|---|---|---|
| Mando físico | Detectar/mapear | Automático | Entrada del invitado | SDL3/XInput; mostrar conectado/desconectado |
| Mando virtual | On/Off | On | Pad táctil | Oculto si hay mando físico |
| Tamaño del pad | 0.6–1.8× | 1.0 | Tamaño de botones/plays | Actualmente por sliders de escala |
| Posición del pad | Offset X/Y | 0,0 | Ubicación | Validar bordes |
| Sensibilidad | 0.2–2.0 | 1.0 | Ejes | Por eje/analog |
| Deadzone | 0–0.5 | 0.1–0.2 | Ruido | Evitar drift |
| Inversión de ejes | Por eje | Off | Invertir | — |
| Vibración | On/Off | On | Haptics | — |
| Ajustes táctiles | Botones/sticks/dpad | — | Posición/escala | Drawer actual por deslizamiento |
| Gestos | Borde izquierdo → derecha | On | Abrir ajustes de mando | Umbral 220 px/2 s actual; documentar |
| Teclas (si hay teclado) | Mapa | — | Entrada | Opcional |

- `[Actual]` `RenderPadSettings` permite tamaño/posición de botones, joysticks, D-pad y guardar/cerrar; no está en el menú principal. `menu.cpp:1247-1304`. El deslizamiento threshold es 220 px y 2 s (`menu.cpp:363-372`).
- `[Propuesta]` Controles accesibles desde menú principal y pausa; el deslizamiento puede quedar como atajo. Incluir vista previa y “Restablecer mando”.
- `[Propuesta]` Mostrar estado de mando físico y qué dispositivo está actuando (jugador 1). Evitar que el táctil compita con el físico.
- `[Gap]` No se observa mapping completo de botones ni deadzone/inversión en config; solo escala/posición. Completar según lo que soporte el driver.

### 7.6 Interfaz, HUD e idioma

| Opción | Valores | Default | Efecto |
|---|---|---|---|
| Mostrar HUD | On/Off | Off retail / On dev | FPS/frametime/gráfica/RAM |
| Esquina del HUD | 4 esquinas | Superior derecha | Anclaje |
| Escala del HUD | 0.6–2.5× | 1.0 | Tamaño |
| Márgenes X/Y | 0–400 px | 0 | Desplazamiento |
| Idioma de UI | Español/English/Francés/Alde... | Español | Texto de UI |
| Tema | Oscuro/claro | Oscuro | Contraste |
| Escala de fuente del sistema | Heredada | Heredada | Accesibilidad |

- `[Actual]` HUD por defecto `show_fps=true` (`config.h:119`) y se dibuja si `show_fps` (`menu.cpp:276`). Idioma en config (`config.h:76`, default English) pero etiquetas hardcodeadas en español; el menú de idioma solo cambia el enum. `[menu.cpp:976-987]`
- `[Propuesta]` HUD off en retail; on en dev. Si el idioma no está traducido, ocultar la opción o marcar “solo español”.
- `[Propuesta]` Respetar escala de fuente del sistema donde sea posible; los píxeles fijos actuales no la respetan. Esto es una limitación de la implementación ImGui, no una opción.

### 7.7 Avanzado / desarrollo

- Renderer/driver Vulkan, driver custom, ruta del plugin, catálogo, limpiar caché de shaders, frame step cap, debug info, logs, fuerza recompilación, mods/LAN/actualizador.
- `[Actual]` Todo esto está en “Modo Desarrollo” (`menu.cpp:1201-1227`) y algunas acciones son no-op (`Instalar Mod`, `Buscar Juegos`, `Crear Sala`, `Enviar Log`, `Borrar Logs`, `Forzar Recompilación`, `Generar Shaders`).
- `[Propuesta]` Ocultar “Desarrollo” en retail. Si se necesita soporte, acceso protegido (gesto/clave) y con aviso. No mostrar placeholders como funcionales.
- `[Requiere decisión]` Alcance de mods/LAN/actualizador en M4: implementar, desactivar o documentar como no soportado.

---

## 8. Rendimiento y térmica

### 8.1 Presupuesto y métricas

- 30 FPS = 33,3 ms/frame; 60 = 16,7 ms; 120 = 8,3 ms.
- “30+ estables” se define como: p95 de FPS ≥ 30 durante 5 min, sin ventana de 2 s por debajo de 20 FPS, y sin caídas de frame time > 2× el p95 de forma sostenida.
- Medir: FPS p50/p95, frame time, uso de GPU/CPU si está disponible, temperatura, batería/estado térmico, memoria (PSS/GPU), underruns de audio, y latencia de entrada si es posible.
- `[Actual]` Solo hay FPS y frametime en HUD/log (`jni_bridge.cpp:659-679`); no hay p95, degradación automática ni registro estructurado.

### 8.2 Escala, resolución y calidad

- El coste de llenado de píxeles escala con la escala; MSAA y efectos añaden coste no lineal. La resolución absoluta es una herramienta de diagnóstico, no el control principal.
- Para 30+ estables en Adreno 710/7xx, la combinación razonable es escala 50–65 %, calidad Medio/Bajo, MSAA 0–2 y motion blur off; 75 %/Alto/8x es para 8xx y con margen térmico.
- `[Actual]` Default 1280×720 + High + MSAA 4 + blur/shadows on; en 2400×1080 equivale a ~53 % de ancho/~67 % de alto, pero no es una política de porcentaje y en 1080p es 100 %. Esto es incoherente con el README.
- `[Propuesta]` Defaults por perfil: 710/8 GB → 55–60 %, Medio, 60 FPS; 8xx/8–12 GB → 70–75 %, Alto, 60 FPS; 120 Hz → cap 60 salvo elección 120.

### 8.3 Térmica y batería

| Tier | Disparador | Escala | Calidad | FPS | UI |
|---|---|---|---|---|---|
| 0 | Inicio / frío | 75 % | Alto | 60 | Normal |
| 1 | Térmica/media o 10 min de carga | 65 % | Medio | 60 | “Optimizado” |
| 2 | Térmica alta o batería < 20 % | 55 % | Bajo | 40/30 | “Optimizado: modos ahorrativos” |
| 3 | No sostiene 30 o térmica crítica | 50 % | Bajo | 30 | “Ajustado para rendir” |

- Histéresis: bajar tras 30 s sostenidos; subir tras 5 min estables. No alternar cada frame.
- El usuario puede fijar modo “Automático” o “Fijo”; si fija un valor agresivo, mostrar advertencia.
- `[Actual]` No hay degradación térmica ni control de batería. `[Gap]`
- `[Propuesta]` No throttlear audio; si el audio se cae, mostrar aviso, no cortar la partida.
- `[Propuesta]` Registrar el tier y el motivo para soporte; no exponer tecnicismos en la UI normal.

### 8.4 Adreno/ARM64/Vulkan

- Objetivo: Adreno 7xx/8xx y 710 (Edge 50 Fusion, 7s Gen 2). Vulkan 1.1+ con Turnip; ARMv8.2/FP16 según README.
- Evitar recreación de swapchain/allocaciones al cambiar escala en mitad de partida; aplicar en transición o pausa.
- Mantener desactivados los logs de validación GPU que spamean logcat (`jni_bridge.cpp:423-434`); no reintroducir.
- `[Actual]` El manifiesto exige una versión de Vulkan con encoding probablemente incorrecto (ver C4); esto puede impedir la instalación en dispositivos válidos.
- `[Propuesta]` Validar en device: `vkEnumerateDeviceExtensionProperties`, features de MSAA, anisotropic, shader float; fallar con mensaje claro si falta algo.

### 8.5 Audio y timing

- 48 kHz, 256 muestras/frame = 5,33 ms; 6 canales BE float del invitado → estéreo float.
- AAudio compartido, modo rendimiento `NONE` por defecto; `LOW_LATENCY` rechazado en Edge 50 Fusion.
- Null mantiene el ritmo del invitado sin sonido; no debe usarse como primer plano sin avisar.
- `[Actual]` Self-test diagnóstico y no bloqueante; sin UI. `[Gap]`
- `[Propuesta]` Medir underruns y latencia percibida; si hay underruns frecuentes, sugerir buffer mayor o SDL.

### 8.6 Memoria y almacenamiento

- 8 GB RAM objetivo; 10 GB libres en README. El XEX es ~9,2 MB y los archives añaden tamaño; la caché puede crecer.
- Evitar fugas por texturas/swapchain al cambiar resolución; monitorizar PSS y memoria GPU.
- `[Actual]` No hay monitoreo de memoria en UI excepto RAM del sistema en HUD (`menu.cpp:1337-1343`). No hay límite de caché ni limpieza automática.
- `[Propuesta]` Caché con límite y “Limpiar caché” en avanzado; advertir si el instalador ocupa más de lo esperado.

### 8.7 Cómo verificar sin dispositivo y en M4

- Sin dispositivo: build debug/release, empaquetado, comprobaciones estáticas de manifiesto/strings/config, tests de acotamiento de valores, verificación de rutas y errores de UI con mocks; no se declara verde el rendimiento.
- En M4: instalación en Edge 50 Fusion, logcat (`MCLA_JNI`, `MCLA_Menu`, `MCLA_JNI_AUDIO`), recorrido completo, FPS/thermal 30 min, audio self-test, pausa/salir, cambio de escala, pérdida de superficie, kill por el sistema.
- El protocolo detallado es `docs/team/m4-protocol.md` (entregable separado de TEAM.md); este documento aporta criterios y estados.

---

## 9. Criterios de aceptación de diseño

Cada criterio debe verificarse con método y umbral. “Sin dispositivo” = verificación estática/build; los de rendimiento requieren M4.

### UX y flujo

| ID | Criterio | Umbral / método |
|---|---|---|
| AC-01 | Arranque a menú interactivo | ≤ 3 s en dispositivo de referencia con datos válidos; splash/carga con texto |
| AC-02 | Recorrido menú → partida → pausa → reanudar | Sin pérdida de partida; estados visibles |
| AC-03 | Salida con partida sin guardar | Confirmación y opciones claras; no cierre abrupto sin advertir |
| AC-04 | Cierre limpio | Runtime/superficie liberados; sin crash por exit; log final coherente |
| AC-05 | Táctil y mando equivalentes | Toda acción reachable con ambos; A confirmar, B atrás, Start pausa |
| AC-06 | Navegación con mando | Recorrido completo con stick/D-pad; sin atajos que excluyan táctil |
| AC-07 | Atención de touch | ≥ 48×48 dp (88×88 en acciones principales); sin áreas inválidas |
| AC-08 | Adaptación a pantallas | Sin recortes/overlap en 1600×720 y 2400×1080, 16:9 y 20:9 |
| AC-09 | Estados vacío/cargando/error | Todos los escenarios de la sección 6 tienen UI y acción |
| AC-10 | Persistencia | Cambios guardados y sobreviven reinicio; valores inválidos acotados |
| AC-11 | Idioma | Español por defecto; si no hay traducción, no ofrecer idiomas falsos |
| AC-12 | Placeholders | Ninguna función inexistente visible como operativa; ocultar o marcar “no disponible” |

### Rendimiento y térmica

| ID | Criterio | Umbral / método |
|---|---|---|
| AC-13 | 30 FPS estables | p95 ≥ 30 durante 5 min; sin 2 s < 20; en 710 y 8xx de referencia |
| AC-14 | 60 FPS (opcional) | p95 ≥ 55 en 8xx cuando el usuario lo selecciona; si no, aviso y degradación |
| AC-15 | Degradación térmica | Tier se aplica en ≤ 30 s; FPS ≥ 30 tras degradación; sin parpadeo de tiers |
| AC-16 | Consumo/térmica | 30 min sin crash; temperatura piel < 43 °C (o criterio del dispositivo); batería estable |
| AC-17 | Cambio de escala | Aplicar sin reiniciar la partida sin aviso; sin crash; restore correcto |
| AC-18 | Memoria | Sin OOM; PSS estable ±10 % en 30 min; sin crecimiento de caché ilimitado |
| AC-19 | Audio | Self-test OK y sin underruns > 1/10 s; si fallback, aviso visible |
| AC-20 | Latencia de audio | Aceptable para el juego (definir umbral con QA; referencia < 100 ms si es posible) |
| AC-21 | UI | Menú/HUD a 60 FPS; sin jank visible; overlay no oculta gameplay crítico |

### Compatibilidad y calidad

| ID | Criterio | Umbral / método |
|---|---|---|
| AC-22 | Instalación | Instala en Edge 50 Fusion y al menos un 8xx; manifiesto no filtra dispositivos válidos |
| AC-23 | Vulkan | Arranca con Vulkan 1.1 (o el mínimo declarado) y Turnip; error claro si falta |
| AC-24 | Permisos | No pedir permisos amplios innecesarios; almacenamiento con SAF/directorio de app |
| AC-25 | Offline | La partida funciona sin red; LAN/mods solo si activados |
| AC-26 | Build | `assembleDebug`/`assembleRelease` reproducibles; rutas portables; sin rutas host |
| AC-27 | Logs | Logcat acotado, sin spam de validación GPU; errores trazables |
| AC-28 | Accesibilidad | Contraste ≥ 4.5:1 (normal) / 3:1 (grande); escala de fuente; no color único para estado FPS |
| AC-29 | Internacionalización | Textos externos a constantes si se declara soporte multiidioma |
| AC-30 | Licencia/legal | XEX no empaquetado; aviso de copia legal; sin distribuir contenido protegido |

**Definición de hecho (M4):** AC-01..AC-12 y AC-22..AC-30 verificados; AC-13..AC-21 medidos en al menos dos dispositivos (Edge 50 Fusion y un 8xx) con reporte de p50/p95, tiers y audio; sin hallazgos bloqueos abiertos.

---

## 10. Preguntas abiertas para el administrador

| # | Pregunta | Contexto | Recomendación | Impacto |
|---|---|---|---|---|
| Q1 | ¿Cuál es la versión mínima de Vulkan correcta para el manifiesto? | `0x00020000` decodifica mal (0.32.0); 1.1 = `0x401000`, 1.3 = `0x403000` | Usar `0x401000` si el plugin funciona en 1.1; verificar con device | Bloqueante: instalación/filtrado |
| Q2 | ¿Se mantiene Vulkan-only o se añade GLES? | README dice GLES 3.0/GLSurfaceView; código/manifiesto Vulkan | Vulkan-only y corregir README; no añadir GLES sin plan | Alto (coherencia) |
| Q3 | ¿Resolución en % o píxeles? | Config 1280×720; slider absoluto; README 50–75 % | % como control principal; píxeles solo avanzado | Alto (UX/rendimiento) |
| Q4 | ¿FPS default: 30, 60 o 120? | `g_target_fps=120`; nota 60; sin UI | 60 default, 30 en ahorro, 120 opcional | Medio |
| Q5 | ¿Pausa real del invitado y guardado automático? | No hay pausa/guardado visibles | Pausa + guardado al pausar/salir; autosave por checkpoint | Bloqueante (flujo) |
| Q6 | ¿Salida con `_Exit(0)` o cierre ordenado? | `_Exit(0)` salta limpieza | Cierre ordenado; confirmación si no guardado | Alto |
| Q7 | ¿Qué hacer con “CONTROLES” que abre Idioma? | Bug de estado | Reasignar a controles y crear sección | Alto (UX) |
| Q8 | ¿Exponer backend de audio al usuario? | Sin UI; config sin backend | Automático por defecto; cambio solo dev | Medio |
| Q9 | ¿“Rubber Banding” es qué? | Checkbox sin definición | Mover a motor/avanzado y documentar; no llamarlo gráfico | Medio |
| Q10 | ¿Qué idiomas están realmente traducidos? | UI hardcoded español; 6 enums | Español solo hasta traducir; luego catálogo | Medio |
| Q11 | ¿Almacenamiento: SAF o directorio de app? | Permisos deprecated en API 34; scoped storage | SAF para carpetas de usuario; app-internal para datos | Bloqueante (UX/instalación) |
| Q12 | ¿Exigir 6 archives o validar por presencia? | `kRequiredArchives=6` | Mínimo 1 + advertencia; validar contra instalación real | Medio |
| Q13 | ¿Mods/LAN/actualizador en M4? | Placeholders/stubs | No en M4; ocultar o “no disponible” | Medio |
| Q14 | ¿“Actualizar” se implementa o se oculta? | TODO/stub | Ocultar hasta funcionar | Bajo/medio |
| Q15 | ¿Mostrar “Desarrollo” en retail? | Menú con placeholders | Oculto/gateado | Bajo |
| Q16 | ¿HUD por defecto? | `show_fps=true` | Off retail, on dev | Bajo |
| Q17 | ¿Release firmado/target SDK? | Solo debug; target 34; min 24 | Definir release y política de target SDK | Alto (distribución) |
| Q18 | ¿8 GB/10 GB son mínimos absolutos? | README | Confirmar y documentar 6 GB como no soportado | Medio |
| Q19 | ¿Soportar 120 Hz o cap 60? | 120 Hz en Edge; cap 120 | Cap 60 por defecto; 120 opcional | Medio |
| Q20 | ¿Cómo se reporta un crash sin dispositivo? | Crash logger stub | Definir logs/device y canal de reporte | Medio |

---

## 11. Contradicciones detectadas (README, manifiesto y código)

### 11.1 Registro

| ID | Severidad | Documento / línea | Dice | Dice el código o manifiesto | Impacto | Acción |
|---|---|---|---|---|---|---|
| C1 | Alta | `README.md:125-127` | “API: OpenGL ES 3.0 (GLSurfaceView)”; resolución 50–75 %; 30+ FPS | `menu.cpp:1-2` “Vulkan… No OpenGL ES”; `MCLASurface.java:22` SurfaceView; manifiesto Vulkan-only | Documento engaña al usuario/dev; se busca un GLES que no existe | Corregir README a Vulkan/SurfaceView; mantener spec |
| C2 | Alta | `README.md:126` vs `config.h:70`, `menu.cpp:1079` | “Resolución 50–75 % por defecto” | Default 1280×720 absoluto; slider 720–3840 px | No hay política de porcentaje; defaults inconsistentes según pantallas | Introducir escala %; migrar default |
| C3 | Media | `README.md:5,25` | Adreno 7xx/8xx; 710 en 888/888+ | Edge 50 Fusion es 7s Gen 2/Adreno 710; 888 es Adreno 730, no 710 | Lista de hardware incorrecta/excluye el dispositivo de test | Actualizar dispositivos y mapping GPU |
| C4 | Crítica | `AndroidManifest.xml:13` | — | `android:version="0x00020000"`; en el codificado de Android (major bits 31-22, minor 21-12, patch 11-0) esto es 0.32.0, no Vulkan 2.0; 1.1 = `0x401000`, 1.3 = `0x403000` | Puede filtrar/bloquear instalación en dispositivos válidos | Corregir a `0x401000` (o `0x403000` si se verifica 1.3) y validar |
| C5 | Baja | `ISSUES.md:122-130`, `AUDITORIA_M3.md:52` | Manifest exige GLES3/AEP required | Manifest actual: `opengles.aep required="false"`, sin `glEsVersion`; solo Vulkan | Docs/issues obsoletos; confusión de estado | Cerrar/actualizar #011 y la auditoría |
| C6 | Baja | `README.md:31` vs `build.gradle.kts:57` | CMake 3.25+ | `externalNativeBuild cmake version = 3.22.1`; `CMakeLists.txt` pide 3.16 | Requisito de build incorrecto | Alinear README a 3.22.1 o quitar el pin |
| C7 | Baja | `TEAM.md:33`, `ISSUES.md:132-139` | C++20 vs C++23; CMake 20 vs 23 | `CMakeLists.txt:5` fija C++23; el `-std=c++2b` de Gradle se eliminó para que CMake sea dueño del estándar | Items abiertos y descripción de build obsoletos | Actualizar/cerrar #012; documentar que C++23 lo define CMake |
| C8 | Media | `menu.cpp:667-668` vs `README.md:114` | “Configurar controles” | “CONTROLES” abre `RenderLanguageMenu` (Idioma); controles solo por swipe | El usuario no encuentra controles | Reasignar estado; crear sección |
| C9 | Media | `menu.cpp:670`, `AUDITORIA_M3.md:2.3` | “ACTUALIZAR” en menú | `/* TODO */`; `updater.cpp` stub | Botón que no hace nada | Ocultar o marcar no disponible |
| C10 | Media | `menu.cpp:580`, `1252` | Drawers grandes | Fijos 1500×1010 y 1000×970 | En pantallas < 1010/970 px se recorta | Escalar a tamaño real/ventana responsiva |
| C11 | Media | `jni_bridge.cpp:114` vs `687-688` | `g_target_fps=120` | Comentario “Target 60 FPS” | Contradicción interna; techo innecesario | Unificar en 60 default y opción |
| C12 | Alta | `jni_bridge.cpp:595-600`, `629-632`, `700-708` | — | Pausa solo duerme el bucle; ESC sale; `_Exit(0)` sin limpieza | Sin pausa real ni salida segura | Implementar pausa/save/exit ordenado |
| C13 | Media | `config.h:119`, `menu.cpp:276` | HUD configurable | Default `show_fps=true`; HUD visible | Retail con overlay por defecto | Default off en retail |
| C14 | Media | `config.h:76`, `menu.cpp:976-987`, etiquetas | 6 idiomas | UI hardcoded español; default English | Idioma no funcional | Implementar i18n o ocultar |
| C15 | Media | `menu.cpp:59-82`, `161-172` | “aspect-fit/letterbox” | Usa `min(sx,sy)` y escala por eje; offsets no se aplican; `m_touch_scale` no se usa | Riesgo de toque desplazado | Unificar mapeo y pruebas |
| C16 | Baja | `main.cpp:67-71,82,105-109` vs `menu.h:56` | Entry point con OpenGL/`Initialize(window)` | No es Android (CMakeLists:134-146); no coincide con `Initialize(ImmediateDrawer*)` | Código obsoleto/confuso | Aislar o eliminar |
| C17 | Media | `docs/AUDIO.md:15` vs cadena | “El juego aborta si no hay driver” | La cadena siempre crea Null (tier 3); no aborta por audio | Redacción engañosa | Aclarar “el invitado requiere driver; el host garantiza Null” |
| C18 | Baja | `docs/AUDIO.md:80`, `AAUDIO_SELFTEST.md:7` | Líneas 360-378 / ~355-378 | Self-test está en `jni_bridge.cpp:496-519` | Referencias de línea rotas | Actualizar referencias |
| C19 | Baja | `docs/AUDIO.md:212` | Enlace a `../AAUDIO_SELFTEST.md` | El archivo está en `m3-android/docs/AAUDIO_SELFTEST.md` | Enlace roto | Corregir ruta |
| C20 | Media | `AndroidManifest.xml:5-10,24` vs `README.md:112` | “Conceder permisos de almacenamiento” | `WRITE/READ_EXTERNAL_STORAGE` con target 34; scoped storage; no SAF visible | Permisos ineficaces/UX incorrecta | Definir SAF/app-private; ajustar manifiesto y texto |
| C21 | Baja | `AndroidManifest.xml:24` | — | `usesCleartextTraffic="true"` | Tráfico claro permitido innecesariamente | Revisar si LAN/updater lo necesita; desactivar por defecto |
| C22 | Media | `menu.cpp:933-950` | Presets de calidad | Medium/Custom no ajustan MSAA; estado acumulativo | Preset no determinista | Aplicar todos los valores por preset |
| C23 | Baja | `menu.cpp:1152-1175`, `1004-1021`, `1114-1121`, `1125-1150` | Funciones de mod/LAN/logs/shaders | Acciones sin implementación | UI promete funcionalidad inexistente | Ocultar o “no disponible” |

### 11.2 Documentos desactualizados

- `ISSUES.md` #010 (rutas absolutas), #011 (GLES requerido) y #012 (C++20/23) describen estados que el código actual ya no tiene (CMake portable, manifiesto sin GLES requerido, C++23). Deben cerrarse o actualizarse; no usarlas como evidencia de bloqueo.
- `AUDITORIA_M3.md` describe el manifiesto con GLES3 requerido y `vulkan.version` required=false; el manifiesto actual es Vulkan-only con versión sospechosa. La auditoría sigue siendo válida para stubs/hooks y rutas, pero no para el manifiesto.
- `TEAM.md` menciona “manifiesto que exige GLES3 en una app Vulkan-only”; ya no aplica al manifiesto actual, aunque la incoherencia README↔código sigue.

### 11.3 Aclaraciones (no son contradicciones)

- 6 canales del invitado (BE float) vs salida estéreo: es un downmix, no un conflicto. `docs/AUDIO.md:53-56`, `README.md:131-132`.
- 120 Hz de pantalla vs 60 FPS objetivo: son cosas distintas (refresco vs techo). La app puede capar en 60.
- minSdk 24 vs Vulkan 1.1: API 24 no implica Vulkan 1.1; el manifiesto debe declarar lo que se requiere. La versión correcta es la de C4.
- `SDL3` para input/audio y `ImmediateDrawer` Vulkan para UI no es contradicción: SDL no implica OpenGL.

---

## 12. Orden de trabajo sugerido (sin código)

1. **Bloqueantes de instalación/arranque (P0):** corregir versión Vulkan en manifiesto; validar que el APK instala en Edge 50 Fusion y un 8xx; definir política de almacenamiento (SAF/app-private); cerrar el flujo de “sin datos/inválido”.
2. **Flujo de partida/pausa/salir (P0):** pantalla de carga, pausa real del invitado, guardado/salir con confirmación, cierre ordenado (no `_Exit(0)`), manejo de pérdida de superficie.
3. **Ajustes mínimos (P1):** escala de renderizado %, límite de FPS 60 default, presets deterministas, sección de controles accesible, sección de audio con estado/self-test, HUD default off.
4. **Limpieza de UI (P1):** ocultar/deshabilitar actualizador/mods/LAN/dev; corregir “CONTROLES”; responsividad de drawers; mapeo táctil unificado.
5. **Medición y térmica (P2):** métricas p50/p95, degradación automática, avisos, límites de caché; validación en M4 con protocolo separado.
6. **Documentación (P2):** actualizar README, ISSUES/TEAM, referencias de AUDIO.md; cerrar contradicciones C1–C23 o marcar decisiones.

No se incluye código en este documento; cada ítem debe moverse a un ticket con verificador y criterio de aceptación.

---

## 13. Historial

| Versión | Fecha | Cambio |
|---|---|---|
| 0.1 | 2026-12-24 | Borrador inicial para administrador: flujos, estados, opciones, rendimiento, criterios, preguntas y registro de contradicciones |

**Próximo paso:** el administrador decide Q1–Q20 (sobre todo Q1, Q2, Q3, Q5, Q11, Q17) y aprueba esta especificación antes de que Diseñador/Coder la conviertan en tickets de M4.
