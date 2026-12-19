# Lyricore Vocal Suite — Phase Reports

## Phase 1 — Research and architecture (complete, 2026-12-19)

### Completed
* Studied the official Akai MPC Plugin SDK v1.2 and the MPC One G2 specifications. Findings and the desktop/MPC feature matrix are in `MPC_PLATFORM.md`.
* Architecture for both editions: layering, full signal chain with an algorithm for every stage, threading and real-time rules, morph engine design, gain staging, Tracking/Mix design, preset format, test strategy (`ARCHITECTURE.md`).
* **Shared parameter definition:** 176 parameters across 22 groups in one X-macro table, generating the enum, ranges, display text, a JSON export and `PARAMETERS.md`.
* **Lock-free `ParameterState`** for host/UI thread → audio thread.
* **Core audio utilities:** decibel helpers; denormal protection (x86, ARM64, ARMv7); linear, gain (dB-linear) and one-pole smoothers; zero-delay-feedback SVF with 8 filter types; Butterworth cascades 12–48 dB/oct; 2x/4x polyphase half-band oversampler with exact integer latency; level meter (peak, hold, RMS, latching clip) and gain-reduction meter.
* Dependency and licence register (`DEPENDENCIES.md`); roadmap with requirement coverage (`ROADMAP.md`).

### Files created
```
CMakeLists.txt  README.md  Build_Scripts/build_and_test.sh
Shared_Parameters/include/lyricore/params/{ParamTypes.h, ParamChoices.h, Params.def, ParamDefs.h, ParameterState.h}
Shared_Parameters/src/ParamMath.cpp
Shared_Parameters/generated/parameters.json            (generated)
Shared_DSP/include/lyricore/dsp/{Decibels.h, Denormals.h, Smoothing.h, Svf.h, Oversampler.h, Meters.h}
Shared_DSP/src/Oversampler.cpp
Tools/param_export.cpp
Tests/{TestHarness.h, TestMain.cpp, test_params.cpp, test_dsp_utils.cpp, test_oversampler.cpp}
Documentation/{ARCHITECTURE.md, MPC_PLATFORM.md, DEPENDENCIES.md, ROADMAP.md, PHASE_REPORTS.md, PARAMETERS.md (generated)}
README.md in each folder that is filled by a later phase
```

### What compiled
* Linux x86-64, GCC 13.3, Release, `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wdouble-promotion`: **no warnings**.
* Cross-compiled with Zig/Clang for `aarch64-linux-gnu` (MPC One G2 / 64-bit MPCs) and `arm-linux-gnueabihf` (32-bit MPCs): **no warnings**. Generated assembly checked: the flush-to-zero code emits `mrs/msr FPCR` (ARM64) and `vmrs/vmsr FPSCR` (ARMv7).
* Not yet compiled: Windows (MSVC) and macOS (Apple Clang). The code uses only standard C++17 plus guarded intrinsics; first build on those in Phase 6.

### What was tested (21 tests, 0 failures; ASan+UBSan clean; TSan clean)
| Area | Result |
|---|---|
| Parameter table | Unique ids/names, valid ranges and defaults, names ≤ 12 chars, value text ≤ 8 chars across the whole range, parameter 0 harmless |
| Conversions | 0–1 ↔ value round trip for every parameter; log midpoint = geometric mean; skew centre = 0.5; non-finite input → default |
| Text | Format → parse round trip for every parameter within half a display step; units (k, s, us), choice names, 1-based choice numbers |
| Thread safety | 200,000 concurrent writes vs audio-thread reads: no out-of-range values, final value never lost, no races under TSan; no allocation on the audio-thread side |
| Smoothing | Linear ramp exact length, monotonic, lands on target; gain ramp dB-linear (halfway point within 0.05 dB of −12 dB on a −24 → 0 dB ramp); no jump on sample-rate change |
| Denormals | Hardware flush active; IIR decay reaches exact zero |
| Filters | Bell/shelf gain within 0.1–0.35 dB at 44.1/48/96 kHz; Butterworth −3.01 dB at the corner and the exact theoretical value one octave out for 12/24/36/48 dB/oct; stable under per-sample sweeping of a +18 dB, Q 8 bell |
| Oversampler | Integer latency verified by impulse (2x: 15 / 47 samples; 4x: 20 / 57 samples, LowLatency / HighQuality); linear phase; passband ±0.1 dB to 15 kHz (LowLatency), ±0.05 dB to 19 kHz (HighQuality); image rejection 92 dB / 111 dB; hard-clip alias at 9.1 kHz drops from −37.8 dBFS (no oversampling) to below −170 dBFS (4x); no allocation while processing; odd block sizes (1, 2, 7, 33…) |
| Meters | Sine peak and RMS within 0.1 dB; 0 dBFS counted as clip; 20 dB/s fall; 1.5 s hold; GR recovery 30 dB/s |

