# Auditoría de audio: Oboe + host LV2

Rama: `feat/lv2-host-android` (base `feat/eel2-extended`, HEAD `c6ff7ad`).
Fecha: 2026-12-14.
Estado: **solo auditoría**. No se modificó motor, audio, EEL2, LiveProg ni convolver.
No se compiló nada (sin Gradle, sin NDK, sin APK). Todo lo de abajo sale de leer el código.

Marcas usadas:
- **[verificado]**: leído en el código o en la documentación oficial, con ruta o enlace.
- **[hipótesis]**: deducción razonable que todavía no se probó en un dispositivo.

---

## A. Arquitectura actual

La app tiene **dos rutas de audio distintas**, y esto condiciona todo el plan.

### A.1 Ruta "rootless" (flavor `rootless`, minSdk 29). La app es dueña del stream.

```
MediaProjection (permiso de captura)
  → AudioPlaybackCaptureConfiguration (USAGE_MEDIA, USAGE_GAME, USAGE_UNKNOWN)
  → AudioRecord  (CHANNEL_IN_STEREO, PCM_FLOAT o PCM_16BIT, BLOCKING)
  → hilo propio (java.lang.Thread, sin prioridad de audio)
  → JamesDspLocalEngine.processFloat / processInt16
  → JNI JamesDspWrapper.processFloat
  → dsp->processFloatMultiplexd  (intercalado)
  → pfloat32Multiplexed: deintercala en tmpBuffer[0]=L / tmpBuffer[1]=R     [jdspController.c:965]
  → processInternal = JamesDSPProcess  (cadena real de efectos)             [jdspController.c:494]
  → reintercala
  → AudioTrack (MODE_STREAM, PERFORMANCE_MODE_LOW_LATENCY, BLOCKING write)
```

Evidencia: `app/src/main/java/.../service/RootlessAudioProcessorService.kt` (`startRecording`, `buildAudioRecord`, `buildAudioTrack`, bucle `while (!isProcessorDisposing)`), `interop/JamesDspLocalEngine.kt`, `interop/JamesDspWrapper.kt`, `cpp/libjamesdsp-wrapper/JamesDspWrapper.cpp:320`.

La cadena procesada hoy, en orden, es la de `JamesDSPProcess()`:

```
tube → comp → bassBoost → EQ → arbEq → convolver (RCU) → DDC → liveprog → crossfeed → sterEnh → reverb → JLimiter
```

En esta rama el alcance funcional está recortado: solo se exponen convolver, liveprog y control de salida (`FX_SCOPE.md`, y el paso "Verify FX scope" de `.github/workflows/build.yml`).

### A.2 Ruta "root" / "enhanced processing". La app NO es dueña del stream.

`JamesDspRemoteEngine` crea un efecto de audio del sistema:

```kotlin
AudioEffectHidden(EFFECT_TYPE_CUSTOM, EFFECT_JAMESDSP, priority, sessionId)
```
(`interop/JamesDspRemoteEngine.kt`; UUID `f27317f4-c984-4de6-9a90-545759495bf2`).

El procesado ocurre **dentro de AudioFlinger**, en el `libjamesdsp.so` del APK de plugin, no en este proceso:

```
effect HAL generic_process → EffectDSPMainProcess → jdsp.processFloatMultiplexd → JamesDSPProcess
```
(`cpp/libjamesdsp/jni/jamesdsp/jamesdsp.c:790` y `:846`).

**[verificado]** El CMake de esta app **no compila** `jamesdsp.c`: el glob solo toma `libjamesdsp/jni/jamesdsp/jdsp/*.c` (`cpp/CMakeLists.txt`). Ese archivo se compila con `libjamesdsp/jni/jamesdsp/Android.mk`, es decir, fuera de este módulo. Consecuencia: el host LV2 en la ruta root obliga además a construir y distribuir el APK de plugin.

### A.3 Consecuencia para el plan

- El único punto donde se procesa audio **en este repositorio, en un `.so` que controlamos**, es `JamesDSPProcess()`.
- La ruta root/enhanced no tiene stream propio: ahí **no hay nada que Oboe pueda sustituir**.
- La ruta rootless tiene captura (AudioRecord) y salida (AudioTrack), ambas en Kotlin.

---

## B. Auditoría del backend de audio

