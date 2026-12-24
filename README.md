# MCLA Recomp — Android

Recompilación estática de **Midnight Club: Los Angeles Complete Edition** (Xbox 360) para dispositivos Android ARM64, usando el SDK **ReXGlue**.

El código nativo de Xbox 360 (PowerPC Xenon) se traduce a C++ y se compila como librería nativa ARM64 (`libmcla_main.so`) con presentación **Vulkan** y audio **AAudio**.

> Estado: **M4 alcanzado** — arranca, menú, título y gameplay en un Motorola Edge 50 Fusion (Snapdragon, Adreno, Android 16) a ~60 FPS (tope configurable).

---

## Capturas

![Menú principal](docs/screenshots/launcher.png)
*Menú principal del launcher (117 FPS).*

| Título | Carga |
|:---:|:---:|
| ![Título](docs/screenshots/title.png) | ![Carga](docs/screenshots/loading.png) |

---

## Estado del proyecto

*Actualizado: 24 de diciembre de 2026*

| Hito | Estado | Detalle |
|---|:---:|---|
| **M1 — SDK ReXGlue ARM64** | ✅ | SDK v0.10.0 compilado para Android ARM64 con Vulkan; `rexglue codegen` funcional |
| **M2 — Codegen** | ✅ | 122 `.cpp` + 123 `.h`; ~29.797 funciones recompiladas |
| **M3 — App Android** | ✅ | 120 particiones enlazadas en `libmcla_main.so`; JNI + menú + input táctil/gamepad |
| **M4 — Boot en hardware real** | ✅ | Motorola Edge 50 Fusion: arranque, menú, título y gameplay; ~60 FPS |
| **M5 — Audio y rendimiento** | 🔄 | Audio AAudio estable; optimización de CPU/GPU en curso |

### Hecho recientemente (24-dic-2026)

- **Audio**: corregido el crackle/clipping (fences y stubs `Ke*`), mezclador estable a 187,5 Hz, downmix 6→2 sin cortes y cola ampliada (`audio_maxqframes=16`) — sin underruns tras el arranque.
- **Vulkan / superficie**: reconexión del presentador al volver de segundo plano (arregla la pantalla negra) y recreación de swapchain.
- **CPU / FPS**: límite de FPS configurable (30/60/90/120/sin límite, por defecto 60) y espera de *fence* con suspensión real (hilo de render del 100 % → ~39 %).
- **Fences ARM64 en el codegen**: `sync`/`lwsync`/`eieio` ahora emiten barreras atómicas (`seq_cst` / `acq_rel` / `release`).
- **Flags del SDK**: `-march=armv8.2-a` (atomics LSE) y `-fno-emulated-tls` para Android arm64.
- **Botones de volumen**: dejan de los consumirse; el sistema los recibe.
- **Hooks de juego**: primeros parches reales (`BypassContentCheck`, `EnablePMTeste`, sonda de idioma).

---

## Requisitos

### Hardware
- **CPU**: ARMv8.2 con FP16 (Snapdragon 888/888+, 8 Gen 1/2/3, 8 Elite o similar)
- **GPU**: Adreno 7xx/8xx con Vulkan
- **RAM**: 8 GB recomendado
- **Almacenamiento**: ~10 GB libres (datos del juego)

### Software
- **Android**: 7.0 (API 24) o superior
- **NDK**: 26.1.10909125
- **CMake**: 3.25 o superior
- **JDK**: 17
- **Gradle**: 8 o superior

---

## Cómo construir

```bash
# 1. Clonar
git clone https://github.com/cjml555/xbox-recomp.git
cd xbox-recomp

# 2. Entorno Android
export ANDROID_HOME=$HOME/android-sdk
export ANDROID_SDK_ROOT=$HOME/android-sdk
export JAVA_HOME=$HOME/opt/jdk-17

# 3. (Opcional) Regenerar codegen si se toca el SDK
cd rexglue-sdk
cmake -S . -B out/build/linux-amd64 -DPYTHON_EXECUTABLE=/usr/bin/python3
ninja -C out/build/linux-amd64 -f build-Release.ninja rexglue
cd ../m2-codegen
../rexglue-sdk/out/linux-amd64/Release/rexglue codegen mcla_manifest.toml --ignore-stamp

# 4. SDK ReXGlue Android (si se cambia el SDK)
cd ../rexglue-sdk
cmake -S . -B build-android5 \
  -DCMAKE_TOOLCHAIN_FILE=$ANDROID_HOME/ndk/26.1.10909125/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 \
  -DREXGLUE_USE_VULKAN=ON -DREXGLUE_ANDROID_ARMV82=ON
ninja -C build-android5

# 5. APK
cd ../m3-android
./gradlew assembleDebug
# app/build/outputs/apk/debug/app-debug.apk
```

> **Nota:** los archivos generados (`m2-codegen/generated/`) y el XEX (`m2-codegen/assets/default.xex`) deben existir antes de compilar. Los parches manuales del codegen están en [docs/team/generated-code-patches.md](docs/team/generated-code-patches.md).

---

## Cómo jugar

1. Instala el APK en un dispositivo compatible.
2. Copia los datos del juego (XEX + `xarchive_*.rpf`) a la carpeta de la app.
3. Abre la app y pulsa **JUGAR**.

### Controles
- **Táctil**: pad virtual en pantalla, configurable desde el menú (tamaño/posición).
- **Gamepad**: gamepads físicos vía SDL3.
- **Teclado**: teclas de navegación cuando está disponible.

### Audio y vídeo
- **Vídeo**: Vulkan vía `librexgpu-xenos.so` (plugin GPU de ReXGlue).
- **Audio**: AAudio 48 kHz estéreo (cadena AAudio → SDL3 → Null), 256 muestras/frame, downmix 6→2.
- **Limitador de FPS**: menú de vídeo → 30/60/90/120/Sin límite.

---

## Estructura del proyecto

```
xbox-recomp/
├── README.md                  # Este documento
├── LICENSE                    # GPL-3.0
├── PROGRESS.md / PLAN.md      # Seguimiento y hoja de ruta
├── docs/
│   ├── AUDIO.md               # Notas de audio
│   ├── screenshots/           # Capturas para el README
│   └── team/                  # Documentos del equipo (triaje, parches, investigación)
├── patches/                   # Parches para ReXGlue
├── rexglue-sdk/               # SDK ReXGlue (repo anidado, no versionado aquí)
├── m2-codegen/                # Manifiesto/config del codegen y salida generada (gitignored)
├── m3-android/                # App Android (NDK/CMake + Java)
└── scripts/                   # Utilidades
```

---

## Licencia

**GPL-3.0** — ver [LICENSE](LICENSE).

## Créditos

- **LARecomp** — [mzzvxm/LARecomp](https://github.com/mzzvxm/LARecomp)
- **mcla-recomp** — [holdmysocks/mcla-recomp](https://github.com/holdmysocks/mcla-recomp)
- **ReXGlue SDK** — [rexglue/rexglue-sdk](https://github.com/rexglue/rexglue-sdk)

## Nota legal

Este proyecto requiere una copia legal del juego original de Xbox 360. No se distribuye ningún contenido del juego.