### Remaining problems / open decisions
1. ~~JUCE licence~~ **Resolved 2026-12-19:** the project is open source under AGPL-3.0-or-later; JUCE is used under its AGPLv3 option. `LICENSE`, `AUTHORS` and SPDX headers added.
2. **MPC latency on mode switch** (Phase 8, needs hardware): if the MPC host does not re-read latency, the MPC edition keeps one fixed (Tracking) latency.
3. **64-bit-only MPC build or also 32-bit** (Phase 7).
4. **Real vocal test material** is needed before presets can be signed off (Phase 5). The owner needs to supply dry rap, sung and spoken recordings with usage rights.
5. Windows/macOS compilers not yet exercised (Phase 6).
6. The working name "Lyricore" needs a trademark search before release.

### Next step: Phase 2, core DSP
Build the engine (`VocalChain`, block processing, parameter smoothing hookup, crossfaded enables, chain order, latency compensation, gain-matched bypass), then modules in this order, each with response, null, click and CPU tests: subtractive EQ → dynamic EQ → dual de-esser → FET → opto (serial/parallel) → saturation (oversampled) → body shaper → parallel bus → delay → reverb → stereo → output limiter.

## Phase 2 — Core DSP (complete, 2026-12-19)

### Completed
* **Engine** (`Shared_DSP/.../engine`): control-rate parameter smoothing (32-sample blocks, per-sample gain ramps); module slots with crossfaded enables and click-free discrete changes; constant latency whether a module is on or off; four chain orders plus Custom; latency-aligned Dry/Wet; gain-matched bypass (K-weighted loudness, 3 s window); click-free global transitions (flush-based, about 25 ms) for mode, oversampling and chain order; meters (input, output, FET, opto, de-esser, limiter).
* **Modules:** subtractive EQ (HPF/LPF 12–48 dB/oct, 4 bands); 2-band dynamic EQ; dual-band de-esser with listen; FET and optical compressors (two-stage opto release) with serial/parallel routing and per-compressor mix; saturation (6 types, 1x/2x/4x oversampling, harmonics, tone, adaptive auto gain); body shaper (8 macros incl. upward-compression Density); parallel crush bus; tempo-synced delay (slap/stereo/ping-pong, filters and wow in the loop); 8-line FDN reverb (7 types, early reflections, modulation, shimmer); smart FX ducking; stereo stage (width, mono-safe spread, centre lock, mono-below, M/S gains, mono check); look-ahead limiter with 4x true-peak detection in Mix mode.
* **`lyricore_render`** offline renderer (WAV in/out, any parameter by id, level and gain-reduction report).
* **User manual** started as a shareable doc, structured as a tutorial-video script.

### Files created or changed
```
Shared_DSP/include/lyricore/dsp/{DelayLine.h, Dynamics.h}                 (new)
Shared_DSP/include/lyricore/engine/{Module.h, Engine.h}, src/engine/Engine.cpp   (new)
Shared_DSP/include/lyricore/modules/{EqModules.h, DynamicsModules.h, FxModules.h}  (new)
Shared_DSP/src/modules/{EqModules.cpp, DynamicsModules.cpp, FxModules.cpp}  (new)
Tools/render.cpp (new); Tests/{TestSignals.h, test_modules.cpp, test_engine.cpp} (new)
Shared_DSP/include/lyricore/dsp/{Smoothing.h, Svf.h, Denormals.h, Meters.h}  (explicit conversions)
Params.def (de-esser listen help text), CMakeLists.txt, build script, docs
```

### What compiled
* Linux x86-64, GCC 13.3, strict warnings: no warnings. ARM64 and ARMv7 cross-compiles of all shared code with `-Werror`: clean.

