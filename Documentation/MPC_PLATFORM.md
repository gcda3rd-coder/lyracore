# Lyricore Vocal Suite — Akai MPC Edition: Platform Facts and Feature Matrix

Sources: the official Akai MPC Plugin SDK v1.2 (`github.com/inmusic-software/mpc-plugin-builder-sdk`, MIT licence), its `docs/host-contract.md` and `docs/supported-devices.md`, and Akai's published MPC One G2 specifications.

**MPC compatibility is not claimed.** It will be claimed only after a successful SDK build, a clean SDK validator run, and a test on an MPC One G2 (Section 15).

## Target hardware

| | MPC One G2 (primary target) |
|---|---|
| Processor | 8-core "G2" processor, 4x the previous generation (Akai) |
| Memory / storage | 4 GB RAM / 64 GB |
| OS | MPC3 OS |
| SDK device group | 64-bit MPCs (same platform as MPC XL / Live III): loads `file64` → `VST/<slug>-arm64.so` |

The SDK builds one plugin folder for every MPC.

**Phase 7 decision: 64-bit MPCs are the supported target. 32-bit MPCs are "not recommended".**
* Measured CPU on one 2.3 GHz Xeon core, 44.1 kHz, 128-frame blocks, on the owner's recordings, across all 55 presets: Mix averages 3.6-3.9% and peaks at 8.5% (Deep Monster); Tracking averages 2.9-3.1% and peaks at 6.7%.
* Estimate for 32-bit MPCs: their quad Cortex-A17 is several times slower per core, which puts Lyricore at roughly 25-85% of a core there. The SDK's guidance is a few percent.
* Estimate for 64-bit MPCs (Cortex-A55 or faster, MPC One G2 / Live III / XL): roughly 6-20% of a core.
* These figures are estimates, not measurements. They are confirmed or corrected by the on-device test.
* Both libraries are still built, because the SDK's validator requires `file32`. The README tells 32-bit owners that it is untested there and likely too heavy.

## Host facts that shape the design

| Host behaviour (SDK host contract) | Consequence for Lyricore |
|---|---|
| VST 2.4 shared library; no plugin windows. UI = data files (`Plugin Skins/TUI.json`, `Q-Links.json`), pages of knobs, faders, switches on a 1280×628 area | No custom-drawn GUI on the MPC. The desktop GUI is replaced by touch pages (Phase 7) |
| Effects receive **no MIDI** | MIDI-guided pitch correction is desktop-only (`pitch.midi`, flag D). On the MPC, correction uses key and scale |
| Sample rate fixed at 44.1 kHz; blocks of 32–512 frames, any smaller count possible | Engine handles any block size ≤ the announced maximum (already a rule) |
| Every parameter is a 0–1 float; names ~12 chars, value text ~8 chars | Enforced by unit tests on the shared parameter table |
| Parameter count read once at load, never changes | Fixed list of 177: the 176 shared parameters plus Preset (index 1) |
| Host nudges **parameter 0** to 1.0 and back on every prepare | Parameter 0 is `meter.view`, display-only and non-automatable |
| Parameters can be written from the UI thread while `process()` runs | Lock-free `ParameterState` (tested, including under ThreadSanitizer) |
| State saved as an opaque chunk keyed by stable parameter **id strings**, plus extra state | Ids are permanent; custom chain order and morph slots go in extra state |
| Transport (tempo, position) available every block | Delay tempo sync works on the MPC |
| Latency read during the load sequence | See ARCHITECTURE.md §6 open question (fixed latency on MPC if not re-read) |
| Audio-thread stack can be as small as 1 MB | Large buffers are heap-allocated in `prepare()` |

## Feature matrix

Status key: **Planned** = designed, not yet built. **Reduced** = available with a lighter algorithm. **Not available** = the platform cannot support it; the alternative is listed.

| Feature (spec section) | Desktop | MPC One G2 | MPC alternative / note |
|---|---|---|---|
| Full 17-stage vocal chain (3) | **Built** | **Built** | Same DSP code; MPC output matches the desktop engine to -71.5 dB |
| Module bypass and reorder (3) | **Built** | **Built** | Custom order is edited on desktop; on MPC, the fixed orders + recall of a saved custom order (saved with the project) |
| Pitch correction, key/scale, speed, humanize… (4) | **Built** | **Built** | |
| MIDI / keyboard-guided correction (4) | Planned | **Not available** | Effects receive no MIDI on MPC. Key/scale mode instead |
| Formant preserve / shift (4) | **Built** | **Built** | |
| Ten vocal-character settings (4) | **Built** | **Built** | |
| Noise reduction / hum / gate (5) | **Built** | **Built** (full) | Same algorithm; CPU measured with it in use (Phase 7) |
| De-reverb (5) | **Built** | **Built** | Kept: included in the measured preset CPU; confirm on hardware |
| De-harsher, body shaper, rider, smart ducking (5) | **Built** | **Built** | |
| EQ, dynamic EQ, dual-band de-esser, FET, opto (6) | **Built** | **Built** | |
| Spectrum analyzer / frequency visualisation (6) | Planned | **Not available** | MPC skins have no custom drawing surface. EQ pages show numeric values |
| Saturation (7) | **Built** | **Built** | Oversample Auto = off in Tracking, 2x in Mix |
| Delay, reverb, shimmer, stereo (8) | **Built** | **Built** | Full reverb kept |
| Sound Morph Wheel (9) | **Built** (graphical wheel) | **Built** (not drawn as a wheel) | MORPH page: angle, depth, intensity, glide knobs; slot recall; slots saved with the project |
| Tracking / Mix modes (10) | **Built** | **Built** | Latency reported on change (Mix 30.2 ms, Tracking 18.4 ms with the first preset); whether the MPC re-reads it is the Phase 8 hardware question |
| 50+ presets (11) | Built (55) | **Built** (55, compiled-in) | `Preset` parameter (a menu on MAIN, a Knob FX knob on the MPC Sample); loads like the desktop (key, scale, input gain and clean-up kept) |
| Large meters, GR meters, clip indicators (12, 13) | **Built** | **Not available** (Phase 7) | The SDK's simple page format has no meters the plugin can feed; possible later with a hand-written skin and display-only parameters |
| Automation (2) | **Built** | **Built** | All parameters; Preset is a parameter on the MPC |

## MPC Sample (Knob FX)

Knobs: Preset, Amount (Vocal Amt), Retune (Retune Spd). With SHIFT: Reverb (Reverb Mix), Delay (Delay Mix), Output (Output Gain). Everything else keeps the preset's settings.

## Build and install path

1. `Akai_MPC/Lyricore/` holds a plugin project in the SDK's layout, derived from `mpc::Plugin`, wrapping the shared engine.
2. `MPC_SDK=<sdk> Akai_MPC/build_mpc.sh --package`. This runs the SDK's `tools/build.py` (native build, parameter extraction, ARM cross-compile, skins, validator), then the host simulator, the page previews, Lyricore's MPC tests and the zip.
3. Install by copying the output folder to `VST2 Plugins/` on a USB drive or SD card. On the MPC, enable **Preferences → Enhancements (Beta) → Enable Enhancements** and **External Plugin Support** (MPC OS 3.10.1 or later).
4. On-device test checklist (owner, with hardware): loads, each page responds, Q-Links map, project save/recall, preset recall, CPU at 128-frame blocks, 30-minute playback/recording soak.
