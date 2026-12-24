# Informe — build M3 y auditoría de stubs (Coder)

- **Fecha:** 2026-12-24
- **Rol:** Coder
- **Alcance:** endurecimiento/build M3 (`m3-android`), verificación real de `assembleDebug`, auditoría de stubs en `game_hooks.cpp` / `stubs.cpp` (sin implementarlos).
- **Entorno:** Linux x86_64, JDK 17 (`/home/jhon/opt/jdk-17`) y JDK 27 presentes; NDK r26.1.10909125; CMake 4.5.2; Ninja. **Sin dispositivo ni `adb`**, por tanto no hay prueba en ejecución (M4 pendiente).

**Veredicto ejecutivo:** el build debug compila y empaqueta con los cambios de build (3 min, 0 errores). El manifiesto **ya no exige GLES3/AEP** (no fue necesario tocarlo). La superficie real de no-ops es **334 stubs**: 240 hooks en `game_hooks.cpp` (todos cableados por el código generado) y 94 símbolos en `stubs.cpp` (compilados/exportados, pero sin referencias directas en el código generado).

---

## 1. Cambios aplicados

Solo archivos de build/CMake/manifiesto. **No se tocó lógica del juego ni `game_hooks.cpp`** (ese archivo tiene un cambio en vuelo de otro rol: 111+/28- frente a HEAD; el build final lo incluyó, pero no lo produzco yo).

| Archivo | Cambio | Por qué | Verificación |
|---|---|---|---|
| `android-clang18-toolchain.cmake` | Eliminadas las rutas absolutas `/home/jhona/...`; `CLANG_18_ROOT`, `ANDROID_NDK_HOME`/`ANDROID_NDK`, `ANDROID_NDK_SYSROOT` y `ANDROID_PLATFORM` se resuelven de env/`-D` con fallback al clang del NDK. Corregido el fallo de `try_compile` (propagación vía `CMAKE_TRY_COMPILE_PLATFORM_VARIABLES`, `CMAKE_ANDROID_NDK`) y el fallback de compilador. | Portabilidad: el archivo no dependía de la máquina actual. | Probe standalone y configure del proyecto real (sección 2.2). |
| `m3-android/app/jni/CMakeLists.txt` | `XEX_SOURCE` se define **antes** del bloque de validación de entradas (antes se usaba antes de asignar; dependía de caché) y se elimina el `set()` duplicado al final. | Fallo latente en configure limpio: la validación de entradas referenciaba una variable aún sin definir. | Build debug limpio OK; configure en `/tmp/m3tc` OK. |
| `m3-android/app/build.gradle.kts` | Eliminado `cppFlags.add("-std=c++2b")`; el estándar lo posee `jni/CMakeLists.txt` (`CMAKE_CXX_STANDARD 23`). Añadido `ndkVersion = "26.1.10909125"` y comentario. | Unifica C++23 en un solo sitio (AGP no inyecta `-std` que compita con CMake). Fija el NDK para reproducibilidad. | Build debug limpio OK; flags reales `-std=gnu++2b` (no `c++2b`, no C++20). |
| `m3-android/app/src/main/AndroidManifest.xml` | **Sin cambio**: ya no declara GLES3/AEP obligatorios. Solo queda `opengles.aep` con `required="false"` y `vulkan.version` (1.0) `required="true"`. | La corrección ya estaba aplicada; el gap del informe anterior estaba resuelto. | Verificado con `aapt2 dump xmltree/badging` sobre el APK final (sección 2.3). |

Notas:
- El toolchain **no lo usa Gradle/AGP**: AGP usa su propio toolchain del NDK. Sirve para builds CMake standalone (p. ej. la librería fuera de AGP). El compilador efectivo del build Android es **Clang 17.0.2 (NDK r26b)**, no Clang 18; el nombre del archivo es heredado. Con `CLANG_18_ROOT` se puede forzar Clang 18.
- `game_hooks.cpp` sigue modificado en el working tree por otro rol (diagnóstico de audio/banks). No lo revertí ni lo edité; el build final lo compila.

---

## 2. Comandos y salida real

### 2.1 Build debug (resultado definitivo)