### What was tested (46 tests, 0 failures; ASan + UBSan clean; TSan clean)
| Area | Result |
|---|---|
| Latency | Reported = measured in all 4 mode/oversampling cases: Mix 132 samples (3.0 ms), Mix 4x 142, Tracking 23 (0.5 ms), Tracking 2x 38; correct after a live mode switch |
| Transparency | Neutral chain nulls against the latency-aligned input (bit-exact) |
| Dry/Wet | 50% mix flat within 0.01 dB from 1 to 16 kHz (no comb filtering) |
| Bypass | Gain Match on: +0.03 dB level change; off: −5.97 dB (expected −6) |
| Clicks | 24 switches (types, slopes, ratios, routing, modes, oversampling, chain order, enables, bypass) with a running tone: none above the signal's own roughness |
| Real-time safety | 10 s of random automation of every parameter with random block sizes 1–512: no heap allocation, no non-finite output |
| EQ / dynamic EQ / de-esser | Band gains within 0.15 dB; Butterworth slopes exact; dynamic band acts only above threshold; de-esser −6.3 dB on 7.5 kHz, −0.01 dB on 800 Hz |
| Compressors | FET within 0.2 dB of its static curve; opto two-stage release; serial and parallel routing differ |
| Saturation | All six types hold level within 0.01 dB with auto gain; 4x oversampling lowers the hard-clip alias from −13.5 to −150 dB |
| Delay / reverb | Delay time exact (250.00 ms), tempo sync exact, ping-pong alternates; reverb RT60 1.7–1.8 s for a 2.0 s setting, L/R correlation below 0.1; stable at 12 s decay with full shimmer |
| Ducking / stereo / limiter | Ducked delay 30 dB lower while singing, tail returns between phrases; spread and width leave L+R unchanged (6e-8); limiter: sample peak never above ceiling, true peak −0.88 dBFS for a −1.0 ceiling in Mix |
| CPU | Full chain incl. delay and reverb: 3.6% (Mix) / 2.9% (Tracking) of one x86-64 core at 44.1 kHz, 128-sample blocks |
| Real vocal (owner's 11-min recording) | Whole file rendered at 53x real time, no clipping; default chain + 18 dB input: FET −2.9 dB average, opto −1.0, de-esser −0.8, output peak exactly −1.0 dBFS; peak-to-loudness range 24.6 → 16.0 dB |

### Changes made because of tests
* Delay was one sample long: fixed. Limiter missed inter-sample peaks on bright material: detection moved to 4x with a wider-band first stage.
* Global switches clicked because audio already inside the pipeline joined the new settings: replaced the simple output dip with the flush-based transition.
* Saturation type changes clicked because the module was reset mid-crossfade: modules now keep their state through discrete changes.
* On the real vocal the opto barely engaged: both compressor Amount controls now follow a curve that acts on normal vocal levels (35% = about −19 dB FET threshold, −24 dB opto).

### Remaining problems
1. Parameters for later phases (pitch, formant, noise reduction, de-reverb, de-harsher, rider, morph, Version) exist but do not process audio yet.
2. Reverb RT60 reads about 12% short of the setting (in-loop damping and diffusion); acceptable, to be calibrated with the presets.
3. The owner's recording sits around −40 dBFS; the compressors are calibrated for about −18 dBFS. An automatic input-level stage is the first Phase 3 item.
4. Windows/macOS compilers still untested (Phase 6). Listening tests are the owner's: the build environment cannot play audio.

### Next step: Phase 3, intelligent processing
Automatic input level, vocal rider, noise reduction (gate, hum, broadband, room), de-reverb, de-harsher, each tested on synthetic signals and on the owner's recording.

## Phase 3 — Intelligent processing (complete, 2026-12-19)

### Completed
* **Auto Input** (new parameter `global.autoInput`): measures the active vocal (voice-activity gated, noise floor tracked) and sets input gain toward -18 dBFS RMS; learns in ~5 s of singing, then follows only slow changes; range -20 to +40 dB.
* **Cleanup** slot, first in the chain: hum notches (50/60 Hz + 5 harmonics), STFT noise reduction (minimum-statistics noise floor, decision-directed Wiener gain, frequency/time smoothing for artifact control), room-noise reduction below 1 kHz (Mix only), STFT de-reverb (late-reverberation estimate from the smoothed spectrum 50 ms earlier, Mix only), downward-expander gate. The STFT (1024 points in Mix, 256 in Tracking at 44.1/48 kHz) and its latency exist only while Cleanup or De-Reverb is on; switching them uses the click-free global transition.
* **De-Harsher**: 12 detector bands across focus/2..focus*2; a band is cut only when it rises above its neighbours 1/3 octave away by more than the sensitivity threshold.
* **Vocal Rider** slot after the inserts: activity-gated level riding with range, speed, Hold and Manual modes.
* Engine: 7 re-orderable inserts (De-Harsher added), fixed Cleanup and Rider slots, UI read-outs for Auto Input trim and rider gain.
* User manual updated (new section, controls table, latency table, chain order, video plan).

### Files created or changed
```
Shared_DSP/include/lyricore/dsp/Fft.h, src/Fft.cpp                               (new)
Shared_DSP/include/lyricore/modules/IntelligentModules.h, src/modules/IntelligentModules.cpp   (new)
Tests/test_intelligent.cpp                                                        (new)
Engine.h/.cpp, Params.def (global.autoInput), test_engine.cpp, CMakeLists.txt, docs
.github/workflows/ci.yml, .github/ISSUE_TEMPLATE/bug_report.md, CONTRIBUTING.md   (GitHub preparation)
```

### What compiled
* Linux x86-64 GCC 13.3 strict warnings: clean. ARM64 + ARMv7 cross-compiles with -Werror: clean.

### What was tested (52 tests, 0 failures; ASan + UBSan clean)
| Area | Result |
|---|---|
| Auto Input | Vocals at -50, -36 and -10 dBFS end at -19.1, -16.7, -16.9 dBFS; room noise alone never raises the gain |
| Vocal Rider | 16 dB loud/quiet phrase difference reduced to 2.8 dB (range 12 dB); Manual mode exact |
| Gate | Gaps -81 -> -100 dBFS, phrases +0.01 dB |
| Hum | 60 Hz -69 dB, 180 Hz -100 dB, 1 kHz 0.0 dB |
| Noise reduction | Steady hiss 13.1 dB lower (setting allows 14.4), tone underneath -0.44 dB; latency reported = measured (1161 samples at 48 kHz incl. the rest of the chain) |
| De-Reverb | Reverb tail -11.4 dB, direct sound -0.3 dB |
| De-Harsher | 3.2 kHz resonance -3.7 dB, plain noise 0.00 dB |
| Clicks | 34 switches including Cleanup, De-Reverb, De-Harsher, Rider modes, Auto Input: none |
| Owner's recordings | Track 1 (in -53 dBFS RMS) and Timeline 1 (in -40 dBFS RMS) both out at -20.1 dBFS RMS with no manual gain; no clipping; Track 1 background between phrases -39 -> -47 dBFS; 27x real time with Cleanup on |

### Changes made because of tests
* The STFT reported one hop less latency than it has: fixed (latency = frame length).
* Noise floor was underestimated 2.6x (bias factor), and power subtraction left 9 dB where 14 was set: moved to a decision-directed Wiener gain with a corrected bias.
* De-reverb compared a smoothed spectrum with an unsmoothed one, hiding most of the tail: both now use the same smoothing.
* De-harsher bands were too far apart to see narrow resonances: 6 -> 12 bands, neighbour-based reference.
* Gate detector released too slowly to close in short gaps: 100 -> 15 ms (hold still prevents chatter).

### Remaining problems
1. Listening tests are the owner's. Before/after clips of Track 1 were provided.
2. With Cleanup or De-Reverb on, Mix-mode latency is about 24 ms at 48 kHz: fine with DAW delay compensation; Tracking mode stays near 6 ms.
3. GitHub: the repository exists (gcda3rd-coder/lyricore-vocal-suite) but the Claude GitHub connector has read-only access; uploads are done by the owner (drag and drop) until write access is granted.

### Next step: Phase 4, pitch and morph engine
Pitch detection (MPM), PSOLA correction with formant preservation, key/scale, retune/humanize/transition, natural and robotic modes, the ten vocal characters, formant shifting, then the Sound Morph Wheel engine.
