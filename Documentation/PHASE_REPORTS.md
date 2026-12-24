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

## Phase 4 — Pitch engine, vocal characters, Sound Morph Wheel (complete, 2026-12-19)

### Completed
* **Pitch detection**: McLeod Pitch Method (normalised square difference via FFT), 2048-sample window in Mix,
  1024 in Tracking (scaled for 88.2/96 kHz and above), clarity-gated voiced/unvoiced decision.
* **Pitch correction**: key and 11 scales, retune speed, humanize (keeps vibrato and drift around the
  average pitch), transition, strength, transpose, fine tune, Natural and Robotic modes, note hysteresis,
  MIDI guide (desktop; MPC effects receive no MIDI).
* **Resynthesis**: TD-PSOLA. Analysis marks are aligned to the previous cycle by waveform similarity,
  refined to a fraction of a sample. Formant Keep holds the spectral envelope; switching it off lets
  formants follow the pitch.
* **Formant shift** (-12..+12 semitones, pitch unchanged) by resampling the grains.
* **Ten vocal characters**: Natural, Modern Rap, Melodic Rap, Hard Tune, R&B, Pop, Robotic, Vintage,
  Deep Vocal, Bright Vocal. Choosing one writes its settings into the pitch and formant controls, which
  stay editable; a saved session restores the written values.
* **Sound Morph Wheel**: 12 destinations, 30 degrees apart (Clean, Warm, Thick, Bright, Aggressive,
  Airy, Vintage, Modern, Wide, Intimate, Radio, Hard Tune), depth, intensity, glide (shortest way round),
  8 saved positions. It is a layer over the user's values and never rewrites them. Hard Tune on the wheel
  engages pitch correction even when Pitch Corr is off.
* **Pass-through when not engaged**: with the wheel on but away from Hard Tune, or Formant at 0 st, the
  pitch stage outputs the delayed input unchanged; engaging crossfades over 20 ms.
* `lyricore_render` applies vocal characters the way the interface does.

### Files created or changed
```
Shared_DSP/include/lyricore/modules/PitchModule.h, src/modules/PitchModule.cpp   (new)
Morph_Engine/include/lyricore/morph/MorphEngine.h, src/MorphEngine.cpp           (new)
Tests/test_pitch_morph.cpp                                                        (new, 15 tests)
Engine.h/.cpp, Module.h (pitchEngage), Tools/render.cpp, Build_Scripts/build_and_test.sh, CMakeLists.txt, docs
```

### What compiled
* Linux x86-64 GCC 13 strict warnings: clean. ARM64 + ARMv7 cross-compiles (all shared code including the
  pitch and morph engines) with -Werror: clean.

### What was tested (67 tests, 0 failures; ASan + UBSan clean; TSan clean)
Pitch is measured independently of the plugin's own detector (Goertzel scan and band-passed zero crossings).

| Area | Result |
|---|---|
| Detection | 82-784 Hz voices within 8 cents, clarity > 0.8; noise read as unvoiced |
| Correction | 449 Hz (+35 c) -> +1.6 c; 431 Hz (-36 c) -> -0.1 c; C major: 375 Hz -> 392.00 Hz (G) |
| Strength / transpose | 50%: +35 c -> +18.6 c; +3 st: 440 -> 523.0 Hz (C5 523.25) |
| Retune speed | 60 ms after a note change: speed 0 -> 2 c off, 250 ms -> 32 c off |
| Humanize / Robotic | Input vibrato 78 c: humanize 100% keeps 72 c; Robotic leaves 26 c |
| Formant | +5 st with Keep: centroid 974 -> 967 Hz (held); without Keep -> 1267 Hz; Formant +5 / -5 st -> 1271 / 742 Hz with pitch unchanged |
| Latency | Reported = measured within 1 ms (Tracking 872 vs 880 samples, Mix 1421 vs 1448 at 48 kHz) |
| MIDI guide | Holding A4 while singing A#4 -> 440.25 Hz |
| Characters | All ten in range; Hard Tune instant; choosing Deep Vocal writes its settings |
| Morph Wheel | Wheel on at depth 0 = wheel off (-99 dB difference); every destination moves its parameters the stated way; full sweeps with 90-degree jumps: no clicks; slots store and recall |
| Hard Tune on the wheel | Pitch Corr off, wheel at Hard Tune: 449 Hz -> 440.25 Hz |
| Real-time safety | No allocation while processing with pitch, formant and morph running |
| Owner's recordings | Share of sung moments within 10 c of a note. Track 1: 19% untreated -> Modern Rap 28%, Hard Tune 87% (median 25 c -> 4 c off). Timeline 1: 20% -> Melodic Rap 47%, Hard Tune 73%. Deep Vocal lowers Track 1's spectral centroid 318 -> 252 Hz with the pitch unchanged. No clipping; about 23x faster than real time with pitch on |

