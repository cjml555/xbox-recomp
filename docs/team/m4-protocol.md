# Protocolo de arranque M4 y criterios de aceptación

| Campo | Valor |
|---|---|
| Documento | `docs/team/m4-protocol.md` |
| Proyecto | Recompilación estática de *Midnight Club: Los Angeles Complete Edition* (Xbox 360) a Android ARM64 con ReXGlue |
| Fase | M3 (≈80 % heredado) → M4 (arranque en dispositivo) |
| Estado | Protocolo v1.0, 24-dic-2026. Evidencia ejecutada en dispositivo el 24-dic-2026; aceptación formal aún no cerrada (falta soak de 10 min y captura formal de jugabilidad) |
| Autoría | QA (`qa`), con datos verificados por Coder/Documentador y evidencia de dispositivo |
| Alcance | Instalación → primer frame → menú estable → (opcional) probe de JUGAR. No cubre M5 (jugabilidad sostenida, 30 min, controles físicos, SAF/ISO) ni M6 (release/firma) |
| Repositorio | `/home/jhon/Proyectos/xbox-recomp` |
| Dispositivo de referencia | Motorola Edge 50 Fusion (`ZY22KLVX6P`, `cusco`), Android 16 (SDK 36), arm64-v8a, 1080×2400 |

**Leyenda de evidencia:** `[Ejecutado]` = comando real en esta sesión; `[Documentado]` = dato de `docs/team/estado.md`, `AUDITORIA_M3.md` o `BUILD_LOG.md` sin re-ejecutar; `[Pendiente]` = no hecho. No se inventan resultados de dispositivo.

---

## 0. Resumen y decisión

### 0.1 Qué es M4 y qué no

M4 es **arranque en dispositivo hasta un primer frame presentado y un menú estable**, con la cadena completa funcionando: APK → JNI → SDL3 → plugin Vulkan `librexgpu-xenos` → `Runtime::Setup` → `xstart` → guest → menú ImGui → presentación Vulkan.

M4 **no** es: jugabilidad completa, 30 min de sesión sin crash (M5), controles táctiles/físicos terminados, acceso SAF/ISO, audio en gameplay validado, ni release firmada (M6). El probe de `JUGAR` es M4b/opcional: demuestra que el guest arranca, pero no sustituye una sesión de jugabilidad.

### 0.2 Estado de la evidencia (24-dic-2026)

- **El dispositivo existe y está conectado.** `TEAM.md` afirma que el entorno "no tiene dispositivo ni adb"; eso es falso el 24-dic-2026. `adb devices` devuelve `ZY22KLVX6P device` (Motorola Edge 50 Fusion, Android 16, arm64). Este documento se escribe con el dispositivo disponible, no con el supuesto de "sin dispositivo".
- **Dos builds han arrancado hasta el menú y renderizan a ~117 FPS:**
  - Build antigo instalado: `13b668934ee4f869f9eab564153394f14ff5d0df5be9e366cacc8e06578d417f`, 57.312.943 B, instalado 11:34:32, probado 11:35:16–11:37:06. Menú, `Runtime initialized (xstart at 0x821322B8)`, `AAUDIO_SELFTEST OK`, sin AV/FATAL; ~110 s de proceso. Un `JUGAR` previo (registro del Documentador, 11:34:46) llegó a `XEX image loaded`, `Module launch initiated - guest main thread running` y 30.047 funciones de guest mapeadas.
  - Build actual (clean `assembleDebug`, 11:39): `f90976b8b66e526654e5e18a7a1418463694bef68da21196cdb82494de043be3`, 40.807.625 B, instalado 11:41 y probado 11:41:14–11:42:10. Menú legible, escena de fondo, `Entering main game loop...`, FPS 116.8→117.1, sin AV/FATAL; ~56 s de proceso.
- **Aún no hay aceptación formal:** no se ejecutó un soak de 10 min con el build actual, no hay captura/vídeo formal de jugabilidad con el build actual, y el build sale del working tree sin commitear (HEAD `b6602c2`, cambios locales de `game_hooks.cpp`, `build.gradle.kts`, `jni/CMakeLists.txt` y `android-clang18-toolchain.cmake`). El boot está corroborado; el cierre de M4 no.
- **Los 283 stubs no existen como conteo.** `game_hooks.cpp` tiene 282 funciones y 124 `Hook_*`; 123 son no-op (96 con `LogStubOnce`, 26 con "hook installed" y sin lógica, 1 `Hook_PumpWakeSlotFreed` con log propio) y 1 (`Hook_PumpWake`) solo hace pacing simple. Hay 240 llamadas a `LogStubOnce` (241 ocurrencias contando la definición). El dato de 283 viene de ocurrencias `stubx`/`(void)` en un archivo de 42 KB (`AUDITORIA_M3.md`, 20-11-2026); hoy `stubx` = 0 y `(void)` = 416 en 73.100 bytes. El gap real es **123 de 124 hooks sin lógica de juego**, no 283 stubs vacíos.

### 0.3 Separación: ejecutable ahora vs. requiere dispositivo

| Bloque | ¿Requiere dispositivo? | Qué incluye | Estado |
|---|---|---|---|
| **A. Pre-vuelo estático** | No | Build clean, empaquetado, manifiesto, símbolos JNI, tamaños, C++23, rutas, conteo de hooks/TODOs, hash | Ejecutable en este entorno; verificado para el build 11:39 |
| **B. Arranque en dispositivo** | Sí | Instalar, lanzar, logcat desde `onCreate`, primer frame, menú, soak 10 min, probe JUGAR | Ejecutado parcialmente (boot/menú, ~1 min); formal pendiente |
| **C. Triaje/repaire** | Depende | Análisis de log/AV, clasificación de hooks, parche, rebuild | Requiere dispositivo/log para reproducir; Coder/Investigador |
| **D. Cierre/aceptación** | Sí (evidencia) | Soak, captura, sign-off, docs | Pendiente |

**Regla:** no se declara M4 verde con solo bloque A. El bloque A puede pasar y aun así fallar en dispositivo (Vulkan, AAudio, thermal, input). Y no se declara fallo por un log sin evidencia visual ni viceversa.

### 0.4 Gate y decisión solicitada

Para cerrar M4 hace falta, como mínimo:

1. Build limpio y reproducible (o APK pinneado con hash) instalado en el dispositivo de referencia.
2. Arranque completo con logcat desde `onCreate`, primer frame y menú visibles.
3. Soak de 10 min: FPS ≥30 sostenido, sin AV/FATAL/ANR/pantalla negra, crecimiento de memoria acotado.
4. (Recomendado para M4b) Probe `JUGAR` con evidencia de guest running y, si es estable, captura de jugabilidad.
5. Registro de evidencia, sign-off de QA y decisión del Administrador; actualización de `PROGRESS.md`/`ISSUES.md`/`estado.md`.

**Decisión pedida al Administrador:** aprobar este protocolo, indicar si se cierra con el build 11:39 (f90976b8) o se espera un commit/tag, y autorizar el soak de 10 min + probe JUGAR. El Documentador no aplica cambios a `PROGRESS.md`/`ISSUES.md` sin autorización.

---

## 1. Definiciones y criterio de M4

### 1.1 "Primer frame" definido operativamente

Un **primer frame** no es "la app se abrió" ni "la ventana existe". Se considera logrado cuando se cumplen las tres:

1. **Log:** `Entering main game loop...` y al menos una línea `FPS: <n>` con `n > 0` (el primer FPS en la sesión 11:41 fue 116.8 a los 1,0 s del loop y 1,44 s del lanzamiento).
2. **Imagen:** `screencap` no es una pantalla negra uniforme; contiene el menú y/o la escena del juego con texto legible. En la captura 11:42 se ven `MIDNIGHT CLUB: LOS ANGELES`, `JUGAR`, `CONFIGURACIÓN`, etc., y un Nissan GT-R sobre el skyline al atardecer.
3. **Proceso:** `com.mcla.recomp` sigue vivo, sin `FATAL`/`AV #`/`ANR`, y el overlay de rendimiento muestra FPS/coherente con el log.

Si hay log de loop pero la imagen es negra, es **render sin imagen**, no "primer frame". Si hay imagen pero el log se corta antes del loop, es un caso ambiguo que requiere repetición y captura vídeo.

### 1.2 Niveles

- **M4.1 Boot/menú:** instalación + primer frame + menú estable ≥1 min (mínimo smoke) o ≥10 min (aceptación).
- **M4b Probe JUGAR:** tap en `JUGAR`, guest running (`XEX image loaded`, `Module launch initiated`, funciones mapeadas), sin crash en 60 s. No es obligatorio para M4.1, pero es el mejor predictor de M5.
- **M5:** jugabilidad sostenida 30 min, FPS ≥30, controles, audio en gameplay, saves, SAF/ISO.

### 1.3 Niveles de aceptación

| Nivel | Significado | Consecuencia |
|---|---|---|
| **PASS** | Todos los criterios obligatorios de §7.1 cumplidos con evidencia | M4.1 cerrado (con limitaciones declaradas si aplica) |
| **PASS CON LIMITACIÓN** | Obligatorios cumplidos; limitaciones conocidas y documentadas (audio por fallback, updater no-op, FPS 20–30 por térmica, etc.) | M4.1 cerrado con issue/limitación; no usar como "sin problemas" |
| **FAIL** | Falla un criterio bloqueante (crash antes del primer frame, negra sin loop, hang >10 s, AV loop, ANR, FPS <30 tras 10 min) | M4.1 abierto; triaje y repaire |
| **INCONCLUSIVO** | Evidencia insuficiente, build mezclado, dispositivo inestable, prueba interrumpida | Repetir con control; no contar como PASS/FAIL |

---

## 2. Prerrequisitos

### 2.1 Hardware y dispositivo

- Motorola Edge 50 Fusion (`ZY22KLVX6P`, `cusco`), Android 16 (SDK 36), arm64-v8a, SoC SM6450/plataforma `parrot`, pantalla 1080×2400, ~7461 MB RAM. [Ejecutado: `getprop`, `wm size`]
- Batería >50 % (observado 97 % cargando), sin modo ahorro agresivo, sin apps en segundo plano que la fuerzan a cerrar, térmica normal (evitar probar justo después de una carga rápida o de un juego intenso).
- Depuración USB activada y autorizada; cable con datos (no solo carga). No se necesita root, ni desbloquear bootloader, ni instalar drivers.
- Almacenamiento interno libre >2 GB (la app extrae `default.xex` de 9.25 MB a `files/assets` y crea cache/metadata; el ISO completo no se usa en este build).
- El dispositivo debe estar desbloqueado, con pantalla encendida y en la pantalla de inicio o directamente lanzable. La app fuerza paisaje; no depender de la rotación del usuario.

### 2.2 Herramientas y versiones

