# Changelog

All notable changes to this project are documented here. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added
- A playback volume slider and a Mute button. They affect only the speakers, not the DSP input.
- Seeking: click or drag the progress bar to move through the current file.
- A view option for the `biDirectionalMedianFiltering` plot: H and P overlaid, or in two stacked plots with linked y axes.
- White-box unit tests and property-based tests for every function in `src/` (GoogleTest 1.18.0 and RapidCheck, vendored in `third_party/`):
  - `build/unit_dsp.exe` covers `src/dsp` and `src/dsp_design`, including `static` functions through shims in `tests/wb/`.
  - `build/unit_app.exe` covers the ring buffer, audio I/O (null audio backend), DSP thread, GUI (headless ImGui with synthetic mouse input) and the Win32 window code.
  - `make test` runs them after `test_dsp.exe`. `make unit` runs only the new binaries.
- `make coverage`: an instrumented build plus a per-function coverage report of `src/` (`scripts/coverage.py`).

### Changed
- LEDs in the live view are drawn as squares.
- The window redraws while it is being resized or maximised, instead of showing stale content.

### Fixed
- Without OpenGL 3 (no GPU driver, or a Remote Desktop session with only OpenGL 1.1), the app aborted on its first frame. It now shows "The GUI needs OpenGL 3.0 or later." and exits.

### Removed
- The live plot of the `automaticGainControl` output.

## [0.1.0] - 2026-12-06

### Added
- A fixed-point HPSS pipeline in `src/dsp`, with these stages:
  - `audioCapture`: hop framing.
  - `compute1DSpectrum`: Q15 Hann window, block-float Q15 FFT, integer magnitude.
  - `logStage`: logarithmic band compression.
  - `biDirectionalMedianFiltering`: causal harmonic and percussive medians.
  - `automaticGainControl`: log2, a shared peak tracker, mapping to [a, b].
  - LED rendering with **Policy A**: harmonic on the left, percussive on the right, mirrored with bass at the centre.
- Configure-time table design in `src/dsp_design`, the only DSP code that may use float.
- A hardware-fidelity build rule for `src/dsp`:
  - The float keywords are poisoned.
  - The code is compiled with `-mgeneral-regs-only` and `-funsigned-char`.
  - A symbol check rejects any soft-float or libm reference.
- A Win32/OpenGL3 GUI (Dear ImGui and ImPlot, dark theme) with:
  - every stage parameter, and on/off tickboxes for logStage and AGC;
  - an LED policy dropdown and an LED count setting;
  - live plots of the median-filter and AGC outputs;
  - a live LED strip.
- Audio input:
  - wav/mp3/flac files streamed in real time, with optional monitor playback and loop. Open them with the button or drag-and-drop.
  - microphone capture with device selection.
  - All input is quantised to INMP441 24-bit q31.
- Headless unit tests in `tests/test_dsp.c`.
- A Makefile and build scripts: `scripts/build.{sh,bat}` and `scripts/clean_build.{sh,bat}`.
- Vendored Dear ImGui 1.93.1, ImPlot 1.1 and miniaudio 0.11.26.