| Punto | Resultado |
|---|---|
| Backend usado | **AudioRecord + AudioTrack de Java** (framework). **[verificado]** |
| AAudio / OpenSL ES | **No se usan**. No hay Oboe en el proyecto. **[verificado]** |
| Callback de procesamiento | **No hay callback.** Es un bucle bloqueante en un `Thread` de Kotlin: `read` → `process` → `write`. **[verificado]** |
| Función que recibe bloques | `AudioRecord.read(...)` en `RootlessAudioProcessorService.startRecording` (líneas del bucle) |
| Función que entrega bloques | `AudioTrack.write(...)` en el mismo bucle |
| Frecuencia negociada | `determineSamplingRate()` = `AudioManager.PROPERTY_OUTPUT_SAMPLE_RATE` (HAL), con `clamp(…, 44100, 48000)`. Si el HAL informa > 48000 se **recorta** a 48000 y el framework remuestrea. **[verificado]** |
| ASRC interno | Si el motor recibe una frecuencia fuera de [44100, 48000] activa su propio ASRC (`JamesDSPInit`: `if (sample_rate < 44100 || > 48000) enableASRC = 1`). Con el clamp actual queda **desactivado**. **[verificado]** |
| Formato de muestra | Por defecto `PcmFloat` (`default_audioformat_encoding = "1"` → `AudioEncoding.PcmFloat`). Alternativa `PcmShort`. **[verificado]** |
| Canales | 2 (estéreo intercalado). Fijo en todo el camino. **[verificado]** |
| Tamaño de bloque | Preferencia `key_audioformat_buffersize`, en **muestras intercaladas**, rango 128–16384, por defecto **8192** → 4096 frames. Al motor se le pasa `bufferSize / 2` frames. El nativo preasigna `JDSP_MAX_BLOCK_SIZE = 8192` frames. **[verificado]** |
| Gestión de buffers | `FloatArray`/`ShortArray` reutilizados fuera del bucle (sin asignación por bloque). JNI fija los arrays con `GetPrimitiveArrayCritical` para float e int16. **[verificado]** |
| Gestión de hilos | Un `Thread` de Kotlin, por defecto. **No se llama a `Process.setThreadPriority(THREAD_PRIORITY_URGENT_AUDIO)`**. **[verificado]** |
| Latencia / underruns | **No se miden.** No hay contadores, ni logs, ni UI. **[verificado]** |
| Dispositivos USB | **No hay gestión explícita.** No se llama a `AudioManager.getDevices` ni a `setPreferredDevice`. Todo depende del enrutado por defecto del framework. **[verificado]** |
| Ciclo de vida | `onStartCommand` → `startRecording`; `requestAudioRecordRecreation` recrea **solo** el `AudioRecord`; `restartRecording` para todo el hilo; pérdida de sesión → 1 reintento → parar (`SESSION_LOSS_MAX_RETRIES = 1`). **[verificado]** |

### B.1 Punto exacto de integración

En `JamesDSPProcess(JamesDSPLib *jdsp, size_t n)` (`cpp/libjamesdsp/jni/jamesdsp/jdsp/jdspController.c:494`).

Ahí `n` son frames estéreo y el audio ya está deintercalado en `jdsp->tmpBuffer[0]` (L) y `jdsp->tmpBuffer[1]` (R). Es exactamente el formato que necesita un host LV2 estéreo (dos puertos `AudioPort` separados), así que la conversión es cero copias.

Punto propuesto: **después de `LiveProgProcess` y antes de `JLimiterProcess`**, es decir, antes del limitador de salida, para que la protección contra clipping siga siendo lo último. Ese orden es configurable en la Parte 3, pero el limitador debe quedar al final.

Alternativa recomendada para probar: parámetro de compilación (`SONICMOON_LV2_INSERT`) en lugar de reordenar la cadena a mano.

### B.2 Problemas encontrados

1. **El clamp 44100–48000 es silencioso.** Con un DAC USB que negocie 96000 el motor recibe 48000 y no hay aviso en la UI. Cualquier trabajo de latencia/frecuencia en la Parte 1 debe mostrar la frecuencia real negociada.
2. **`PROPERTY_OUTPUT_SAMPLE_RATE` describe el dispositivo de salida primario**, no el dispositivo realmente enrutado. Con USB DAC puede no coincidir. **[hipótesis]** (documentado por Android como propiedad del "primary output"), hay que medirlo en el HONOR X5c con DAC USB.
3. **Hilo sin prioridad de audio.** Es la causa más probable de glitches con bloques pequeños. Se puede corregir sin tocar el motor.
4. **Sin métricas.** No se puede afirmar mejora de latencia ni de underruns con Oboe sin instrumentar antes (ver C).
5. **`GetPrimitiveArrayCritical` durante todo el bloque.** Bloquea el GC mientras dura el DSP. Aceptable, pero es un detalle a tener en cuenta si el bloque crece con plugins.
6. **La ruta root no compila el HAL aquí** (ver A.2): cualquier prueba LV2 en esa ruta requiere el APK de plugin.
7. **`enableASRC` se activa solo por frecuencia.** No hay control de usuario sobre el remuestreo. No se toca.

