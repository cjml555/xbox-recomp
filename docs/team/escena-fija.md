# Escena fija para medir: free roam con el coche parado (24 dic 2026)

Autor: JARVIS (sesión desktop). Nace de un problema práctico: **el título engaña**. Con la misma
configuración, dos corridas dan 114 y 218 ms de tick según el tramo del vuelo de cámara (60 % de
dispersión), así que cualquier A/B hecho ahí es humo. Esta es la escena que sí sirve, y cómo
reproducirla.

## Cómo llegar (protocolo, ~3 minutos)

```bash
# 1. arrancar el port (o pulsar JUGAR en su menú)
adb shell monkey -p com.mcla.recomp -c android.intent.category.LAUNCHER 1
sleep 30 && adb shell input tap 1900 444          # JUGAR
sleep 95                                          # título / attract con el vuelo de cámara
# 2. A del pad virtual MANTENIDO (un toque corto no basta)
adb shell input swipe 2160 692 2160 692 4000
sleep 60                                          # carga del mundo
```

- **Por qué A mantenido:** el guest sondea el pad a 2–5 Hz (su frame es de 200–400 ms) y se pierde
  los toques cortos. Con 4 s de pulsación el registro del port (`MCLA_GPAD: BTN_CHANGE
  buttons=0x1000`) y el sondeo del guest (`GetDeviceState … s.a=1`, siete muestras) lo confirman.
- **Dónde está A:** pad virtual, pantalla 2400x1080 → `face = {w*0.90, h*0.52}` = (2160, 562) y
  `A = (face.x, face.y + face_r*2.10)` con `face_r = 62` → **(2160, 692)**. La geometría está en
  `gamepad_manager.cpp` (`VirtualPadLayout::Make`). El pad no se dibuja mientras el juego corre
  (experimento `22c92f6`), pero **el toque sí llega**.
- **Hallazgo de paso:** con esto **el port entra en jugabilidad** (free roam en la calle, vista de
  perseguido del coche). Los documentos de M4 daban por no hecha cualquier sesión de jugabilidad;
  esta es la primera medida hecha en juego.

## Estabilidad (lo que hace que sirva)

| | mismo run (84 s) | entre corridas |
|---|---|---|
| tick mediano | **201 ms** (min 170, max 214, **σ 9 ms = 4 %**) | 201 vs 224 ms (±11 %) |
| reloj del mundo | 498 ms/s (50 %) | **498 vs 496 ms/s (±0,4 %)** |
| draws/frame | 3.422 | 3.422 vs 4.003 |
| pases/frame | 1.594 | 1.594 vs 2.097 (**±30 %**) |

Comparación con el título: la misma configuración allí da 114–218 ms según el tramo. **Aquí el
ruido dentro de una corrida es del 4 %.**

El escenario **no es idéntico entre corridas** (el punto de aparición cambia: de ahí el ±30 % en
pases/frame), así que para A/B:

1. usar como métrica principal el **reloj del mundo** (coincidió al 0,4 % entre corridas), y
2. normalizar el coste: **µs por pase** = tick / (pases/s × tick/s). Es lo que cambia un ajuste del
   backend, y así el escenario distinto no lo enmascara.

Con eso, un efecto del 10 % ya es distinguible; con el título, no lo era ni un 100 %.

## Cifras de referencia

En juego, coche parado, **640x360 sin MSAA**: tick ~200 ms, 4,2 actualizaciones/s, reloj del mundo
50 %, 3.400 draws/frame, 1.594 pases/frame, 4.046 barreras/frame.

## Pendiente de esta escena

- Repetir el A/B de los cvars del host (`occlusion_query_enable`, `vulkan_dynamic_rendering`,
  `vulkan_submit_on_primary_buffer_end`, `swap_post_effect=fxaa`) con este protocolo.
- Medir de verdad la **distancia de dibujo** aquí: el tráfico y la ciudad lejana sí aparecen en
  juego (en el título no había nada que recortar).
- El garaje propiamente dicho (menú del juego → garaje) es otro par de pulsaciones; esta escena ya
  cumple el papel de referencia y es más barata de alcanzar.
