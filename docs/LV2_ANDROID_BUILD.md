# Host LV2 nativo para Android — segunda etapa (preparación)

Rama: `feat/lv2-host-preparation` (base `feat/lv2-host-android`).
Fecha: 2026-12-14.
Alcance: infraestructura LV2 aislada, dependencias fijadas, plugin de prueba y workflows de
compilación remota. **El host no está conectado al audio de producción.**

Marca usada en todo el documento:

| Marca | Significado |
|---|---|
| **[implementado]** | El código existe en esta rama. |
| **[preparado]** | El código o la configuración existe, pero falta ejecutarlo o conectarlo. |
| **[verificado en Actions]** | Solo se puede afirmar cuando el workflow terminó bien. |
| **[sin verificar]** | Nadie lo probó todavía. |

En el momento de escribir este documento, el workflow **no se ha ejecutado**: todo lo de esta
etapa es **[implementado]** o **[preparado]**, nada es **[verificado en Actions]**.

Lo que sí se comprobó en el entorno de edición (sin compilar la app ni el NDK):

- `gcc -std=c11 -Wall -Wextra -fsyntax-only` sobre los 9 archivos C del módulo: sin errores ni avisos.
- `python3 app/src/main/cpp/lv2/tests/check_sources.py`: correcto.
- `bash -n` sobre `build-deps.sh`: correcto.
- `yaml.safe_load` sobre `.github/workflows/lv2-android-build.yml`: válido.
- `rdflib` sobre `manifest.ttl` (3 tripletas) y `gain.ttl` (50 tripletas): Turtle válido.
- SHA-256 de las seis dependencias descargadas y calculadas con `sha256sum`.

---

## 1. Arquitectura del host

```
[Control thread · Kotlin/JNI]                    [Audio thread · más adelante]
  LilvWorld                                        sonicmoon_lv2_chain_run()
  ├── bundle paths privados                          └── instancia 1..N → run()
  ├── scan de plugins                                    (sin malloc, sin E/S, sin locks)
  └── instanciar / activar / liberar
```

Capas de esta etapa:

| Capa | Archivos | Responsabilidad |
|---|---|---|
| Descubrimiento | `host/lv2_host.c` | `LilvWorld`, rutas de bundles, lista de plugins, instanciación. |
| Puertos | `host/lv2_ports.c` | Puertos de audio y de control, rangos, `toggled`/`integer`. |
| Instancia | `host/lv2_instance.c` | `instantiate → connect → activate → run → deactivate → free`. |
| URID | `host/lv2_urid.c` | `urid:map` / `urid:unmap` con tabla fija de 128 URIs. |
| Features | `host/lv2_features.c` | `urid:map` y `buf-size:boundedBlockLength`. |
| Runtime | `runtime/lv2_chain.c` | Cadena de instancias segura para tiempo real. |
| Buffers | `runtime/lv2_buffers.c` | Dos arrays `float` preasignados (izquierda/derecha). |
| Plugin de prueba | `plugins/gain/` | Ganancia estéreo + bypass, bundle LV2 completo. |
| Pruebas | `tests/test_lv2_host.c` | 61 comprobaciones nativas de descubrimiento y proceso. |

Decisiones de diseño:

- Se procesa con **dos `float*` separados** (`left`, `right`), igual que `tmpBuffer[0]` y
  `tmpBuffer[1]` en `jdspController.c`. Por eso el futuro punto de inserción no necesita
  conversión de intercalado.
- El host **no usa `LV2_PATH`**. Solo escanea los directorios que se le pasan con
  `sonicmoon_lv2_host_add_bundle_path()`. Así no puede cargar archivos ajenos del dispositivo.
- Los plugins deben ser **efectos estéreo** (2 entradas y 2 salidas de audio). Cualquier otro
  perfil se rechaza con `SONICMOON_LV2_ERR_UNSUPPORTED`. No hay MIDI, ni instrumentos, ni
  `worker`, ni `state`, ni `options` en esta etapa.
- `inPlaceBroken` se detecta y se compensa con buffers propios preasignados.
- La instancia guarda una **copia** de los metadatos del plugin, para que un `scan` posterior no
  invalide instancias vivas.

## 2. Dependencias, versiones y hashes

