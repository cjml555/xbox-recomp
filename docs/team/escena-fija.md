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

---

## Resultados de la primera ronda (24 dic, 22:00–23:00)

Protocolo de `run_variant.sh` (JUGAR → 92 s → A mantenido 4 s → 55 s de carga → 65 s de medida),
siete corridas, 640x360 sin MSAA:

| variante | tick mediano | ticks/s | reloj del mundo | pases/frame | µs/pase |
|---|---|---|---|---|---|
| base (1) | 186 ms (σ6) | 5,0 | 577 | 1.628 | 114 |
| base (2) | 166 ms (σ3) | 5,5 | 634 | 1.517 | 110 |
| base (3) | 344 ms (σ3) | 3,0 | **336** | 1.544 | **223** |
| `swap_post_effect=fxaa` | 153 ms (σ3) | 5,5 | 648 | 1.317 | 116 |
| distancia de dibujo 0,5x | 152 ms (σ3) | 5,5 | 677 | 1.345 | 113 |
| `occlusion_query_enable=false` (1) | 106 ms | 7,0 | **819** | **844** | 125 |
| `occlusion_query_enable=false` (2) | 169 ms (σ3) | 5,5 | 628 | 1.525 | 111 |
| `vulkan_dynamic_rendering=false` | 230 ms (σ7) | 4,0 | 491 | **2.331** | 99 |

**Lo que se puede afirmar:**

- La escena es **estable dentro de una corrida** (σ de 3–9 ms en el tick, o sea 2–5 %): sirve para
  comparar dos estados *sin reiniciar*.
- **No es comparable entre corridas.** Con la misma configuración el reloj del mundo va de 336 a 634
  ms/s (1,9x) y el coste por pase de 110 a 223 µs: el punto de aparición y el tráfico cambian de una
  corrida a otra. Es la misma trampa que el título, más pequeña. Un A/B de una corrida por variante
  **sigue sin valer**.
- Por eso **no se sostiene** ninguno de los efectos que apuntaban las lecturas sueltas: la primera
  corrida con las consultas de oclusión apagadas dio 819 ms/s (82 % del reloj) y 844 pases/frame — un
  resultado estupendo —, pero la repetición dio 628 ms/s y 1.525 pases/frame, dentro del rango de las
  tres bases. La ganancia era la escena, no el ajuste. Lo mismo con `vulkan_dynamic_rendering=false`:
  menos coste por pase (99 µs) pero **más del doble de pases** (2.331).
- `swap_post_effect=fxaa` **no cuesta nada medible** (116 vs 110–114 µs/pase: un pase más entre
  1.300–1.600) y suaviza los bordes que deja el MSAA apagado. Recomendado encenderlo.
- La **distancia de dibujo a 0,5x** no movió nada en este punto de aparición (calle tranquila, sin
  tráfico a la vista): la prueba hay que repetirla en un sitio con tráfico.

**Para cerrar cualquiera de estas preguntas hace falta una de dos cosas:**

1. Tres a cinco corridas por variante y comparar medianas (cada variante, ~20 min), o
2. una escena **sin tráfico y con luz fija**: el garaje, o el juego en pausa (START), o fijar la
   densidad ambiental y la hora del día desde los hooks de densidad (`ambient_density`/`traffic_*` de
   LARecomp, hoy stubs en el port).

Lo aprendido se queda: protocolo reproducible de free roam, contadores por frame y una regla clara —
**una corrida no decide nada**.