---

## C. Evaluación de Oboe

Versión estable actual: **Oboe 1.11.2** (tag publicado el 23-11-2026; el AAR más reciente en Maven es `com.google.oboe:oboe:1.11.0`). Integración oficial: AAR + Prefab (`buildFeatures { prefab true }`, `find_package(oboe REQUIRED CONFIG)`, `target_link_libraries(.. oboe::oboe)`), o fuente fija por tag con `add_subdirectory`.

### C.1 Lo que Oboe no puede hacer aquí

**[verificado] La captura de reproducción de otras apps (`AudioPlaybackCaptureConfiguration`) solo existe en `AudioRecord.Builder.setAudioPlaybackCaptureConfig`.** No hay API equivalente en AAudio. Por tanto:

- Oboe **no puede sustituir la pata de captura** de la ruta rootless. Esa pata debe seguir siendo `AudioRecord` con `MediaProjection`.
- En la ruta root/enhanced **no hay stream**: el audio lo entrega AudioFlinger al efecto. Oboe no aplica.

### C.2 Lo único que Oboe podría sustituir

La **pata de salida** (`AudioTrack` → `AAudio` en API 26+, `OpenSL ES` por debajo). Con minSdk 26/29 y `PERFORMANCE_MODE_LOW_LATENCY` ya activo, la mejora esperada es pequeña y no está medida.

Riesgo añadido: hoy captura y salida son bloqueantes en el mismo hilo, lo que da un control de flujo natural. Con Oboe la salida sería por callback en otro hilo y haría falta un buffer intermedio; un bloqueo en la captura provocaría underrun en la salida. **Es un cambio de arquitectura, no un reemplazo de una llamada.**

### C.3 Decisión propuesta (no ejecutada)

**No integrar Oboe en la primera pasada.** Antes hay que instrumentar latencia y underruns en la ruta actual. Si la medición en el HONOR X5c con DAC USB muestra underruns o latencia inaceptable, se integra Oboe **solo como backend de salida alternativo**, con selección explícita y el backend actual conservado. Esto cumple la regla del documento: no integrar Oboe si no aporta una ventaja demostrable.

Consecuencia práctica: la Primera Parte se convierte en "instrumentación + decisión", no en "integrar Oboe". Se documentará como tal.

---

## D. Auditoría de proyectos LV2 y dependencias

### D.1 Versiones a fijar

| Componente | Versión | Licencia | Notas |
|---|---|---|---|
| lv2 (headers/spec) | 1.18.2 o superior (lilv exige ≥ 1.18.2) | ISC / 0BSD | solo cabeceras y `.ttl`; no genera `.so` |
| lilv | **0.28.1** (main) / 0.28.0 estable en distros | ISC | usa Meson |
| serd | ≥ 0.30.10 (0.30.16 disponible) | ISC | Meson |
| sord | ≥ 0.16.20 (0.16.14 en algunos empaquetados — **revisar**, lilv 0.28 pide 0.16.20) | ISC | Meson, depende de serd + zix |
| sratom | ≥ 0.6.10 (0.6.14 disponible) | ISC | Meson, depende de lv2 + serd + sord |
| zix | ≥ 0.6.0 | ISC | **obligatorio desde lilv 0.24.22** |
| Oboe | 1.11.2 (si se usa) | Apache-2.0 | AAR con Prefab |

**[verificado]** dependencias reales de lilv 0.28.x según su `meson.build`: `zix-0 >= 0.6.0`, `serd-0 >= 0.30.10`, `sord-0 >= 0.16.20`, `lv2 >= 1.18.2`, `sratom-0 >= 0.6.10`. Es decir, **Sord, Zix y Sratom sí son necesarios**; no se pueden omitir.

Los hashes SHA-256 se fijan al vendorizar cada tarball; no se copian aquí porque todavía no se descargaron.

### D.2 Licencias: comprobación

