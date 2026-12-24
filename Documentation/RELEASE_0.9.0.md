# Lyricore Vocal Suite 0.9.0 — release report (2026-12-24)

This is the first full release: all ten phases are done.

* The version is 0.9.0, not 1.0. Two things have not happened yet: an on-device test on the MPC One G2, and a first run of the Windows and macOS builds.
* Lyricore is free software under the GNU AGPL v3 or later. The source zip is the complete source of every binary.

## What is in the release

| File | For | Built and tested here? |
|---|---|---|
| `Lyricore-0.9.0-Linux-x64.zip` | VST3 + Standalone, Linux x86-64 (glibc 2.38+, e.g. Ubuntu 24.04) | Yes |
| `lyricore-0.9.0-mpc.zip` | Akai MPC hardware (64-bit MPCs recommended; 32-bit MPCs likely too heavy) | Built, validated, host simulator. **Not yet on a device** |
| `lyricore-0.9.0-mpc-and-desktop-unsigned.zip` | The same, plus the MPC desktop software 3.10.2+ on macOS (Apple silicon, Intel) and Windows (x64, ARM64) | Built and checked without loading them. **Not run**: the MPC software exists only for macOS and Windows |
| `Lyricore-0.9.0-source.zip` | Source, from git tag `v0.9.0` | — |
| Windows / macOS VST3, AU, Standalone | Run `.github/workflows/build.yml` on GitHub | **Not built.** They need MSVC or Apple's SDK (see "Not done") |

## Tests run for this release

| Suite | What it covers | Result |
|---|---|---|
| Core tests (Release) | DSP modules, engine, pitch/morph, presets, parameters, real-time safety | 75 tests, 0 failed |
| Core tests under ASan + UBSan | same | 75 tests, 0 failed |
| Threading tests under TSan | parameter state across threads | 2 tests, 0 failed |
| ARM cross-compile (aarch64, armv7, `-Werror`) | shared code for the MPC | clean |
| Plugin tests (processor + editor, xvfb) | parameters, characters, presets, latency, MIDI guide, automation during playback, all editor pages | 378 checks, 0 failed |
| Plugin tests under valgrind memcheck | same | 378 checks, 0 memory errors |
| VST3 host check (JUCE VST3 host) | scan, 44.1/48/96 kHz, block sizes 1–4096, automation, editor, two instances, state round trip | 45 checks, 0 failed |
| VST3 host check under valgrind (leak check) | same | 45 checks, 0 errors, 0 bytes definitely lost |
| **pluginval 2.0.0, strictness 10** | the 31 test groups at level 10 (state, automation, thread safety, editor stress, allocations during process, bus layouts, parameter fuzzing) | 31 groups, 0 failed |
| **pluginval, extended** | strictness 10, 3 randomised repeats, 22.05–192 kHz, blocks 16–4096 | 87 test results, 0 failed |
| Stripped release VST3 (the one in the zip) | host check + pluginval strictness 10 | 45 checks / SUCCESS |
| MPC: SDK build + validator | native, arm32, arm64, 4 desktop libraries, skins | 0 errors, 0 warnings |
| MPC: SDK host simulator, blocks 32 / 128 / 512 | load sequence, re-prepare, random parameter writes, state round trip, silence/NaN/denormals | 20 + 20 + 19 passed, 0 failures |
| MPC: page previews | 17 touch pages | 0 problems |
| MPC wrapper tests | value mapping, presets, characters, project save/load, latency, 600 random blocks | 557 checks, 0 failed |
| MPC wrapper tests under valgrind | same | 557 checks, 0 memory errors |
| MPC desktop libraries (`check_desktop_libs.py`) | format, CPU, `VSTPluginMain`, minimum macOS 11.0 / 10.15, Windows needs only system DLLs | 4 / 4 |
| Workflows (`actionlint`) | `ci.yml`, `build.yml` | 0 problems |

Not run: valgrind on the MPC plugin inside the SDK host simulator. The SDK builds it for this machine's CPU (AVX-512), and valgrind cannot run those instructions. The same wrapper code ran under valgrind in the MPC wrapper tests.

## Performance (from Phase 8, unchanged)

* **CPU:** average on one 2.3 GHz Xeon core, 44.1 kHz, 128-frame blocks, the owner's recordings: Mix 3.2%, Tracking 2.4%.
* **Worst preset (Deep Monster):** peaks of 8.5% in Mix and 6.7% in Tracking.
* **MPC estimate:** roughly 6–20% of a core on 64-bit MPCs. This is not measured.

| Latency at 44.1 kHz | Presets | Mix | Tracking |
|---|---|---|---|
| No pitch, no clean-up | 26 | 3.0 ms | 0.5 ms |
| Clean-up on | 5 | 26.2 ms | 6.3 ms |
| Pitch Corr (or Formant) on | 19 | 30.2 ms | 18.4 ms |
| Morph Wheel on, Pitch Corr off | 4 | 30.2 ms | 0.5 ms |
| Clean-up + Pitch Corr (Bedroom R&B) | 1 | 53.4 ms | 24.2 ms |

Latency is reported to the host, so delay compensation lines the vocal up. Optimisation for this release:
* The release binaries are stripped: the VST3 library drops from 7.8 MB to 6.6 MB.
* pluginval's "allocations during process" test passes at every rate and block size.
* The algorithmic work was done in Phase 8.

## Fixed during Phases 9 and 10

* **MPC desktop libraries for macOS:** the SDK's default build marks them "macOS 15.0 or later", so they would not load on older macOS. They are now built for macOS 11.0+ (Apple silicon) and 10.15+ (Intel), and a check guards this.
* **`ci.yml`:** the MPC ARM cross-compile job would have failed on its first run, because a Morph Engine include path was missing.

## Not done, and why

1. **No Windows or macOS build of the JUCE plugin.**
   * JUCE 9 dropped MinGW, so it cannot be cross-compiled from Linux with free tools.
   * MSVC needs Windows, and Apple's SDK may be used only on Apple hardware.
   * What is needed: push the repository to GitHub and run `build.yml`, or run the README's CMake commands on a Windows PC or a Mac. That run also does pluginval on those systems, and auval for the AU.
2. **No on-device MPC test.** The checklist is in `MPC_PLATFORM.md`: loading, pages, Q-Links, project and preset recall, CPU at 128 frames, a 30-minute soak, and whether the MPC re-reads latency when Mode changes.
3. **No code signing.**
   * Windows loads unsigned plugins, though SmartScreen may warn about the download.
   * macOS blocks downloaded unsigned plugins until the user runs the `xattr` command in INSTALL.txt. Signing and notarizing needs an Apple Developer ID and a Mac.
4. **Tracking latency with pitch correction is 18.4 ms,** against a 12 ms target. This is the PSOLA limit (Phase 8). A low-latency monitoring shifter is an option for a later version.
5. **The MPC edition has no meters and no drawn Morph Wheel.** MIDI-guided pitch is desktop-only, because MPC effects receive no MIDI.
6. **The Linux build needs glibc 2.38 or newer,** because it was built on Ubuntu 24.04. The CI Linux job builds on Ubuntu 22.04, which gives a more widely compatible binary.

## How to reproduce

```
Build_Scripts/build_and_test.sh --sanitize --cross
JUCE_DIR=/path/to/JUCE PLUGINVAL=/path/to/pluginval Build_Scripts/build_and_test.sh --desktop
MPC_SDK=/path/to/mpc-sdk Akai_MPC/build_mpc.sh --desktop --package
PLUGINVAL=/path/to/pluginval Build_Scripts/package_release.sh
```