Fijadas en `app/src/main/cpp/lv2/dependencies/versions.env`. Todas se descargan, se verifican y
se compilan con `dependencies/build-deps.sh`; ninguna se copia al repositorio.

| Componente | Versión | URL | SHA-256 |
|---|---|---|---|
| lv2 | 1.18.10 | `https://github.com/lv2/lv2/archive/refs/tags/v1.18.10.tar.gz` | `250a9a213551795f7f11ea44ae1013a1a9ee2dbb910dc2616a954797bd0e272f` |
| zix | 0.6.2 | `https://github.com/drobilla/zix/archive/refs/tags/v0.6.2.tar.gz` | `755932ca14023de8822d0cede2442e2850c43b74382f645bf3bd8065454c0e47` |
| serd | 0.32.10 | `https://github.com/drobilla/serd/archive/refs/tags/v0.32.10.tar.gz` | `3d754863c4910205f126aa031a409b678ee0cd51fe2b5b3b9b9eb7fdfebab74d` |
| sord | 0.16.20 | `https://github.com/drobilla/sord/archive/refs/tags/v0.16.20.tar.gz` | `700922a39c3b6323ca13d2f03e523fc0a2eed94ae0b4bcee84d4e0faeb95ca7e` |
| sratom | 0.6.14 | `https://github.com/drobilla/sratom/archive/refs/tags/v0.6.14.tar.gz` | `d597c61a6b51380ba9f0f77fd7bc66854779c8c0edb8e0b495858875ebabd59d` |
| lilv | 0.28.0 | `https://github.com/drobilla/lilv/archive/refs/tags/v0.28.0.tar.gz` | `8bfff546b92a8b8528327cb5cf47b5a57028319bae3b16fd6fdc1aebb1fa39b6` |

Dependencias transitivas (leídas en cada `meson.build`):

```
lv2   → (sin dependencias; solo cabeceras y .ttl)
zix   → threads
serd  → libm
sord  → zix-0 >= 0.4.0, serd-0 >= 0.30.10, libm
sratom→ lv2, serd-0, sord-0, libm
lilv  → zix-0 >= 0.6.0, serd-0 >= 0.30.10, sord-0 >= 0.16.20,
        lv2 >= 1.18.2, sratom-0 >= 0.6.10, libm, libdl
```

**Serd debe ser 0.32.0 o superior.** El `meson.build` de lilv 0.28.0 pide 0.30.10, pero
`src/load_skimmer.h` y `src/syntax_skimmer.h` usan el atributo `SERD_UNSPECIFIED`, que serd solo
define desde 0.32.0. Con serd 0.30.16 la compilación de lilv falla con
`expected ';', ',' or ')' before 'handle'` y `liblilv-0.a` no se genera. Por eso se fija 0.32.10.

Las versiones elegidas cumplen todas esas restricciones. Las librerías se compilan **estáticas**
(`--default-library static`) y con `-fPIC`.

## 3. Licencias

| Proyecto | Licencia | Compatible con GPLv3 |
|---|---|---|
| lv2, lilv, serd, sord, sratom, zix | ISC (algunos archivos 0BSD) | Sí |
| Sonicmoon | GPLv3 | — |

Los avisos están en `app/src/main/cpp/lv2/licenses/THIRD_PARTY_NOTICES.md`. No se copió código de
AAP-LV2 (MIT), GuitarRackCraft (GPLv3), Opiqo Kitty/Multi ni NNAGA: solo se usaron como referencia
de estructura, como quedó anotado en `docs/AUDIO_LV2_OBOE_AUDIT.md`.

## 4. Estructura de directorios

```
app/src/main/cpp/lv2/
├── CMakeLists.txt                 proyecto CMake independiente (no lo incluye la app)
├── dependencies/
│   ├── versions.env               versiones, URL y SHA-256
│   ├── build-deps.sh              descarga + verifica + compila con Meson
│   └── README.md
├── host/
│   ├── lv2_host.h                 API pública en C
│   ├── lv2_internal.h             estructuras internas
│   ├── lv2_log.h                  log Android / stderr
│   ├── lv2_host.c                 mundo, bundles, descubrimiento, instanciación
│   ├── lv2_ports.c                metadatos de puertos
│   ├── lv2_instance.c             ciclo de vida y proceso
│   ├── lv2_urid.c                 URID map/unmap
│   └── lv2_features.c             features de LV2
├── runtime/
│   ├── lv2_chain.h / .c           cadena segura para tiempo real
│   └── lv2_buffers.h / .c         buffers preasignados
├── plugins/gain/
│   ├── gain.c                     plugin (ganancia estéreo + bypass)
│   ├── manifest.ttl               manifest LV2
│   └── gain.ttl                   metadatos y puertos
├── tests/
│   ├── test_lv2_host.c            61 comprobaciones nativas
│   └── check_sources.py           comprobaciones estáticas (sin compilador)
└── licenses/
    └── THIRD_PARTY_NOTICES.md
```

