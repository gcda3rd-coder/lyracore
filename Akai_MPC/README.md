# Akai MPC edition

`Lyricore/` is a plugin project in the official MPC Plugin SDK layout: `plugin.json`, `ui.json` (touch pages),
`src/LyricoreMPC.cpp` (a class derived from `mpc::Plugin` that wraps the shared engine). The shared engine is
copied into `src/` by `sync_shared.py`; the copies are not kept in git.

| File | Purpose |
|---|---|
| `build_mpc.sh` | One command: copy the shared code, generate the pages, build (native + arm32 + arm64), validate, run the SDK host simulator, draw the page previews, run Lyricore's own MPC tests. `--package` also makes the zip |
| `sync_shared.py` | Copies Shared_Parameters, Shared_DSP and Morph_Engine into the project |
| `gen_ui.py` | Writes `Lyricore/ui.json` from the page lists in the script and the shared parameter table |
| `tests/test_mpc.cpp` | Wrapper tests: value mapping, presets, characters, project save/load, latency, stress |
| `tests/bench_mpc.cpp` | CPU per preset, Mix and Tracking, on a vocal recording |

```
MPC_SDK=/path/to/mpc-sdk Akai_MPC/build_mpc.sh --package
```

Install: copy `Lyricore - VST - Lyricore` (in `Lyricore/build/`, or from the zip) into `VST2 Plugins` on a USB
drive or SD card. The MPC needs MPC OS 3.10.1 or later, with Preferences → Enhancements (Beta) → Enable
Enhancements and External Plugin Support turned on. Lyricore is an effect, so it also runs on the MPC Sample as a
Knob FX (firmware 1.4.0 or later; MIDI Config → Dev Enhancements (Beta) → Custom Plug-In Support; copy it to
`VST2 Plugins` on the microSD card in SD Card Access mode).

MPC compatibility is claimed only after an on-device test (the owner's MPC One G2; checklist in
Documentation/MPC_PLATFORM.md). Until then: builds, validates and passes the SDK's host simulator.
