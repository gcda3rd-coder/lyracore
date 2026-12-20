#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
# Lyricore Vocal Suite - configure, build, test, and regenerate parameter docs.
# Usage: Build_Scripts/build_and_test.sh [--sanitize] [--cross]
#   --sanitize  also run the suite under ASan+UBSan and the threading tests under TSan
#   --cross     also compile the shared code for MPC ARM targets (needs: pip install ziglang)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

GEN=""; command -v ninja >/dev/null && GEN="-G Ninja"
cmake -S . -B build $GEN -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/lyricore_tests
./build/param_export md Documentation/PARAMETERS.md
./build/param_export json Shared_Parameters/generated/parameters.json
python3 Tools/gen_presets.py --check

for arg in "$@"; do
  case "$arg" in
    --sanitize)
      cmake -S . -B build-asan $GEN -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -O1"
      cmake --build build-asan && ./build-asan/lyricore_tests
      cmake -S . -B build-tsan $GEN -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="-fsanitize=thread -O1"
      cmake --build build-tsan && ./build-tsan/lyricore_tests parameter_state
      ;;
    --cross)
      OBJ="$(mktemp -d)"
      for T in aarch64-linux-gnu arm-linux-gnueabihf; do
        echo "== cross-compile $T"
        for f in Shared_Parameters/src/*.cpp $(find Shared_DSP/src Morph_Engine/src -name "*.cpp"); do
          python3 -m ziglang c++ -target "$T" -std=c++17 -O2 -Wall -Wextra -Werror \
            -IShared_Parameters/include -IShared_DSP/include -IMorph_Engine/include -c "$f" -o "$OBJ/$(basename "$f").$T.o"
        done
      done
      rm -rf "$OBJ"
      ;;
  esac
done
echo "All done."
