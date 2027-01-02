# Lyricore Vocal Suite

A professional vocal-processing plugin in two editions that share one DSP core:

* **Desktop**: VST3 / AU / Standalone for Windows, macOS and Linux (JUCE)
* **Akai MPC**: native plugin for the MPC One G2 and other MPCs, built with the official Akai MPC Plugin SDK

Current status: **version 0.9.0, all 10 phases complete** (release report: `Documentation/RELEASE_0.9.0.md`). Built and tested on Linux. The Windows and macOS builds are made by `.github/workflows/build.yml`, which has not run yet. MPC compatibility is claimed only after the on-device test on an MPC One G2.

What it does: Auto Input, clean-up (hum, noise reduction, gate), de-reverb, EQ, dynamic EQ, de-esser, de-harsher, FET and opto compression, saturation, body shaper, vocal rider, parallel bus, delay, reverb, smart ducking, stereo, limiter, pitch correction (key/scale or MIDI-guided on the desktop), formant shift, 10 vocal characters, the Sound Morph Wheel, Tracking and Mix modes, 55 factory presets.

## Install

| Download | Contents |
|---|---|
| `Lyricore-0.9.0-Linux-x64.zip` | `Lyricore.vst3` (copy it to `~/.vst3`) and the standalone app |
| `lyricore-0.9.0-mpc.zip` | MPC hardware (64-bit MPCs; see `Akai_MPC/README.md` and INSTALL.txt) |
| `lyricore-0.9.0-mpc-and-desktop-unsigned.zip` | The MPC build, plus libraries for the MPC desktop software 3.10.2+ on macOS and Windows (unsigned, for testing) |
| `Lyricore-0.9.0-source.zip` | Complete source (AGPL) |
| Windows / macOS VST3, AU, Standalone | Artifacts of a run of `.github/workflows/build.yml` |

## Render a vocal offline

```
build/lyricore_render in.wav out.wav global.inputGain=18 rev.enable=on rev.type=Plate dly.enable=on dly.division=1/8
```

Any parameter id from `Documentation/PARAMETERS.md` can be set as `id=value`.

## Build and test

```
Build_Scripts/build_and_test.sh              # core library, 75 tests, regenerate parameter docs, preset check
Build_Scripts/build_and_test.sh --sanitize   # + ASan/UBSan and TSan runs
Build_Scripts/build_and_test.sh --cross      # + compile shared code for MPC ARM targets (pip install ziglang)
Build_Scripts/build_and_test.sh --desktop    # + JUCE VST3/Standalone, plugin tests, VST3 host check, pluginval (PLUGINVAL=...)
MPC_SDK=/path/to/mpc-sdk Akai_MPC/build_mpc.sh --desktop --package   # MPC edition (see Akai_MPC/README.md)
```

Windows (Visual Studio 2022) and macOS (Xcode) build the desktop edition with the same CMake commands:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DLYRICORE_BUILD_DESKTOP=ON
cmake --build build --config Release --target Lyricore_VST3 Lyricore_Standalone   # + Lyricore_AU on macOS
```

Requirements: CMake 3.22+, a C++17 compiler (GCC 9+, Clang 10+, MSVC 2019+). The desktop edition downloads JUCE 9.0.7 (or `-DLYRICORE_JUCE_DIR=...`); on Linux it needs the JUCE packages listed in `.github/workflows/build.yml`.

## Support Lyricore

Lyricore is free. If it helps your music, you can support its development at
**[buymeacoffee.com/gcda3rd](https://buymeacoffee.com/gcda3rd)**. Donations are optional and never unlock
anything: every feature stays free for everyone.

## Licence and donations

Lyricore is free and open-source software under the **GNU Affero General Public License v3.0 or later** (`LICENSE`). The desktop edition is built on JUCE under its AGPLv3 option, so no JUCE licence fee or revenue limit applies.

* Anyone may use, study, modify and share Lyricore. Anyone who distributes a binary (including a modified one) must also offer the complete corresponding source under the same licence.
* Donations are welcome and allowed. The licence places no limit on them.
* Tune Sound "Best" uses the WORLD vocoder by Masanori Morise (modified BSD licence, `Shared_DSP/third_party/world/LICENSE.txt`), which must ship with its licence text.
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
| `Documentation/RELEASE_0.9.0.md` | Release report: what was tested, on what, and what is still open |
