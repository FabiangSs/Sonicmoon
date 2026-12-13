# Manual: how to write and compile EEL scripts in Sonicmoon

This manual shows how to write a LiveProg script (EEL2) with the new
extensions, how to test it, and how to build the app with it.

Sonicmoon uses the EEL2 interpreter that ships with libjamesdsp. The parser,
the slider support and the extension functions live in
`app/src/main/cpp/libjamesdsp/jni/jamesdsp/jdsp/Effects/liveprogWrapper.c`.
The compatibility table is in [eel2-jsfx-compat.md](eel2-jsfx-compat.md).

## 1. Where a script lives

- Put the file in `app/src/main/assets/Liveprog/` to ship it with the app.
- Or import it on the phone: **Settings → LiveProg → select file**.
- Or edit it in the app: **LiveProg → Edit**. The app compiles again when you
  save.

The app shows the compiler result as a snackbar. A broken script shows
`LiveProg compile fail` and the reason text (see section 8).

## 2. Structure of a script

A script is plain text with section headers. Each header starts a section and
must be alone on its line.

```
desc: My effect
// free comment lines are allowed above the sections

@init
  ...code that runs once...
@slider
  ...code that runs after a slider change...
@block
  ...code that runs once per block...
@sample
  ...code that runs once per sample...
```

Rules:

| Section | Required | When it runs |
|---|---|---|
| `@init` | no | once, at load, before the other sections |
| `@slider` | no | once after load, and again at the next block after a slider or sample-rate change |
| `@block` | no | once per audio block, before the sample loop |
| `@sample` | **yes** | once per sample |
| `@serialize` | no | ignored, the text is dropped |
| `@gfx` | no | ignored, the text is dropped |

An unknown `@name` header is ignored, together with its text. Old scripts with
only `@init` and `@sample` work as before.

Do not leave a section with only comments: it counts as a syntax error. If you
do not need `@block`, remove the header. To keep a block that does nothing, put
one real statement in it (for example `lastBlock = samplesblock;`).

The extension library (section 6) is added in front of `@init`. All sections
can call its functions. Do not define a function with the same name: you get a
compile error.

## 3. Variables the host provides

| Name | Meaning |
|---|---|
| `spl0`, `spl1` | left and right sample. Write the output here in `@sample`. |
| `srate` | sample rate in Hz. Updated when the engine changes rate. |
| `samplesblock` | number of samples in this block. Valid in `@block`. |
| `slider1` ... `slider8` | the eight slider values |
| `reg00` ... `reg99` | shared registers, free to use; 0 on every compile |

The app applies the slider values and sets `srate` before it runs `@slider`.
Use `@slider` to recalculate coefficients, not `@sample`.

## 4. Sliders

Declare a slider with a JSFX style line. Put it above the sections or in
`@init`; the parser removes it from the code:

```
slider1:0.5<0,1>Mix
slider2:-6<-24,12>Gain (dB)
```

- The number after `slider` is the index. Valid range: 1 to 8. A line with a
  higher number is dropped: the app shows no control for it and the script
  reads 0.
- The value after `:` is the default. It is applied at load.
- `<min,max>` is the range. A third number is the step: `<0,1,0.01>`.
- The text after `>` is the label.
- The app lists the declared sliders in **LiveProg** → **Parameters**. The
  label is the title and the range is the slider range.
- A change writes the new value into the script text and sends it to the
  engine. The audio thread applies it at the next block and runs `@slider`.
  The script is not compiled again and `@init` does not run, so the audio does
  not cut.
- A value stays when the script compiles again, if the default in the text did
  not change. If you change the default, the new default wins.
- The host keeps every value inside the declared range.
- A script never runs on the UI thread. The UI only stores the value.
- A full reload (`ACTION_SERVICE_RELOAD_LIVEPROG`) only happens on a code
  change, on a script reload and on a sample-rate change.

Example:

```
slider1:0<-24,24>Gain (dB)

@init
gainLin = 1;

@slider
gainLin = db2lin(slider1);

@sample
spl0 *= gainLin;
spl1 *= gainLin;
```

## 5. Host API for sliders (C)

The app and other hosts change sliders with these functions
(`jdsp_header.h`):

```c
LiveProgSetSlider(jdsp, 1, 0.5f);  /* queue a new value, applied at the next block */
float v = LiveProgGetSlider(jdsp, 1);

float min, max;
const char *label;
if (LiveProgGetSliderInfo(jdsp, 1, &min, &max, &label))
    /* the script declares slider1 */;

LiveProgNotifySampleRate(jdsp);    /* call after a sample-rate change; reruns @slider */
```

`LiveProgSetSlider` only stores the value and bumps an atomic counter. No EEL
code runs on the caller thread. The audio thread compares the counter with the
last one it applied, copies the values and runs `@slider` once per block. A
value that arrives during that block is applied in the next one, so a fast
drag never loses an update and never compiles anything.

The Android app uses this path for every declared slider. The plugin (root)
flavor sends the same call as effect command `12002` (index, value).

`LiveProgGetSliderInfo` returns 1 while the script declares that slider. When
the declaration has no range, it gives 0 and 1.

## 6. Extension functions

These functions exist in every script:

