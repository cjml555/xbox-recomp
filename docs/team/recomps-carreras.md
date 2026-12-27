# Recompilaciones de juegos de carreras: comparativa y gamepad táctil

**Objetivo:** investigar los proyectos de recompilación estática (ReXGlue) de juegos de carreras existentes, con foco en **cómo resuelven los controles táctiles en Android**, para aplicar lo mejor a nuestro gamepad virtual de `xbox-recomp` (MCLA).

**Investigado:** 2026-12-26 · Fuentes: repos GitHub, README, código fuente (`android/MclaTouchControls.java`, `src/touch_controls.cpp`), documentación de cada proyecto.

---

## 1. Mapa de recomps de carreras (Xbox 360 → nativo)

| Proyecto | Juego | Plataforma | Backend | Estado | Controles táctiles |
|----------|-------|------------|---------|--------|--------------------|
| **gabrielbskk/mcla-recomp-rv** (+ `mcla-recomp-source`) | Midnight Club: LA Complete Ed. | **Android ARM64** | ReXGlue + Vulkan (Adreno/Turnip) | **Archivado/pausado** (v0.1.65 exp.) | **Sí — HUD Xbox 360 + pedales analógicos `%`** ← referencia directa |
| **holdmysocks/mcla-recomp** | Midnight Club: LA Complete Ed. | PC/Linux x86-64 | ReXGlue + Vulkan | Activo | No (gamepad físico) |
| **RenanQueiroz/mcla-recomp** → **LARecomp** | Midnight Club: LA Complete Ed. | PC | ReXGlue | Activo | No |
| **meller2/pgr4-android** | Project Gotham Racing 4 | **Android ARM64** | ReXGlue + Vulkan | Activo | No documentado |
| **PGR4-Recomp / pgr4-native** (beatrixzy, safzanpirani, shaunsingh) | Project Gotham Racing 4 | PC | D3D12 (nativo) | Activo | No |
| **fm4-static-recomp-android** (davydovdaniil4406-prog) | Forza Motorsport 4 | **Android ARM64** | ReXGlue/Pinyon + Vulkan | Activo | No documentado |
| **rally2-recomp-android** (fractalstudio-sd) | Sega Rally 2 (arcade Model 3) | **Android** | Recomp + Vulkan | Activo | No documentado |
| **springah/daytona_recomp** | Daytona USA (XBLA 2011) | Windows / Steam Deck / Linux | ReXGlue + D3D12/Vulkan (plume) | Activo | No (gamepad físico + volante FF) |
| **ShiftGlue SDK** (arcanite24) | Forza (fork) | PC | ReXGlue fork | Activo | No |

**Conclusión del mapa:** solo **un** proyecto de carreras Android publicó un gamepad táctil completo y validado: **mcla-recomp-rv**, y es **el mismo juego que el nuestro**. Es la referencia directa a estudiar/adaptar.

---

## 2. El gamepad táctil de mcla-recomp-rv (la referencia)

Es un **mando Xbox 360 sintético** que se inyecta como `InputDriver` del SDK y se fusiona con el mando físico en el guest (usuario 0).

### 2.1 Inyección en el SDK (`src/touch_controls.cpp`)

- Clase `TouchPad : rex::input::InputDriver` con `DeviceId = 0x544f5543` ("TOUC"), `synthetic = true`.
- `GetDeviceState` llena `X_INPUT_STATE`: `buttons` (uint16), `left_trigger`/`right_trigger` (0–255 analógicos), `thumb_lx/ly/rx/ry` (±32767), `packet_number` incrementado por frame.
- `GetDeviceKeystroke` traduce cambios de botón a `VirtualKey` (D-pad, Start, Back, L3, R3, LB, RB, A, B, X, Y) para el sistema de UI/menús.
- `MclaTouchControlsConfigure(RuntimeConfig&)` envuelve `input_factory` y añade el `TouchPad` al `InputSystem` cuando no está en modo tool.
- JNI `nativeSetState(buttons, lt, rt, lx, ly, rx, ry)` es el único punto de entrada desde Java, con `clamp` de triggers a 0–255 y sticks a ±32767.

### 2.2 Mapa de botones (bitmask de 16 bits)

