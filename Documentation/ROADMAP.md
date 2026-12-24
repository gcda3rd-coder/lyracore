# Lyricore Vocal Suite — Roadmap and Requirement Coverage

Phases follow Section 16 of the master specification and run in order. Each phase ends with a report in `PHASE_REPORTS.md`.

| Phase | Scope | Status |
|---|---|---|
| 1 | Research and architecture | **Complete** |
| 2 | Core DSP: EQ, dynamic EQ, de-esser, FET, opto, saturation, body, parallel, delay, reverb, smart ducking, stereo, limiter, engine + gain staging | **Complete** |
| 3 | Intelligent processing: automatic input level, noise reduction, hum, gate, de-reverb, de-harsher, rider | **Complete** |
| 4 | Pitch engine, formant, vocal characters, Sound Morph Wheel | **Complete** |
| 5 | 50+ factory presets (one version each, owner's decision 2026-12-19) | **Complete** (55) |
| 6 | Desktop interface (JUCE) | **Complete** |
| 7 | MPC interface (SDK skins, Q-Links) | **Complete** (hardware test pending) |
| 8 | Tracking and Mix modes (final latency/CPU tuning) | **Complete** (MPC latency re-read needs hardware) |
| 9 | Platform builds: Windows, macOS, MPC ARM | **Complete**: Linux VST3, MPC ARM and MPC desktop libraries built here; Windows/macOS VST3 via `.github/workflows/build.yml` (not run: not pushed) |
| 10 | Testing, optimisation, release | **Complete**: 0.9.0 (`RELEASE_0.9.0.md`); Windows/macOS run and MPC on-device test still open |

## Requirement coverage by spec section

"Defined" = parameters, ranges and design fixed and tested at the definition level; the audio code is not built yet.

| Section | Requirement | Status |
|---|---|---|
| 1, 2 | Two separate editions sharing core DSP | Architecture done; shared code C++17 and cross-compiles for MPC ARM |
| 3 | 17-stage configurable chain | Defined (order, enables, Chain Order); DSP Phase 2–4 |
| 4 | Pitch correction + 10 characters | **Built and tested** (Phase 4) |
| 5 | Rider, NR, de-reverb, de-harsher, body, smart ducking | **Built and tested** (Phases 2–3), plus Auto Input |
| 6 | EQ, dynamic EQ, dual de-esser, FET, opto, serial/parallel | Defined; filters + Butterworth slopes built and tested; rest Phase 2 |
| 7 | Saturation family | Defined; oversampler built and tested; shapers Phase 2 |
| 8 | Delay, reverb (7 types), stereo | Defined; DSP Phase 2 |
| 9 | Sound Morph Wheel | **Built and tested** (Phase 4) |
| 10 | Tracking / Mix modes | **Built and measured** (Phase 8): latency per preset and mode documented; 12 ms Tracking target not met with pitch on (PSOLA limit) |
| 11 | 50+ presets (Augmented versions dropped at the owner's request) | **Built and tested** (55, Phase 5) |
| 12 | Producer UI, advanced pages, MPC touch UI | **Built and tested**: desktop (Phase 6), MPC 17 touch pages + Q-Links (Phase 7) |
| 13 | Meters, clip detection, GR meters, gain-matched bypass | Meters **built and tested**; gain match designed (Phase 2) |
| 14 | Modular C++, RT safety, smoothing, denormals, SR changes, oversampling, licences | Utilities **built and tested**; DEPENDENCIES.md written; project licensed AGPL-3.0-or-later |
| 15 | MPC optimisation | MPC edition built, validated, CPU measured per preset (Phase 7); on-device test pending |
| 17 | Project structure | Done |
| 18 | Quality rules | Enforced in tests where testable (e.g. no RT allocation, MPC text limits) |