## 5. Targets CMake

Proyecto `sonicmoon_lv2`, separado del `CMakeLists.txt` de la app. Opciones:

| Opción | Defecto | Efecto |
|---|---|---|
| `SONICMOON_ENABLE_LV2` | `OFF` | Si está `OFF`, el proyecto no compila nada. |
| `SONICMOON_LV2_DEPS_PREFIX` | vacío | Prefijo con `include/` y `lib/` de las dependencias. |
| `SONICMOON_LV2_BUILD_TESTS` | `ON` | Pruebas nativas (solo escritorio). |
| `SONICMOON_LV2_BUILD_GAIN_PLUGIN` | `ON` | Plugin de prueba y bundle. |
| `SONICMOON_LV2_API_LEVEL` | `29` | Nivel mínimo de API de Android. |

Targets:

| Target | Tipo | Contenido |
|---|---|---|
| `sonicmoon_lv2_host` | estático | `host/*.c` + lilv/sord/sratom/serd/zix |
| `sonicmoon_lv2_runtime` | estático | `runtime/*.c`, enlaza con el host |
| `sonicmoon_lv2_gain` | módulo | `plugins/gain/gain.c` → `gain.so` (sin prefijo `lib`) |
| `sonicmoon_lv2_tests` | ejecutable | pruebas nativas, solo si no es Android |

El ABI se limita a `arm64-v8a`: con cualquier otro `ANDROID_ABI`, CMake falla con un mensaje
explícito. La app **no** añade este subdirectorio a su build, así que otras ABI no se ven afectadas.

El bundle se prepara automáticamente al compilar el plugin:

```
build/lv2-android/bundle/sonicmoon-gain.lv2/
├── manifest.ttl
├── gain.ttl
└── gain.so
```

## 6. Requisitos de Android NDK

- NDK del runner de GitHub Actions (`ANDROID_NDK_LATEST_HOME`). No se fija `ndkVersion` en Gradle
  porque esta etapa no compila el módulo desde Gradle.
- CMake ≥ 3.22.1 y Ninja.
- Toolchain: `$NDK/build/cmake/android.toolchain.cmake`.
- `-DANDROID_ABI=arm64-v8a`, `-DANDROID_PLATFORM=android-29` (minSdk de Sonicmoon).
- El cross file de Meson lo genera `build-deps.sh` a partir de `$ANDROID_NDK_HOME`.
- Meson ≥ 1.4 y Ninja se instalan con pip en el workflow.

## 7. Rutas de bundles

Lilv abre `manifest.ttl` y `dlopen()` el `.so` con rutas POSIX reales: los bundles **deben existir
como ficheros** en el sistema de archivos. En la app, el plan es:

1. Copiar los bundles desde `assets/` a `context.filesDir/lv2/<bundle>.lv2/` al primer arranque
   (o al actualizar), comprobando un `version` en el nombre.
2. Llamar `sonicmoon_lv2_host_add_bundle_path(filesDir/lv2)` y después
   `sonicmoon_lv2_host_scan()`.
3. Nunca escanear ni cargar desde el hilo de audio.

`LV2_PATH` no se usa. Un bundle sin `manifest.ttl`, con un `lv2:binary` distinto del `.so` real o
para otra ABI simplemente no aparece en la lista.

En esta etapa esa copia desde `assets/` **no está implementada**: solo existe el bundle de prueba
que prepara CMake.

## 8. Funcionamiento del descubrimiento