| Bit | Constante | Botón | Función en MCLA |
|-----|-----------|-------|-----------------|
| 0x0001 | `DPAD_UP` | D-pad ↑ | UI / menú |
| 0x0002 | `DPAD_DOWN` | D-pad ↓ | UI / menú |
| 0x0004 | `DPAD_LEFT` | D-pad ← | Dirección digital |
| 0x0008 | `DPAD_RIGHT` | D-pad → | Dirección digital |
| 0x0010 | `START` | Start | Pausa |
| 0x0020 | `BACK` | Back | Menú |
| 0x0040 | `LS_BTN` | L3 | Click stick izq |
| 0x0080 | `RS_BTN` | R3 | Click stick der |
| 0x0100 | `LB` | LB | Bumper izq |
| 0x0200 | `RB` | RB | Bumper der |
| 0x1000 | `BTN_A` | A | Acelerar/confirmar |
| 0x2000 | `BTN_B` | B | Mirar atrás/cámara |
| 0x4000 | `BTN_X` | X | Cambiar cámara |
| 0x8000 | `BTN_Y` | Y | Acción |
| — | `LT` | Gatillo izq | **Freno (analógico)** |
| — | `RT` | Gatillo der | **Gas (analógico)** |

### 2.3 Layout por defecto (coordenadas normalizadas `x,y` de 0..1, landscape)

| Control | X | Y | Nota |
|---------|-----|-----|------|
| Left Stick (LS) | 0.145 | 0.74 | Lado izquierdo |
| Right Stick (RS) | 0.665 | 0.77 | Lado derecho (con pedales) |
| **Pedal GAS (RT)** | **0.932** | **0.730** | **Vertical, abajo-derecha** |
| **Pedal BRK (LT)** | **0.828** | **0.765** | **Vertical, junto al gas** |
| LB | 0.145 | 0.115 | Bumper superior izq |
| RB | 0.855 | 0.115 | Bumper superior der |
| Back | 0.435 | 0.115 | Píldora superior centro-izq |
| Start | 0.565 | 0.115 | Píldora superior centro-der |
| L3 | 0.055 | 0.91 | Bajo el stick izq |
| R3 | 0.575 | 0.91 | Bajo el stick der |
| D-pad ↑ | 0.312 | 0.67 | Dish unificado |
| D-pad ↓ | 0.312 | 0.83 | |
| D-pad ← | 0.275 | 0.75 | |
| D-pad → | 0.349 | 0.75 | |
| Y | 0.845 | 0.245 | Joya ámbar |
| A | 0.845 | 0.455 | Joya esmeralda |
| X | 0.798 | 0.350 | Joya zafiro |
| B | 0.892 | 0.350 | Joya rubí |

**Geometría de pedales** (con `cachedRadius = min(w/2.1, h) * 0.076 * size/100`):
- **GAS (RT):** medio-ancho = `0.56·r`, medio-alto = `1.52·r` (más grande, el control principal).
- **BRK (LT):** medio-ancho = `0.50·r`, medio-alto = `1.24·r`.
- **Presión analógica:** el **fondo** del pedal arranca en ~6 % y sube suavemente al **100 % cerca del tope** (`ratio = (bottomY − touchY) / span`; `≥1 → 255`).
- Se dibujan como **pedal metálico** con relleno vertical que sube de 0 % a 100 %, estrías de agarre, **píldora `%` encima** y micro-etiqueta `GAS`/`BRK` abajo. Color: gas verde (`0xFF22C55E`), freno rojo (`0xFFF43F5E`).
- Modo sin pedales (clásico): LT/RT se convierten en botones tipo bumper en la parte superior.

### 2.4 Sticks analógicos

- **Re-centrado donde toca el dedo:** el stick se mueve al `originX/Y` del primer toque dentro de su zona de hit (radio `1.62·r`), y el pulgar visible sigue al dedo.
- **Deadzone:** 0.08 (radio interno); luego `magnitude = min(1, (length − .08) / .92)`.
- **Viaje:** clamp a `0.86·r` del origen.
- Estética Xbox 360: goma grafito cóncava + **4 puntos táctiles cardinales** + anillo exterior.

### 2.5 Hit-testing y multitouch

