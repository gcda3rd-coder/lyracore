# Lyricore Vocal Suite

A professional vocal-processing plugin in two editions that share one DSP core:

* **Desktop**: VST3 / AU / Standalone for Windows and macOS (JUCE)
* **Akai MPC**: native plugin for the MPC One G2 and other MPCs, built with the official Akai MPC Plugin SDK

Current status: **Phase 3 of 10 complete.** The processing engine and its modules work (Auto Input, cleanup with hum removal / noise reduction / gate, de-reverb, EQ, dynamic EQ, de-esser, de-harsher, FET and opto compression, saturation, body shaper, vocal rider, parallel bus, delay, reverb, smart ducking, stereo, limiter) and can be used offline with `lyricore_render`. Pitch correction, the Morph Wheel, presets and the plugin interfaces come in later phases. See `Documentation/PHASE_REPORTS.md`.

## Render a vocal offline

```
build/lyricore_render in.wav out.wav global.inputGain=18 rev.enable=on rev.type=Plate dly.enable=on dly.division=1/8
```

Any parameter id from `Documentation/PARAMETERS.md` can be set as `id=value`.

## Build and test (Linux or macOS)

```
Build_Scripts/build_and_test.sh              # build, 21 unit tests, regenerate parameter docs
Build_Scripts/build_and_test.sh --sanitize   # + ASan/UBSan and TSan runs
Build_Scripts/build_and_test.sh --cross      # + compile shared code for MPC ARM targets (pip install ziglang)
```

Requirements: CMake 3.22+, a C++17 compiler (GCC 9+, Clang 10+, MSVC 2019+).

## Licence and donations

Lyricore is free and open-source software under the **GNU Affero General Public License v3.0 or later** (`LICENSE`). The desktop edition is built on JUCE under its AGPLv3 option, so no JUCE licence fee or revenue limit applies.

* Anyone may use, study, modify and share Lyricore. Anyone who distributes a binary (including a modified one) must also offer the complete corresponding source under the same licence.
* Donations are welcome and allowed. The licence places no limit on them.
* The licence covers the code, not the name. "Lyricore" can be protected separately as a trademark.

## Documentation

| File | Contents |
|---|---|
| `Documentation/ARCHITECTURE.md` | Design of both editions, signal chain, threading, morph engine, modes, presets, tests |
| `Documentation/MPC_PLATFORM.md` | MPC SDK facts, MPC One G2 target, desktop vs MPC feature matrix |
| `Documentation/PARAMETERS.md` | Every parameter (generated) |
| `Documentation/DEPENDENCIES.md` | Third-party code and licences |
| `Documentation/ROADMAP.md` | Phases and requirement coverage |
| `Documentation/PHASE_REPORTS.md` | Report at the end of each phase |