- `adb`/`platform-tools` (el `adb` del sistema ve el dispositivo), `am`, `logcat`, `screencap`, `screenrecord`, `dumpsys`, `pm`, `install`, `pull`.
- Para el pre-vuelo: `sha256sum`, `unzip`, `zipinfo`, `llvm-readelf`, `llvm-nm`, `strings` (o `readelf`/`nm` equivalentes). `aapt2`/`apkanalyzer` son preferibles para manifiesto/badging; en este entorno no estaban en `PATH`, así que se usó el manifiesto merged y `unzip`.
- Build: Gradle 8.6 (wrapper), JDK 17/27 (el `PATH` trae 27; el build documentado pide 17+), NDK 26.1.10909125, CMake 3.31.0 y Ninja 1.12.1 vía `/home/jhon/tools/...` (ojo: en `PATH` aparecen CMake 4.5.2 y Ninja 1.13.2; el build de la app usó las rutas documentadas). Clang target 17.0.2.
- Registro obligatorio en cada ejecución: versión de Gradle/NDK/CMake/Ninja/Clang, commit/`git status`, hash del APK, ruta del log, hora del dispositivo y del host.

### 2.3 Artefactos y datos (24-dic-2026)

| Artefacto | Build 11:25:53 (instalado antiguamente) | Build 11:39 (actual, instalado y probado) |
|---|---|---|
| APK debug | `13b66893…78d417f`, 57.312.943 B | `f90976b8…43be3`, 40.807.625 B |
| `libmcla_main.so` (en APK) | 34.802.752 B | 34.802.752 B |
| `librexruntime.so` | 10.313.384 B | 10.313.384 B |
| `librexgpu-xenos.so` | 4.881.432 B | 4.881.432 B |
| `libc++_shared.so` | 1.330.832 B | 1.330.832 B |
| `assets/default.xex` | 9.252.864 B (SHA-256 `c386f4001fa569e6ad4b982f441f67412f00b3f47c166134555cd4b59854a432`) | ídem |
| Entradas APK | 905 archivos, 76.004.032 B sin comprimir (build 11:39) | — |

Notas:
- La diferencia de tamaño total entre builds (57,3 MB vs 40,8 MB) es de empaquetado/compresión, no de librerías: las cuatro libs y el XEX tienen el mismo tamaño en ambas columnas. Para el pre-vuelo, el tamaño de referencia es el del APK que se va a instalar, no una cifra heredada.
- El XEX es el de `m2-codegen/assets/default.xex` (9.252.864 B, título `545407F8`), no un ISO de 6 GB. Este build no usa SAF/ISO; el acceso a ISO es M5.
- El build 11:39 sale del working tree con cambios sin commitear (`game_hooks.cpp` +96/−15, `build.gradle.kts` +4/−1, `jni/CMakeLists.txt` +3/−1, `android-clang18-toolchain.cmake` +75/−11). HEAD es `b6602c2` (2026-12-23). Para release/tag, commitear y reconstruir; para M4 se puede usar el build pinneado si se documenta el diff.

### 2.4 Estado del árbol y control de build

- `git status`: 4 archivos modificados sin commitear + `TEAM.md`/`docs/team/` sin trackear. El build 11:39 incluyó esos cambios (se compiló y arrancó), pero **no son un commit**; cualquier "build oficial" debe pintear commit o diff.
- Existe un backup del APK antiguo en `/tmp/m4_test/old-installed.apk` (hash `13b66893…`); el APK nuevo está en `m3-android/app/build/outputs/apk/debug/app-debug.apk` (hash `f90976b8…`). No mezclar builds en una misma sesión de aceptación: si se cambia de APK, repetir desde la fase 2 y anotar el hash.
- El build limpio `clean assembleDebug` finalizó a las 11:39; no se ejecutó `assembleRelease` (no hay firma/config de release) ni un rebuild desde caché completamente vacía después de los últimos cambios de docs. El build de 11:39 sí fue `clean`, no incremental.

### 2.5 Condiciones de entorno y límites

- Sin dispositivo: solo bloque A (estático). El emulador x86_64 **no** es sustituto: las libs son arm64 y el objetivo es Adreno real; un emulador no valida Vulkan/AAudio/thermal.
- Con dispositivo pero no autorizado: `adb devices` muestra `unauthorized`; aceptar el prompt en el teléfono. Si está `offline`: probar cable/modo USB, `adb kill-server` + `adb start-server`, `adb reconnect`. Si hay varios dispositivos, usar `-s SERIAL` siempre.
- La app es un debug `debuggable`, con `extractNativeLibs=true`, `allowBackup=true` y `usesCleartextTraffic=true`. Estos son conveniencias de debug; en release deben cambiarse (§9C).
- La app extrae el XEX a almacenamiento interno en el primer lanzamiento si no existe; con `pm clear` se borra y se re-extrae. Esto puede añadir segundos en un primer arranque en frío; no es un fallo.
- `updater.cpp` es stub (no hace redes reales), `shader_generator.cpp` y `vulkan_catalog.cpp` tienen TODOs; no esperar que "Actualizar" descargue nada ni que el catálogo instale drivers. El arranque no depende de esos caminos.

### 2.6 Lo que no se necesita

- Root, `adb root`, acceso a `/data/tombstones` (el crash logger usa logcat/cache), firma release, ProGuard/R8, testigo de juego, ISO completo, SAF, cuenta de desarrollador, red (el updater es stub; el arranque funciona offline).

---

## 3. Procedimiento exacto: desde instalar el APK hasta el primer frame

Cada fase indica **quién** la ejecuta (QA por defecto), la entrada/salida, las comandos, lo esperado y la condición de parada. Los comandos usan `$SERIAL` y `-s`; si solo hay un dispositivo, se puede omitir `-s`, pero conviene dejarlo explícito.

### Fase 0 — Pre-vuelo estático (sin dispositivo; QA/Coder)

Ejecutar §9 completo contra el APK que se va a instalar. **Gate:** no pasar a la fase 1 si hay FAIL de build, símbolos JNI, librerías faltantes, manifiesto con GLES requerido o hash no registrado. Las limitaciones conocidas (updater/shader/vulkan, 44 rutas absolutas en el .so, 123/124 hooks no-op) no bloquean el boot, pero se declaran.

Salida: tabla `CHECK | RESULTADO | EVIDENCIA` y hash/build/commit. Si el build cambió, repetir toda la fase.

### Fase 1 — Conectar y verificar el dispositivo (QA)

```bash
export SERIAL=ZY22KLVX6P   # o el que devuelva `adb devices`
adb devices -l
adb -s "$SERIAL" shell getprop ro.product.model
adb -s "$SERIAL" shell getprop ro.product.device
adb -s "$SERIAL" shell getprop ro.build.version.release
adb -s "$SERIAL" shell getprop ro.build.version.sdk
adb -s "$SERIAL" shell getprop ro.product.cpu.abilist
adb -s "$SERIAL" shell wm size
adb -s "$SERIAL" shell dumpsys battery | grep -E 'level|status'
adb -s "$SERIAL" shell pidof com.mcla.recomp || echo "no corriendo"
```

Esperado: `device` (no `unauthorized`/`offline`), `motorola edge 50 fusion`, `16`, `arm64-v8a,...`, `1080x2400`, batería >50 %. Si `pidof` devuelve un PID, es la instalación anterior; la fase 2 la detendrá/cleará.

**Parada:** `unauthorized`, `offline`, modelo/version inesperados, batería <20 % o térmica extrema → corregir entorno antes de instalar. No continuar con un dispositivo distinto sin anotarlo.

### Fase 2 — Preparar estado limpio (QA)

Para una prueba de arranque en frío y reproducible:

```bash
adb -s "$SERIAL" shell am force-stop com.mcla.recomp
adb -s "$SERIAL" pm clear com.mcla.recomp      # borra datos/XEX/cache; la app re-extrae
adb -s "$SERIAL" logcat -c
adb -s "$SERIAL" logcat -G 16M                   # ~16 MiB; ver §4 por el volumen de MCLA_UPDATE
adb -s "$SERIAL" shell wm size
```

- `pm clear` es fuerte: borra perfiles/saves/config. Para una regresión con datos, usar `am force-stop` + instalación `-r` sin `pm clear`, y anotar que no es en frío.
- `logcat -c` vacía búferes; `logcat -G 16M` fija el tamaño. El log de `MCLA_UPDATE` es muy verbos (~118 líneas/s en la práctica), así que 16 MB dura ~2 min; para soak de 10 min usar 64 MB o capturar filtrado (§5).
- Si el teléfono está caliente, esperar a que baje la térmica; un soak iniciado en thermal throttling no es representativo.

**Parada:** si `pm clear` falla por permisos/dispositivo, detener y reportar; no seguir con datos mezclados.

### Fase 3 — Instalar y verificar el artefacto (QA; build verificado por Coder)

```bash
cd /home/jhon/Proyectos/xbox-recomp/m3-android
sha256sum app/build/outputs/apk/debug/app-debug.apk
adb -s "$SERIAL" install -r -d app/build/outputs/apk/debug/app-debug.apk
adb -s "$SERIAL" shell pm path com.mcla.recomp
adb -s "$SERIAL" shell dumpsys package com.mcla.recomp | grep -E 'versionCode|versionName|lastUpdateTime'
adb -s "$SERIAL" shell sha256sum "$(adb -s "$SERIAL" shell pm path com.mcla.recomp | sed 's/^package://' | tr -d '\r')"
```

Esperado: `Success`, `versionCode=1`, `versionName=1.0.0`, hash instalado = hash local (el `base.apk` instalado coincide con el APK debug; se verificó con `13b66893…` y `f90976b8…`). Si el hash no coincide, no seguir: puede haber split/repack/otra instalación; revisar `pm path`, `dumpsys package` y el directorio de instalación.

- `-r` actualiza conservando datos; `-d` permite downgrade. Para una prueba en frío limpia, instalar y luego `pm clear` (o `pm clear` antes de instalar). Para regresión, `-r` sin clear.
- El APK debug es de 57,3 MB (build 11:25) o 40,8 MB (build 11:39) según empaquetado; el tamaño no es criterio, el hash y el contenido sí.

**Parada:** `INSTALL_FAILED_*` (firma, ABI, versión, espacio, manifest), hash mismatch, o paquete con otra versión/codigo. Triaje §8 (crash/instalación) y corregir antes de lanzar.

### Fase 4 — Lanzar con captura de logcat desde el inicio (QA)

Empezar el logcat **antes** de `am start` para no perder `onCreate`/early init. En una terminal:

```bash
adb -s "$SERIAL" logcat -v threadtime -b main -b system -b crash > /tmp/m4-$(date +%Y%m%d-%H%M%S)-$SERIAL.log &
LOGPID=$!
adb -s "$SERIAL" shell am start -W -n com.mcla.recomp/.MainActivity
```

- `am start -W` espera la actividad y devuelve `TotalTime`/`WaitTime`; en la observación fue ~937–956 ms. Si tarda >10 s, no es necesariamente un fallo (primero instaló/caché), pero activar el watchdog de §4 y capturar pantalla.
- Dejar el logcat corriendo durante todo el test; pararlo con `kill $LOGPID` o `timeout` al cerrar. Usar `-b crash` para incluir tombstones/errores del sistema; el tag `MCLA_CrashTrace` es el prioritario.
- Alternativa filtrada (más ligera): §5. Para la prueba formal, capturar completo en archivo y filtrar después; el spam de `MCLA_UPDATE` no impide si el búfer es 64 MB o si se filtra.