- Sonicmoon (este repo): **GPLv3** (`LICENSE`).
- lilv, serd, sord, zix, sratom: ISC (permisiva, compatible con GPLv3).
- lv2: ISC/0BSD (permisiva).
- Oboe: Apache-2.0 (compatible con GPLv3; hay que conservar `NOTICE`).
- **AAP-LV2: MIT** (verificado en el repositorio). Se puede estudiar y adaptar dejando aviso de copyright.
- **GuitarRackCraft: GPLv3.** Al ser Sonicmoon también GPLv3, **no hay conflicto de licencia**, pero sí obligaciones: si se copia código, el conjunto sigue siendo GPLv3 y hay que distribuir la fuente correspondiente y mantener los avisos. Recomendación: no copiar código, solo usar sus ideas de estructura (cadena, presets).

### D.3 Qué hace cada referencia, y qué copiar (nada literal)

| Proyecto | Qué aporta | Qué usar |
|---|---|---|
| **AAP-LV2** | lilv modificado para Android, empaquetado de `.so` en AAR, carga de bundles desde el APK, problemas de acceso a ficheros | el patrón: lilv + deps compilados por ABI, bundles como ficheros reales, URID Map propio |
| **Opiqo Kitty / Multi** | app Android con C++/JNI/Oboe + LV2 empaquetado | el patrón JNI y el ciclo de vida del host; es experimental |
| **GuitarRackCraft** | cadenas, presets y administración de plugins (GPLv3) | la idea de modelo de cadena y presets, no el código |
| **NNAGA** | host LV2 en Android, enfoque minimalista | el orden de llamadas `instantiate → connect → activate → run` |
| **lilv / jalv** | API de descubrimiento e instanciación; jalv es el host de referencia | `lilv_world_*`, `lilv_plugin_*`, `lilv_instance_*`; jalv como ejemplo de puertos y features |
| **lv2-examples** | plugin de ganancia mínimo de referencia | base para `plugins/gain/` |

**[verificado]** AAP-LV2 no compila lilv con Meson dentro del proyecto: consume binarios ya construidos por `android-native-audio-builders` y los empaqueta en un AAR. Eso confirma que el camino realista es **cross-compilar las C libs por ABI** y no intentar meter Meson dentro de Gradle.

### D.4 Riesgos técnicos conocidos de lilv en Android

1. **Acceso a ficheros.** Lilv abre `manifest.ttl`, binarios `.so` y recursos con rutas POSIX. Los bundles **tienen que existir como ficheros reales** en el sistema de archivos. Copiar de `assets/` a `filesDir` en el primer arranque. **[verificado por documentación de lilv/AAP-LV2]**
2. **`dlopen`.** Los plugins son `.so` que lilv abre en tiempo de carga; en Android deben estar descomprimidos (`android:extractNativeLibs` aplica a jniLibs, no a bundles del usuario). Los bundles de usuario hay que validar antes de cargarlos.
3. **URID Map.** Lilv no lo trae; hay que implementarlo en el host.
4. **Hilos.** `lilv_world_load_all` recorre directorios y hace E/S: **solo fuera del callback**.
5. **ABI.** Un plugin compilado para `arm64-v8a` no carga en `armeabi-v7a`. El host debe rechazar por ABI y por metadatos.
6. **Tamaño.** lilv + serd + sord + sratom + zix suman varios MB por ABI. Con 4 ABI el APK universal crece de forma apreciable; conviene limitar LV2 a `arm64-v8a` al principio.

---

## E. Propuesta de arquitectura y plan

### E.1 Arquitectura propuesta

```
[Captura] AudioRecord (sin cambios)
    ↓ hilo de audio (prioridad alta)
[Coordinador] SonicmoonDspChain  (nuevo, C)
    ├─ EEL2 / LiveProg  (sin cambios)
    ├─ Host LV2         (nuevo, opcional por ABI)
    ├─ Convolver        (sin cambios)
    └─ Limitador        (sin cambios, siempre al final)
    ↓
[Salida] AudioTrack (sin cambios)  ── opción futura: Oboe
```

Todo en el mismo `.so` que ya procesa hoy (`libjamesdsp-wrapper`), para no añadir saltos JNI.

### E.2 Módulos y archivos que habrá que modificar (Parte 2/3)

Crear:
- `app/src/main/cpp/lv2/CMakeLists.txt`
- `app/src/main/cpp/lv2/third_party/` (lilv, serd, sord, sratom, zix, lv2 headers)
- `app/src/main/cpp/lv2/host/lv2_host.c`, `lv2_instance.c`, `lv2_ports.c`, `lv2_urid.c`, `lv2_features.c`
- `app/src/main/cpp/lv2/runtime/lv2_chain.c`, `lv2_buffers.c`
- `app/src/main/cpp/lv2/jni/Lv2HostJni.cpp`
- `plugins/gain/` (plugin de prueba + bundle)
- `app/src/main/java/.../interop/Lv2Host.kt`
- `app/src/main/res/xml/dsp_lv2_preferences.xml` + pantalla de administrador

