# Referencia: gamepad virtual y controles táctiles para juegos de carreras móviles

**Objetivo:** servir de base de decisión para rediseñar el **gamepad virtual (on-screen)** de xbox-recomp (MCLA, Android ARM64) con un layout estilo juego de carreras, en lugar del layout genérico de mando Xbox 360 actual.

**Fuentes consultadas:**
- `gamepad.space` — "Designing a touch layout that your thumbs can actually use" (principios generales de diseño touch).
- `BoneCracker Games RCCP 2` — documentación oficial de controles móviles para carreras (estilos de dirección, pedales, layout editor, safe areas).
- `PixelForge Ports / Real Racing 3` — mapping del gamepad físico del juego y sus esquemas de control (Wheel/Buttons/Tilt).
- `Reddit r/RealRacing3` — comentarios de jugadores sobre esquemas Tilt/Wheel/Buttons.
- `Quora` — controles touch de Asphalt 8.

---

## 1. Principios generales de diseño touch (gamepad.space)

Estos principios aplican a cualquier gamepad virtual, y son especialmente críticos en carreras donde el pulgar debe mantener el control constante:

| Principio | Qué significa | Aplicación a carreras |
|-----------|---------------|-----------------------|
| **Tamaño por importancia** | Los controles que se pulsan más deben ser los más grandes | El acelerador es el botón más usado; debe ser grande y de fácil acceso. |
| **Espacio entre controles** | Dejar separación para no pulsar dos a la vez | Los pedales (gas/freno) deben estar separados del volante y entre sí. |
| **Bordes libres** | Mantener los extremos de la pantalla despejados | Evitar que el pulgar se salga del control sin darse cuenta; dejar margen para gestos del sistema y notch. |
| **Controles analógicos donde haya espacio** | Los sticks necesitan área para arrastrar | El joystick de dirección (si se usa) necesita zona suficientemente grande. |
| **Widget adecuado para cada función** | No forzar un botón donde va una palanca | Dirección: volante o joystick, no botones izquierda/derecha. Acelerador/freno: gatillos o pedales, no botones digitales pequeños. |
| **Menos controles gana** | Priorizar lo esencial | En carreras: dirección, acelerador, freno, freno de mano, nitro, cámara. El resto puede ir en menú secundario. |

---

## 2. Comparativa de layouts de carreras móviles reales

### Real Racing 3 (Firemint/Firemonkeys)

RR3 ofrece **tres esquemas de control** seleccionables desde el juego. Esta es la referencia más cercana a un juego de carreras serio en móvil:

| Esquema | Dirección | Acelerador | Freno | Notas |
|---------|-----------|------------|-------|-------|
| **Tilt A** (default en Android) | Inclinación del dispositivo (acelerómetro) | Automático (el juego acelera solo) | Automático | Para dispositivos sin gamepad; requiere giroscopio. |
| **Wheel B** (`Wheel_Manual`) | Palanca analógica izquierda (stick) | Jugador (analógico R2 / gatillo derecho) | Jugador (analógico L2 / gatillo izquierdo) | El único que combina dirección analógica + acelerador/freno bajo control del jugador. |
| **Buttons** | Botones Izquierda / Derecha (digital) | Botón digital | Botón digital | Dirección todo-o-nada, menos preciso. |

Mapping del gamepad físico de RR3 (perfil `[Android Gamepad]`):

| Control físico | Acción en juego |
|----------------|-----------------|
| Stick izquierdo (izq/der) | Dirección |
| R2 | Acelerador (analógico) |
| L2 | Freno (analógico) |
| R1 / L1 | Emulan stick derecho (izq/der) |
| A | Acelerador (digital, a fondo) |
| Y | Freno (digital, a fondo) |
| B | Mirar atrás |
| X | Cambiar cámara |
| D-pad izq/der | Dirección (digital, bloqueo total) |

**Lección para xbox-recomp:** MCLA ya usa gamepad físico (Xbox 360). El gamepad virtual debe emular ese mismo mapa, pero adaptado a touch: los gatillos LT/RT (acelerador/freno) son los controles más importantes y deben ser grandes y analógicos (presión).

---

### BoneCracker Realistic Car Controller Pro 2 (RCCP 2)