1. `sonicmoon_lv2_host_new()` crea el `LilvWorld` y el mapa URID.
2. `sonicmoon_lv2_host_add_bundle_path()` guarda hasta 8 rutas privadas.
3. `sonicmoon_lv2_host_scan()`:
   - comprueba que cada ruta es un directorio (si no, avisa y sigue);
   - `lilv_world_load_bundle()` por cada ruta;
   - `lilv_world_load_specifications()` y `lilv_world_load_plugin_classes()` en modo tolerante
     (si faltan los `.ttl` de LV2 no rompe nada);
   - recorre `lilv_world_get_all_plugins()` y rellena `sonicmoon_lv2_plugin_info`:
     URI, nombre, autor, ruta del bundle, puertos (índice, símbolo, nombre, tipo, rango, defecto,
     `integer`, `toggled`) y si es un efecto estéreo.
   - Límites: 64 plugins y 32 puertos por plugin; lo que sobra se avisa y se ignora.
4. `sonicmoon_lv2_host_instantiate()` encuentra el plugin por URI, exige el perfil estéreo,
   instancia con `urid:map` y `buf-size:boundedBlockLength`, conecta los controles a celdas propias
   (valor inicial = `lv2:default`) y prepara buffers si el plugin declara `inPlaceBroken`.
5. `sonicmoon_lv2_instance_run()` reconecta los cuatro puertos de audio al bloque recibido y llama
   `run()`. No asigna memoria, no abre ficheros y no toma locks.
6. `sonicmoon_lv2_instance_free()` desactiva y libera la instancia.

Errores: cada función devuelve `sonicmoon_lv2_status` y hay `sonicmoon_lv2_status_string()`. Un
plugin roto no bloquea la reproducción: la cadena simplemente no procesa (devuelve el error y el
llamador deja pasar el audio seco).

## 9. Plugin de prueba (Gain)

URI: `https://sonicmoon.dev/lv2/gain`.

| Puerto | Índice | Tipo | Rango |
|---|---|---|---|
| `input_l` | 0 | audio entrada | — |
| `input_r` | 1 | audio entrada | — |
| `output_l` | 2 | audio salida | — |
| `output_r` | 3 | audio salida | — |
| `gain` | 4 | control entrada | 0.0 … 4.0, defecto 1.0 |
| `bypass` | 5 | control entrada `toggled` | 0.0 … 1.0, defecto 0.0 |

`bypass > 0.5` pasa la señal seca sin aplicar la ganancia. `gain` no se suaviza (no hay rampas):
es un plugin de prueba, no un efecto de producción.

Pruebas nativas (`tests/test_lv2_host.c`), 61 comprobaciones:

- el directorio del bundle existe y el escaneo encuentra exactamente un plugin;
- URI, nombre, perfil estéreo, 2 entradas y 2 salidas;
- puertos `gain` (índice 4, 0…4, defecto 1) y `bypass` (`toggled`);
- `run` antes de `activate` se rechaza; bloque mayor que el negociado se rechaza;
- ganancia 1.0 es transparente; 0.5 escala ambas vías; `bypass` pasa la señal seca;
- lectura y escritura de controles; símbolo desconocido se rechaza;
- cadena: se añade la instancia, procesa, el bypass de la cadena es transparente y se vacía;
- 20 ciclos de cargar/procesar/liberar.

## 10. Workflows de GitHub Actions

Archivo nuevo: `.github/workflows/lv2-android-build.yml`. No modifica `.github/workflows/build.yml`
y no crea releases ni APK de producción.

Disparadores: `workflow_dispatch` (manual) y `push` a `feat/lv2-host-preparation` /
`feat/lv2-host-android` cuando cambian `app/src/main/cpp/lv2/**` o el propio workflow.

| Job | Qué hace | Artefacto |
|---|---|---|
| `static-checks` | `bash -n`, `check_sources.py`, validación YAML | — (falla rápido) |
| `lv2-deps` | Descarga, verifica y compila las 6 dependencias para `arm64-v8a` con Meson + NDK | `lv2-deps-arm64-v8a-<sha>` (include/ + lib/) |
| `lv2-module` | CMake + Ninja para Android, compila host, runtime y `gain.so`; inspecciona el `.so` con `llvm-readelf` y `llvm-nm` | `sonicmoon-lv2-arm64-v8a-api29-<sha>` (bundle, `.a`, logs) |
| `lv2-native-tests` | Compila las dependencias para x86_64 y ejecuta `ctest` | `sonicmoon-lv2-tests-x86_64-<sha>` |
| `android-app` | `assembleRootlessFullPreview` para comprobar que la app sigue compilando | `sonicmoon-Rootless-preview-arm64-v8a-<sha>` (APK arm64 y universal) |

