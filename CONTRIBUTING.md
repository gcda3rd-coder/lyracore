# Contributing to Lyricore Vocal Suite

Thanks for helping. Lyricore is free software under the AGPL-3.0-or-later (see `LICENSE`).
By submitting a contribution you agree that it is licensed under the same terms.

## Ground rules
* **Real-time safety:** no heap allocation, locks, file or console I/O inside `process()`.
  The tests fail if a guarded audio section allocates.
* **One source of truth for parameters:** add or change parameters only in
  `Shared_Parameters/include/lyricore/params/Params.def`. Never rename or remove a released id.
* **C++17, no new dependencies** without an entry in `Documentation/DEPENDENCIES.md`.
  Dependencies must be compatible with the AGPL (MIT, BSD, Apache-2.0, zlib, GPLv3 are fine).
* **Every control must change the sound.** Add a test that proves it.
* **Honest claims:** don't call a feature "AI" unless it uses machine learning, and don't claim
  MPC compatibility without an on-device test.

## Before opening a pull request
```
Build_Scripts/build_and_test.sh --sanitize --cross
```
All tests must pass, with no compiler warnings. CI runs the same checks on Linux, macOS and Windows.