**Parada:** `am start` falla, el proceso muere en <2 s sin log útil, o el dispositivo se desconecta. Anotar y triar.

### Fase 5 — Observar hitos y primer frame (QA)

Mientras corre, tomar capturas y consultar el log según §6. Comandos:

```bash
adb -s "$SERIAL" exec-out screencap -p > /tmp/m4-frame-02s.png
sleep 10
adb -s "$SERIAL" exec-out screencap -p > /tmp/m4-frame-12s.png
sleep 20
adb -s "$SERIAL" exec-out screencap -p > /tmp/m4-frame-32s.png
adb -s "$SERIAL" logcat -d -v threadtime > /tmp/m4-snapshot.log
```

Chequeos visuales y de log:

- ¿Hay menú legible (`MIDNIGHT CLUB: LOS ANGELES`, `JUGAR`, `CONFIGURACIÓN`, etc.)? ¿La escena de fondo renderiza? ¿Hay overlay FPS?
- ¿El log tiene `Runtime initialized (xstart at 0x821322B8)`, `AAUDIO_SELFTEST OK` (o warning de fallback), `Menu system initialized`, `Entering main game loop...`, y al menos un `FPS:`?
- ¿Proceso vivo (`pidof`)? ¿`dumpsys window` muestra `mCurrentFocus` en `com.mcla.recomp/.MainActivity`?
- ¿Hay `Runtime::Setup failed`, `Failed to load GPU plugin`, `AV #`, `FATAL`, `DEBUG CHECK`, `ANR`?

**Primer frame:** se declara cuando las tres condiciones de §1.1 se cumplen (log loop + FPS>0, imagen no negra con contenido, proceso vivo). El tiempo observado: loop a ~0,45 s del lanzamiento y primer FPS a ~1,0 s del loop / ~1,44 s del launch; el menú completo se aprecia a los 2–4 s.

**Parada/triaje:** si a los 10 s no hay `Surface ready`/`Entering main game loop`, o la imagen es negra con loop, o el proceso muere, entrar a §8 y no continuar el soak con esa_BUILD.

### Fase 6 — Decisión de primer frame / aceptación mínima (QA + Admin)

- Si PASS mínimo: iniciar soak de 10 min (fase 7) con el mismo proceso, sin reinstalar.
- Si FAIL: no hacer soak; triaje §8, corregir/rebuild, repetir desde fase 2.
- Si INCONCLUSIVO (log incompleto, captura oscura por reflejo, dispositivo reiniciado): repetir con control limpio y captura vídeo si hace falta.

Registrar: build/hash, hora de inicio/fin, TotalTime, límites de log, FPS medios, decisiones.

### Fase 7 — Soak de estabilidad 10 min (QA)

Mismo proceso, sin reinstalar, sin tocar la interfaz (salvo para pruebas de input). Monitoreo cada 30–60 s:

```bash
# en bucle, por ejemplo 10 iteraciones de 60 s
for i in $(seq 1 10); do
  date
  adb -s "$SERIAL" shell pidof com.mcla.recomp
  adb -s "$SERIAL" logcat -d -v time | grep -E 'FPS:|AV #|FATAL|DEBUG CHECK' | tail -5
  adb -s "$SERIAL" shell dumpsys meminfo com.mcla.recomp | grep -E 'TOTAL PSS|JAVA|NATIVE'
  adb -s "$SERIAL" shell cat /sys/class/thermal/thermal_zone*/temp 2>/dev/null | head -5
  sleep 60
done
```

Criterios de soak (§7.1): FPS mediano y percentil 5 ≥30; sin AV/FATAL/ANR/pantalla negra; crecimiento de PSS acotado (regla práctica: <300–500 MB sobre el mínimo estable; un crecimiento lineal o oom es FAIL); sin matines por batería/ajustes; audio sigue estable (o fallback documentado).

- Si el FPS cae por térmica, anotar la temperatura y el FPS; un throttling a 20–25 FPS con térmica alta es un hallazgo de M5, no necesariamente un fallo de boot, pero si baja <20 de forma sostenida en 10 min, FAIL por objetivo de 30+ estables.
- El soak de 10 min no sustituye la sesión de 30 min de M5.
- Si el proceso muere, capturar `logcat -b crash`, `dumpsys dropbox` (si está disponible) y la última pantalla; no reiniciar sin conservar evidencia.

**Parada:** cualquier crash/AV/ANR, OOM, o negra persistente >30 s → detener y triar.

### Fase 8 — Probe opcional JUGAR (M4b; QA + Coder si falla)

Solo después de M4.1 PASS. Coordenadas conocidas del menú en la captura 2400×1080: `JUGAR` en `(1222,465)` (usado en sesiones previas). Verificar la posición visual antes de tocar; si el layout cambia (orientación/densidad), usar la coordenada real o una automatización de UI. Tap:

```bash
adb -s "$SERIAL" shell input tap 1222 465
sleep 5
adb -s "$SERIAL" logcat -d -v threadtime | grep -E 'JUGAR|XEX image loaded|Module launch|guest functions mapped|FPS:|AV #|FATAL' | tail -40
adb -s "$SERIAL" exec-out screencap -p > /tmp/m4-gameplay-05s.png
```

Esperado: `JUGAR clicked`, `XEX image loaded`, `Initializing rexcrt heap (256 MB)`, `Module launch initiated - guest main thread running`, `30047 guest functions mapped` (o similar), FPS estable; la pantalla deja de ser el menú y entra en el juego/escena. Si aparece `AV #`/crash, triaje §8: es el terreno de los 123/124 hooks no-op, no del boot. No se considera M4.1 FAIL por un crash de JUGAR, pero sí un hallazgo de M4b/M5; se registra y se prioriza según ruta.

- Riesgo: el juego puede escribir perfil/save. Para un probe limpio, `pm clear` antes y aceptar recreación; o usar un perfil de prueba y documentarlo. No modificar datos del usuario.
- El build actual (11:39) **no** ha sido probado con JUGAR en esta sesión; el JUGAR previo fue con el build 11:25. No dar por hecho que el cambio de `game_hooks.cpp` (+96/−15) mantiene el comportamiento.

### Fase 9 — Cierre, evidencia y limpieza (QA + Documentador)

1. Parar logcat (`kill $LOGPID` o `timeout`), no borrar el archivo.
2. Guardar en `docs/team/evidence/m4-YYYYMMDD-HHMM-<serial>-<hash8>/` (crear si no existe): `logcat.txt`, `dumpsys/`, `screens/`, `video/` (si se usó `screenrecord`), `README.md` con build/hash/commit/fecha/resultado.
3. Anexar la tabla de aceptación (§7C) y los comandos exactos; no incluir logs con datos personales/sin redactar si se comparten (el serial, rutas de usuario y logs pueden contener identificadores).
4. Actualizar `docs/team/estado.md` y, con autorización del Admin, `PROGRESS.md`/`ISSUES.md`; registrar el resultado y las limitaciones.
5. Limpieza opcional: `adb shell am force-stop com.mcla.recomp`; `pm clear` si se quiere dejar el dispositivo como estaba; restaurar ajustes; desconectar. No desinstalar si el equipo sigue usando el build.
6. Sign-off: QA certifica la evidencia; Admin decide PASS/FAIL. Coder no se autodicta; Investigador aporta triaje; Documentador conserva la trazabilidad.

---

## 4. Milenios de espera justificados

"Milennio" aquí se lee como **milisegundos**; todas las esperas se expresan en ms y en segundos para evitar ambigüedad. La columna "observado" viene de las sesiones 11:35–11:42 del 24-12-2026; no es una garantía para otro dispositivo/build.

| Parámetro | Valor | Por qué | Observado / base | Si se excede |
|---|---|---|---|---|
| Sleep del bucle de superficie (código) | 10 ms | Latencia de reacción sin consumir CPU; `while (!g_surface_ready) sleep(10ms)` | `Waiting for surface...` → `Surface ready` en ~60 ms (14.101→14.153) | No hay timeout en el código: si la superficie nunca llega, gira indefinidamente. El watchdog externo es 10 s (abajo). **Fix recomendado:** timeout/log y salida con error. |
| Sleep de pausa del bucle (código) | 100 ms | No gastar CPU con la app pausada | No aplica en prueba activa | — |
| `am start -W` | 5 s (límite externo; el comando espera la actividad) | El lanzamiento observado fue 937–956 ms; 5 s cubre frío/caché sin confundir un hang con lentitud | 945 ms (build antigo), 937 ms (build nuevo) | >10 s → sospechar hang/instalación; capturar log/pantalla |
| Espera a `nativeInit`/thread game | 2 s | `nativeInit` lanza un `std::thread`; el log `Game thread started` aparece en el mismo ms (~1 ms) | 1 ms | >2 s → hilo no arranca/crash temprano |
| Espera a `Surface ready` | 10 s (10.000 ms) | El código no tiene timeout; la superficie normalmente llega en ~50–60 ms. 10 s = ~150× lo observado y cubre un dispositivo frío/lento | 47–60 ms | >10 s sin `Surface ready` → hang/black screen; detener y triar |
| Espera a `Runtime initialized` | 5 s | Setup de runtime/AAudio; observado ~230 ms tras surface (14.152→14.386) y ~280 ms incluye surface | 234 ms (14.152→14.386) | >5 s → setup lento/bloqueado; revisar log/error |
| Espera a `Menu system initialized`/`ImGuiDrawer` | 5 s | Init de menú/ImGui; observado ~75–100 ms tras runtime | 138 ms (14.386→14.524) | >5 s → shader/ImGui/disco; triaje |
| Primer `FPS:` | 5 s | El log de FPS se emite ~1 s después del loop; 5 s cubre el primer segundo y un frame lento | 1,0 s (14.526→15.528) | >5 s sin FPS → render/presentación no arranca; triaje |
| Menú interactivo/legible | 30 s | Pipeline/shaders/cache en frío; el menú ya se veía a los 2–4 s. 30 s = ~10× lo observado y cubre compilación de shaders/cache | 2–4 s | >30 s sin menú usable → hang/render; triaje |
| Soak mínimo smoke | 2 min | Estabilidad básica, no térmica | 56 s (build nuevo), ~110 s (build antiguo) | <2 min con crash → FAIL; sin crash → pasar a 10 min |
| Soak de aceptación | 10 min (600.000 ms) | Objetivo M4: estabilidad sostenida, no solo primer frame. No es M5 (30 min) | No ejecutado formalmente (se hicieron 56 s y ~110 s) | Cualquier crash/AV/ANR/negra → FAIL; FPS <30 sostenido → FAIL/limitación |
| Sesión M5 (referencia) | 30 min | Jugabilidad/tuning, no M4 | No ejecutado | — |
| Búfer de logcat | 16 MB (smoke) / 64 MB (soak) | `MCLA_UPDATE` emite ~118 líneas/s; ~120 B/línea → ~14 KB/s; 16 MB ≈ 20 min, pero el búfer es circular y se pierde el principio con el spam; 64 MB da margen para soak/filtros | 16 MB usado; log de 56 s con ~6.570 updates | Si el log se corta por el principio, repetir con 64 MB o filtro |
| Instalación | 120 s | APK de 40–57 MB por USB/streamed; observado <10 s | Instantáneo en la sesión | >120 s → cable/almacenamiento; no seguir |
| `pm clear`/extracción XEX | 30 s | 9,25 MB de XEX + creación de dirs; observado <1 s en segundo plano | <1 s | >30 s → I/O/error; triaje |
| `screenrecord` (si se usa) | 120 s | Evidencia vídeo de negro/hang; 2 min cubre un ciclo de boot/soak corto | No usado en la sesión formal | — |
| Captura de pantalla | por hito (2, 12, 32 s) | Evidencia visual sin overhead significativo | Capturas a 20/50 s en la prueba | Si la captura es negra por timing, repetir a 5/10/30 s |

