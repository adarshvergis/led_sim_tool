# LED Sim Tool (`ledsimtool`)

A desktop simulator for designing the music-processing algorithm of a music-reactive LED strip, before it runs on the hardware. It streams audio from a file or a microphone through the same fixed-point HPSS (harmonic/percussive separation) pipeline the firmware will use, and shows each stage's output and the LEDs live.

**Target hardware**
- WS2812B strip, 60 LEDs, 1 m
- Seeed Studio XIAO ESP32-C3 (RISC-V RV32IMC, **no FPU**, 400 KB SRAM)
- INMP441 I2S MEMS microphone (single channel, 24-bit)

## Build

Requirements: MSYS2 UCRT64 gcc/g++ (tested with 13.2) and `mingw32-make`. Everything else is vendored in `third_party/`.

| Script | What it does |
|---|---|
| `scripts/build.sh` / `scripts\build.bat` | Incremental build, then run the unit tests |
| `scripts/clean_build.sh` / `scripts\clean_build.bat` | Delete `build/`, then the same as above |

Both scripts accept make targets, for example `scripts/build.sh all` (no tests) or `scripts/build.sh test`. The `.bat` files put `C:\msys64\ucrt64\bin` and `C:\msys64\usr\bin` on PATH, because the Makefile needs `sh`, `nm` and coreutils.

