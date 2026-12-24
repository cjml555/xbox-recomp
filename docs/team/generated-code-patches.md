# Parches manuales sobre código generado (m2-codegen/generated)

Los ficheros de `m2-codegen/generated/` están en `.gitignore` (son ~1 MB cada uno y se regeneran).
Estos tres retoques son necesarios para el audio y hay que re-aplicarlos si se vuelve a generar el codegen.

## 1. `larecomp_recomp.117.cpp` — `rex_sub_823ECA40` (audio worker, 0x823ECA40)

Al final del callback (`loc_823ECB3C`) el invitado limpia `audio_engine+0x12C` (`stw r28,300(r31)` con `r28=0`).
El hilo mixer (`0x823EC8C8`) interpreta 0 como "stop" y sale. Se sustituye por un 1 constante:

```cpp
loc_823ECB3C:
	// stw r28,300(r31)
	// [MCLA] Keep audio_engine+0x12C non-zero: the guest mixer thread
	// (0x823EC8C8) treats 0 there as "stop" and exits. The SDK audio-worker
	// thread has PCR current_thread == 0, so the original store kills the mixer
	// on its first check and nothing is ever mixed.
	REX_STORE_U32(ctx.r31.u32 + 300, 1u);
```

Y al final de la espera `KeWaitForMultipleObjects` (hacia `loc_823ECB08`) se añadió una sonda de diagnóstico:

```cpp
extern void MCLA_Audio_WaitResult(PPCRegister& r3, PPCRegister& r29);   // antes de DEFINE_REX_FUNC
...
	MCLA_Audio_WaitResult(ctx.r3, ctx.r29);
```

## 2. `larecomp_recomp.79.cpp` — `rex_sub_823EC8C8` (hilo mixer, 0x823EC8C8)

Declaración antes de `DEFINE_REX_FUNC(rex_sub_823EC8C8)`:

```cpp
extern void MCLA_Audio_MixerWait(PPCRegister& r3, PPCRegister& r29);
```

Y tras la espera del bucle (`loc_823EC908`):

```cpp
	// bl 0x827bd5a4
	ctx.lr = 0x823EC920;
	__imp__KeWaitForSingleObject(ctx, base);
	MCLA_Audio_MixerWait(ctx.r3, ctx.r29);
```

`MCLA_Audio_MixerWait` (en `m3-android/app/jni/src/game_hooks.cpp`) solo registra el resultado y la frecuencia
del bucle; con los `Ke*` reales del SDK el mixer queda a 187,7 Hz (48000/256).

## 3. Notas relacionadas (ya en el código versionado)

- `m3-android/app/jni/src/stubs.cpp`: los `DEFINE_STUB_2` de `KeSetEvent`, `KeWaitForSingleObject`,
  `KeWaitForMultipleObjects` y `KeDelayExecutionThread` están comentados porque tapaban los exports reales
  de `librexruntime.so` (causa del crackle y del mixer girando a ~1500 Hz).
- `m3-android/app/jni/src/game_hooks.cpp` (`rex_sub_823ECA40`): antes de llamar al original se escribe 1 en
  `PCR+0x100` (`r13+256`) si vale 0, para que el worker copie un valor no-cero en `audio_engine+0x12C`;
  después restaura el valor original.
