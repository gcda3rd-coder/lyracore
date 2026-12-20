#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
# Builds and tests the MPC edition with the official MPC Plugin SDK
# (https://github.com/inmusic-software/mpc-plugin-builder-sdk, MIT).
#   MPC_SDK=/path/to/mpc-sdk Akai_MPC/build_mpc.sh [--package]
# Output: Akai_MPC/Lyricore/build/Lyricore - VST - Lyricore/  (copy it into "VST2 Plugins" on the MPC's drive)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SDK="${MPC_SDK:-$HERE/../../mpc-sdk}"
PROJ="$HERE/Lyricore"
OUT="$PROJ/build/Lyricore - VST - Lyricore"

python3 "$HERE/sync_shared.py"
python3 "$HERE/gen_ui.py"
( cd "$SDK" && python3 tools/build.py "$PROJ" ) | tee "$PROJ/build.log" | grep -E "errors,|ERROR|Build finished"
grep -q "^Build finished: " "$PROJ/build.log"
# Both libraries ship (the SDK validator requires file32). 64-bit MPCs are the supported target; on 32-bit
# MPCs the estimated CPU is too high (see Documentation/MPC_PLATFORM.md), so they are listed as not recommended.
test -f "$OUT/VST/lyricore-arm64.so" && test -f "$OUT/VST/lyricore-arm32.so"
"$SDK/.sdk-tools/host_sim" "$PROJ/build/native/lyricore.so" test --seconds 3 --wav "$PROJ/build/test.wav"
for b in 32 512; do "$SDK/.sdk-tools/host_sim" "$PROJ/build/native/lyricore.so" test --block "$b" --playing --seed 99 | tail -1; done
( cd "$SDK" && python3 tools/preview_ui.py "$PROJ" | tail -1 )
MPC_SDK="$SDK" "$HERE/tests/run_tests.sh"
if [[ "${1:-}" == "--package" ]]; then ( cd "$SDK" && python3 tools/package.py "$PROJ" ); fi