Outputs:
- `build/ledsimtool.exe`: the simulator. It is statically linked and runs without MSYS2.
- `build/test_dsp.exe`: the original headless DSP tests (plain C).
- `build/unit_dsp.exe`, `build/unit_app.exe`: white-box unit tests and property-based tests (see [Tests](#tests)).

## Tests

`make test` (or `scripts/build.sh`) runs all three test binaries. `make unit` runs only the two GoogleTest binaries.

| Binary | Covers | Frameworks |
|---|---|---|
| `test_dsp.exe` | the DSP pipeline end to end, against double-precision references | none (plain C) |
| `unit_dsp.exe` | every function in `src/dsp` and `src/dsp_design`, including `static` ones | GoogleTest, RapidCheck |
| `unit_app.exe` | every function in `src/app`: ring buffer, audio I/O, DSP thread, GUI, window | GoogleTest, RapidCheck |

Every function has example-based unit tests and RapidCheck properties: model-based (against a reference implementation or a simple model), metamorphic (for example, doubling the input doubles the spectrum) and invariant checks.

White-box access:
- **C `static` functions:** a shim in `tests/wb/` `#include`s the `.c` file, renames its public symbols with macros so that they do not clash with the real object, and exports `wb_*` wrappers.
- **C++ private members:** each class names one `friend` access struct (`tests/support/access.h`, `app_access.h`).
- **File-local C++ functions:** the test `#include`s the `.cpp` file (`gui.cpp`, `main.cpp`).

The app tests need no hardware. Audio devices use miniaudio's null backend, and ImGui runs headless: its test-engine hooks report each widget's position, and the tests click and drag with synthetic mouse events (`tests/support/imgui_harness.*`). The `WinMain` smoke test opens the real window for about a second. On a machine without OpenGL 3 (as in a Remote Desktop session), it checks the error path instead: a message box appears briefly and is dismissed automatically. The three other tests that render through OpenGL are skipped there.

RapidCheck runs 100 cases per property with a random seed. A failure prints an `RC_PARAMS="reproduce=..."` line to replay it. For a longer run, set for example `RC_PARAMS="max_success=2000"`.

`make coverage` builds instrumented copies in `build/cov`, runs them, and prints `scripts/coverage.py`'s per-file line and function coverage of `src/`. It fails if a function in `src/` never ran.

## Usage

Run `build/ledsimtool.exe`.

- **Audio input**
  - **File**: click *Open...* or drag a wav/mp3/flac file onto the window.
    - The file is decoded to mono, resampled to the selected sample rate and streamed **in real time**: the audio device clock paces it, exactly like a microphone.
    - Click or drag the progress bar to seek through the file. *Loop* restarts it at the end; without *Loop*, silence follows the end of the file.
    - *Mute* and the *Volume* slider control only the speakers. The DSP always gets the full-level signal, so the LEDs react the same at any volume.
  - **Microphone**: choose a capture device and press *Start*.
- **Parameters**: the left panel holds every stage parameter. A change is applied at the next frame boundary and resets the pipeline state. Changing the sample rate restarts the audio stream; a file keeps its position.
- **Plot**
  - It shows the `biDirectionalMedianFiltering` output, H and P, as linear magnitudes on a log axis.
  - *Overlay* draws both in one plot. *Separate* draws H and P in two stacked plots whose y axes are linked.
  - Hovering shows the band's frequency range and values. Double-click a plot to fit its axes.
- **LED strip**
  - The LEDs are drawn as squares (like the 5050 WS2812B package) in one line, in the colours the firmware would send.
  - LED duty is linear light, so it is shown sRGB-encoded: a dim LED looks as bright on the monitor as it would on the real strip.
- **Status line**
  - Frame rate, DSP time per frame (host CPU, not the C3), ring-buffer fill and overruns.
  - A non-zero overrun count means the settings cannot run in real time.

## Pipeline

```
INMP441 / file -> [audioCapture] -> [compute1DSpectrum] -> [logStage]* -> [biDirectionalMedianFiltering]
                -> [automaticGainControl]* -> [LED render: policy] -> RGB[n]        (* = can be switched off)
```

| Stage | Input | Output | Parameters (default) |
|---|---|---|---|
| `audioCapture` (`src/dsp/audio_capture.c`) | q31 stream (24-bit left-aligned, low byte 0) | frame of N q31 samples, every M samples | fs 2/4/8/16/32 kHz (16k); N 64-2048 (512); overlap 0-100 % (50 %) |
| `compute1DSpectrum` (`src/dsp/spectrum.c`, `fft_q15.c`) | N x q31 | (N/2+1) x uint32 linear magnitude | none |
| `logStage` (`src/dsp/log_bands.c`) | (N/2+1) x uint32 | K x uint32 | K 4/8/16/24/32/48 (24); on/off (on) |
| `biDirectionalMedianFiltering` (`src/dsp/hpss_median.c`) | K x uint32 | H, P: K x uint32 each | Lt 2-15 (9); Lf 2-15 (5) |
| `automaticGainControl` (`src/dsp/agc.c`) | H, P | Hn, Pn: K x int16 Q12, within [a, b] | a -5..0 (0); b 0..5 (1), step 0.1; on/off (on) |
| LED render (`src/dsp/led_render.c`) | Hn, Pn | n x {u8 r, g, b} | policy (A); LED count 2-300 (60) |

### Stage details

**audioCapture**
- M = max(1, round(N * (100 - overlap) / 100)). At 100 % overlap M is clamped to 1, so a frame is emitted for every sample.
- The first frame is emitted once N samples have arrived.

**compute1DSpectrum**
1. **Block normalisation:** the frame is normalised into Q15 using its peak's leading zeros (block exponent s).
2. **Window:** multiply by a Q15 Hann window.
3. **FFT:** radix-2 DIT Q15 FFT. Before each butterfly stage the data is scaled down only when it could overflow, and the FFT exponent e is tracked.
4. **Magnitude:** `isqrt(re^2 + im^2)`, rescaled to |X[k]|/N in q31 units.
   - The scale is the same for every N: a full-scale sine reads about 2^29 in its bin (Hann coherent gain 0.5 x one-sided 0.5).
   - Phase is discarded.
- **Accuracy:** 66-73 dB SNR against a double-precision DFT for N = 64-2048, measured by the unit tests.

**logStage**
- Band edges are geometric in bin index from bin 1 to bin N/2; DC is skipped.
- Each band is the mean of its bins, and covers at least one bin. When K is larger than the number of distinct low bins, neighbouring bands share a bin.
- **Off:** the linear bins pass straight through, and K = N/2+1.

**biDirectionalMedianFiltering**
- H[b] is the median of band b over the last Lt frames. While fewer than Lt frames have arrived, the frames so far are used.
- P[b] is the median over Lf neighbouring bands of the current frame, centred on b. The window shrinks at the edges.
- An even count gives the floor mean of the two middle values.
- Insertion sort is used, since there are at most 15 values.

**automaticGainControl**

On:
- Takes `log2` (Q16) of H and P.
- One peak tracker is shared by H and P, so their relative strength is kept. It attacks instantly and releases at **6 dB/s**. The peak never drops below a gate at **-60 dB** relative to a full-scale sine, so silence is not boosted into noise.
- The window [peak - **36 dB**, peak] is mapped linearly to [a, b] and clamped.
- These constants are `AGC_*` in `src/dsp/pipeline.h`.

Off:
- Linear pass-through with no log and no gain: `a + (b - a) * min(x, FS) / FS`, where FS is a full-scale sine.
- Real signals are much smaller than FS, so the LEDs are dim; this shows what the AGC contributes.

**LED render.** Policies are entries of `led_policies[]` in `src/dsp/led_render.c`; adding an entry adds it to the dropdown.

**Policy A**
- **Layout:** the left half shows harmonic and the right half percussive, mirrored at the centre: bass is in the middle and high frequencies are at both ends.
  ```
  LED 0 .................. n/2-1 | n/2 .................. n-1
  [ H: high freq ...... bass ]  |  [ P: bass ...... high freq ]
    hue = band position         |    warm white
  ```
- **Brightness:** `(x - a) / (b - a)`, then a gamma-2.2 LUT.
- **Colour:** the harmonic hue runs from 0 deg (bass, red) to 270 deg (top band, violet). Percussive is warm white (255, 180, 110).
- **Band lookup:** LEDs between band positions interpolate linearly (Q8 fraction).

## Hardware fidelity

- **No float in the per-frame path.** `src/dsp/` is integer-only, and the build enforces it in two ways:
  1. `-DDSP_NO_FLOAT` poisons the `float`/`double` keywords, so using them is a compile error.
  2. A symbol check runs after compiling. `build/dsp_nofloat.ok` fails the build if a DSP object references any soft-float helper (`__mulsf3`, `__floatsidf`, ...), libm, or anything outside `src/dsp` except `memcpy`/`memmove`/`memset`.
  - `src/dsp` is also compiled with `-mgeneral-regs-only`. On x86 this turns any float that slips through into soft-float library calls, as on the C3.
- **Configure-time code may use float.** `src/dsp_design/pipeline_configure.c` builds the window, twiddle, band, AGC and gamma tables when a parameter changes, like the firmware's `configure()` functions. On the C3 this runs once, in soft-float.
- **Types match the C3.**
  - Only fixed-width integers are used: `int16_t`/`int32_t`/`uint32_t`, with `int64_t`/`uint64_t` for accumulators. RV32 handles 64-bit values with register pairs.
  - `sizeof(int) == sizeof(long) == 4` is asserted.
  - `-funsigned-char` matches RISC-V `char`.
- **Mic model.** Every input sample is truncated to 24 bits, left-aligned in 32 (`pipeline_mic_quantise`), which is what the INMP441 delivers over I2S.
- **No heap per frame.** All state is in one `pipeline_t` with arrays sized for the maxima.

### Memory footprint

`sizeof(pipeline_t)` = **116,280 bytes** at the maximum limits (N = 2048, logStage off with K = 1025, Lt = 15). The largest parts are:

| Buffer | Size |
|---|---|
| Median history, 15 x 1025 x 4 B | 61.5 KB |
| FFT work buffer + window + twiddles | 16 KB |
| Capture ring + frame copy | 16 KB |

A firmware build sized for its own settings is much smaller. For example, N = 512 with logStage on and K <= 48 needs under 20 KB, well within the C3's 400 KB SRAM.

## Repository layout

```
src/dsp/          per-frame DSP, integer only (portable C11, the code to port to the firmware)
src/dsp_design/   configure-time table design (float allowed)
src/app/          Win32/OpenGL/ImGui GUI, miniaudio I/O, ring buffer, DSP thread (C++17)
tests/            test_dsp.c, plus unit/ (GoogleTest + RapidCheck suites), wb/ (white-box shims), support/
scripts/          build / clean build (.sh and .bat), coverage.py
third_party/      Dear ImGui 1.93.1, ImPlot 1.1, miniaudio 0.11.26; GoogleTest 1.18.0, RapidCheck (tests only; see VERSIONS.md)
note.txt          original requirements
```

## Assumptions and known limits

- **100 % overlap.** It gives M = 0, so M is clamped to 1. A frame per sample at high fs and large N may not keep up in real time; watch the overruns counter.
- **Sample rates.** The microphone is opened at the selected rate, and miniaudio resamples if the device cannot run at that rate natively (for example 2 kHz).
- **One-LED half.** With one LED per half (LED count 2), that LED shows the bass band.
- **Plot x-axis.** It shows the band index, or the bin index when logStage is off. Hover over a plot for frequencies.

## Third-party licences

| Library | Version | Licence |
|---|---|---|
| Dear ImGui | 1.93.1 | MIT |
| ImPlot | 1.1 | MIT |
| miniaudio | 0.11.26 | public domain / MIT-0 |
| GoogleTest (tests only) | 1.18.0 | BSD-3-Clause |
| RapidCheck (tests only) | commit 2c3c436 | BSD-2-Clause |

The licence texts are in each `third_party/` folder.
