#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
# Makes the release zips in dist/ from builds that already passed their tests:
#   build-desktop/ (Build_Scripts/build_and_test.sh --desktop) and the MPC build (Akai_MPC/build_mpc.sh --desktop --package).
#   Build_Scripts/package_release.sh [out_dir]
# Zips: Lyricore-<v>-Linux-x64.zip (VST3 + Standalone, stripped), lyricore-<v>-mpc.zip,
#       lyricore-<v>-mpc-and-desktop-unsigned.zip, Lyricore-<v>-source.zip (git archive of HEAD), SHA256SUMS.txt.
# The stripped VST3 is checked again (host check, and pluginval if PLUGINVAL is set) before it is zipped.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
OUT="${1:-$ROOT/dist}"
VER="$(sed -n 's/^project(LyricoreVocalSuite VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)"
MPCVER="$(python3 -c 'import json;print(json.load(open("Akai_MPC/Lyricore/plugin.json"))["version"])')"
DESKVER="$(sed -n 's/^ *VERSION \([0-9.]*\)$/\1/p' Desktop/CMakeLists.txt)"
[[ "$VER" == "$MPCVER" && "$VER" == "$DESKVER" ]] || { echo "version mismatch: project $VER, MPC $MPCVER, desktop $DESKVER" >&2; exit 1; }
[[ -z "$(git status --porcelain --untracked-files=no)" ]] || { echo "commit first: the source zip is made from HEAD" >&2; exit 1; }
mkdir -p "$OUT"
STAGE="$(mktemp -d)"; trap 'rm -rf "$STAGE"' EXIT

# Desktop, Linux x64
ART=build-desktop/Desktop/Lyricore_artefacts/Release
D="$STAGE/Lyricore-$VER-Linux-x64"
mkdir -p "$D"
cp -R "$ART/VST3/Lyricore.vst3" "$D/"
cp "$ART/Standalone/Lyricore" "$D/Lyricore-Standalone"
strip --strip-unneeded "$D/Lyricore.vst3/Contents/x86_64-linux/Lyricore.so"
strip "$D/Lyricore-Standalone"
GUI=(); [[ -z "${DISPLAY:-}" ]] && GUI=(xvfb-run -a)
"${GUI[@]}" build-desktop/Desktop/lyricore_host_check_artefacts/Release/lyricore_host_check "$D/Lyricore.vst3" | tail -1
if [[ -n "${PLUGINVAL:-}" ]]; then "${GUI[@]}" "$PLUGINVAL" --strictness-level 10 --timeout-ms 900000 --validate "$D/Lyricore.vst3" | tail -1; fi
cp LICENSE "$D/"
cp Shared_DSP/third_party/world/LICENSE.txt "$D/WORLD-LICENSE.txt"
cp "Documentation/RELEASE_$VER.md" "$D/RELEASE_NOTES.md"
cat > "$D/INSTALL.txt" <<EOF
Lyricore Vocal Suite $VER - Linux x86-64 (VST3 + Standalone)

VST3: copy Lyricore.vst3 into ~/.vst3 (just you) or /usr/lib/vst3 (everyone), then rescan plugins in your DAW.
Standalone: run ./Lyricore-Standalone.

Needs glibc 2.38 and libstdc++ from GCC 13 or newer (Ubuntu 24.04, Debian 13, Fedora 39 or later), plus
fontconfig and freetype. Built on Ubuntu 24.04.

Free software under the GNU AGPL v3 or later (LICENSE). Source: Lyricore-$VER-source.zip.
EOF
(cd "$STAGE" && zip -qr9 "$OUT/Lyricore-$VER-Linux-x64.zip" "Lyricore-$VER-Linux-x64")

# MPC zips (made by build_mpc.sh --desktop --package)
for z in "lyricore-$VER-mpc.zip" "lyricore-$VER-mpc-and-desktop-unsigned.zip"; do
  test -f "Akai_MPC/Lyricore/dist/$z" || { echo "missing Akai_MPC/Lyricore/dist/$z: run Akai_MPC/build_mpc.sh --desktop --package" >&2; exit 1; }
  cp "Akai_MPC/Lyricore/dist/$z" "$OUT/"
done

# Source (AGPL: the complete corresponding source of the binaries above)
git archive --format=zip --prefix="Lyricore-$VER-source/" -o "$OUT/Lyricore-$VER-source.zip" HEAD

(cd "$OUT" && sha256sum "Lyricore-$VER-Linux-x64.zip" "lyricore-$VER-mpc.zip" "lyricore-$VER-mpc-and-desktop-unsigned.zip" \
  "Lyricore-$VER-source.zip" > SHA256SUMS.txt && cat SHA256SUMS.txt)
