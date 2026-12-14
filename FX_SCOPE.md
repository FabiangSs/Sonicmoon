# Alcance de efectos (convolver + liveprog EEL)

Esta rama deja solo dos modulos de efectos visibles y activos:

- Convolver: carga de IR (.wav/.irs/.flac), modos de convolucion, edicion avanzada y archivos por frecuencia de muestreo.
- Liveprog: scripts .eel, editor, parametros EEL y variables de la VM.

## Se conserva (necesario para que la app funcione)

Captura y sesiones:
- `service/`, `session/`, `receiver/`, `MainActivity`, `MainApplication`
- `interop/JamesDspBaseEngine.kt`, `JamesDspLocalEngine.kt`, `JamesDspRemoteEngine.kt`
- `interop/JamesDspWrapper.kt`, `JdspImpResToolbox.kt`, `PreferenceCache.kt`, `ProcessorMessageHandler.kt`
- `utils/`, `preference/FileLibraryPreference.kt`, `model/preset`, `backup/`, `utils/ProfileManager.kt`

Convolver:
- `res/xml/dsp_convolver_preferences.xml`
- `utils/ConvolverSampleRateFiles.kt`, `utils/AudioSampleRateDetector.kt`
- Metodos `setConvolver*` en los motores y en el wrapper JNI
- `libjamesdsp/jni/jamesdsp/jdsp/Effects/convolver.c` y el toolbox de IR

Liveprog:
- `res/xml/dsp_liveprog_preferences.xml`
- `activity/LiveprogEditorActivity.kt`, `activity/LiveprogParamsActivity.kt`
- `fragment/LiveprogParamsFragment.kt`, `editor/`, `liveprog/`
- Metodos `setLiveprog*` y utilidades de la VM EEL (`enumerateEelVariables`, etc.)

Control de salida (no es un efecto, se conserva):
- `res/xml/dsp_output_control_preferences.xml` (limiter y post-gain)

## Se elimino

- Bass boost, compander, equalizador de 30 bandas, EQ grafico, EQ parametrico,
  DDC/Viper, reverb, stereo wide, crossfeed y vacuum tube.
- Tarjetas en `fragment_dsp.xml` y llamadas en `DspFragment.kt`.
- Su configuracion en `JamesDspBaseEngine` y en los motores local/remoto.
- Pantallas, fragmentos, adaptadores, vistas y preferencias de EQ.
- Selector AutoEq y su cliente HTTP (`api/`), mas el ajuste de URL en Settings.
- Layouts y XML de preferencias de esos efectos.

## Nota sobre el codigo nativo

La libreria `libjamesdsp` sigue compilando el motor completo. Los efectos extra
quedan sin interfaz y el motor Java ya no los activa, por lo que nunca se
configuran ni procesan. Borrarlos del C exige tocar el registro interno de
efectos y no se hizo aqui para no romper el enlace sin poder compilar.
