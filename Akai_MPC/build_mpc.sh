#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
# Builds and tests the MPC edition with the official MPC Plugin SDK
# (https://github.com/inmusic-software/mpc-plugin-builder-sdk, MIT).
#   MPC_SDK=/path/to/mpc-sdk Akai_MPC/build_mpc.sh [--desktop] [--package]
#   --desktop  also build the plugin for the MPC desktop software (macOS arm64/Intel, Windows x64/ARM64), cross-compiled
#              with zig from any computer. Unsigned: macOS needs a Developer ID + notarization to share it (see INSTALL.txt).
#   --package  make the zips in Akai_MPC/Lyricore/dist/: the standalone-MPC zip and, with --desktop, a second zip that
#              also carries the (unsigned) desktop libraries.
# Output: Akai_MPC/Lyricore/build/Lyricore - VST - Lyricore/  (copy it into "VST2 Plugins" on the MPC's drive)
set -euo pipefail
DESKTOP=0; PACKAGE=0
for a in "$@"; do
  case "$a" in
    --desktop) DESKTOP=1 ;;
    --package) PACKAGE=1 ;;
    *) echo "unknown option: $a" >&2; exit 2 ;;
  esac
done
HERE="$(cd "$(dirname "$0")" && pwd)"
SDK="${MPC_SDK:-$HERE/../../mpc-sdk}"
PROJ="$HERE/Lyricore"
OUT="$PROJ/build/Lyricore - VST - Lyricore"

python3 "$HERE/sync_shared.py"
python3 "$HERE/gen_ui.py"
BUILD_ARGS=()
if [[ $DESKTOP == 1 ]]; then BUILD_ARGS+=(--desktop --zig "$HERE/zig_desktop.sh"); fi   # sets the minimum macOS version
( cd "$SDK" && MPC_SDK="$SDK" python3 tools/build.py "$PROJ" "${BUILD_ARGS[@]}" ) | tee "$PROJ/build.log" | grep -E "errors,|ERROR|Build finished"
grep -q "^Build finished: " "$PROJ/build.log"
# Both libraries ship (the SDK validator requires file32). 64-bit MPCs are the supported target; on 32-bit
# MPCs the estimated CPU is too high (see Documentation/MPC_PLATFORM.md), so they are listed as not recommended.
test -f "$OUT/VST/lyricore-arm64.so" && test -f "$OUT/VST/lyricore-arm32.so"
if [[ $DESKTOP == 1 ]]; then
  # all four desktop libraries must be built, export the VST entry point and be listed in the built plugin.json
  python3 "$HERE/tests/check_desktop_libs.py" "$OUT"
fi
"$SDK/.sdk-tools/host_sim" "$PROJ/build/native/lyricore.so" test --seconds 3 --wav "$PROJ/build/test.wav"
for b in 32 512; do "$SDK/.sdk-tools/host_sim" "$PROJ/build/native/lyricore.so" test --block "$b" --playing --seed 99 | tail -1; done
( cd "$SDK" && python3 tools/preview_ui.py "$PROJ" | tail -1 )
MPC_SDK="$SDK" "$HERE/tests/run_tests.sh"
if [[ $PACKAGE == 1 ]]; then
  ( cd "$SDK" && python3 tools/package.py "$PROJ" )
  if [[ $DESKTOP == 1 ]]; then
    VER="$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1]))["version"])' "$PROJ/plugin.json")"
    TMP="$(mktemp -d)"
    ( cd "$SDK" && python3 tools/package.py "$PROJ" --allow-unsigned-desktop --out "$TMP" ) | grep -E "Packaged|zip$"
    mv "$TMP/lyricore-$VER-mpc.zip" "$PROJ/dist/lyricore-$VER-mpc-and-desktop-unsigned.zip"; rmdir "$TMP"
    echo "  $PROJ/dist/lyricore-$VER-mpc-and-desktop-unsigned.zip"
  fi
fi
