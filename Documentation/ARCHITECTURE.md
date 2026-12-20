# Lyricore Vocal Suite — Architecture

Status: Phase 1 (research and architecture). This document is the design every later phase builds against. Items marked **target** are design goals still to be measured; nothing here is claimed as achieved until a phase report records the test.

## 1. Editions and layering

```
                    ┌─────────────────────────────┐   ┌─────────────────────────────┐
                    │ Desktop edition (Phase 6)   │   │ MPC edition (Phase 7)       │
                    │ JUCE: VST3 / AU / Standalone│   │ MPC SDK: VST 2.4 .so        │
                    │ custom GUI, MIDI, analyzer  │   │ TUI.json pages + Q-Links    │
                    └──────────────┬──────────────┘   └──────────────┬──────────────┘
                                   │   thin wrappers: parameters in, audio through, meters out
                    ┌──────────────┴──────────────────────────────────┴──────────────┐
                    │ Lyricore Engine (Phase 2+): VocalChain, ModeManager, GainStager │
                    ├────────────────┬──────────────────┬────────────────────────────┤
                    │ Morph_Engine   │ Shared_Presets   │ Shared_DSP modules         │
                    ├────────────────┴──────────────────┴────────────────────────────┤
                    │ Shared_Parameters (Params.def)  ·  Shared_DSP utilities        │
                    └─────────────────────────────────────────────────────────────────┘
```

Rules that keep the two editions identical in sound:

* All DSP, presets, parameter definitions and the morph engine are **plain C++17 with no framework dependency**. The MPC SDK compiles with `-std=c++17`; JUCE accepts C++17.
* The wrappers contain no DSP. A wrapper maps host parameters to `ParameterState`, calls `Engine::process()`, and reads meters.
* One parameter table (`Shared_Parameters/include/lyricore/params/Params.def`) generates the parameter enum, ranges, display text, the MPC parameter list and `Documentation/PARAMETERS.md`. Nothing is typed twice.

## 2. Signal chain