```bash
cd /home/jhon/Proyectos/xbox-recomp/m3-android
export JAVA_HOME=/home/jhon/opt/jdk-17
export ANDROID_HOME=/home/jhon/android-sdk
export ANDROID_SDK_ROOT=/home/jhon/android-sdk
./gradlew clean assembleDebug --no-daemon --console=plain \
  -Porg.gradle.jvmargs=-Xmx4g --max-workers=2
```

Salida real (final):

```
BUILD SUCCESSFUL in 3m
40 actionable tasks: 39 executed, 1 up-to-date
```

- Exit code: **0**; errores de compilación: **0**.
- Advertencias: **132**, todas `rexglue-sdk/include/rex/platform/fpscr.h:78` (`-Wasm-operand-widths`, asm inline del SDK, preexistente). Sin errores ni warnings tratados como fallo.
- Primero se probó con 12 trabajadores y luego con `--no-daemon`/JDK 27: fallos **no de código**, documentados para no confundirlos con un fallo del build:
  - JDK 27 + Kotlin 1.9.22: `IllegalArgumentException: 27.0.1.1` en el plugin Kotlin (el plugin no soporta JVM 27) → usar JDK 17.
  - 12 trabajadores + JDK 17: `clang++` hacía SIGSEGV (exit 139) compilando `larecomp_recomp.115.cpp/.119.cpp` (contención de memoria/recursos con builds concurrentes de otros roles). Con `--max-workers=2` el build limpio termina bien.
- Artefactos (build final, 11:54):

| Artefacto | Tamaño | SHA-256 (prefijo) | Notas |
|---|---:|---|---|
| `app-debug.apk` | 40,808,125 B | `3d5560d25c13decc…` | debug, minify off |
| `lib/arm64-v8a/libmcla_main.so` | 34,803,480 B | `94f8f9f831570434…` | ARM aarch64, Android 24, NDK r26b, **stripped** |
| `lib/arm64-v8a/librexruntime.so` | 10,313,384 B | — | prebuilt SDK |
| `lib/arm64-v8a/librexgpu-xenos.so` | 4,881,432 B | — | prebuilt SDK |
| `assets/default.xex` | 9,252,864 B | — | XEX M2 |

  El APK anterior documentado (55 MB) fue sobrescrito por el rebuild limpio; el actual es 40.8 MB (nativas comprimidas en el zip y `.so` stripped). No se conservó el artefacto de 55 MB para comparación.
- El `.so` es `stripped`; por eso los conteos de stubs se verificaron en los **objetos** (`app/.cxx/Debug/.../*.o`) y en `readelf --dyn-syms`, no en el APK.

### 2.2 Toolchain standalone (verificación del archivo parametrizado)

Probe mínimo (`/tmp/tcprobe`, `project(tc CXX)`, C++23) con el toolchain:

```bash
cmake -S . -B build -G Ninja -DCMAKE_MAKE_PROGRAM=$(which ninja) \
  -DCMAKE_TOOLCHAIN_FILE=.../android-clang18-toolchain.cmake \
  -DCLANG_18_ROOT=$ANDROID_HOME/ndk/26.1.10909125/toolchains/llvm/prebuilt/linux-x86_64 \
  -DANDROID_NDK_HOME=$ANDROID_HOME/ndk/26.1.10909125
cmake --build build
```

Salida real: binario `ELF 64-bit LSB pie executable, ARM aarch64, …, for Android 24, built by NDK r26b (10909125)`. También funciona **sin** `CLANG_18_ROOT` (usa el clang del NDK). Y el `CMakeLists.txt` real se configura con el toolchain (`/tmp/m3tc`): `Found 120 generated recomp files`, `Configuring done`, sin errores.

### 2.3 Manifiesto (verificación real, sin cambios)

`aapt2 dump xmltree --file AndroidManifest.xml app-debug.apk` y `dump badging`:

- No existe `android:glEsVersion` ni requisito GLES3.
- `uses-feature-not-required: name='android.hardware.opengles.aep'` (opcional).
- `uses-feature: name='android.hardware.vulkan.version' version='131072'` (Vulkan 1.0, obligatorio).
- `minSdkVersion 24`, `targetSdkVersion 34`, `native-code: 'arm64-v8a'`.

