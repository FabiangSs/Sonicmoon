# Android VST3 host — implementation plan

## Goal

Add a native VST 3 **effect host** to Sonicmoon, initially for Android ARM64, and connect it to the existing native DSP path without replacing EEL2, the convolver, or the current audio backend.

## Verified project baseline

- Working base: `feat/eel2-extended` at `c6ff7ad908438b80e41de8dc48f32e0532659dd0`.
- Native build: Android Gradle Plugin + CMake 3.22.1 + NDK.
- Main native target: `jamesdsp`, currently compiled from the vendored JamesDSP C sources.
- Existing processing includes EEL2/LiveProg and the convolver.
- ABI filters currently include `armeabi-v7a`, `arm64-v8a`, `x86`, and `x86_64`.

## Important compatibility boundary

The official Steinberg VST 3 SDK currently documents Windows, macOS, iOS and Linux platforms; Android is not listed as an officially supported host platform. Android support must therefore be treated as a custom NDK port and validated experimentally.

A desktop VST3 binary is **not** an Android plugin. A plugin must be built for Android/NDK and the matching ABI (initial target: `arm64-v8a`), and it must not depend on unavailable desktop APIs or runtimes. Initial support will be limited to headless audio-effect plugins; plugin GUIs, instruments/MIDI, sandboxing and broad third-party compatibility are explicitly out of scope for the first proof of concept.

## Proposed architecture

```
Android global-audio capture / existing input
                 |
          Sonicmoon audio callback
                 |
       Native DSP chain coordinator
          |                 |
       EEL2            VST3 Host
          |          (VST3 component)
          |          (audio processor)
          |          (controller/parameters)
          +                 +
                 |
          Existing convolver
                 |
          Existing output path
```

The VST3 host is a separate C++ library/target. It must not be coupled to EEL2 internals. A small stable C ABI/JNI-facing facade will expose plugin discovery, load/unload, activation, parameter access, bypass and processing.

## Proof-of-concept milestones

1. **SDK/toolchain smoke test**
   - Pin a known VST3 SDK revision under `third_party/vst3sdk` (submodule or reproducibly fetched source).
   - Exclude VSTGUI and desktop-only host examples from the Android build.
   - Compile the minimum VST3 interfaces and host support with the Android NDK for `arm64-v8a`.
   - Keep other ABIs building unchanged; VST3 can be disabled for them initially.

2. **Headless host**
   - Load one Android-built VST3 module from app-private storage.
   - Resolve the VST3 module entry/factory and enumerate audio-effect classes.
   - Instantiate component/controller, negotiate stereo audio buses, configure sample rate/block size, activate and process.
   - Expose parameter metadata/current values and bypass.
   - Start with one plugin instance and one stereo input/output bus.

3. **Audio-engine integration**
   - Preallocate all buffers and event/parameter queues outside the real-time callback.
   - No file I/O, allocation, locks, plugin scanning, UI calls or blocking work in the audio callback.
   - Process bounded blocks; handle silence, bypass, plugin failure and latency reporting.
   - Never let a plugin change the engine's sample rate. The engine's negotiated rate is passed to the plugin.

4. **Android UI and lifecycle**
   - Plugin browser, load/unload and parameter controls on a non-audio thread.
   - Persist plugin identity and parameter state.
   - Defer editor UI until the headless host is stable.

5. **Validation**
   - Test a tiny self-built VST3 gain plugin compiled for Android ARM64 before trying third-party plugins.
   - Verify bit-transparent bypass, unity gain, channel order, no clicks on load/unload, bounded CPU/RAM, and long-duration playback.
   - Build and run the Android ARM64 debug variant in CI.

## Real-time safety rules

- Plugin scan/load/instantiate/deactivate/destroy only on a control thread.
- Use immutable processing snapshots or a safe handoff when swapping instances.
- Preallocate audio buffers to the maximum supported block size.
- Never call plugin UI code from the audio thread.
- Catch and contain host-side errors where possible; a native plugin crash may still terminate the process.
- Report plugin latency and compensate in the chain only after the basic host is proven.

## Licensing

The repository is GPL-3.0. The current Steinberg VST3 SDK (3.8.x) is MIT-licensed; retain its copyright and license notices when vendoring or redistributing it. Re-check the exact SDK revision's license before pinning it. The VST trademark/logo is separate from the code license.

## First deliverable

A CI-built ARM64 native smoke test plus a minimal host that loads and runs a self-built Android VST3 gain plugin. No promise of compatibility with ordinary Windows/macOS VST3 plugins.
