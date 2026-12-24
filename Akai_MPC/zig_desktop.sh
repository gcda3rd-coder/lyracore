#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
# zig wrapper that build_mpc.sh --desktop hands to the SDK's build.py (ZIG=...). It passes everything to zig unchanged,
# except for the two macOS targets:
#   * a minimum macOS version: zig's default is the newest macOS it knows (15.0 with zig 0.17), and macOS refuses to
#     load a library built for a newer version than the one running. Apple silicon: 11.0 (the first such macOS);
#     Intel: 10.15.
#   * an install name relative to the bundle, instead of the absolute path of the build folder.
set -euo pipefail
if command -v zig >/dev/null 2>&1; then ZIG=(zig)
elif python3 -c "import ziglang" 2>/dev/null; then ZIG=(python3 -m ziglang)
elif [[ -n "${MPC_SDK:-}" && -x "$MPC_SDK/.sdk-tools/zigenv/bin/python" ]]; then ZIG=("$MPC_SDK/.sdk-tools/zigenv/bin/python" -m ziglang)
else echo "zig_desktop.sh: no zig found (pip install ziglang)" >&2; exit 1; fi
args=(); mac=0; prev=""
for a in "$@"; do
  if [[ "$prev" == "-target" ]]; then
    case "$a" in
      aarch64-macos) a="aarch64-macos.11.0"; mac=1 ;;
      x86_64-macos)  a="x86_64-macos.10.15"; mac=1 ;;
    esac
  fi
  args+=("$a"); prev="$a"
done
if [[ $mac == 1 ]]; then args+=("-Wl,-install_name,@loader_path/lyricore"); fi
exec "${ZIG[@]}" "${args[@]}"