Conclusión: el manifiesto **no exige GLES3/AEP**; no requiere parche. Recomendación (no aplicada, fuera de scope mínimo): si el render necesita Vulkan 1.1/1.2, subir la versión declarada; no lo he verificado contra el driver objetivo.

### 2.4 Estándar C++ real (no asumido)

`app/.cxx/Debug/b17nq425/arm64-v8a/CMakeFiles/*/flags.make`:

```
124  ... -std=gnu++2b      (target larecomp_generated)
 15  ... -std=gnu++2b      (target mcla_main)
```

- `gnu++2b` = C++23 con extensiones GNU (`CMAKE_CXX_EXTENSIONS ON` en CMakeLists). No aparece `-std=c++2b` inyectado por AGP ni C++20. Si se quiere C++23 estricto, poner `CMAKE_CXX_EXTENSIONS OFF` (no lo cambié: el build actual pasa y podría afectar código generado que use extensiones GNU).

---

## 3. Estado del build

- **Debug compile/package: OK** (`BUILD SUCCESSFUL`, 0 errores, 132 warnings preexistentes de SDK).
- Artefacto debug instalable (válido según `aapt2`), ABI `arm64-v8a`, minSdk 24 / targetSdk 34.
- **No probado en dispositivo**: sin `adb`/dispositivo; no se ha lanzado la app ni capturado logcat. M4 sigue pendiente.
- No hay build release/firma propia (`isMinifyEnabled=false`, debug only).
- Concurrencia: otros roles editaban `game_hooks.cpp` y ejecutaban builds simultáneos; algunas fallos intermedios fueron locks/contención, no cambios míos.

---

## 4. Auditoría de stubs (sin implementarlos)

Método: recuento sobre fuente (ignorando comentarios y `#define`), comparación con símbolos definidos en los `.o` (`nm`), referencias en el código generado (`grep`/regex) y símbolos exportados en el `.so` (`readelf --dyn-syms`). Conteo reproducible con el script de auditoría (no se cometió; solo lectura).

### 4.1 `game_hooks.cpp` — 240 stubs de runtime

- **240** `LogStubOnce(...)` únicos: cuerpo `(void)args; LogStubOnce(...);`, sin efecto (o solo logs diagnosticos en algunos helpers).
- Desglose por tipo de retorno: **53 `bool`** (hoy `return false`, es decir, “no hook / deja que corra el vanilla”) y **187 `void`**.
- Por categoría:

| Categoría | Nº | Qué intercepta |
|---|---:|---|
| `Hook_*` | 96 | callbacks del guest (cámara, menús, sesiones, prompts, scripting, etc.) |
| `MCLA*` | 65 | helpers/guards propios de MCLA (cámaras, chasis, cine, música, tiempo) |
| `Patch_*` | 50 | patches/guards de código del guest (FOV, MSAA, motion blur, física, UI) |
| `VehicleRecords_*` | 25 | tablas de datos de vehículos (direcciones de texto) |
| `Showroom*` | 2 | datos de showroom |
| `SkipIntro` | 1 | flujo de intro |
| `RpcHook_*` | 1 | RPC/servicio de juego |
| **Total** | **240** | |

- **Los 240 están referenciados por el código generado** (0 huérfanos); el generador contiene **538 llamadas** a familias `Hook_/Patch_/MCLA/…`. Son interceptores vivos: cuando el guest ejecuta esa dirección, se entra en el stub, se loguea una vez (`[Stub] … (no-op on Android)`) y se retorna sin ejecutar la lógica original.
- Junto a ellos, **42 funciones no-stub** con lógica real (11 `bool`, 31 `void`), p. ej. `Hook_CarbonPartPop/Push`, `Hook_CarbonToggle`, `Hook_ControlCaptureKey`, `Hook_EnablePMSave`, `Hook_PumpWake`, `MCLA_UI_SkipMissingLights`, `MCLAUseRealDelta`, hooks de descompresión LZX y diagnósticos de audio. No son stubs.

**Implicación:** cada stub es una funcionalidad del juego ausente (no implementada). Los `bool` que devuelven `false` pueden hacer que el guest siga por la ruta vanilla o que una condición de UI/script nunca se active; los `void` simplemente no ejecutan la acción. En arranque, los que caen en rutas de init/recursos pueden producir colgados o fallos; la confirmación requiere logcat/dispositivo. Como el `.so` va stripped, no se puede contar símbolos en el APK; se verificó en los objetos.

