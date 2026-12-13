# EEL2 / JSFX compatibility in Sonicmoon

Sonicmoon uses the EEL2 interpreter that already ships with libjamesdsp
(`app/src/main/cpp/libjamesdsp/jni/jamesdsp/jdsp/Effects/eel2/`). This document
lists what works today, what was added, and what is still missing. To write and
build your own script, read [eel2-manual.md](eel2-manual.md).

## Sections

| Section | Status | Notes |
|---|---|---|
| `@init` | works | Runs once per load. The extension library is prepended here. |
| `@slider` | works | Runs once after load and again at the next block after a slider change or a sample-rate change. |
| `@block` | works | Runs once per block, before the sample loop. |
| `@sample` | works | Runs once per sample. Required. |
| `@serialize` | ignored | The text is dropped. No state saving yet. |
| `@gfx` | ignored | No UI. |

Old scripts with only `@init` and `@sample` behave exactly as before.

## Variables

| Name | Status |
|---|---|
| `srate` | works, updated on sample-rate change |
| `samplesblock` | works, set before `@block` |
| `spl0`, `spl1` | works |
| `slider1` ... `slider8` | works, see below |
| `reg00` ... `reg99` | works, start at 0 on every compile |

## Slider declarations

JSFX style lines are parsed and removed before compilation:

```
slider1:0.5<0,1>Mix
slider2:-6<-24,12>Gain (dB)
```

The `<min,max>` range, an optional step `<min,max,step>` and the label after
`>` are read too. The app shows one slider per declaration in **LiveProg** →
**Parameters**: the label is the title, the range is the slider range.

A change does two things, and neither of them compiles the script:

1. The new value is written into the script text, so it survives a restart.
2. The value goes to the engine on its own path. The audio thread applies it
   at the next block and runs `@slider`. `@init` does not run and the bytecode
   is not built again, so the audio does not cut.

Rules:

- Only `slider1` to `slider8` are read. A `slider9` line is dropped, so the
  script sees 0 for it, and the app shows no control for it.
- A value stays when the script compiles again, if the declared default did
  not change. A real reload does not reset it to zero.
- The host clamps every value to the declared range.
- The UI thread only stores the value and a counter. No EEL code runs there.
- `ACTION_SERVICE_RELOAD_LIVEPROG` is not used for a slider move. It stays for
  a code change, a script reload and a sample-rate change.
- The C API is `LiveProgSetSlider`, `LiveProgGetSlider` and
  `LiveProgGetSliderInfo`.

## Memory and FFT

Already present in the interpreter, no change needed:

- memory blocks with `x[i]`, `x[i] = v`
- `memcpy`, `memset`
- `fft`, `ifft`, `fft_real`, `ifft_real`, `fft_permute`, `fft_ipermute`

## Extension functions

These are defined in every script by the host (in `@init`), so `@block` and
`@sample` can call them:

| Function | Meaning |
|---|---|
| `safe_tanh(x)` | soft clip, no overshoot |
| `adaa(x)` | soft clip with half-sample interpolation, less aliasing |
| `smooth_param(cur, target, ms)` | one-pole parameter smoothing in milliseconds |
| `denorm_guard(x)` | maps tiny values to 0 |
| `lerp(a, b, t)` | linear interpolation |
| `db2lin(db)`, `lin2db(x)` | level conversion |
| `true_peak(x)` | 4x true-peak estimate from the last four samples |
| `onepole_lp(state, x, hz)` | one-pole low pass with external state |

Notes:

- `adaa` and `true_peak` keep state in hidden globals (`_adaa_x`, `_tp0.._tp3`).
  One instance per script.
- A script that defines a function with the same name gets a compile error.

## Not implemented

- `@serialize` state saving and presets.
- `@gfx` and `gfx_*` drawing functions.
- `midi_*` functions.