Detalles:

- Caché de descargas con clave `hashFiles(versions.env)`.
- Caché de Gradle con `gradle/actions/setup-gradle`.
- Los jobs están separados para que se vea si falla una dependencia, el host o la app.
- La compilación de la app es opcional desde el diálogo manual (`build_android_app`).
- Los nombres de artefacto incluyen ABI, variante y commit.

## 11. Cómo ejecutar la compilación manualmente

En GitHub: **Actions → "LV2 host (Android ARM64)" → Run workflow**, rama
`feat/lv2-host-preparation`. Entradas:

- `api_level`: por defecto `29`.
- `build_android_app`: por defecto activado. Desactívalo si solo quieres el módulo LV2.

Enlace directo:

```
https://github.com/FabiangSs/Sonicmoon/actions/workflows/lv2-android-build.yml
```

Equivalente local (solo si tienes NDK, Meson y Ninja), sin compilar la app:

```bash
app/src/main/cpp/lv2/dependencies/build-deps.sh --android --abi arm64-v8a --api-level 29 \
  --out "$PWD/build/lv2-deps-arm64-v8a"

cmake -S app/src/main/cpp/lv2 -B build/lv2-android -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 \
  -DSONICMOON_ENABLE_LV2=ON \
  -DSONICMOON_LV2_DEPS_PREFIX="$PWD/build/lv2-deps-arm64-v8a"

cmake --build build/lv2-android
```

Pruebas nativas en un PC Linux (es lo que hace el job `lv2-native-tests`):

```bash
app/src/main/cpp/lv2/dependencies/build-deps.sh --native --out "$PWD/build/lv2-deps-native"
cmake -S app/src/main/cpp/lv2 -B build/lv2-native -G Ninja \
  -DSONICMOON_ENABLE_LV2=ON -DSONICMOON_LV2_DEPS_PREFIX="$PWD/build/lv2-deps-native"
cmake --build build/lv2-native
ctest --test-dir build/lv2-native --output-on-failure
```

## 12. Cómo descargar los artefactos

1. Abre la ejecución del workflow.
2. Al final de la página, en **Artifacts**, descarga:
   - `sonicmoon-lv2-arm64-v8a-api29-<sha>`: `bundle/sonicmoon-gain.lv2/` (`manifest.ttl`,
     `gain.ttl`, `gain.so`), `libsonicmoon_lv2_host.a`, `libsonicmoon_lv2_runtime.a` y los logs de
     `llvm-readelf` / `llvm-nm`.
   - `sonicmoon-lv2-tests-x86_64-<sha>`: los mismos binarios para escritorio y el log de `ctest`.
   - `sonicmoon-Rootless-preview-arm64-v8a-<sha>`: APK arm64-v8a y universal de la app.
   - `lv2-deps-...-logs` si algo falló en las dependencias.
3. Cada artefacto caduca según la configuración del repositorio (por defecto 90 días).

Los `.so` y `.a` no se publican en el repositorio: se generan solo en Actions.

## 13. Limitaciones pendientes

1. **El host no está conectado a `JamesDSPProcess()`.** No hay llamada desde el motor, ni JNI, ni
   preferencias, ni UI. Esta etapa es infraestructura aislada.
2. **No hay copia de bundles desde `assets/` a `filesDir`.** Los bundles tienen que existir ya en
   disco para que el descubrimiento funcione.
3. **Solo `arm64-v8a`.** Otras ABI no compilan el módulo y CMake falla con un mensaje explícito.
4. **Solo efectos estéreo.** Sin MIDI, instrumentos, `worker`, `state`, `options` ni UI de plugin.
5. **Sin suavizado de parámetros.** Un cambio de control puede producir un salto de ganancia.
6. **Sin prueba en dispositivo.** Ni latencia, ni CPU, ni estabilidad de la cadena en un teléfono.
7. **Sin ruta root.** LV2 solo tiene sentido en la ruta rootless; la ruta root necesitaría el APK
   de plugin y no tiene stream propio.
8. **Sin integración en `app/build.gradle.kts`.** El módulo no añade argumentos de CMake a la app.
9. **`lv2.ttl` no se empaqueta todavía.** `lilv_world_load_specifications()` trabaja en modo
   tolerante; conviene copiar los `.ttl` de LV2 junto al bundle cuando se conecte la UI.