Modificar:
- `app/src/main/cpp/CMakeLists.txt` (opción `SONICMOON_ENABLE_LV2`, gate por ABI)
- `app/src/main/cpp/libjamesdsp/jni/jamesdsp/jdsp/jdspController.c` (una llamada al coordinador)
- `app/src/main/java/.../interop/JamesDspWrapper.kt` (+ funciones LV2)
- `app/src/main/cpp/libjamesdsp-wrapper/JamesDspWrapper.cpp` (+ JNI)
- `app/src/main/res/xml/dsp_preferences.xml` (acceso a la pantalla LV2)
- `app/src/main/java/.../fragment/DspFragment.kt` (tarjeta de entrada)

No tocar: `convolver1D.c`, `liveprogWrapper.c`, `EELStdOutExtension.c`, motor EEL2, valores por defecto de preferencias.

### E.3 Plan de compilación ARM64

1. Compilar lilv y deps **una sola vez** con el NDK, ABI `arm64-v8a`, `-DANDROID_PLATFORM=android-29`, estáticas (`.a`) y con `-fPIC`.
2. Vendorizar `.a` + headers en `lv2/third_party/<abi>/` con un script reproducible y versiones/hashes fijados.
3. `option(SONICMOON_ENABLE_LV2 OFF)` y gate `ANDROID_ABI STREQUAL "arm64-v8a"`, como pide el documento.
4. Resto de ABI sin LV2: el host simplemente no se enlaza y la UI muestra "no disponible en esta arquitectura".
5. Compilar en GitHub Actions (no en este entorno): el workflow ya construye `assembleRootlessFullPreview` y separa APKs por ABI.

### E.4 Riesgos principales

1. **Ruta root**: el host LV2 tendría que vivir dentro del APK de plugin y ejecutarse en el proceso de audio del sistema, sin acceso a `filesDir` del usuario. Recomendación: **LV2 solo en la ruta rootless** en la primera versión, y anotarlo en la UI.
2. **Tiempo real**: lilv hace `dlopen` y E/S al instanciar. Debe ocurrir al añadir el plugin, nunca en `run()`.
3. **Descarga de plugins en caliente**: hace falta el patrón RCU que ya usa el convolver (`convRuntime`/`convReaders`) para no liberar mientras el hilo de audio procesa.
4. **Licencias**: mantener `NOTICE`/`COPYING` de cada dependencia y la fuente completa (GPLv3).
5. **Tamaño del APK** y de la RAM en un dispositivo de 4 GB.
6. **Compatibilidad de plugins**: muchos LV2 asumen Linux (X11, `libsndfile`, rutas). El host debe rechazar de forma segura lo que no soporte.

---

## F. Resumen de decisiones de esta etapa

| Pregunta | Respuesta |
|---|---|
| ¿Se puede reemplazar el backend por Oboe? | **No en la captura** (la API de captura de reproducción solo existe en `AudioRecord`). Como mucho, la salida. **No se integra ahora.** |
| ¿Dónde se integra LV2? | `JamesDSPProcess()`, con `tmpBuffer[0]/[1]`, después de LiveProg y antes del limitador. |
| ¿Se toca EEL2 o el convolver? | No. |
| ¿Qué versión de lilv? | 0.28.x + serd, sord, sratom, zix y headers lv2 ≥ 1.18.2. |
| ¿Cómo se compila lilv? | Cross-compilado por ABI, estático, vendorizado. Meson fuera de Gradle. |
| ¿ABI inicial? | `arm64-v8a`. |
| ¿Ruta root? | Fuera del alcance inicial; requiere el APK de plugin. |

## G. Lo que NO se ha comprobado

- Nada se compiló. No hay evidencia de que los cambios futuros compilen.
- No se ejecutó la app. No hay datos de latencia, underruns, CPU ni RAM.
- No se probó ningún plugin LV2 en Android.
- `PROPERTY_OUTPUT_SAMPLE_RATE` con DAC USB en el HONOR X5c: pendiente de medir.

## H. Próximo paso propuesto

Antes de escribir código de Oboe o LV2, instrumentar la ruta actual (frecuencia real, tamaño de bloque real, underruns, tiempo de proceso por bloque, prioridad del hilo) y decidir con datos. Después, Segunda Parte: host LV2 + plugin de ganancia, solo `arm64-v8a`, sin tocar el motor.