Documentación oficial de un sistema de controles móviles para carreras en Unity. Ofrece **cuatro estilos de dirección** seleccionables, todos compartiendo los mismos pedales:

| Estilo | Control de dirección | Primera comprobación |
|--------|----------------------|----------------------|
| **Touch Screen** | Botones Izquierda / Derecha | Pulsar cada botón y examinar la dirección. |
| **Steering Wheel** | Volante que el jugador gira con un dedo | Girar el volante a izquierda/derecha y soltar. |
| **Joystick** | Pulgar virtual (thumbstick) | Arrastrar el stick izquierda/derecha y soltar. |
| **Gyro** | Inclinación del dispositivo (acelerómetro) | Probar en dispositivo con acelerómetro. |

Controles compartidos (siempresentes):
- **Pedales:** Acelerador, Freno, Freno de mano, Nitro.
- Los botones se pueden reposicionar en un **layout editor** en tiempo de ejecución (drag & drop), y la posición se guarda en `PlayerPrefs`.
- **Safe area:** el canvas respeta los bordes seguros del dispositivo (notch, barra de gestos) con padding extra.
- Los iconos no tienen texto (atlas compartido), para que funcionen en cualquier idioma.

**Lección para xbox-recomp:** permitir al usuario reposicionar y redimensionar los controles del gamepad virtual (layout editor) y respetar los safe areas del dispositivo es un estándar de la industria en juegos de carreras móviles.

---

### Asphalt 8 y otros (touch drive / tilt)

- **Touch drive:** el juego gestiona acelerador y dirección automáticamente; el jugador solo toca para drift/nitro. No aplica a MCLA (necesita control manual completo).
- **Tilt:** dirección por inclinación del dispositivo. Útil como opción adicional, pero no suficiente para MCLA (que tiene botones LT/RT/LB/RB/A/B/X/Y/DPad).
- Los juegos arcade suelen usar **volante en pantalla** en el lado izquierdo y **pedales de gas/freno en el lado derecho**, ambos grandes y de pulgar.

---

## 3. Elementos clave del gamepad virtual para carreras

Basado en las fuentes anteriores, un gamepad virtual para carreras móviles debe incluir:

| Elemento | Ubicación recomendada | Tipo | Notas |
|----------|----------------------|------|-------|
| **Volante / Joystick de dirección** | Lado izquierdo | Analógico (arrastrar) | Widget de volante o joystick; permite dirección gradual. |
| **Pedal acelerador (gas)** | Lado derecho, inferior | Analógico (presión) | El control más usado; botón grande. Mapea a RT (Xbox 360). |
| **Pedal freno** | Lado derecho, superior o junto al gas | Analógico (presión) | Mapea a LT (Xbox 360). |
| **Freno de mano** | Lado derecho, accesible | Digital (toggle) | Mapea a una tecla del juego (ej. espacio / handbrake). |
| **Nitro / Boost** | Lado derecho | Digital | Si el juego lo tiene. |
| **Cámara / Mirar atrás** | Lado derecho o superior | Digital | Mapea a B/X de Xbox 360. |
| **Cambiar cámara** | Lado derecho | Digital | Mapea a X. |
| **Menú / Pausa** | Esquina superior derecho | Digital | Mapea a Start/Back. |

**Distribución clásica de pulgares:**
- Pulgar izquierdo: volante / joystick de dirección.
- Pulgar derecho: pedales (gas/freno) + botones de acción (nitro, cámara, freno de mano).

---

## 4. Mapeo a controles de MCLA (Xbox 360)

El juego usa el layout de botones de Xbox 360 (orden de bits del guest):

| Bit | Botón Xbox 360 | Función probable en MCLA | Widget virtual sugerido |
|-----|----------------|--------------------------|-------------------------|
| 0x01 | LT | Freno / Acelerar inverso | Pedal freno (analógico) |
| 0x02 | RT | Acelerador | Pedal gas (analógico) |
| 0x04 | LB | ? | Botón superior izq |
| 0x08 | RB | ? | Botón superior der |
| 0x10 | Y | ? | Botón cara superior |
| 0x20 | B | Mirar atrás / cámara | Botón cara derecho |
| 0x40 | A | Acelerar (digital) / Confirmar | Botón cara abajo |
| 0x80 | X | Cambiar cámara | Botón cara izquierdo |
| 0x100 | Back | Menú / Pausa | Botón sistema izq |
| 0x200 | L3 | ? | Click stick izq |
| 0x400 | R3 | ? | Click stick der |
| 0x800 | Start | Pausa | Botón sistema der |
| 0x1000 | D-pad Arriba | ? | D-pad |
| 0x2000 | D-pad Derecha | Dirección digital | D-pad |
| 0x4000 | D-pad Abajo | ? | D-pad |
| 0x8000 | D-pad Izquierda | Dirección digital | D-pad |

