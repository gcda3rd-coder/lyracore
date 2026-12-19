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

The SDK builds one plugin folder for every MPC. A 64-bit-only build is possible: omitting `file32` means 32-bit MPCs ignore the plugin. That would let Lyricore use more CPU than the SDK's 32-bit guidance (a few percent of one core per instance). **Decision deferred to Phase 7:** ship 64-bit only, or also ship a reduced 32-bit build. The shared code already cross-compiles for both.

## Host facts that shape the design

| Host behaviour (SDK host contract) | Consequence for Lyricore |
|---|---|
| VST 2.4 shared library; no plugin windows. UI = data files (`Plugin Skins/TUI.json`, `Q-Links.json`), pages of knobs, faders, switches on a 1280×628 area | No custom-drawn GUI on the MPC. The desktop GUI is replaced by touch pages (Phase 7) |
| Effects receive **no MIDI** | MIDI-guided pitch correction is desktop-only (`pitch.midi`, flag D). On the MPC, correction uses key and scale |
| Sample rate fixed at 44.1 kHz; blocks of 32–512 frames, any smaller count possible | Engine handles any block size ≤ the announced maximum (already a rule) |
| Every parameter is a 0–1 float; names ~12 chars, value text ~8 chars | Enforced by unit tests on the shared parameter table |
| Parameter count read once at load, never changes | Fixed table of 176 parameters |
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
| Full 17-stage vocal chain (3) | Planned | Planned | Same DSP code |
| Module bypass and reorder (3) | Planned | Planned | Custom order is edited on desktop; on MPC, four fixed orders + recall of a saved custom order |
| Pitch correction, key/scale, speed, humanize… (4) | Planned | Planned | Low-latency variant if CPU requires |
| MIDI / keyboard-guided correction (4) | Planned | **Not available** | Effects receive no MIDI on MPC. Key/scale mode instead |
| Formant preserve / shift (4) | Planned | Planned | |
| Ten vocal-character settings (4) | Planned | Planned | |
| Noise reduction / hum / gate (5) | Planned | Reduced (target) | Smaller FFT; hum + gate are cheap and unchanged |
| De-reverb (5) | Planned | Under evaluation | Decided by ARM CPU benchmark in Phase 7 |
| De-harsher, body shaper, rider, smart ducking (5) | Planned | Planned | |
| EQ, dynamic EQ, dual-band de-esser, FET, opto (6) | Planned | Planned | |
| Spectrum analyzer / frequency visualisation (6) | Planned | **Not available** | MPC skins have no custom drawing surface. EQ pages show numeric values; meters via available skin controls (to be confirmed in Phase 7) |
| Saturation (7) | Planned | Planned | Oversampling may default to Off/2x on MPC |
| Delay, reverb, shimmer, stereo (8) | Planned | Planned / Reduced (target) | Reverb line count may be reduced if CPU requires |
| Sound Morph Wheel (9) | Planned (graphical wheel) | Planned (not drawn as a wheel) | Angle + depth on two Q-Links / touch knobs; slot recall; it still changes the sound |
| Tracking / Mix modes (10) | Planned | Planned | Latency handling per ARCHITECTURE.md §6 |
| 50+ presets, regular + augmented (11) | Planned | Planned | Compiled-in table: fast loading |
| Large meters, GR meters, clip indicators (12, 13) | Planned | Reduced (target) | Depends on what the skin format can display; confirmed in Phase 7 |
| Automation (2) | Planned | Planned | All parameters except `meter.view` |

## Build and install path (Phase 7/9)

1. `Akai_MPC/` holds a plugin project in the SDK's layout, derived from `mpc::Plugin`, wrapping the shared engine.
2. `python tools/build.py <plugin>`: native build, host-simulator parameter extraction, ARM cross-compile, skins, validator.
3. Install by copying the output folder to `VST2 Plugins/` on a USB drive or SD card. On the MPC, enable **Preferences → Enhancements (Beta) → Enable Enhancements** and **External Plugin Support** (MPC OS 3.10.1 or later).
4. On-device test checklist (owner, with hardware): loads, each page responds, Q-Links map, project save/recall, preset recall, CPU at 128-frame blocks, 30-minute playback/recording soak.