Notas:
- Las esperas de código (10 ms/100 ms) son internas y no configurables desde fuera; el protocolo las usa como referencia, no las cambia. El bucle de superficie **no tiene timeout**: es un hallazgo de robustez (sugieren issue/fix de Coder), y el watchdog de 10 s es la red de seguridad del procedimiento.
- "Milenios" no es una unidad estándar; usar `ms` explícito. 10 s = 10.000 ms; 10 min = 600.000 ms.
- Un primer FPS no garantiza estabilidad: el primer frame puede ser un shader/cache en frío; el soak es lo que confirma.

---

## 5. Logcat y filtros

### 5.1 Tags relevantes

| Tag | Origen | Qué aporta |
|---|---|---|
| `MCLA_Android` | `MainActivity.java` | `onCreate`, `surfaceCreated/Changed`, `onResume/Pause/Destroy`, extracción de XEX, dirección de librerías nativas |
| `MCLA_JNI` | `jni_bridge.cpp` (`LOG_TAG`) | Init de hilo, SDL3, XEX, plugin GPU, surface, runtime/AAudio/t:, ventana/menú, loop/FPS, errores |
| `MCLA_JNI_AUDIO` | `jni_bridge.cpp`/audio | `OutputWithFallback`, AAudio abierto/callbacks, selftest |
| `MCLA_Menu` | `menu.cpp` | mapping de touch, estado del menú, decisions |
| `MCLA_UPDATE` | bucle/menu | `Update #N type=... joysticks=...` — muy verbos, sirve para vivacidad/contador de frames |
| `MCLA_CrashTrace` | `crash_trace.cpp` | `AV #n read guest ... \| host pc ... \| libmcla_main.so+0x...` |
| `AndroidRuntime` | runtime Android | `FATAL EXCEPTION`, `UnsatisfiedLinkError`, `SIGSEGV` |
| `ActivityManager`/`ActivityTaskManager` | sistema | arranque/muerte/ANR, `Force-stop`, transacciones |
| `SurfaceFlinger`/`HWComposer` | sistema | surface/composición; ruido frecuente, no prioritario |

El `spdlog` se enruta a logcat con etiquetas de logger (`MCLA_Menu`, `MCLA_UPDATE`, etc.); no asumir una etiqueta única "spdlog".

### 5.2 Comandos

Limpiar/fijar búfer (antes de lanzar):

```bash
adb -s "$SERIAL" logcat -c
adb -s "$SERIAL" logcat -G 16M        # smoke; 64M para soak
```

Captura completa (formal):

```bash
adb -s "$SERIAL" logcat -v threadtime -b main -b system -b crash > m4-full.log
```

Captura filtrada (triage/soak, más liviana):

```bash
adb -s "$SERIAL" logcat -v threadtime \
  MCLA_JNI:V MCLA_Android:V MCLA_Menu:V MCLA_UPDATE:V \
  MCLA_CrashTrace:V MCLA_JNI_AUDIO:V \
  AndroidRuntime:E ActivityManager:I ActivityTaskManager:I *:S \
  > m4-filtrado.log
```

- `*:S` silencia el resto; si se omite, se mezcla ruido de sistema. Para capturar todo, usa la completa y filtra con `grep`.
- Por PID (útil con varios procesos): `adb logcat --pid "$(adb shell pidof com.mcla.recomp)"`.
- Volcar sin seguir: `adb logcat -d -v threadtime > snap.log`; con `-t 2000` para las últimas N líneas.
- Buscar fallos: `grep -E 'AV #[0-9]+|FATAL|DEBUG CHECK|UnsatisfiedLinkError|SIGSEGV|ANR|Force-stop' m4-full.log`.
- FPS/vivacidad: `grep -E 'FPS:|Entering main game loop|Runtime initialized|Menu system initialized' m4-full.log`.
- Contador de updates/framos: `grep -c 'Update #' m4-full.log`; el último `Update #N` y el delta entre instantes dan una cota de FPS (~N/segundos; en la práctica ~117/s).
- Crash trace: `grep 'MCLA_CrashTrace' m4-full.log`; la línea incluye AV, PC host y offset en `libmcla_main.so`. Para simbolizar, si hay un binario no stripped o símbolos, `llvm-symbolizer --obj=libmcla_main.so 0x<offset>`; el build debug actual está stripped, así que el mapeo guest→function de `crash_trace.cpp` es la evidencia principal. Si se necesita símbolo exacto, Coder construye un artefacto con símbolos (`-g`/no strip) o usa el trace v2.
- ANR: `adb shell dumpsys activity processes | grep -A20 -i mcla` y `adb logcat -d | grep -i 'ANR in com.mcla.recomp'`; `/data/anr/traces` puede requerir root, no asumir.
- Vídeo para negro/hang: `adb shell screenrecord --bit-rate 8M --time-limit 120 /sdcard/m4.mp4` y `adb pull /sdcard/m4.mp4`; `screencap` es estático y puede escapar un flash/negura breve.
- Registro de evidencia: nombre `m4-YYYYMMDD-HHMM-<serial>-<hash8>.log`, hora del dispositivo y del host, y guardar el log completo (no solo el filtro) para auditoría.

### 5.3 Interpretación

- `MCLA_UPDATE` cada ~0,25 s (≈118/s) es normal en menú/juego; no es un error. Su exceso puede ocultar líneas; usar búffer 64 MB o filtro.
- `AV #` repetido a miles/s es un bucle de access violation (ejemplo histórico 0x504 por motor de audio nulo); no confundir con un AV aislado al arrancar. Ver §8.
- `Unable to open libdolphin.so: dlopen failed` fue observado en la sesión 11:34:46 (build 11:25) y no detuvo el arranque; no apareció en el log capturado del build 11:39. Es #013 propuesta (baja prioridad); confirmar si se necesita o es inofensivo.
- `WindowSDL opened (physical 0x0)` es esperado justo después de `Open()` (la superficie aún no informa tamaño); lo que importa es que luego hay `Surface ready`, `Menu system initialized`, loop y FPS. No marcar FAIL por ese 0x0 aislado.
- `Runtime::Setup failed: 0x...` es fallo bloqueante de inicialización; capturar el código y el log completo.

---

## 6. Hitos esperados

Tiempos "típicos" de las sesiones 11:35–11:42 del 24-12-2026 (builds 11:25 y 11:39). Un primer arranque tras `pm clear` puede ser algo más lento por extracción de XEX/cache; un arranque en frío de dispositivo también. No usar estos tiempos como umbral duro sin el watchdog de §4.

| Hito | Evidencia en log (cadena) | Tiempo esperado | Método | Observado build 11:25 | Observado build 11:39 |
|---|---|---|---|---|---|
| M4.0 Instalación | `install Success`, `versionCode=1`, hash instalado=local | <120 s | `adb install -r`, `sha256sum` | instalado 11:34:32 | instalado 11:41 |
| M4.1 Actividad/proceso | `onCreate`, `nativeInit`, `Game thread started` | ~0,1–0,5 s tras `am start` | logcat + `pidof` | 11:35:16.322–.328 | 11:41:14.087–.088 |
| M4.2 SDL3/XEX/GPU | `SDL3 initialized`, `Found XEX`, `GPU plugin loaded` | ~10–70 ms | logcat | .333–.343 | .100–.101 |
| M4.3 Surface | `Surface ready (2400x1080)` | ~50–100 ms tras `Waiting for surface` | logcat + `surfaceCreated` | .382–.384 | .148–.152 |
| M4.4 Runtime/audio | `Runtime initialized (xstart at 0x821322B8)`, `AAUDIO_SELFTEST OK`, `Registered t:` | ~200–400 ms tras surface | logcat | .615–.675 | .386–.430 |
| M4.5 Menú/ventana | `WindowSDL opened`, `Menu system initialized`, `ImGuiDrawer installed` | ~100–300 ms tras runtime | logcat | .677–.789 | .431–.526 |
| M4.6 Loop/primer frame | `Entering main game loop...` + `FPS: >0` | loop ~0,4–0,6 s; FPS ~1,0 s después | logcat + screencap | loop .789; FPS 17.774 (116.9) | loop ~.53; FPS 15.528 (116.8) |
| M4.7 Menú legible/estable 1 min | screencap con menú/escena; sin AV/FATAL | 2–10 s para menú; 60 s para smoke | screencap + logcat | menú a 117 FPS; ~110 s sin error | menú a 117 FPS; 56 s sin error |
| M4.8 Soak 10 min | FPS ≥30 sostenido, sin AV/FATAL/ANR/negra | 10 min | bucle de §Fase 7 | No ejecutado formalmente | No ejecutado formalmente |
| M4b JUGAR (opcional) | `JUGAR clicked`, `XEX image loaded`, `Module launch...`, funciones mapeadas, FPS | 5–30 s tras tap | `input tap` + logcat + captura | Build 11:25: llegó a guest running (registro Documentador, 11:34:46) | No ejecutado con build 11:39 |

Observaciones:
- El build 11:25 llegó a `Entering main game loop...` a .789 y primer FPS a 17.774 (1,45 s del launch; 116.9). El build 11:39: loop a .526 y primer FPS a 15.528 (1,44 s del launch; 116.8).
- El build 11:25 estuvo ~110 s (hasta 11:37:06, `Update #12870`) sin AV/FATAL; el build 11:39 ~56 s (hasta 11:42:10, `Update #6570`) sin AV/FATAL. Ambas sesiones están en menú, no en gameplay (salvo el JUGAR previo del build 11:25).
- El contador `Update #` avanza ~117/s; es útil para demostrar vivacidad cuando el log de FPS está sporádico.
- Un build puede arrancar y luego fallar al entrar a JUGAR por hooks; por eso M4.1 y M4b se miden por separado.

---

## 7. Criterios de éxito y de fallo

### 7.1 M4.1 Boot/menú — obligatorios (PASS)