| Function | Meaning |
|---|---|
| `safe_tanh(x)` | soft clip, no overshoot, cheap |
| `adaa(x)` | soft clip with half-sample interpolation, less aliasing |
| `smooth_param(cur, target, ms)` | one-pole smoothing of a parameter, in milliseconds |
| `denorm_guard(x)` | maps tiny values to 0, stops denormal CPU spikes |
| `lerp(a, b, t)` | linear interpolation |
| `db2lin(db)`, `lin2db(x)` | level conversion |
| `true_peak(x)` | 4x true-peak estimate from the last four samples |
| `onepole_lp(state, x, hz)` | one-pole low pass; keep the state in your own variable |

Notes:

- `adaa` and `true_peak` keep hidden state (`_adaa_x`, `_tp0`...`_tp3`). One
  instance per script. Do not use them in two places with different signals.
- `onepole_lp` needs a variable for the state, because the state is passed by
  value:
  ```
  @init
  lpState = 0;
  @sample
  spl0 = onepole_lp(lpState, spl0, 800);
  ```
  EEL passes numbers, so this works only when you assign the result back to the
  same variable, as above.

Example with smoothing and soft clip:

```
slider1:0<-24,24>Drive (dB)

@init
drive = 0;
@slider
drive = db2lin(slider1);
@sample
spl0 = safe_tanh(spl0 * drive);
spl1 = safe_tanh(spl1 * drive);
```

## 7. Memory and FFT

These are part of the interpreter and already work:

- memory blocks: `x[i]`, `x[i] = v`
- `memcpy`, `memset`
- `fft`, `ifft`, `fft_real`, `ifft_real`, `fft_permute`, `fft_ipermute`

Example: a 64-sample delay line.

```
@init
buf = 0;              /* first free memory slot */
pos = 0;
@sample
tmp = buf[pos];
buf[pos] = spl0;
spl0 = tmp;
pos = (pos + 1) % 64;
```

## 8. Compile errors

`LiveProgStringParser` returns a code. The app shows the matching text:

| Code | Text | Cause |
|---|---|---|
| 1 | No syntax errors detected | OK |
| 0 | @init section not found | the script was empty |
| -1 | Syntax error at @init section | bad syntax in `@init` or in the library call |
| -2 | @sample section not found | no `@sample` section |
| -3 | Syntax error at @sample section | bad syntax in `@sample` |
| -4 | Syntax error at @block section | bad syntax in `@block` |
| -5 | Syntax error at @slider section | bad syntax in `@slider` |

Common causes:

- A missing `;` at the end of a statement.
- A function used before it is defined. Put functions in `@init`.
- A name that is already a host function (`safe_tanh` and so on).
- A function with local variables must use this form:
  `function f(x) local(a b) ( ... );`
- `@sample` is missing, or the header has a typo.
- An empty section, or a section with only comments.

EEL2 has no `if`/`else` keywords in this dialect. Use `cond ? (a) : (b);`.

## 9. Limits

Not implemented yet:

- `@serialize` (state saving), `@gfx` (drawing), `midi_*`.
- More than 8 sliders. The engine has `LIVEPROG_SLIDERS` = 8, and the app
  parser stops at 8 too, so the two cannot disagree.

Other points:

- `reg00`...`reg99` work as shared registers. They start at 0 on every
  compile.
- The slider UI exists in the app. The C API is in section 5.

- A script that returns NaN or inf does not kill the audio: the host sets that
  sample to 0.
- One script runs at a time.
- Keep `@sample` short. It runs once per sample, per channel pair.

## 10. Test before you build

The CI job checks every preset in `assets/Liveprog`:

```
python3 - <<'PY'
import pathlib, re, sys
root = pathlib.Path('app/src/main/assets/Liveprog')
bad = []
for p in sorted(root.rglob('*.eel')):
    text = p.read_text(encoding='utf-8', errors='replace')
    heads = [m.group(1) for m in re.finditer(r'^\s*@(\w+)', text, re.M)]
    if 'init' not in heads:
        bad.append(f'{p}: missing @init')
    if 'sample' not in heads:
        bad.append(f'{p}: missing @sample')
    unknown = sorted(set(heads) - {'init', 'slider', 'block', 'sample', 'serialize', 'gfx'})
    if unknown:
        bad.append(f'{p}: unknown section {unknown}')
print('\n'.join(bad) if bad else 'LiveProg presets OK')
sys.exit(1 if bad else 0)
PY
```

This script only checks the section headers. To check the syntax, load the
script in the app and look at the snackbar. The compile also runs on the phone,
so a syntax error never breaks the build.

## 11. Build the app

The workflow is `.github/workflows/build.yml`. It runs on every push:

1. Push the script and the code to a branch.
2. Open the **Actions** tab of the repository.
3. Open the run for your branch. The job is **Build app**.
4. When it is green, download the APK from **Artifacts**
   (`RootlessJamesDSP-arm64-v8a-preview_apk` for most phones).
5. Install it and test the script on the device.

Local builds need the Android SDK and the NDK. This VM does not build the APK.

## 12. Full example

A stereo gain with drive, smoothing and a DC blocker.

```
desc: Gain and drive
slider1:0<-24,24>Gain (dB)
slider2:1<1,10>Drive

@init
gain = 1;
drive = 1;
dcL = 0;
dcR = 0;
dcX_L = 0;
dcX_R = 0;

@slider
gain = db2lin(slider1);
drive = slider2;

@block
lastBlock = samplesblock;

@sample
spl0 = safe_tanh(spl0 * gain * drive);
spl1 = safe_tanh(spl1 * gain * drive);
dcL = spl0 - dcX_L + 0.995 * dcL;
dcX_L = spl0;
dcR = spl1 - dcX_R + 0.995 * dcR;
dcX_R = spl1;
spl0 = dcL;
spl1 = dcR;
```