### Changes made because of tests
* Marks were snapped to the highest sample in each cycle. A strong harmonic made them flip between two
  peaks, misaligning grains and adding roughness (vibrato measured 3x wider than sung). Marks now follow
  the previous cycle's waveform.
* Whole-sample mark alignment let errors add up (a 431 Hz note came out at 438.5 Hz instead of 440): marks
  are now fractional.
* An "in tune: copy the input" shortcut switched on and off with vibrato and made grain timing jump
  (humanized vibrato came out at 369 c): removed. Exact pass-through is now handled by the wet/dry stage,
  which also made the wheel at depth 0 identical to off.

### Remaining problems
1. Listening tests are the owner's: 16 before/after clips of both recordings are provided.
2. With pitch on, latency is about 30 ms in Mix and 18 ms in Tracking at 48 kHz (the detector needs two
   cycles of the lowest note). Fine with DAW delay compensation; Tracking mode is for monitoring while recording.
3. Natural is deliberately gentle (70% strength, 60% humanize): on fast rap phrasing it changes little. Use
   Modern Rap, Melodic Rap or Hard Tune for audible correction.
4. Strong downward formant shifts on very low voices can shorten grains; heard as slight graininess below
   about -8 st on bass voices.

### Next step: Phase 5, factory presets
50+ presets built from the finished DSP, pitch and morph engines. (Augmented versions were dropped at the owner's request on 2026-12-19; the Version parameter was removed.)

## Phase 5 — Factory presets (complete, 2026-12-19)

### Completed
* **55 factory presets in 11 categories** (Rap 8, Melodic 6, R&B 5, Pop 5, Rock 4, World 4, Voice 6,
  Vintage 4, FX 6, Tracking 3, Basics 4). One version each: Augmented versions were dropped at the owner's
  request, and the `global.version` parameter was removed (176 parameters now).
* **Source of truth:** one JSON file per preset in `Factory_Presets/` (name, category, description, values by
  parameter id, choices by name). `Tools/gen_presets.py` validates every id, range and choice name and compiles
  the library into `FactoryPresets.cpp`, so the MPC edition loads presets from code. The build script and CI
  fail if the compiled table and the JSON disagree.
* **Loading rules:** every setting returns to its default except the session settings (key, scale,
  Tracking/Mix, input gain, Auto Input, noise reduction and de-reverb, range, metering and listen switches);
  a preset that lists one of these sets it anyway. A preset that picks a vocal character gets that
  character's settings for every pitch control it does not list. `presets::matches()` tells the interface
  when settings have been edited since loading.
* **Level-matched:** each preset's output gain was set from measurements on the owner's two recordings with
  Auto Input on. The 52 main presets land within 0.5 dB of each other; Rap Ad-Libs, Rap Doubles and Pop
  Backing Vocals sit 3-4 dB lower by design.
* **Fixed a Phase 4 bug found while building this:** restoring a session re-sent the vocal character,
  which then overwrote the saved pitch settings. Restores and preset loads now set values "quietly", and a
  character writes its settings only when it actually changes.
* `lyricore_render --preset "<name>"` and `--list-presets`.

### Files created or changed
```
Factory_Presets/*.json (55)                                              (new)
Tools/gen_presets.py                                                      (new)
Shared_DSP/include/lyricore/presets/Presets.h, src/presets/Presets.cpp   (new)
Shared_DSP/src/presets/FactoryPresets.cpp                                 (generated)
Tests/test_presets.cpp                                                    (new, 6 tests)
ParameterState.h (quiet restores), Engine.h/.cpp (character only on change), Params.def, ParamChoices.h,
Tools/render.cpp, CMakeLists.txt, Build_Scripts/build_and_test.sh, .github/workflows/ci.yml, docs
```

### What compiled
* Linux x86-64 strict warnings: clean. ARM64 + ARMv7 cross-compiles with -Werror: clean.

### What was tested (73 tests, 0 failures; ASan + UBSan clean; TSan clean)
| Area | Result |
|---|---|
| Library | 55 unique names, 11 categories, every value in range |
| Loading rules | Key, scale, input gain and cleanup kept; other settings reset; Tracking presets switch to Tracking; explicit pitch values beat the character's |
| Session restore | A hand-edited retune speed survives a quiet restore, a re-sent character, and a preset load through the engine |
| Every preset through the full engine | All finite, none over the output ceiling, levels -25.9 to -20.2 dBFS RMS on the test phrase |
| Switching | 23 preset changes during playback: largest sample step 0.007, no allocation on the audio thread |
| Distinct | No two presets load identical settings |
| Owner's recordings | 52 main presets within 0.5 dB loudness of each other (median -22.5 dB gated RMS); 26 demo clips |

### Remaining problems
1. Listening tests are the owner's: 13 presets on both recordings are provided as demo clips.
2. Presets were voiced on synthetic signals and the two recordings provided; they are starting points and
   may need adjusting by ear for other voices and microphones.

### Next step: Phase 6, desktop interface
JUCE VST3 / AU / Standalone wrapper and the full interface (pages, meters, Morph Wheel, preset browser).

## Phase 6 — Desktop interface (complete, 2026-12-20)

Resumed at the owner's request on 2026-12-20 after a pause.

### What was built
* **JUCE desktop edition** (JUCE 9.0.7 under its AGPLv3 option), `Desktop/`. It builds on Linux as VST3 and Standalone; AU is configured for macOS.
* **Processor.**
  * 176 host parameters, backed by the engine's ParameterState and grouped like the plugin.
  * Latency is reported to the host. MIDI notes drive the MIDI guide.
  * Session save/restore uses quiet restores.
  * The 55 presets are exposed as host programs.
  * Host bypass is the plugin's own Bypass, so gain matching and latency are kept.
* **Interface.**
  * Main page: Morph Wheel, pitch readout and the main controls.
  * Seven pages generated from the parameter definitions: Pitch, Clean-up, EQ & De-ess, Dynamics, Colour, Space, Output.
  * Meters: input/output, GR for FET, opto, de-esser and limiter, Auto Input and Rider.
  * Preset browser that shows "(edited)".
  * Header with Mode, Oversample, Bypass, Gain Match and latency.
* Screenshots of all eight pages are in `Documentation/screenshots/`.

### Fixed on resuming
* The host sees 177 parameters, because JUCE adds the VST3 program-change parameter. The host check now excludes parameters the host adds, and the state round trip is exact.
* The labels for the Mode and Oversample drop-downs were clipped at the top of the window. They now use the full header height.
* Compiler warnings about hidden double-precision `processBlock` overloads are fixed.

### What was tested
| Suite | Result |
|---|---|
| Core (`lyricore_tests`) | 73 tests, 0 failed |
| Plugin (`lyricore_plugin_tests`, editor under xvfb) | 386 checks, 0 failed |
| Host check: built VST3 loaded through JUCE's VST3 host. Covers scan, 44.1/48/96 kHz, block sizes 1-4096, automation, editor, two instances, state round trip | 45 checks, 0 failed |

### Remaining problems
1. pluginval has not been run. Running the downloaded validator was blocked in this build environment, so it is a release step (Phase 10) on a Windows or macOS machine.
2. The macOS AU and Windows VST3 binaries are not built yet. They need those systems or CI (Phase 9).

### Next step: Phase 7, MPC interface
Touch pages and Q-Links for the MPC edition, built with the official MPC Plugin SDK.

## Phase 7 — MPC interface (complete; on-device test pending, 2026-12-20)

### What was built
* **MPC edition** (`Akai_MPC/Lyricore/`). It is an MPC Plugin SDK effect project, with `src/LyricoreMPC.cpp` derived from `mpc::Plugin`. It runs the shared engine unchanged; `sync_shared.py` copies the code in.
* **177 parameters.**
  * Index 0 is Meter View, which is display only, so the MPC's nudge of parameter 0 is harmless.
  * Index 1 is **Preset**, covering the 55 factory presets. It loads them the same way as the desktop: key, scale, input gain and clean-up are kept.
  * Every other shared parameter follows in the shared table's order.
  * Value curves are identical to the desktop's, so one knob position means the same value in both editions.
* **17 touch pages:** MAIN, MORPH, PITCH, CLEAN UP, EQ, EQ 2, DYN EQ, DE-ESS, HARSH, COMP, COLOUR, BODY, RIDER, DELAY, REVERB, SPACE, OUTPUT.
  * Every control the MPC can use is on a page.
  * Each row of four is one row of Q-Links.
  * Delay Time and Delay Div swap places with Delay Sync.
  * `gen_ui.py` writes `ui.json` from the page lists and the shared parameter table.
* **MPC Sample Knob FX:** Preset, Amount and Retune; with SHIFT, Reverb, Delay and Output.
* **Screen follows the engine.** When a vocal character or a preset changes values, the MPC's display is updated about 15 times a second. A preset choice updates it immediately. These updates are atomic stores, safe on the audio thread.
* **Projects.**
  * Every parameter is saved by id, plus extra state: the engine's values, the custom chain order and the morph slots.
  * Loading restores the values "quietly", so a restored vocal character never overwrites restored pitch settings.
  * Saving straight after loading gives the same bytes.
* **Latency** is measured on the audio thread and reported to the host from the UI thread. With the first preset it is 30.2 ms in Mix and 18.4 ms in Tracking.
* `build_mpc.sh` runs everything with one command. Outputs:
  * `dist/lyricore-0.7.0-mpc.zip`, containing the plugin folder and INSTALL.txt;
  * page previews in `Documentation/screenshots/mpc/`.

### Decisions
* **64-bit MPCs are the supported target.** 32-bit MPCs are listed as not recommended because of CPU.
  * Measured on a 2.3 GHz Xeon core, 128-frame blocks, across all 55 presets on the owner's recordings: Mix averages 3.6-3.9% and peaks at 8.5% (Deep Monster); Tracking averages 2.9-3.1% and peaks at 6.7%.
  * The 32-bit library is still shipped, because the SDK's validator requires it.
* **Nothing reduced:** noise reduction, de-reverb and the reverb run the same algorithms as on the desktop.
* **No meters on the MPC yet.** The SDK's simple page format has no meters the plugin can feed.

### What was tested
| Check | Result |
|---|---|
| SDK build (native, arm32, arm64), skins, validator | 0 errors, 0 warnings |
| SDK host simulator, blocks of 32 / 128 / 512. Covers re-prepare, 200 random parameter writes, state round trip (byte-identical), invalid chunk, in-place processing, silence, NaN/clipping/denormals | 20 + 20 + 19 passed, 0 warnings, 0 failures |
| Page previews (17 pages) | 0 problems |
| Lyricore MPC tests (`Akai_MPC/tests`). Covers: value mapping identical to the shared table at 21 points per parameter; defaults; Knob FX indices; presets keep key and scale with the screen following; a character from the screen; project round trip with a character and hand-edited pitch, custom order and morph slot; load after random edits (byte-identical); chunk without extra state; latency in both modes; 600 random blocks of 1-512 frames | 557 checks, 0 failed |
| MPC build against the desktop engine (`lyricore_render`), first preset, owner's recording | Same output to -71.5 dB, offset by exactly the reported latency |
| Desktop suites, unchanged | core 73/73, plugin 386/386, host check 45/45 |

Also fixed during testing: a value written to a switch or list was stored unsnapped until the next screen update, and preset values reached the screen one update late. As a result, a save made in that gap was not byte-identical. Both now update immediately.

Owner's recordings rendered through the MPC plugin build (`host_sim render`): Track 1 with Modern Rap Lead; Timeline with Melodic Trap in Mix and in Tracking. Track 1 stays quiet after processing (output about -44 dBFS RMS). The recording itself is around -52 dBFS RMS, which is below the range Auto Input can lift fully.

### Remaining problems
1. **No on-device test yet.** Compatibility is claimed only after the owner's MPC One G2 test. The checklist is in MPC_PLATFORM.md: loads, pages, Q-Links, project and preset recall, CPU at 128 frames, a 30-minute soak.
2. The ARM CPU figures are estimates from x86 measurements.
3. Whether the MPC re-reads latency when Mode changes needs the hardware (Phase 8).
4. No meters, spectrum display or drawn Morph Wheel on the MPC.
5. MIDI-guided pitch correction is desktop only, because MPC effects receive no MIDI.

### Next step: Phase 8, Tracking and Mix modes
Final latency and CPU tuning.

## Phase 8 — Tracking and Mix modes (complete, 2026-12-20)

### Measured latency, all 55 presets, 44.1 kHz
| Configuration | Presets | Mix | Tracking |
|---|---|---|---|
| No pitch, no clean-up | 26 | 3.0 ms | 0.5 ms |
| Clean-up on | 5 | 26.2 ms | 6.3 ms |
| Pitch Corr (or Formant) on | 19 | 30.2 ms | 18.4 ms |
| Morph Wheel on, Pitch Corr off (Old Radio, Warm And Thick, Airy Lift, Intimate Close) | 4 | 30.2 ms | **0.5 ms** (was 18.4) |
| Clean-up + Pitch Corr (Bedroom R&B) | 1 | 53.4 ms | 24.2 ms |

The architecture's targets were Tracking ≤ 12 ms and Mix ≤ 30 ms. They are not met with pitch correction on.

### What changed
* **Morph Wheel in Tracking.**
  * The wheel's Hard Tune sector can tune with Pitch Corr off, so the wheel kept the pitch corrector, and its 18 ms, ready even in Tracking.
  * In Tracking the sector now tunes only while Pitch Corr is on, so the wheel alone adds no latency. Mix is unchanged.
  * The Morph help text says so. Test: `tracking_morph_without_pitch_adds_no_pitch_latency`.
* **Pitch detector, half the FFT work.**
  * The autocorrelation of the real analysis window now uses half-size complex FFTs (even/odd packing) instead of full-size ones.
  * About 10% fewer instructions for whole presets with pitch on (Deep Monster 2.65 → 2.38 G, Melodic Trap 2.69 → 2.42 G, valgrind, Mix + Tracking).
  * Against the old method on 18,000 windows of the owner's recordings, voiced pitches agree within 0.009 cents.
  * Average CPU on one Xeon core (Phase 7 bench, back to back): Mix 3.39 → 3.18%, Tracking 2.76 → 2.37%.
* **Pitch detector bug fixed (it existed before this phase).**
  * When the best peak was a lobe cut off by the search range (the voice just below the lowest tracked pitch), the parabolic interpolation extrapolated its vertex anywhere. Seen on the owner's recording: 35 Hz with a "clarity" of 5.3 (the maximum is 1).
  * Separately, plausible-looking values just above the 100 Hz Tracking floor came from voice that was really below it.
  * These became a voiced pitch and briefly pulled the correction toward a wrong note.
  * Now only a true local maximum counts. The interpolation is limited to ±half a sample, clarity is capped at 1, and a result outside the requested range is unvoiced.
  * New property test `pitch_detector_stays_in_range`: 3,000 windows, including partials just below the range. Before the fix, 121 were out of range; after it, 0. The detector now reports about 0.3-0.65% of the owner's Tracking windows as unvoiced. These are voice below the 100 Hz floor, which was mis-measured before.

### Tried and rejected: shorter pitch look-ahead
* **Goal:** meet 12 ms in Tracking and 30 ms in Mix by reporting a shorter look-ahead: 1.0 period + 96-sample hop in Tracking, 1.0 period in Mix, instead of 1.5 periods.
* **What the quality measures showed:** pitch accuracy, wobble and harmonicity on synthetic voices (70-330 Hz, ±7 st transposes, ±4 st formant shifts), and the cepstral peak on the owner's recordings, were all the same or slightly better.
* **Why it was rejected:** the existing `pitch_latency_reported_matches_audio` test failed. The audio did not get earlier (Tracking: 552 samples reported, 800 measured), because the grains simply used older pitch marks. The quality measures could not see timing.
* **Consequence if shipped:** vocals would sit about 5 ms late after the host's delay compensation. Reverted.
* **Conclusion:** PSOLA needs about 1.5-2 periods of the lowest tracked pitch. A real 12 ms Tracking mode needs a different shifter for monitoring (resampling, about 5-10 ms, formants follow the pitch) or a higher floor. That is listed as an option below.

### What was tested
| Suite | Result |
|---|---|
| Core (`lyricore_tests`), Release / ASan+UBSan / TSan | 75 / 75 / 2 tests, 0 failed |
| ARM cross-compile (aarch64, armv7, -Werror) | clean |
| Desktop plugin tests / VST3 host check | 378 / 45 checks, 0 failed |
| MPC: SDK build + validator; host simulator at 32/128/512; page previews; MPC tests | 0 errors / PASS ×3 / 0 problems / 557 checks |

### Remaining problems
1. Tracking latency with pitch on is 18.4 ms, not the 12 ms target, and Mix with Clean-up + Pitch is 53 ms. Both work with host delay compensation; for live monitoring, Tracking without pitch is 0.5 ms.
2. **Option for the owner:** a "Low latency" pitch shifter for Tracking (about 5-10 ms; formants move with the pitch; transposition and formant shift limited). This would add one parameter.
3. Whether the MPC re-reads the latency when Mode changes is still open, and needs the MPC One G2.
4. The user manual's latency table, delivered earlier, should be updated with the figures above.

### Next step: Phase 9, platform builds


## Phase 9 — Platform builds (complete, 2026-12-24)

### What was built
| Build | How | Status here |
|---|---|---|
| Linux VST3 + Standalone (x86-64) | JUCE 9.0.7, GCC | Built and tested (plugin tests, host check, pluginval) |
| MPC standalone, arm64 + arm32 | MPC SDK 1.2 (`0e1866d`), zig 0.17.1 | Built, validator clean, host simulator, MPC tests |
| **MPC desktop software**: macOS Apple silicon, macOS Intel, Windows x64, Windows ARM64 (new) | `build_mpc.sh --desktop` → SDK `build.py --desktop`, zig cross-compile | Built and checked without loading (see below). Cannot be run here: the MPC software exists only for macOS and Windows |
| Windows VST3 + Standalone (MSVC) | `.github/workflows/build.yml` (new) | **Not built here.** Workflow prepared, not run (not pushed) |
| macOS VST3 + AU + Standalone (universal) | same workflow | **Not built here.** Same reason |

### MPC desktop libraries
* All four built from the same source as the hardware build. Each is a single file with the C++ runtime linked in. The Windows DLLs import only `KERNEL32.dll` and the Universal CRT (part of Windows 10 and 11), so no extra runtime is needed.
* **Problem found in the SDK's default desktop build:** the macOS libraries were marked "minimum macOS 15.0". zig defaults to the newest macOS it knows, and macOS refuses to load a library marked for a newer version than the one running. Such a build would load only on macOS 15 and later. Their install name was also the absolute path of the build folder on this machine.
* **Fix, without changing the SDK:** `Akai_MPC/zig_desktop.sh` is passed to the SDK as its zig. It adds a minimum version (11.0 for Apple silicon, 10.15 for Intel) and a bundle-relative install name, and passes everything else through unchanged.
* **New check `Akai_MPC/tests/check_desktop_libs.py`,** run by `build_mpc.sh --desktop`:
  * each platform is listed in the built `plugin.json`;
  * each file has the right format and CPU, and exports `VSTPluginMain`;
  * the macOS minimum version is 11.0 / 10.15 or lower, and the install name is not a build-machine path;
  * the Windows DLLs need only system DLLs.
  * It fails on the SDK's default output (2 of 4 failed: minimum macOS 15.0) and passes with the wrapper (4 of 4).
* **Packaging:**
  * The SDK's packager leaves unsigned desktop libraries out of a shared zip. Windows needs an Authenticode certificate; macOS needs a Developer ID and notarization, which need a Mac.
  * So `--package` now makes two zips: `lyricore-<v>-mpc.zip` (standalone MPCs) and `lyricore-<v>-mpc-and-desktop-unsigned.zip` (also the desktop libraries, for testing).
  * INSTALL.txt in the second zip has the macOS unblock command. MPC desktop software 3.10.2 or later is needed.

### Why the Windows and macOS VST3 cannot be built here
* **Windows:**
  * JUCE 9 removed MinGW support (JUCE `BREAKING_CHANGES.md`: "MinGW can no longer be used to build JUCE"), so the zig/MinGW cross-compiler that builds the MPC DLLs cannot build the JUCE plugin.
  * The supported toolchain is MSVC with the Windows SDK, which runs on Windows. Using it from Linux (clang-cl with a downloaded copy of the MSVC and Windows SDK files) would mean accepting Microsoft's licence on the owner's behalf.
* **macOS:** JUCE needs Apple's SDK frameworks (Cocoa, AudioUnit, CoreAudio), which are licensed for use on Apple hardware only. No macOS SDK is on this machine.
* **What is needed:** a GitHub Actions run of `.github/workflows/build.yml`, or the owner's Windows PC or Mac with the build commands in README.md.

### The release workflow `.github/workflows/build.yml` (new; run by hand or on a `v*` tag)
* **desktop** job, on Windows, macOS and Linux. It builds:
  * VST3 + Standalone (universal arm64 + x86_64, macOS 10.15+) and the AU on macOS;
  * the core tests, plugin tests (processor + editor) and the VST3 host check;
  * pluginval at strictness 10 on the VST3 (and the AU).
  * The builds and pluginval logs are uploaded.
* **mpc** job: clones the MPC SDK at the pinned commit and runs `build_mpc.sh --desktop --package`. It uploads both zips.
* `actionlint` reports no problems for either workflow. It has not run on GitHub, because the repository is not pushed (owner's instruction).

### Also fixed
* **`ci.yml`, MPC ARM cross-compile job:** it compiled `Shared_DSP` without `-IMorph_Engine/include` and skipped `Morph_Engine/src`. It would have failed on its first run: Engine.cpp includes the Morph Engine header (checked: it does not compile with the old flags). It now matches `build_and_test.sh --cross`.
* **`build_and_test.sh` has two new options:**
  * `--desktop` builds the JUCE edition and runs the plugin tests, the host check and pluginval (if `PLUGINVAL` is set);
  * `--mpc` runs the MPC build with the desktop libraries.

### pluginval, first run
* pluginval 2.0.0 was built from source here, against JUCE 9.0.4, which it pins (downloading the release binary was blocked).
* The Linux VST3 at **strictness 10**: **31 of 31 test groups passed, 0 failures**. This includes state restoration, automation, parameter thread safety, editor stress, allocations during process at 3 rates × 5 block sizes, and parameter fuzzing.
* Built without Steinberg's embedded vstvalidator and without rtcheck (both are optional in pluginval). The auval group applies to macOS only.

### What was tested
| Suite | Result |
|---|---|
| Core tests (Release) | 75 / 75 |
| Desktop plugin tests / VST3 host check | 378 / 45 checks, 0 failed |
| pluginval strictness 10 (Linux VST3) | 31 groups, 0 failed (new) |
| MPC: SDK build + validator; host simulator 32/128/512; page previews; MPC tests | 0 errors, 0 warnings / PASS ×3 / 0 problems / 557 checks |
| MPC desktop libraries (`check_desktop_libs.py`) | 4 / 4 (new) |

### Remaining problems
1. **Windows and macOS have not been built or run anywhere.** That includes the JUCE plugin and the MPC desktop libraries. MSVC compilation of the shared code has never run, because `ci.yml` has never run.
2. **Code signing:** the Windows DLLs and VST3 are not signed (Windows still loads them). The macOS builds are ad-hoc or unsigned. Gatekeeper blocks a downloaded copy until the user runs the `xattr` command, or until it is signed with a Developer ID and notarized on a Mac.
3. **The MPC One G2 on-device test is still pending** (Phase 7 checklist).

### Next step: Phase 10, testing, optimisation and release

## Phase 10 — Testing, optimisation and release (complete, 2026-12-24)

Version **0.9.0**: desktop plugin, MPC edition and CMake project all carry the same version. The full test matrix, performance figures and open items are in `Documentation/RELEASE_0.9.0.md`.

### What was done
* **Every suite was run on the 0.9.0 build:**
  * core 75 (Release, ASan+UBSan), TSan 2, ARM cross-compile;
  * plugin tests 378, host check 45, pluginval at strictness 10 (31 groups) and an extended pluginval run (87 results, 22.05–192 kHz, blocks 16–4096, 3 randomised repeats);
  * MPC validator, host simulator ×3, page previews, MPC tests 557, desktop-library check 4/4.
  * No test failed, so no code fix was needed in this phase.
* **New: valgrind memcheck** on the plugin tests (0 errors), the VST3 host check (0 errors, no definite leaks) and the MPC wrapper tests (0 errors).
* **An ASan build of the whole JUCE desktop edition was tried and dropped.** At one compile job (two ran out of memory) it would have taken hours on this 2-core machine. Valgrind covers the same memory errors for the plugin code.
* **Release packaging:**
  * `Build_Scripts/package_release.sh` checks that the three version numbers agree and that the tree is committed.
  * It strips the Linux binaries (VST3 7.8 → 6.6 MB) and runs the host check and pluginval again on the stripped VST3.
  * It collects the MPC zips, makes the source zip from HEAD and writes SHA256SUMS.txt.
* **README rewritten:** current status, downloads, desktop build commands for Windows/macOS. It was still describing Phase 3.

### Remaining problems
See "Not done, and why" in `RELEASE_0.9.0.md`: no Windows/macOS build yet (CI not run), no MPC on-device test, no code signing, 18.4 ms Tracking latency with pitch, Linux binary needs glibc 2.38+.