1. **Artefacto:** APK instalado con hash registrado, `versionCode=1`, ABI arm64-v8a, libs esperadas presentes, manifiesto sin GLES requerido (§9).
2. **Arranque:** `am start -W` completa (`Complete`), proceso vivo, `onCreate`→`nativeInit`→`Game thread`→`SDL3`→GPU plugin→`Surface ready`→`Runtime initialized`→`Menu system initialized`→`Entering main game loop...`.
3. **Primer frame:** log con `FPS: >0` y captura no negra con menú/escena legible (§1.1).
4. **Estabilidad mínima:** 2 min sin crash/AV/FATAL/ANR/negra; FPS >0 y coherente con el overlay.
5. **Audio:** `AAUDIO_SELFTEST OK` con callbacks, o warning de fallback documentado; si hay fallback, el soak debe mostrar que no deteriora el render.
6. **Recursos:** sin OOM; PSS crecimiento acotado en el smoke; sin matines del sistema.
7. **Evidencia:** log completo, capturas, hashes, fechas/horas y tabla de aceptación; sin evidencia = INCONCLUSIVO.

Para la aceptación formal de 10 min, añadir:

8. **Soak 10 min:** FPS mediano y p5 ≥30 (objetivo 30+ estables; el objetivo de producto es 30+, no 117), sin AV/FATAL/ANR/negra; crecimiento de PSS <300–500 MB sobre el mínimo estable; sin throttling a <20 de forma sostenida (si lo hay, documentar como limitación térmica y decidir).
9. **Repetibilidad:** al menos dos arranques limpios con el mismo build/hash, o una explicación de la variación (frío/templado, caché, datos).

### 7.2 PASS CON LIMITACIÓN

Cumple 7.1, pero con limitaciones conocidas y documentadas, por ejemplo:
- Audio por fallback (AAudio no disponible/permitido) pero video/FPS OK.
- Updater no-op (es stub; el menú "Actualizar" no descarga) — gap conocido de M3, no afecta al boot.
- 123/124 hooks no-op: el boot/menú funcionan, pero jugabilidad frágil; no ocultarlo.
- FPS 20–30 por térmica/resolución en soak, con datos de temperatura y decisión de perfil.
- Rutas absolutas de build en strings del .so (44) en debug; no afectan al arranque, pero se documenta para release.
En este nivel, el Admin decide si M4.1 se cierra "con limitaciones" o se espera repaire; no es "sin problemas".

### 7.3 FAIL (bloqueante)

- Fallo de instalación/instalación rechazada, hash mismatch, ABI/manifiesto que impide instalar.
- Crash/muerte antes del primer frame: `FATAL EXCEPTION`, `UnsatisfiedLinkError`, `SIGSEGV`, `Abort`, `Runtime::Setup failed`, falta de librería/plugin, JNI no resuelto.
- Pantalla negra con loop pero sin presentación/imagen, o hang >10 s sin `Surface ready`/loop.
- Bucle de AV (muchos `AV #`/segundo) o proceso no responde/ANR >5 s.
- Soak 10 min con FPS <30 sostenido, OOM, o crash/AV/ANR/negra.
- Build mezclado/hash no registrado: la prueba no es válida (INCONCLUSIVO hasta repetir con un build pinneado; si el build es el culpable, FAIL del artefacto).

### 7.4 INCONCLUSIVO / reintento

Evidencia insuficiente (log cortado, captura oscura por reflejo, dispositivo reiniciado, instalación interrumpida, build cambiado a mitad), o resultados contradictorios (log dice loop pero captura negra y viceversa). Reintentar con control limpio, build pinneado y, si es necesario, captura vídeo. No contar como PASS/FAIL.

### 7.5 Matriz de decisión y sign-off

| Resultado | QA | Admin | Coder | Investigador | Documentador |
|---|---|---|---|---|---|
| PASS | Registra evidencia/criterios | Aprueba cierre | Nada (salvo mejora) | Nada | Actualiza docs |
| PASS CON LIMITACIÓN | Registra limitaciones | Decide si cierre con limitaciones | Documenta gaps | Opcional | Actualiza docs/issues |
| FAIL | Triage/evidencia | Decide siguiente acción | Repara/rebuild | Analiza AV/hooks | Registra incidente |
| INCONCLUSIVO | Repite/controla | Autoriza reintento | Rebuild si aplica | — | Registra |

Regla: **QA ejecuta y certifica la evidencia; Admin decide y firma; Coder no se autodictas; Investigador aporta causa; Documentador conserva trazabilidad.** Sin evidencia, no hay PASS.

---

## 8. Tabla de triaje

Columnas: síntoma | qué mirar | causa probable | evidencia | acción inmediata | impacto M4 | responsable | ejemplo conocido.

| Síntoma | Qué mirar | Causa probable | Evidencia | Acción inmediata | Impacto M4 | Responsable | Ejemplo |
|---|---|---|---|---|---|---|---|
| **Crash** (muerte, `FATAL EXCEPTION`, SIGSEGV, abort) antes/desde el primer frame | `logcat -b crash`, `AndroidRuntime:E`, `MCLA_CrashTrace`, `pm dead`, `dumpsys activity processes` | JNI no resuelto, librería faltante, AV en guest/hooks, OOM, setup fallido, build mezclado | `FATAL EXCEPTION`/`UnsatisfiedLinkError`, `AV #... \| host pc ... \| libmcla_main.so+0x...`, `Runtime::Setup failed`, hash | No reinstalar a ciegas: conservar log/tombstone, verificar hash/libs/NEEDED, triaje con crash_trace; si es build/hash, repetir con build pinneado | Bloqueante si antes del primer frame; funcional si en JUGAR | QA/Coder/Investigador | AV 0x504 histórico (motor de audio nulo) → loop de AV; se mitigó con `audio_factory`/`input_factory`/`t:`; el build 11:25/11:39 no lo muestra en el log capturado |
| **Black screen** (ventana/surface, loop posible, sin imagen) | `screencap`, `dumpsys window`, log `Surface ready`, `WindowSDL opened`, `Runtime initialized`, `Entering main game loop`, `FPS:` | Vulkan present/sin present, tamaño 0/letterbox, plugin GPU fallido, shader/pipeline, capa vacía, pantalla bloqueada por sistema | `physical 0x0` aislado es esperado; si persiste negro con loop/FPS, es render; si no hay loop, es boot/hang | Captura estática + vídeo 30–120 s; revisar tamaño/formatos/log de GPU; si hay FPS, no es hang: triaje de presentación; si no hay loop, triaje de boot | Bloqueante para primer frame | QA (evidencia)/Coder (fix)/Researcher (GPU) | `WindowSDL opened (physical 0x0)` ocurre antes del resize; no es negro por sí solo |
| **Hang** (sin respuesta, logs congelados) | Última línea de log, `pidof`, `dumpsys activity`, `am kill`? (no matar antes de evidencia), `logcat -b crash` | `while (!g_surface_ready)` sin timeout, shader/compilación, I/O de disco, updater/red (stub), input, deadlock | `Waiting for surface...` repetido sin `Surface ready`; log congelado; proceso vivo; batería/thermal | Watchdog 10 s; si no avanza, capturar log/vídeo, no matar primero; revisar si es superficie/VA; Coder añade timeout/log; repetir con build | Bloqueante para primer frame si >10 s | QA (detectar)/Coder (fix)/Researcher | El bucle de superficie no tiene timeout en código; el protocolo aporta el watchdog externo |
| **Render sin imagen** (FPS/alto, pero negro/ruido/geometría incorrecta) | `screencap`/vídeo, `FPS:`, log GPU/`gpu_allow_invalid_fetch_constants`, `vulkan_log_debug_messages`, texturas/RPF, shader/vulkan catalog | Shader generator TODO, Vulkan catalog no-op, constantes de fetch inválidas, texturas/RPF faltantes, swapchain/format, capa de menú vs juego, legal/loading screen | FPS alto + imagen negra/incorrecta; warnings de validación; `Menu system initialized` pero escena vacía; capturas comparables | Captura/vídeo, revisar flags/warnings, comparar build con/sin cambios, comprobar assets/XEX, triaje de shader/Vulkan; no atribuir a térmica si FPS es alto | Bloqueante si no hay imagen; funcional si solo parte de la escena | QA (evidencia)/Coder/Researcher | `shader_generator.cpp` TODO l.49 y `vulkan_catalog.cpp` TODOs l.31/37; el menú renderiza, la escena/jugabilidad puede depender de fallback |
| **Audio** (sin sonido, fallback, desync) | `MCLA_JNI_AUDIO`, `[aaudio]`, `OutputWithFallback`, `AAUDIO_SELFTEST`, `dumpsys audio`, ruta/Bluetooth | AAudio denegado/no disponible, fallback SDL/null, permisos, dispositivo de salida, volumen, audio en gameplay no probado | `[aaudio] opened successfully`, callbacks, `OutputWithFallback constructed`, selftest OK/fail | Comprobar selftest/callbacks; si fallback, documentar; probar rutas de salida; no bloquear boot por audio si video OK | Limitación/calidad; no bloqueante para M4.1 si declarado | QA (evidencia)/Designer/Desing? (audio)/Coder | `AAUDIO_SELFTEST OK` y callbacks en menú; audio en gameplay aún no probado |
| **Menu visible no interactivo / input roto** | log `MCLA_Menu`, touch mapping, tap, `gamepads/joysticks` | Touch mapping/coordenadas, gamepad virtual, foco, superficie rotada | `Touch mapping: surface=... rt=... scale`, `JUGAR clicked` (o no) | Verificar coordenadas/orientación, tap, log de input; si no responde, input/UI | M4b/M5, no M4.1 si el menú se ve | QA/Designer | El menú muestra `JUGAR` seleccionado; el tap previo llegó a guest running (build 11:25) |
| **JUGAR crash/hang/loop** | Log de JUGAR, `AV #`, funciones mapeadas, FPS, captura | 123/124 hooks no-op, guest AV, falta de hook de save/load/render/input, build | `XEX image loaded`, `Module launch`, `guest functions mapped`, `AV #`, crash_trace | Triaje por ruta, Investigador clasifica hooks, Coder implementa/rebuild; repetir con build pinneado | M4b/M5, no M4.1 | QA/Coder/Investigador | JUGAR previo build 11:25 llegó a guest running/94–117 FPS; build 11:39 no probado |
| **Lento/stutter/thermal** | FPS a lo largo del soak, temperatura, resolución, caché de shaders | Térmica, resolución, shader cache, carga, background | FPS/temperatura en bucle, `dumpsys thermalservice`/sysfs, perfil | Anotar, ajustar perfil/resolución/caché, repetir en térmica normal; no confundir con hang | M5/limitación | QA/Designer/Coder | Objetivo 30+; observado 117 en menú, no soak 10 min |