**Recomendación:** el gamepad virtual debe priorizar **LT (freno)** y **RT (gas)** como pedales analógicos grandes en el lado derecho, y la **dirección** (stick izquierdo o D-pad) en el lado izquierdo. El resto de botones (A/B/X/Y, LB/RB, Start/Back) pueden ir en un segundo nivel o como botones pequeños periféricos.

---

## 5. Recomendaciones para xbox-recomp

### A corto plazo (ajustar el existente)
El gamepad virtual actual ya existe (`gamepad_manager.cpp`, `VirtualPadLayout`, `menu.cpp:RenderPadSettings()`). Mejoras de bajo costo:

1. **Renombrar etiquetas visuales** de los botones a funciones de carreras (Gas, Freno, Freno de mano, Nitro, Cámara) en lugar de "A/B/X/Y".
2. **Agrandar los pedales** (gas/freno) y ponerlos en el lado derecho, siguiendo el principio "tamaño por importancia".
3. **Añadir modo "volante"** (estilo RCCP2 `Steering Wheel`) como alternativa al joystick/d-pad actual.
4. **Respetar safe areas** del dispositivo (notch, barra de gestos) para que los controles no queden bajo zonas inaccesibles.
5. **Permitir reposicionar controles** (layout editor en menú) guardando la posición en `config.json`.

### A medio plazo (rediseño estilo juego de carreras)
Crear un layout dedicado "Carreras" con:

- **Lado izquierdo:** volante circular o joystick analógico para dirección.
- **Lado derecho:** dos pedales grandes (gas arriba, freno abajo) + botones de acción (nitro, cámara, freno de mano).
- **Opcional:** control por inclinación (gyro) como tercer estilo de dirección, igual que RR3 y RCCP2.
- **Alternancia:** permitir cambiar entre layout "Mando Xbox" (genérico) y layout "Carreras" desde el menú de opciones.

### A largo plazo
- Soporte para múltiples perfiles de control guardados (como RCCP2 guarda en PlayerPrefs).
- Sensibilidad ajustable para dirección analógica y pedales.
- Retroalimentación visual al pulsar (cambio de color del botón al activarse).

---

## 6. Conclusión

No hay un único "estándar", pero los juegos de carreras móviles más exitosos (Real Racing 3, sistemas tipo RCCP2) coinciden en:

1. **Dirección analógica** (stick o volante), no solo botones izquierda/derecha.
2. **Acelerador y freno como pedales grandes y separados**, bajo control del jugador (no automático).
3. **Pulgares separados:** izquierda para dirección, derecha para pedales y acciones.
4. **Layout personalizable** y respetuoso de safe areas.

Para xbox-recomp, el camino más pragmático es añadir un **layout "Carreras"** al gamepad virtual existente, con pedales de gas/freno grandes en el lado derecho y dirección por volante/joystick en el izquierdo, mapeados a RT/LT y stick izquierdo de Xbox 360 respectivamente. Esto da al jugador táctil el mismo control que el gamepad físico, sin tener que usar un mando Bluetooth.

---

## Referencias

- [gamepad.space — Designing a touch layout](https://gamepad.space/guides/design-a-good-touch-layout)
- [BoneCracker RCCP 2 — Configure mobile controls](https://bonecrackergames.com/bonecrackergames.com/admin/AssetStoreDemos/RCCP2/New12/Documentation/HTML/14_mobile.html)
- [PixelForge Ports / Real Racing 3 — Handheld controls](https://pixelforge-ports.github.io/guides/realracing3-portmaster.html)
- [Reddit r/RealRacing3 — Recommend controls](https://www.reddit.com/r/RealRacing3/comments/b7a90m/recommend_controls/)