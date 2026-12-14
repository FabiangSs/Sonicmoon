# Android LV2 host — implementation plan

## Decision

Use LV2 as Sonicmoon's first external plugin format. Keep EEL2 as the native scripting/effect engine and keep the convolver and current Android audio route unchanged.

## Verified baseline

- Base branch: `feat/eel2-extended`.
- Native build uses Android Gradle + CMake 3.22.1 + NDK.
- Main native shared library is `jamesdsp`, compiled from the existing JamesDSP C sources.
- The project already has EEL2/LiveProg and convolution processing.
- Android ABI filters currently include armeabi-v7a, arm64-v8a, x86 and x86_64.

## Proposed architecture

```
Existing Android audio input/capture
              |
       Sonicmoon audio engine
          /          \
        EEL2        LV2 host
          \          /
       Native chain coordinator
                 |
          Existing convolver
                 |
          Existing output route
```

LV2 is a plugin ABI, not a global Android audio-routing mechanism. This host only processes audio already delivered to Sonicmoon's engine. Global capture/routing remains a separate concern.

## Dependency strategy

- LV2 headers/specification: vendor a pinned LV2 release.
- Lilv: use for plugin discovery, metadata, instantiation and lifecycle, after verifying Android/NDK build compatibility.
- Serd and Sord: include only if required by the selected Lilv configuration.
- Avoid bringing in desktop GTK/Qt plugin UIs or unrelated desktop dependencies.
- Build the first target for arm64-v8a. Keep LV2 optional for other ABIs until verified.
- Record exact upstream versions, licenses and source hashes before adding vendored code.

## First proof of concept

1. Build a minimal LV2 host library with CMake for Android arm64-v8a.
2. Build a tiny in-repository LV2 gain plugin as an Android shared library.
3. Discover the plugin from app-private storage using an explicit LV2 bundle path.
4. Instantiate it as a stereo audio effect at the engine's existing sample rate and block size.
5. Process preallocated float buffers; expose one gain control and bypass.
6. Add a native test harness and CI build before integrating the host into the production audio callback.

## Real-time constraints

- Never scan bundles, parse metadata, load libraries, allocate memory, lock mutexes, perform file I/O or update UI from the audio callback.
- Scan, load, instantiate, activate, deactivate and unload on a control thread.
- Preallocate audio buffers and parameter/event queues.
- Use a safe immutable instance handoff when changing the active chain.
- Define behavior for plugin failure, silence, bypass, channel mismatch and unsupported sample formats.
- Do not silently resample or change the engine sample rate. Pass the negotiated engine rate to the plugin.
- Start with one stereo effect instance; defer MIDI, instruments, plugin GUIs and advanced LV2 features.

## Acceptance tests

- Android ARM64 CI build succeeds.
- The test host discovers and loads the bundled gain plugin.
- Unity gain and bypass are bit-transparent within expected floating-point behavior.
- Gain parameter changes work without callback allocation or blocking.
- Correct stereo channel order.
- Repeated load/unload and extended playback do not cause clicks, crashes or unbounded memory growth.
- CPU and memory use are measured on a low-end Android device before enabling the feature by default.

## Scope boundary

This work adds an LV2 host inside Sonicmoon. It does not make every Android app's audio available to the host, and it does not make desktop Linux LV2 binaries automatically compatible: plugins must be built for Android and the matching ABI.