Reglas de triaje:
1. **Evidencia primero:** sin log/captura/hora, el triaje es `INCONCLUSIVO`, no causa.
2. **Un síntoma, una hipótesis principal:** si hay varias, clasificar por el punto de la cadena (instalación → JNI → SDL → GPU → runtime → guest → presentación → input/audio).
3. **No borrar evidencia para "probar rápido":** si se reinstala, conservar el log anterior y el hash.
4. **Un crash de JUGAR no es automáticamente un fallo de M4.1**, pero sí un hallazgo de M4b/M5; se registra y se prioriza.
5. **El AV 0x504 histórico** fue un bucle por motor de audio nulo; las mitigaciones (`audio_factory`, `input_factory` con `SharedAssignment`, enlace simbólico `t:`) están en el árbol y no aparecen como bucle en el log capturado de 11:39. Si reaparece, el crash_trace v2 debe dar el caller/guest LR y el Researcher clasifica.

---

## 9. Checklist estático de pre-vuelo (sin dispositivo)

Ejecutar contra el APK que se va a instalar. Los valores "observados" son del build 11:39 (`f90976b8…`, 40.807.625 B) salvo indicación; el build 11:25 (`13b66893…`, 57.312.943 B) se usa para comparar. Un PASS en esta sección no garantiza arranque; un FAIL bloquea.

### A. Build

```bash
cd /home/jhon/Proyectos/xbox-recomp/m3-android
./gradlew clean assembleDebug --stacktrace
ls -l app/build/outputs/apk/debug/app-debug.apk
sha256sum app/build/outputs/apk/debug/app-debug.apk
```

- Esperado: `BUILD SUCCESSFUL`; APK existe; sin `FAILURE: Build failed`/FATAL; el log de CMake/Gradle no contiene errores de compilación/link.
- Conteo de generados: `find ../m2-codegen/generated -maxdepth 1 -name 'larecomp_recomp.*.cpp' | wc -l` → 120 (más `larecomp_init.cpp`/`larecomp_register.cpp`; 251 archivos totales en `m2-codegen/generated` incl. headers/CMake/stamps).
- Warnings: se esperan los 2 avisos conocidos de `rexglue-sdk/include/rex/platform/fpscr.h:78` (`-Wasm-operand-widths`, `setcsr`); no son errores. Cualquier otro warning/error nuevo revisar.
- Reproducibilidad: el build 11:39 fue `clean assembleDebug`; para una medición formal, repetir `clean` desde caché vacía y registrar tiempo/versions. `assembleRelease` no está configurado/firmado; M6 lo requiere, no M4.
- Salida: `BUILD_OK`, hash, tiempo, versions, conteo, warnings. Si el build es incremental y no limpio, marcar "no reproducible" hasta repetir clean.

### B. Empaquetado / contenidos del APK

```bash
cd /home/jhon/Proyectos/xbox-recomp/m3-android
unzip -l app/build/outputs/apk/debug/app-debug.apk | grep -E 'lib/arm64-v8a|assets/default.xex'
unzip -p app/build/outputs/apk/debug/app-debug.apk assets/default.xex | sha256sum
sha256sum app/build/outputs/apk/debug/app-debug.apk
```

Esperado (build 11:39): APK 40.807.625 B, `libmcla_main.so` 34.802.752 B, `librexruntime.so` 10.313.384 B, `librexgpu-xenos.so` 4.881.432 B, `libc++_shared.so` 1.330.832 B, `assets/default.xex` 9.252.864 B con SHA-256 `c386f400…a432`. El build 11:25 tiene el mismo tamaño de libs/XEX pero APK 57.312.943 B (empaquetado/distinción).
- ABI: solo `arm64-v8a` (sin x86/armeabi-v7a en el APK final; el soporte del dispositivo incluye v7a pero el build filtra arm64).
- `assets/default.xex` debe coincidir con la fuente; si no, el build usó otro XEX/ruta (revisar `-DXEX_SOURCE=`/`CMakeCache`).
- `zipalign -c -p 4` y `apksigner verify --print-certs` si están disponibles; debug firmado con clave debug, v1/v2 según AGP. `apksigner` no estaba en `PATH` en esta sesión; si no, anotar "no verificado" y no declarar PASS de firma.
- `useLegacyPackaging=true`/`extractNativeLibs=true`: las libs se extraen; comprimir/descomprimir no cambia la funcionalidad, pero el tamaño total sí. No usar el tamaño como criterio único.

### C. Manifiesto (fuente + merged)

```bash
cd /home/jhon/Proyectos/xbox-recomp/m3-android
grep -nE 'vulkan|opengles|glEsVersion|enableVrMode|screenOrientation|launchMode|resizeableActivity|exported' app/src/main/AndroidManifest.xml
sed -n '1,80p' app/build/intermediates/merged_manifest/debug/processDebugMainManifest/AndroidManifest.xml
```