### 4.2 `stubs.cpp` — 94 símbolos de stub

- **84** `DEFINE_STUB_EMPTY` + **4** `DEFINE_STUB_2` (crea 2 símbolos: nombre y `__imp__nombre` = 8) + 2 alias `ppc___imp__sprintf`/`ppc____imp__sprintf` = **94 símbolos**, exactamente los definidos en `stubs.cpp.o` (`nm` coincide 1:1).
- **14** `DEFINE_STUB_EMPTY` comentadas (p. ej. `grcTextureFactoryXenon_*`, `grcDevice_*`) desactivadas a propósito porque el código generado ya aporta cuerpo real.
- Cubren kernel/FS (`Io*`), memoria (`Mm*`, `Rtl*`), objetos (`Ob*`), RTL/critical sections, red (`NetDll_*`), XEX (`Xex*`), XAudio2, XAM, debug y `HalReturnToFirmware`.
- **Todas son no-op vacías** (salvo los alias de `sprintf`, que delegan).
- Verificación en el artefacto: los símbolos aparecen **definidos/exportados** en `libmcla_main.so` (`readelf --dyn-syms`: `IoCreateFile`, `RtlAllocateHeap`, `XexLoadImage`, `NetDll_socket`, etc.), pero el código generado **no los referencia** (0 ocurrencias de `IoCreateFile` en `m2-codegen/generated/*.cpp`) y los objetos generados **no los tienen como undefined**. Es decir, en este build son inertes salvo que el runtime los resuelva por nombre (no verificado); el riesgo funcional real está en los 240 hooks de `game_hooks.cpp`.

**Implicación:** si el runtime de ReXGlue resolviera imports por símbolo, estos stubs podrían envenenar rutas de FS/red/XEX; si no, son código muerto. No se ha implementado nada; requiere triaje de runtime (Investigador) para confirmar el mecanismo de resolución de imports.

### 4.3 Total y discrepancia

- **334 no-ops** = 240 (`game_hooks.cpp`) + 94 (`stubs.cpp`).
- `TEAM.md`/informes previos citan **283** hooks: **no es reproducible** con el árbol actual (240 + 94 = 334; solo `game_hooks` da 240). El 283 probablemente corresponde a una instantánea anterior o a un conteo parcial. Se recomienda corregir la cifra en `PROGRESS.md`/`TEAM.md` (no lo edité: fuera de mi scope de archivos).

---

## 5. Siguiente paso

1. **Triaje por ruta de arranque** de los 240 hooks (Investigador/QA): marcar cuáles se ejecutan en init/recursos/UI y cuáles solo en gameplay; priorizar los que puedan bloquear el primer frame o el arranque de sesión.
2. Implementar solo los stubs críticos de arranque (no los 240 de una vez), con logcat M4 para confirmar que el guest avanza; el resto puede seguir como no-op documentado.
3. Confirmar si `stubs.cpp` se resuelve por nombre en runtime (si sí, revisar que las no-op no rompan FS/red/XEX; si no, limpiar o documentar como muertas).
4. M4: instalar el APK en el Edge 50 Fusion, logcat (`[Stub]`, `MCLA_JNI`, `MCLA_AudioTrace`) hasta `Runtime::Setup` + `xstart`; este entorno no lo puede hacer.
5. Opcional: subir la versión Vulkan declarada si el driver/render lo exige; y decidir si el toolchain `android-clang18-toolchain.cmake` se integra a Gradle o se documenta como solo standalone (hoy no lo usa AGP).

---

## 6. Limitaciones

- Sin dispositivo/`adb`: no hay prueba de arranque, rendimiento ni logcat; el build es la única verificación ejecutada.
- El build final corresponde al working tree en el momento del build (incluye el cambio en vuelo de `game_hooks.cpp` de otro rol); si ese archivo cambia, los conteos de stubs y el artefacto pueden variar.
- Los 132 warnings son del SDK (`fpscr.h`), no del código M3; no los suavisé.
- El build con 12 trabajadores falló por SIGSEGV del compilador bajo contención; con 2 trabajadores es verde. No es un fallo de fuente.