10. **Rendimiento sin medir.** El coste de lilv en el hilo de control y el de la cadena en el hilo
    de audio solo se conocerán tras medir en el dispositivo.

## 14. Próxima etapa sugerida

1. Ejecutar el workflow y confirmar `lv2-native-tests` y `lv2-module` en verde.
2. Añadir JNI (`Lv2HostJni.cpp`), copia de bundles desde `assets/`, preferencias y pantalla de
   administración; cargar y descargar siempre en el hilo de control.
3. Instrumentar la ruta de audio actual (frecuencia real, bloque real, underruns, prioridad) antes
   de conectar el host.
4. Conectar el host a `JamesDSPProcess()` detrás de `SONICMOON_LV2_INSERT` y un gate de ABI, con
   el limitador siempre al final.

## 15. Correcciones de entrega y ejecución manual

- Un push a esta rama ejecuta únicamente `static-checks`; no inicia compilaciones nativas ni Gradle.
- Para compilar dependencias, host ARM64 y pruebas nativas, ejecutar manualmente el workflow con **Actions → LV2 host (Android ARM64) → Run workflow**.
- La opción `build_android_app` queda desactivada por defecto. Actívala únicamente si también quieres generar el APK Rootless Preview.
- El prefijo de Lilv usa la ruta Meson `include/lilv-0/lilv/lilv.h`; el workflow comprueba esa ubicación.
- La función `fetch_package` emite los mensajes y el resultado de SHA-256 por stderr para que la sustitución de comandos capture exclusivamente la ruta del directorio fuente. Esto evita que Meson reciba un argumento de ruta contaminado por logs.
- Ninguna de estas correcciones equivale a una compilación verificada. La validación de dependencias, CMake, pruebas nativas y APK sigue pendiente de una ejecución de GitHub Actions.


## 16. Integración en la aplicación Rootless

La rama de preparación ahora incorpora una primera integración de extremo a extremo para ARM64:

- El CMake principal agrega el subproyecto LV2 únicamente cuando recibe `SONICMOON_LV2_DEPS_PREFIX` y el ABI es `arm64-v8a`.
- El puente nativo `sonicmoon_lv2_bridge.c` conecta Lilv con `JamesDSPProcess()`.
- El punto de procesamiento está después de LiveProg y antes de Crossfeed y del limitador de salida.
- El puente publica instancias ya creadas desde el hilo de control; el hilo de audio solo ejecuta `sonicmoon_lv2_instance_run()`. El intercambio usa un contador de lectores para retirar la instancia anterior fuera del audio.
- El host actual activa un plugin estéreo a la vez. El soporte de cadenas múltiples y automatización de controles queda para una iteración posterior.
- JNI expone descubrimiento, carga, consulta y descarga.
- En Ajustes aparece **LV2 plug-ins** en las compilaciones Rootless.
- El importador acepta ZIP de bundles LV2, extrae a `filesDir/lv2`, limita tamaño y número de entradas, y rechaza rutas ZIP inseguras.
- La selección se guarda y se restaura cuando el servicio Rootless vuelve a iniciarse. Si el servicio está activo, el cambio se envía mediante broadcast local.
- La ruta root/enhanced no está integrada.

### Uso

1. Construir el APK Rootless ARM64 desde este workflow con `build_android_app=true`.
2. Abrir Sonicmoon → Ajustes → **LV2 plug-ins**.
3. Importar un ZIP que contenga el directorio del bundle `.lv2`, con `manifest.ttl` y el binario Android ARM64 del plugin.
4. Seleccionar el plugin detectado.
5. Iniciar o reiniciar la sesión Rootless si el servicio no estaba activo al seleccionar el plugin.

### Estado de validación

La integración está implementada en código, pero aún no debe considerarse verificada en ejecución. La confirmación requiere que GitHub Actions compile ARM64 y que el plugin se pruebe en un dispositivo real. El primer objetivo de prueba es el bundle Gain incluido como artefacto de la tarea LV2, importado como ZIP.


**Current UI limitation:** this first integration imports, discovers, activates and unloads one stereo LV2 plugin at a time. It exposes generic numeric and toggle control widgets, but does not yet provide multi-plugin chains, MIDI/event ports, state save/restore, or automation.
