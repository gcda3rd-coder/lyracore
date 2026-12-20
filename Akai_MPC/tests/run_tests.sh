#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Builds and runs the MPC edition's own tests natively. Needs the MPC Plugin SDK (MPC_SDK, default ../mpc-sdk).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SDK="${MPC_SDK:-$HERE/../../../mpc-sdk}"
python3 "$HERE/../sync_shared.py" >/dev/null
OUT="$(mktemp -d)"
SRC="$HERE/../Lyricore/src"
c++ -std=c++17 -O2 -Wall -Wextra -I"$SDK/framework" -I"$SRC" "$HERE/test_mpc.cpp" \
    $(ls "$SRC"/shared_*.cpp) -o "$OUT/test_mpc" -lpthread
"$OUT/test_mpc"