Esperado:
- `android.hardware.vulkan.version` `required="true"` `version="0x00020000"`; `android.hardware.opengles.aep` `required="false"`; **sin** `glEsVersion`; **sin** `enableVrMode` (el cruft del template SDL ya no está en el manifiesto actual).
- `minSdkVersion=24`, `targetSdkVersion=34`; activity `com.mcla.recomp/.MainActivity`, `exported="true"`, `launchMode="singleTask"`, `screenOrientation="landscape"`, `resizeableActivity="false"`, configChanges `orientation|screenSize|keyboardHidden`.
- Debuggable true solo en debug; release debe ser false. `allowBackup`/`usesCleartextTraffic` true son debug; release debe revisarse.
- `extractNativeLibs=true`, `hardwareAccelerated=true`.
- Si `aapt2 dump badging`/`apkanalyzer manifest print` están disponibles, contrastar: package, sdkVersion, native-code arm64-v8a, feature Vulkan, ausencia de GLES. Si no, el merged XML es la evidencia y se anota la herramienta ausente.
- Observado: manifiesto corregido (sin `glEsVersion`, Vulkan required, AEP false); `AUDITORIA_M3.md` y `ISSUES.md` siguen diciendo que falta, pero el árbol está corregido (#011 cerrado en código). Desfase documental, no técnico.

### D. Símbolos JNI / dependencias

```bash
cd /tmp && rm -rf m4apk && mkdir m4apk && cd m4apk
unzip -o /home/jhon/Proyectos/xbox-recomp/m3-android/app/build/outputs/apk/debug/app-debug.apk 'lib/arm64-v8a/*'
llvm-nm -D --defined-only lib/arm64-v8a/libmcla_main.so | grep -c 'Java_com_mcla_recomp_MainActivity_'
llvm-nm -D --defined-only lib/arm64-v8a/libmcla_main.so | grep -E ' xstart$'
llvm-readelf -d lib/arm64-v8a/libmcla_main.so | grep NEEDED
llvm-nm -D --undefined-only lib/arm64-v8a/libmcla_main.so | grep 'Java_com_mcla_recomp' || echo "sin JNI undefined"
```

Esperado:
- **16** exportaciones `Java_com_mcla_recomp_MainActivity_*` (nativeInit, nativeRunGame, nativeShutdown, nativeOnPause, nativeOnResume, nativeOnSurfaceCreated, nativeOnSurfaceChanged, nativeOnTouchEvent, nativeOnKeyEvent, nativeSetAssetManager, nativeSetNativeLibraryDir, nativeGetFPS, nativeSaveConfig, nativeLoadConfig, nativeSetFPSVisible, nativeIsGameRunning).
- `xstart` presente como símbolo weak global (offset en el .so; la entrada guest es `0x821322B8`). En el build 11:39 el símbolo está en `0x17b3a8c` (WEAK GLOBAL); el offset puede cambiar entre builds, el símbolo/no puede faltar.
- `NEEDED`: `librexgpu-xenos.so`, `librexruntime.so`, `libandroid.so`, `libdl.so`, `libm.so`, `liblog.so`, `libc++_shared.so`, `libc.so`. Todas las locales deben estar en el APK (las de sistema `libandroid/libdl/libm/liblog/libc` no se empaquetan). Si falta una local, FAIL.
- Sin `Java_*` undefined; si hay, el JNI no coincidirá con Java → FAIL.
- Observado: 16 exports, `xstart` WEAK GLOBAL, NEEDED completo, 0 `Java_*` undefined. `librexruntime.so`/`librexgpu-xenos.so` se empaquetan y se cargan (evidencia de arranque).

### E. Tamaños / capacidad / empaquetado

- APK build 11:39: 40.807.625 B; 905 entradas; 76.004.032 B sin comprimir. Build 11:25: 57.312.943 B (distinta compresión/empaquetado; mismas libs/XEX).
- Librerías: 34.802.752 + 10.313.384 + 4.881.432 + 1.330.832 B; XEX 9.252.864 B. La suma de librerías+XEX (~60,6 MB sin comprimir) supera el APK comprimido; no usar la suma como tamaño instalado.
- Tamaño instalado en dispositivo: `adb shell dumpsys package` no da el tamaño directo; usar `adb shell du -sh <base.apk>` y, tras primer arranque, `du -sh /data/user/0/com.mcla.recomp` (XEX extraído + cache/metadata). Asegurar >2 GB libres antes de probar.
- `zipinfo -l` para ver tamaños/compresión; `zipalign -c -p 4` si disponible. Una alineación incorrecta no siempre falla la instalación, pero afecta rendimiento/alcance; tratar como WARN y revisar.
- Observado: libs/XEX como arriba; APK 40.8 MB; instalación exitosa y arranque. No se midió `du` del data dir en la sesión formal; anotar como Pendiente si se requiere.

### F. C++ standard / compilación

- `jni/CMakeLists.txt`: `CMAKE_CXX_STANDARD 23`, `CMAKE_CXX_STANDARD_REQUIRED ON`, `CMAKE_CXX_EXTENSIONS ON` (l.5–8). `build.gradle.kts` **no** pasa `-std` (se retiró `-std=c++2b` para que no pelee con CMake); `-std=c++2b` equivale a C++23, pero la fuente de verdad es CMake.
- Esperado: log de compilación con C++23/`c++2b` consistente; 0 errores de standard; los 2 warnings conocidos de `fpscr.h` no son de standard. Si aparece "C++20" o "cxx_std_23" duplicado, FAIL/revisar.
- Observado: build 11:39 OK con 2 warnings de `fpscr.h`; no se observó conflicto de standard. El desfase `ISSUES #012` está cerrado en código.

### G. Rutas absolutas / portabilidad

```bash
cd /home/jhon/Proyectos/xbox-recomp
grep -rn '/home/jhona' m3-android/app/jni/CMakeLists.txt m3-android/app/build.gradle.kts || echo "0 en build"
strings /tmp/m4apk/lib/arm64-v8a/libmcla_main.so | grep -c '/home/jhona' || true
strings /tmp/m4apk/lib/arm64-v8a/libmcla_main.so | grep -c '/home/jhon/Proyectos/xbox-recomp' || true
```

- Build scripts: 0 `/home/jhona` en `jni/CMakeLists.txt`/`build.gradle.kts` (el NDK se localiza por env/SDK; `REPO_ROOT` relativo). El toolchain legacy `android-clang18-toolchain.cmake` fue parametrizado (+75/−11) y no se usa en el build de la app; es residuo, no gate.
- Binario: el build 11:39 contiene **44 cadenas absolutas `/home/jhon/Proyectos/xbox-recomp/...`** (rutas de `__FILE__` de código generado/headers/stb/imgui) y **0 `/home/jhona`**. No afectan al arranque (el cargador no las interpreta), pero son paths de host en el artefacto. Para release, compilar con `-ffile-prefix-map=/home/jhon/Proyectos/xbox-recomp=. -fmacro-prefix-map=...` (o equivalente) y re-verificar 0; en debug se aceptan con documentación.
- Cachés `.cxx/*/CMakeCache.txt` y docs (`AAUDIO_SELFTEST.md` con `JAVA_HOME=/home/jhona`) tienen rutas absolutas, pero son cachés/gitignoradas o documentación, no el APK. Corregir la doc o anotar.

### H. Gaps/hooks/TODOs

```bash
cd /home/jhon/Proyectos/xbox-recomp/m3-android/app/jni/src
grep -c 'LogStubOnce' game_hooks.cpp          # 240 llamadas (241 con definición)
grep -c 'DEFINE_STUB' stubs.cpp               # 103 macros
grep -c '^bool Hook_' game_hooks.cpp          # 29 (incluye pass-throughs)
grep -n 'TODO\|not implemented' updater.cpp shader_generator.cpp vulkan_catalog.cpp
```

- Esperado/conservador: `game_hooks.cpp` 2.375 líneas/73.100 B, 282 funciones, 124 `Hook_*`, 123 no-op (96 `LogStubOnce`, 26 "hook installed" sin lógica, 1 `Hook_PumpWakeSlotFreed` log propio), 1 `Hook_PumpWake` pacing; 240 llamadas `LogStubOnce`. `stubs.cpp` 103 macros `DEFINE_STUB` (símbolos name/imp_name). El "283 stubs" es un conteo viejo de ocurrencias, no de funciones; documentarlo así.
- `updater.cpp`: 84 líneas, TODO/parseo JSON sin implementar (l.76); `DownloadUpdate`/`VerifyGameFiles`/`CheckNetworkConnectivity` no hacen trabajo real. `shader_generator.cpp`: 100 líneas, TODO de binario de shader (l.49). `vulkan_catalog.cpp`: 71 líneas, TODOs de install/uninstall (l.31/37); `DetectInstalledDrivers` marca todo como instalado.
- Impacto: updater = menú "Actualizar" no-op (no boot); shader/vulkan = riesgo de render/feature en drivers concretos, observado OK en menú/boot; no bloquean M4.1, pero se declaran como limitaciones/gaps y se priorizan para M4b/M5.
- `libdolphin.so`: el log del build 11:25 mostró `Unable to open libdolphin.so: dlopen failed`; no en el log capturado de 11:39. #013 propuesta, baja prioridad; confirmar si se necesita.

### I. Gate del pre-vuelo

- **PASS:** A/B/C/D/E/F/G/H sin FAIL; limitaciones conocidas documentadas (H, G en debug, updater/shader/vulkan, 123/124 hooks).
- **FAIL bloqueante:** build falla, hash no reproducible, símbolos JNI faltantes/undefined, librería local faltante, manifiesto con GLES requerido o actividad no lanzable, XEX hash distinto, APK sin arm64.
- **WARN/no bloqueante:** 44 paths absolutas en debug, warnings de `fpscr.h`, herramientas de análisis ausentes (`aapt2`/`apksigner`/`zipalign`), tamaño/empaquetado distinto entre builds, `libdolphin` no verificado.
- Si hay FAIL de build/símbolos/manifiesto, **no instalar/probar** hasta resolver; si solo hay WARN, probar y declarar la limitación.

---

## 10. Dispositivo conectado: qué hacer y quién ejecuta cada paso

### 10.1 Roles y responsabilidades

| Rol | Ejecuta/entrega | No hace |
|---|---|---|
| **QA (`qa`)** | Fases 1–9: conectar/verificar, instalar, lanzar, logcat, capturas, soak, tabla de aceptación, evidencia | No parchea código ni decide PASS/FAIL final |
| **Coder (`coder`)** | Builds/rebuilds, parches, símbolos/sin strip si hace falta, reproducibilidad, fixes de hang/timeout/hooks | No ejecuta la aceptación del dispositivo ni se autodictas |
| **Administrador (`default`/Jarvis)** | Decisión PASS/FAIL, cierre con limitaciones, autorización de soak/probe, integración, representación al usuario | No sustituye la ejecución de QA ni inventa evidencia |
| **Investigador (`researcher`)** | Triaje de AV/crash, clasificación de hooks/rutas, análisis de log, `hooks-triage.md` | No cambia el build sin Coder |
| **Diseñador (`designer`)** | Observación de UI/input/audio, capturas de menú/gameplay, especificación | No es el ejecutor principal del arranque/logcat |
| **Documentador (`documenter`)** | `estado.md`, `PROGRESS.md`/`ISSUES.md` con autorización, índice de evidencia, hashes/trazabilidad | No firma aceptación ni modifica `PROGRESS`/`ISSUES` sin Admin |

### 10.2 Quién ejecuta cada fase (resumen)

| Fase | Ejecuta | Apoyo | Evidencia | Gate |
|---|---|---|---|---|
| 0 Pre-vuelo | QA (verifica), Coder (build/fix) | Documentador (docs) | Tabla checks/hash | PASS/WARN/FAIL |
| 1 Conectar | QA | Admin (USB/OS si falla) | `adb devices -l`, props | device/autorizado |
| 2 Preparar | QA | — | Logs de force-stop/clear | limpio |
| 3 Instalar | QA | Coder (build) | hash instalado=local, version | hash match |
| 4 Lanzar/logcat | QA | — | log completo, TotalTime | log desde onCreate |
| 5 Hitos/primer frame | QA | Designer (UI visual) | screencaps, hitos | §1.1 |
| 6 Decisión mínima | QA + Admin | — | registro | PASS mín/FAIL/INCONS |
| 7 Soak 10 min | QA | Coder (si crash), Researcher (AV) | FPS/mem/thermal, log | §7.1 |
| 8 JUGAR (opcional) | QA | Coder/Investigador si falla | log/captura/guest running | M4b |
| 9 Cierre/evidencia | QA + Documentador | Admin (sign-off) | evidencia/README/actualizaciones | evidencia completa |

### 10.3 Si el dispositivo está conectado

1. **Verificar autorización/conectividad** (fase 1). Si `unauthorized`, aceptar prompt en el teléfono; si `offline`, cable/modo/`adb kill-server`/`start-server`/`reconnect`. Si hay varios, `-s`.
2. **Elegir build pinneado:** el instalado (hash) o el nuevo (`f90976b8`). Anotar hash/commit/diff. No mezclar builds dentro de una misma aceptación; si se cambia, repetir desde fase 2.
3. **Ejecurar fases 2–7** con el protocolo y el registro de evidencia. QA lleva la cronología; si aparece FAIL, detener y triar antes de repetir.
4. **Si el build en curso (11:39) no está instalado:** instalarlo (`adb install -r`) y repetir; o quedarse con el instalado 11:25 y declarar que la evidencia es de ese build. El build 11:39 ya está instalado y probado hasta ~56 s en esta sesión; para 10 min, repetir soak con ese hash.
5. **Si el dispositivo se desconecta/reauth:** detener la prueba, conservar logs, reconectar y repetir desde la fase correspondiente (idealmente desde fase 2/3). No completar una aceptación con una prueba interrumpida.
6. **Si el build cambia (Coder rebuild):** invalidar la evidencia anterior; instalar el nuevo, repetir desde fase 2 y actualizar hashes/evidencia. Un rebuild parcial/`-r` sin clear puede dejar datos/cache mix; para formal, `pm clear` y build pinneado.
7. **Si no hay dispositivo:** solo bloque A; declarar M4 "no verificado"; no usar emulador como sustituto; escalar al Admin para conectar/probar. El Documentador no escribe "PASS" sin evidencia de dispositivo.

### 10.4 Nombres de evidencia y actualización de docs

- Carpeta: `docs/team/evidence/m4-YYYYMMDD-HHMM-<serial>-<hash8>/` con `logcat.txt`, `dumpsys/`, `screens/`, `video/` (opcional), `README.md` (build/hash/commit/diff, versions, comando, hitos, FPS/mem/thermal, resultado, limitaciones).
- Redactar serial/rutas personales antes de compartir; los logs pueden contener identificadores de cuenta/dispositivo.
- Actualizar `docs/team/estado.md` con el resultado y el hash; `PROGRESS.md`/`ISSUES.md` solo con autorización del Admin (el Documentador ha propuesto cambios, no aplicado).
- Registro en `TEAM.md`/índice: quién ejecutó, cuándo, build, resultado, limitaciones, siguiente acción.
- Si el resultado es PASS/FAIL, el Admin firma; si es INCONCLUSIVO, se abre reintento con causa.

---

## 11. Evidencia ejecutada el 24-dic-2026

Todo lo de esta sección es `[Ejecutado]` salvo el JUGAR previo, que es `[Documentado]` en `docs/team/estado.md` §3 (build 11:25, PID 19576, 11:34:46). Los logs/capturas de esta sesión están en `/tmp/m4_test/` (no en el repo); el Documentador puede copiarlos a `docs/team/evidence/` con autorización.

### 11.1 Builds y dispositivo

| Concepto | Build 11:25:53 | Build 11:39 |
|---|---|---|
| APK SHA-256 | `13b668934ee4f869f9eab564153394f14ff5d0df5be9e366cacc8e06578d417f` | `f90976b8b66e526654e5e18a7a1418463694bef68da21196cdb82494de043be3` |
| Tamaño APK | 57.312.943 B | 40.807.625 B |
| Instalado/probado | instalado 11:34:32; probado 11:35:16–11:37:06 | instalado 11:41; probado 11:41:14–11:42:10 |
| Dispositivo | `ZY22KLVX6P`, Edge 50 Fusion, Android 16, arm64, 1080×2400 | ídem |
| Resultado | menú, 117 FPS, sin AV/FATAL; ~110 s; JUGAR previo a guest running (Documentador) | menú, 117 FPS, sin AV/FATAL; ~56 s |

### 11.2 Secuencia de arranque (build 11:39, PID 20207)

| Hora (dispositivo) | Evento |
|---|---|
| 11:41:14.087 | `MCLA_Android: onCreate` |
| .088 | `nativeInit`, `Game thread started` (hilo 20231), `Asset manager set` |
| .100 | `SDL3 initialized`, `Found XEX`, `Game data root`, `GPU plugin loaded` |
| .148 | `surfaceCreated/Changed 2306x1080`, `Surface ready` |
| .153 | `SDLWindowedAppContext created`, `App context set` |
| .171 | `surfaceChanged 2400x1080`, `OutputWithFallback constructed` |
| .386 | `Runtime initialized (xstart at 0x821322B8)` |
| .428 | `[aaudio] opened`, `AAUDIO_SELFTEST OK` |
| .430 | `Registered t: symbolic link`, `WindowSDL opened` |
| .524 | `Menu system initialized`, `MenuSystem added` |
| .526 | `ImGuiDrawer installed`, `Entering main game loop...` |
| 11:41:15.528 | `FPS: 116.8, frames=117` (primer FPS) |
| 11:41:25–34 | FPS 116.9–117.2 sostenidos |
| 11:42:10 | `Update #6570`; proceso vivo; sin AV/FATAL/ANR en el log capturado |

### 11.3 Secuencia del build 11:25 (PID 19860)

| Hora | Evento |
|---|---|
| 11:35:16.322 | `onCreate` |
| .324–.328 | `nativeInit`, `Game thread`, SDL3, XEX, GPU plugin, `Waiting for surface` |
| .379–.384 | `surfaceCreated/Changed 2306x1080` → `Surface ready (2306x1080)` |
| .385–.413 | `SDLWindowedAppContext created`, `App context set on runtime` |
| .629 | `Runtime initialized (xstart at 0x821322B8)` |
| .673–.675 | `[aaudio] opened`, `AAUDIO_SELFTEST OK`, `Registered t: symbolic link` |
| .677–.789 | `WindowSDL`, `ImmediateDrawer`, `Menu system`, `Entering main game loop...` (.789) |
| 11:35:17.774 | `FPS: 116.9` (primer FPS; 1,45 s del launch) |
| ~11:37:06 | `Update #12870`, proceso vivo, sin AV/FATAL; captura de menú a 117 FPS / 8,5 ms / RAM 3400/7461 MB |

- El build 11:25 tenía un `JUGAR` previo a 11:34:46 (PID 19576) que llegó a `XEX image loaded`, `Initializing rexcrt heap (256 MB)`, `Module launch initiated - guest main thread running`, `30047 guest functions mapped` y FPS 93.8→117 (registro Documentador). No se repitió JUGAR con el build 11:39 en esta sesión.
- `Unable to open libdolphin.so` apareció en el log 11:34:46 (build 11:25); no en el log capturado de 11:39. #013 baja prioridad.

### 11.4 Capturas/visuales

- Build 11:25: menú `MIDNIGHT CLUB: LOS ANGELES` con `JUGAR` seleccionado, `CONFIGURACIÓN`, `CONTROLES`, `DESARROLLO`, `CRÉDITOS`, `ACTUALIZAR`, `SALIR`, `v0.1.0`, overlay 117 FPS / 8,5 ms / RAM 3400/7461 MB; fondo Nissan GT-R/skyline.
- Build 11:39: mismo menú/legibilidad, overlay 117 FPS / 8,5 ms / RAM 3329/7461 MB; escena de fondo; sin error/negra.

### 11.5 Qué NO se hizo / límites

- No se ejecutó soak de 10 min con el build 11:39 (solo ~56 s) ni con el 11:25 (solo ~110 s); no hay aceptación formal de §7.1.8.
- No se probó JUGAR con el build 11:39; el JUGAR previo es del 11:25 y no hay captura formal de jugabilidad.
- No se ejecutó `assembleRelease`/firma, SAF/ISO, controles físicos, audio en gameplay, ni sesión de 30 min (M5).
- El build 11:39 es del working tree sin commitear; no hay commit/tag. Para cierre, pintear commit/diff o reconstruir desde un commit.
- Los logs/capturas están en `/tmp/m4_test/`, no en el repo; no se han copiado a `docs/team/evidence/` (no se autorizó/creó esa carpeta en esta sesión).

### 11.6 Conclusión

- **M4.1 boot/menú está corroborado en dispositivo real con dos builds**, con log completo, primer frame, menú legible, ~117 FPS y sin AV/FATAL en las ventanas observadas. Esto supera el "0% / próximo" de `PROGRESS.md` en hechos, pero **no es una aceptación formal**: faltan soak 10 min, repetición/estadísticas, captura formal y cierre de build/commit.
- Los gaps de M3 (123/124 hooks no-op, updater/shader/vulkan, paths absolutos en debug, #013) son reales pero **no impidieron el boot/menú**; sí son riesgos para JUGAR/M5 y deben seguir priorizados.
- El dato "283 stubs" y el supuesto "sin dispositivo" están corregidos por esta evidencia/`estado.md`; no se inventaron resultados: cada cifra está marcada y vinculada a su origen.

---

## 12. Anexos

### A. Script de humo M4 (opcional, para repetir rápido)

No se ejecutó como script completo; las comandos de la sesión se ejecutaron manualmente. Guía para QA:

```bash
#!/usr/bin/env bash
set -euo pipefail
SERIAL="${1:-}"; APK="${2:-m3-android/app/build/outputs/apk/debug/app-debug.apk}"
OUT="${3:-/tmp/m4-$(date +%Y%m%d-%H%M%S)}"
mkdir -p "$OUT"
[ -n "$SERIAL" ] || { echo "uso: $0 <serial> <apk> [out]"; exit 2; }
adb -s "$SERIAL" devices | tail -n +2 | grep -q . || { echo "sin dispositivo"; exit 3; }
adb -s "$SERIAL" shell am force-stop com.mcla.recomp
adb -s "$SERIAL" pm clear com.mcla.recomp
adb -s "$SERIAL" logcat -c
adb -s "$SERIAL" logcat -G 64M
adb -s "$SERIAL" logcat -v threadtime -b main -b system -b crash > "$OUT/logcat.txt" &
LPID=$!
adb -s "$SERIAL" install -r -d "$APK"
adb -s "$SERIAL" shell am start -W -n com.mcla.recomp/.MainActivity | tee "$OUT/start.txt"
sleep 20
adb -s "$SERIAL" exec-out screencap -p > "$OUT/frame-20s.png"
sleep 40
adb -s "$SERIAL" exec-out screencap -p > "$OUT/frame-60s.png"
adb -s "$SERIAL" logcat -d -v threadtime > "$OUT/snapshot.txt"
kill "$LPID" 2>/dev/null || true
echo "Evidencia en $OUT"
grep -E 'Entering main game loop|FPS:|AV #|FATAL|DEBUG CHECK' "$OUT/logcat.txt" | tail -30 || true
```

Ajustar `SERIAL`, `APK` y tiempo; el script no decide PASS/FAIL (lo hace QA con §7). Para soak, repetir con bucle y 64 MB; para JUGAR, `input tap` después de PASS mínimo.

### B. Chuleta de filtros

```bash
# boot/primer frame
grep -E 'onCreate|nativeInit|Game thread|SDL3 initialized|GPU plugin|Surface ready|Runtime initialized|AAUDIO_SELFTEST|Menu system initialized|Entering main game loop|FPS:' logcat.txt
# errores/crash
grep -E 'AV #[0-9]+|FATAL|DEBUG CHECK|UnsatisfiedLinkError|SIGSEGV|ANR|Force-stop|Runtime::Setup failed' logcat.txt
# vivacidad
grep -c 'Update #' logcat.txt; grep 'Update #' logcat.txt | tail -1
# input/menu
grep -E 'Touch mapping|JUGAR|clicked|surface=' logcat.txt
# audio
grep -E 'MCLA_JNI_AUDIO|\[aaudio\]|AAUDIO_SELFTEST|OutputWithFallback' logcat.txt
```

### C. Plantilla de registro de aceptación

| Campo | Valor |
|---|---|
| Fecha/hora (dispositivo/host) | |
| Dispositivo/serial/modelo/Android/SoC/resolución | |
| Build/hash/commit/diff/toolchain | |
| Install (`pm path`, hash instalado=local) | |
| `am start -W` TotalTime/WaitTime | |
| Logcat: hitos y tiempos | |
| Primer frame: screencap/qué se ve/FPS overlay | |
| Soak: duración, FPS mediano/p5, PSS, térmica, AV/FATAL/ANR | |
| Audio: selftest/callbacks/fallback | |
| JUGAR (opcional): log/captura/resultado | |
| Resultado (PASS/PASS CON LIMITACIÓN/FAIL/INCONCLUSIVO) | |
| Limitaciones/gaps | |
| Evidencia (rutas/redacción) | |
| QA/Admin sign-off | |

### D. Glosario de tags/abreviaturas

`AV` = access violation; `FPS` = frames por segundo; `PSS` = private set size (memoria); `AAudio` = API de audio de Android; `Vulkan` = API gráfica; `ImGui` = immediate mode GUI; `XEX` = ejecutable Xbox; `guest` = código recompilado del juego; `hook` = interceptación de función; `stub` = implementación vacía/no-op; `pass-through` = hook que devuelve false/deja ejecutar el original; `soak` = prueba de estabilidad prolongada; `M4.1` = boot/menú; `M4b` = probe JUGAR; `M5` = jugabilidad/tuning.

### E. Gaps/issues de referencia

- **#009** hooks: 124 `Hook_*`, 123 no-op, 1 pacing; 240 llamadas `LogStubOnce`; el "283" es stale. Priorizar ruta de arranque y JUGAR; clasificar en `hooks-triage.md` (entregable del Investigador).
- **#010** rutas absolutas: cerrado en código (CMake 0 `/home/jhona`); residuo: 44 paths absolutas en el .so debug y toolchain legacy; usar prefix-maps para release.
- **#011** manifiesto: cerrado en código (Vulkan required 0x00020000, AEP false, sin glEsVersion); docs/AUDITORIA desfasados.
- **#012** C++ standard: cerrado en código (`CMAKE_CXX_STANDARD 23`, sin `-std` en Gradle); build OK.
- **#013** `libdolphin.so`: observado en 11:34:46 (build 11:25), no en 11:39; baja prioridad, confirmar si se necesita.
- **Documentación:** `AUDITORIA_M3.md`/docs desfasados en 283, 55/34,6 MB, dispositivo, manifiesto; `estado.md` es la base actualizada. El Documentador debe reconciliar con autorización.

### F. Referencias

`README.md`, `PLAN.md`, `PROGRESS.md`, `ISSUES.md` (#009–#013), `TEAM.md`, `docs/team/estado.md`, `docs/team/ui-config.md`, `m3-android/AUDITORIA_M3.md`, `m3-android/AV_0x504_DIAGNOSIS.md`, `m3-android/logs/AV_0x504_20261221.log`, `m2-codegen/generated/`, `m3-android/app/jni/CMakeLists.txt`, `m3-android/app/build.gradle.kts`, `m3-android/app/src/main/AndroidManifest.xml`, `m3-android/app/jni/src/jni_bridge.cpp`, `game_hooks.cpp`, `updater.cpp`, `shader_generator.cpp`, `vulkan_catalog.cpp`, `crash_trace.cpp`, `BUILD_LOG.md`.

---

*Fin del protocolo. Estado: M4.1 boot/menú corroborado en dispositivo con dos builds; aceptación formal pendiente de soak 10 min, repetición/captura y cierre de build/commit. No se declaran PASS/FAIL definitivos sin el registro de §7C y sign-off de Admin.*