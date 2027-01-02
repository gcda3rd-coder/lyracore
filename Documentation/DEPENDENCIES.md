# Lyricore Vocal Suite — Third-Party Dependencies and Licences

Every dependency must be listed here before it enters the build (Section 14).

## Project licence

**Lyricore is licensed under AGPL-3.0-or-later** (`LICENSE`; owner decision, 2026-12-19). Every source file carries an `SPDX-License-Identifier: AGPL-3.0-or-later` header. A dependency may only be added if its licence allows distribution as part of an AGPLv3 work. Permissive licences (MIT, BSD, Apache-2.0, zlib, ISC) and GPLv3 are fine. Proprietary, GPLv2-only and "non-commercial" licences are not.

Every release must ship (or link to) the complete corresponding source of the exact version distributed, for both editions.

## In use now

| Component | Used for | Licence | Ships in product? |
|---|---|---|---|
| C++17 standard library | Everything | Toolchain's (libstdc++ GPL with runtime exception / libc++ Apache-2.0 with LLVM exception / MSVC STL Apache-2.0 with LLVM exception) | Linked |
| CMake, Ninja | Build | BSD-3 / Apache-2.0 | No |
| Zig (`ziglang` Python package) | ARM cross-compile checks (also the MPC SDK's default toolchain) | MIT | No |

| WORLD vocoder (M. Morise), commit c794856b537758a3d300757db2e5e31685a822c2 | Tune Sound "Best": CheapTrick spectral envelope, D4C aperiodicity and the streaming synthesizer (`Shared_DSP/third_party/world/`, also copied into the MPC build as `shared_world_*.cpp`) | Modified BSD (`Shared_DSP/third_party/world/LICENSE.txt`) | Yes, linked. Compatible with AGPLv3; the licence text ships with every download |

Third-party source included: WORLD only (unmodified files, listed in `Shared_DSP/third_party/world/README.txt`).

## Planned

| Component | Phase | Used for | Licence | Notes |
|---|---|---|---|---|
| JUCE 8 | 6 | Desktop wrapper: VST3, AU, Standalone, GUI | **AGPLv3** (chosen) | Used under its AGPLv3 option: no fee, no revenue or donation limit. JUCE is dual-licensed; we do not accept its commercial EULA |
| VST 3 SDK (bundled by JUCE) | 6 | VST3 format | MIT (since VST 3.8, Oct 2025); GPLv3 before | Both compatible. Record the exact SDK version in the JUCE release we pin. The "VST" logo is optional; if used, follow Steinberg's trademark guidelines |
| Apple Audio Unit SDK (via JUCE) | 6 | AU format | Apache-2.0 | Compatible with AGPLv3 |
| Akai MPC Plugin SDK v1.2 | 7 | MPC wrapper framework, build tools, validator | MIT | "Plugins you build with it are yours." No Steinberg code included |
| pluginval | 9 | Desktop plugin validation (test only) | GPLv3 | Test tool, not shipped |

## Published methods implemented from scratch (no code copied)

| Method | Where | Reference |
|---|---|---|
| Trapezoidal-integrated state-variable filter | `Shared_DSP/.../Svf.h` | A. Simper, "Linear Trapezoidal Integrated SVF", Cytomic, 2013 |
| Kaiser-windowed half-band FIR, polyphase | `Shared_DSP/src/Oversampler.cpp` | J. F. Kaiser, 1974; standard multirate DSP texts |
| Butterworth cascade pole Qs | `Svf.h` | Standard filter theory |
| McLeod Pitch Method (planned) | Phase 4 | P. McLeod, G. Wyvill, "A Smarter Way to Find Pitch", ICMC 2005 |
| TD-PSOLA (planned) | Phase 4 | E. Moulines, F. Charpentier, Speech Communication 9, 1990 |
| Minimum-statistics noise estimation | `IntelligentModules.cpp` | R. Martin, IEEE Trans. Speech & Audio 9(5), 2001 |
| Decision-directed Wiener noise suppression | `IntelligentModules.cpp` | Y. Ephraim, D. Malah, IEEE Trans. ASSP 32(6), 1984 |
| Late-reverberation spectral suppression | `IntelligentModules.cpp` | K. Lebart, J.-M. Boucher, P. Denbigh, Acta Acustica 87, 2001 |
| Radix-2 FFT | `Fft.cpp` | Cooley & Tukey, 1965 |
| Feedback delay network reverb (planned) | Phase 2 | J.-M. Jot, A. Chaigne, AES 1991 |

Patents: the original real-time pitch-correction patent (US 5,973,252, filed 1998) has expired. The planned methods are published academic techniques. A formal freedom-to-operate review is a legal task outside this project and is recommended before commercial release.