- **Zona de hit priorizada:** en el pase 0 se prueban pedales y botones de cara; en el pase 1 los sticks — para que un toque cerca de un pedal no lo robe el stick adyacente.
- **10 dedos simultáneos** (`MAX_FINGERS`), tabla de dedos con arrays fijos (**cero heap allocations** en el camino de touch/draw a 240 Hz).
- Botones: `buttons |= control` en `sendState()`; se usa el **máximo** entre dedos para LT/RT (permite dos dedos en el gas, por ejemplo).

### 2.6 Auto-ocultar y gamepad

- Se oculta a los **6,5 s sin interacción** (`IDLE_MS = 6500`) y sin dedos.
- **Si hay gamepad físico conectado** (`setGamepadConnected(true)`), se oculta y limpia input; al desconectarlo vuelve.
- Al tocar la pantalla reaparece.

### 2.7 Editor de controles (`MclaTouchEditorActivity.java`)

- **Arrastrar** cualquier botón/stick/pedal en un preview normalizado con **grid 10×6**.
- Sliders: **tamaño HUD 60–150 %** y **opacidad 35–100 %**.
- Toggle **Pedals (%): ON/OFF**.
- Botones **Reset** (restaura default) y **Hide Bar**.
- **Save & Done** guarda en `SharedPreferences("touch_layout")` → **sobrevive a `pm install -r`** (claves `px64_`/`py64_` por control; `cx64_`/`cy64_` para modo sin pedales).

### 2.8 Qué NO tiene (limitaciones)

- **Sin volante circular** (usa stick izquierdo; el volante es opcional en otros juegos).
- **Sin giroscopio/inclinación** (RR3 y RCCP2 sí lo ofrecen como esquema).
- **Sin nitro/freno de mano dedicados** (MCLA no los expone como botón aparte en este mapeo).
- **Sin perfiles múltiples** (un solo layout guardado).
- **Proyecto pausado/archivado** — no hay mantenimiento activo.

---

## 3. Referencia de otros juegos de carreras

### 3.1 Daytona USA Recomp (`springah/daytona_recomp`) — el más pulido en PC

- **Renderer nativo** (D3D12/Vulkan vía `plume`), **sin emulación de GPU**.
- **Volantes con force feedback** (F-GT, Moza R5 reportados), **teclado 100 % reasignable**, menú de ajustes **usable solo con mando** (F4 / Start+Back / doble click de sticks).
- **Ultrawide** real (no estirado), **90/100/120/144 FPS**, `vsync`, gamma de consola (off por defecto).
- Conclusión: en PC el estándar es volante FF + FPS altos; el gamepad táctil no aplica.

### 3.2 PGR4, Forza 4, Sega Rally 2 (Android)

- **PGR4-Android** (meller2): mismo SDK ReXGlue + Vulkan en Android; sin documentación de controles táctiles (usa gamepad/teclado).
- **FM4-static-recomp-android**: ReXGlue/Pinyon + Vulkan; sin gamepad táctil publicado.
- **rally2-recomp-android**: arcade Model 3 traducido en dispositivo; sin HUD táctil documentado.
- Conclusión: estos son **in-gamepad** o no publican controles táctiles; no son referencia de UX táctil.

### 3.3 Real Racing 3 y RCCP2 (no recomp, pero referencia de diseño touch)

- **Real Racing 3:** 3 esquemas — **Tilt** (acelerómetro, auto-acelera), **Wheel** (stick + pedales analógicos), **Buttons** (digital). Mapping gamepad físico: stick izq = dirección, R2/L2 = gas/freno analógico, A/Y = gas/freno digital.
- **BoneCracker RCCP2 (Unity):** 4 estilos — Touch Screen, **Steering Wheel**, Joystick, Gyro; pedales compartidos (gas/freno/mano/nitro); **layout editor** drag&drop con `PlayerPrefs`; **safe areas** respetadas; iconos sin texto.
- **Conclusión:** el estándar de carreras móviles = dirección analógica (stick/volante) + **pedales de gas/freno grandes y analógicos**, pulgares separados, layout personalizable.

---

## 4. Qué podemos aplicar a nuestro `xbox-recomp`

Nuestro gamepad virtual ya existe (`gamepad_manager.cpp`, `VirtualPadLayout`, `menu.cpp:RenderPadSettings()`). Comparado con mcla-recomp-rv:

| Aspecto | Nosotros (actual) | mcla-recomp-rv (referencia) | Acción |
|---------|-------------------|-----------------------------|--------|
| Pedales gas/freno analógicos | Probablemente botones digitales | **Sí, verticales, 0–100 %** | **Añadir pedales GAS/BRK analógicos** mapeados a RT/LT |
| Dirección | Stick/d-pad | Stick con deadzone + re-centrado en toque | Verificar deadzone 0.08 y viaje 0.86r |
| Editor de layout | Parcial | **Drag & drop + tamaño 60–150 % + opacidad** | Ampliar editor |
| Persistencia | `config.json` | `SharedPreferences` (sobrevive a update) | Guardar layout |
| Auto-ocultar / gamepad | Sí | 6,5 s + ocultar con gamepad conectado | Alinear |
| Estética Xbox 360 | Genérica | Joyas de color (Y ámbar, A esmeralda, X zafiro, B rubí), dish D-pad, sticks cóncavos | Adoptar paleta/estética |
| Cero GC en touch | — | Arrays fijos, 10 dedos | Adoptar |

**Ruta recomendada (por prioridad):**
1. **Pedales analógicos verticales GAS/BRK** (RT/LT) con medidor `%` — el mayor salto de UX de carreras.
2. **Editor drag & drop** con tamaño/opacidad y persistencia.
3. **Deadzone y viaje de stick** alineados (0.08 / 0.86r).
4. **Estética Xbox 360** (paleta joya, dish D-pad, sticks cóncavos).
5. Ocultar con gamepad físico conectado + auto-hide 6,5 s.

**Nota legal:** mcla-recomp-rv es GPL-3.0-or-later. Su código de touch (`MclaTouchControls.java`, `touch_controls.cpp`) puede servir de referencia de diseño; si se portara código directamente, habría que respetar GPL-3.0. Nuestro `xbox-recomp` debería implementar una versión propia basada en los mismos conceptos, no copiar archivos.

---

## 5. Conclusión

De todos los recomps de carreras investigados, **solo mcla-recomp-rv** (el mismo MCLA, mismo SDK ReXGlue, Android) publicó un gamepad táctil completo y validado. Su solución es la referencia a adaptar: **mando Xbox 360 sintético** (`InputDriver` con `DeviceId` "TOUC"), **pedales verticales GAS/BRK analógicos con medidor 0–100 %**, **sticks con deadzone/re-centrado**, **editor drag & drop** con persistencia, y estética auténtica de joyas Xbox 360. El resto de recomps (PGR4, Forza 4, Sega Rally 2) no publican HUD táctil; Daytona en PC usa volante FF + FPS altos.

La mejora de mayor impacto para nuestro gamepad virtual es **convertir gas/freno en pedales analógicos verticales** con indicador de presión, mapeados a RT/LT, manteniendo la dirección por stick con deadzone y re-centrado.

---

## Referencias

- **mcla-recomp-rv** (archivado): https://github.com/gabrielbskk/mcla-recomp-rv
- **mcla-recomp-source** (fuente): https://github.com/gabrielbskk/mcla-recomp-source
  - `android/MclaTouchControls.java` · `android/MclaTouchEditorActivity.java` · `src/touch_controls.cpp`
- **holdmysocks/mcla-recomp**: https://github.com/holdmysocks/mcla-recomp
- **RenanQueiroz/mcla-recomp / LARecomp**: https://github.com/RenanQueiroz/mcla-recomp
- **PGR4-Android**: https://github.com/meller2/pgr4-android
- **PGR4-Recomp / pgr4-native**: https://github.com/beatrixzy/PGR4-Recomp
- **FM4-static-recomp-android**: https://github.com/davydovdaniil4406-prog/fm4-static-recomp-android
- **rally2-recomp-android**: https://github.com/fractalstudio-sd/rally2-recomp-android
- **daytona_recomp**: https://github.com/springah/daytona_recomp
- **ShiftGlue SDK**: https://github.com/arcanite24/shiftglue-sdk
- **gamepad.space — Designing a touch layout**: https://gamepad.space/guides/design-a-good-touch-layout
- **BoneCracker RCCP2 — Configure mobile controls**: https://bonecrackergames.com/bonecrackergames.com/admin/AssetStoreDemos/RCCP2/New12/Documentation/HTML/14_mobile.html
- **PixelForge — Real Racing 3**: https://pixelforge-ports.github.io/guides/realracing3-portmaster.html