Default order (Section 3 of the spec). Every stage has its own enable switch, and `global.chainOrder` offers four fixed orders plus **Custom** (free order, stored in the plugin's extra state; editable in the desktop GUI, recalled on the MPC).

| # | Stage | Method (all original implementations of published techniques) | Tracking mode | MPC |
|---|---|---|---|---|
| 1 | Input gain | Smoothed gain, input meter | yes | yes |
| 2 | Cleanup | Downward expander; hum notch comb (fundamental + 5 harmonics); STFT noise suppression with minimum-statistics noise-floor tracking and temporal smoothing (artifact control); room-tone reduction | gate + hum only | reduced FFT size (target) |
| 3 | De-reverb (shares the STFT with stage 2) | STFT late-reverberation suppression from an exponential-decay model of the room (spectral decay estimate per bin) | paused | under evaluation (CPU) |
| 4 | Pitch correction | Detection: McLeod Pitch Method (normalised square difference) with octave-error checks. Correction: TD-PSOLA (pitch-synchronous overlap-add). PSOLA keeps the spectral envelope, so formants are preserved by construction | low-latency variant | yes (no MIDI guide) |
| 5 | Formant | Grain resampling inside PSOLA moves the envelope independently of pitch | yes | yes |
| 6 | Subtractive EQ | Butterworth HPF/LPF 12–48 dB/oct + 4 bands, all zero-delay-feedback SVF | yes | yes |
| 7 | Dynamic EQ | 2 SVF bells whose gain follows a band-pass sidechain | yes | yes |
| 8 | De-esser | 2 independent split-band detectors (low "sh" band, high "s" band); reduction with dynamic bells, not wideband ducking; listen mode | yes | yes |
| 9 | De-harsher | Bank of dynamic bells across focus ±1 octave; each band reduced when it rises above a smoothed spectral-tilt reference | yes | yes |
| 10 | FET compressor | Feed-forward peak detector, 20 µs–800 µs attack, ratio set incl. "All" mode; input stage saturates (oversampled) | yes | yes |
| 11 | Opto compressor | Two-stage, history-dependent release modelling a photo-cell (fast ~60 ms first stage, slow 0.5–5 s second stage); soft knee | yes | yes |
| 12 | Saturation | Six waveshaper families (tube, tape with pre/de-emphasis, console, analog, exciter, soft clip) inside the oversampler; automatic output compensation | yes, no oversampling by default | yes |
| 13 | Body shaper | Macro controls mapped onto SVF shelves/bells; Density = gentle upward compression | yes | yes |
| 14 | Vocal rider | Loudness-weighted level detector + voice-activity gate, range-limited gain with Hold / Manual override | yes | yes |
| 15 | Parallel bus | Heavy compression + drive + tone, blended back in latency-aligned | yes | yes |
| 16 | Delay | Interpolated delay lines, host-tempo sync, filters and wow inside the feedback loop, slap/stereo/ping-pong | yes | yes |
| 17 | Reverb | 8-line feedback delay network (Hadamard mixing, modulated lines) + early reflections; types are tuned parameter sets; shimmer = octave-up grain shifter in the feedback path | yes | reduced line count if needed (target) |
| 18 | Smart FX ducking | Envelope follower on the dry vocal drives delay and reverb return gains | yes | yes |
| 19 | Stereo | Mid/side; width on side only; mono-compatible decorrelation (complementary all-pass) for spread; mono-below crossover; centre lock leaves the mid untouched | yes | yes |
| 20 | Output | Look-ahead limiter; true-peak detection (4x) in Mix mode; output meter | yes (short look-ahead) | yes |

Stages 2–3 and the de-harsher are signal analysis, not machine learning. They will be described as "adaptive" or "intelligent", never "AI-powered" (Section 18).

### Pitch engine notes

* The spec's ten vocal characters (`pitch.character`) are parameter sets over speed, humanize, transition, strength, robotic mode and formant. Selecting one sets those parameters; the user can then edit them.
* **Latency (measured, Phase 8, 44.1 kHz).**
  * Pitch Corr on: Tracking 18.4 ms (812 samples, tracked range from 100 Hz); Mix 30.2 ms (1333 samples, from 70 Hz).
  * Without pitch: Tracking 0.5 ms; Mix 3.0 ms.
  * With Clean-up on as well: Mix 53.4 ms. The STFT and PSOLA delays add up in series.
  * The original targets (Tracking ≤ 12 ms, Mix ≤ 30 ms) are not met with pitch on. TD-PSOLA's delay is set by its grains: each grain needs about one period after its mark, plus the time to find that mark, which is roughly 1.5-2 periods of the lowest tracked pitch.
  * Phase 8 tested shorter look-aheads. The *reported* latency dropped, but the audio did not get earlier (envelope delay unchanged), so they were rejected (PHASE_REPORTS.md, Phase 8).
  * Reaching about 12 ms in Tracking would need a different low-latency shifter (resampling, formants follow pitch) or a higher range floor.
* Artifact controls: pitch marks locked to waveform peaks (no phasiness), grain crossfades at zero crossings where possible, unvoiced segments (s, f, breaths) passed through uncorrected, and transition shaping to avoid steppy glides unless Robotic is selected.
* Licensing: no third-party pitch code. MPM and PSOLA are published methods (McLeod & Wyvill 2005; Moulines & Charpentier 1990). Commercial pitch libraries (e.g. zplane élastiquePitch, Celemony) were considered and rejected because they require paid licences.

## 3. Real-time and threading rules

* `process()` never allocates, locks, logs, reads files or waits. All buffers are sized in `prepare()` for the largest block. The tests fail if a guarded section allocates (`AllocationGuard`).
* Parameters: hosts and UIs write to `ParameterState` (lock-free atomics + dirty bitmask) from any thread. The audio thread drains changes once per block, then smooths per sample. The MPC host can write parameters from the UI thread while `process()` runs; this design tolerates that.
* Continuous parameters are smoothed (`LinearSmoother`, `GainSmoother`) with the per-parameter time in `Params.def`. Discrete parameters (choices, switches) are not smoothed: each module crossfades between old and new state over 5–20 ms so switching never clicks.
* Denormals: `ScopedNoDenormals` around every callback (x86 MXCSR, ARM64 FPCR, ARMv7 FPSCR; the ARM paths are verified in the cross-compiled assembly), plus `flushDenormal()` on every feedback state variable.
* Sample rate and block size: `prepare(sampleRate, maxBlock)` may be called any number of times (the MPC calls it on every rate/size change and after suspend). Smoothers keep their value across a rate change. The MPC runs at a fixed 44.1 kHz with blocks of 32–512 frames. Desktop must support 44.1–192 kHz and any block size up to the announced maximum, including blocks smaller than announced.

## 4. Sound Morph Wheel (Morph_Engine, Phase 4)

* 12 destinations at 30° spacing: Clean, Warm, Thick, Bright, Aggressive, Airy, Vintage, Modern, Wide, Intimate, Radio, Hard Tune.
* Each destination is a sparse list of **offsets in normalised parameter space** for parameters flagged `M` (57 in the current table). The wheel's angle picks the two neighbouring destinations and blends them (circular interpolation); depth (radius) scales the blend; intensity scales everything (0–200%).
* The morph writes an **effective-value layer**. It never overwrites the user's own parameter values. Automation, presets and undo stay consistent, and turning the morph off returns exactly to the user's sound.
* Glide: angle follows the shortest arc; angle and depth are smoothed (`morph.glide`), and the resulting parameter values go through each parameter's own smoother. No jumps, even when a slot recall moves the wheel across the circle.
* "Hard Tune" needs pitch correction to be audible. That destination therefore carries a morph-owned engage amount that crossfades pitch correction in, so the wheel always changes the sound (Section 9).
* Saved states: 8 slots (angle, depth, intensity) in extra state, recalled with `morph.slot`. Custom positions are any angle and depth.
* Control: host automation and MIDI learn (desktop), Q-Links on the MPC (angle and depth on two knobs).

## 5. Gain staging and metering

* 32-bit float throughout; every stage is designed for unity gain at its neutral setting. Nonlinear stages have automatic output compensation.
* Inter-stage protection: each stage's output is checked against +12 dBFS headroom in debug builds (test assertion). In release, a soft safety clip lives only before the output limiter, never between stages, so stages are not coloured by hidden clipping.
* **Gain-matched bypass:** the engine continuously measures short-term loudness (K-weighted, 3 s window) of the dry and processed signals. When bypass is engaged with Gain Match on, the dry signal is played at the processed loudness. Bypass is crossfaded and latency-aligned.
* Meters (Phase 1, done): input/output peak with hold, RMS, latching clip detection with sample count, gain reduction (FET, opto, de-esser, limiter).

## 6. Tracking and Mix modes

`global.mode` changes processing quality only; it never changes parameter values (Section 10).

Mode, oversampling and chain-order changes use a click-free global transition (built in Phase 2): input and output fade out together, the pipeline is flushed with silence, the change is applied, the pipeline settles, then both fade back in. Total dip about 25 ms; measured with no click in the switching test. Per-module choices (filter type, ratio, saturation type...) crossfade only that module to its latency-aligned input for 8 ms. In Tracking mode:

* Modules flagged `X` pause, with a crossfade. Their settings stay stored and come back in Mix mode.
* The oversampler uses LowLatency filters or is off (measured: 2x adds 15 samples = 0.34 ms).
* Pitch uses its shorter analysis window (lowest tracked pitch 100 Hz instead of 70 Hz); the limiter uses a short look-ahead.
* The Morph Wheel adds no pitch latency in Tracking: its Hard Tune sector tunes only while Pitch Corr is on (in Mix the sector works with Pitch Corr off, so the wheel keeps the corrector ready).

**Open question (needs the MPC hardware; not settled in Phase 8):** desktop hosts accept a latency change when the mode switches. The MPC host reads latency during plugin load (host-contract.md, load sequence step 5), and may not re-read it. If it does not, the MPC edition will keep one fixed latency (the Tracking value), and its Mix mode will use low-latency variants of the pitch and limiter stages. This will be decided by testing on hardware.

## 7. Presets (Phase 5)

* Source format: one JSON file per preset in `Factory_Presets/` (name, description, category, parameter map, morph slots), keyed by **parameter id**, so reordering parameters never breaks presets.
* Build step: a tool validates every preset against the parameter table, then compiles all of them into a constant table (generated C++ header). The MPC loads presets with no file parsing, which keeps loads fast.
* Every preset must be checked for gain staging (output loudness within a set window of the input, no clipping) by an offline render test over the test material.

## 8. Test strategy

| Level | What | Status |
|---|---|---|
| Unit | Parameter table, conversions, text; smoothing; denormals; filters; oversampler; meters; RT allocation guard | Phase 1: 21 tests passing |
| Sanitizers | ASan + UBSan full suite; TSan on concurrent parameter access | Phase 1: clean |
| Cross-compile | Shared code built for ARMv7 (MPC 32-bit) and ARM64 (MPC One G2 / 64-bit) | Phase 1: compiles warning-free |
| Module | Frequency/gain response, null tests, latency, crossfade click detection, per-module CPU benchmark | from Phase 2 |
| Offline render | Whole chain over `Test_Audio/` for every preset: loudness, peak, spectral sanity | from Phase 5 |
| Host | Desktop: pluginval + DAWs. MPC: SDK host simulator + validator, then on-device | Phases 6, 7, 9 |

**Test material:** `Test_Audio/` will contain synthetic test signals (sweeps, vowel models, sibilance bursts, noise beds) that can be generated freely. Judging presets as "professional" needs real dry vocal recordings with clear usage rights (rap, sung, spoken). These are not available in the build environment, and the project owner will need to supply them before Phase 5 sign-off.

## 9. Directory layout

```
Lyricore/
  Akai_MPC/            MPC edition wrapper, TUI skins, Q-Link maps (Phase 7)
  Build_Scripts/       build/test scripts for each platform
  Desktop/             JUCE edition wrapper and GUI (Phase 6)
  Documentation/       this file, PARAMETERS.md (generated), MPC_PLATFORM.md, DEPENDENCIES.md, ROADMAP.md, PHASE_REPORTS.md
  Factory_Presets/     preset source JSON (Phase 5)
  Morph_Engine/        Sound Morph Wheel (Phase 4)
  Shared_DSP/          DSP utilities (Phase 1) and modules (Phases 2-4)
  Shared_Parameters/   Params.def, ParameterState, conversions; generated/parameters.json
  Shared_Presets/      preset loader/compiler shared by both editions (Phase 5)
  Test_Audio/          generated test signals; owner-supplied vocals
  Tests/               unit and integration tests
  Tools/               developer tools (param_export)
```
