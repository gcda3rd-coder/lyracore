# SPDX-License-Identifier: AGPL-3.0-or-later
# Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
# Copies the shared engine (parameters, DSP, presets, morph) into the MPC plugin project, because the MPC SDK
# compiles a project's src/*.cpp with src/ on the include path. Run before tools/build.py:
#   python3 Akai_MPC/sync_shared.py
import glob, os, shutil

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SRC = os.path.join(HERE, "Lyricore", "src")

inc = os.path.join(SRC, "lyricore")
shutil.rmtree(inc, ignore_errors=True)
for lib in ("Shared_Parameters", "Shared_DSP", "Morph_Engine"):
    shutil.copytree(os.path.join(ROOT, lib, "include", "lyricore"), inc, dirs_exist_ok=True)
for f in glob.glob(os.path.join(SRC, "shared_*.cpp")):
    os.remove(f)
n = 0
for lib in ("Shared_Parameters", "Shared_DSP", "Morph_Engine"):
    for f in sorted(glob.glob(os.path.join(ROOT, lib, "src", "**", "*.cpp"), recursive=True)):
        shutil.copy(f, os.path.join(SRC, "shared_" + os.path.basename(f)))
        n += 1
# the WORLD vocoder (Tune Sound Best; modified BSD): its sources, and its world/ headers
wdir = os.path.join(ROOT, "Shared_DSP", "third_party", "world")
shutil.rmtree(os.path.join(SRC, "world"), ignore_errors=True)
shutil.copytree(os.path.join(wdir, "world"), os.path.join(SRC, "world"))
for f in sorted(glob.glob(os.path.join(wdir, "*.cpp"))):
    shutil.copy(f, os.path.join(SRC, "shared_world_" + os.path.basename(f)))
    n += 1
# its licence ships inside the plugin folder (Content/ is copied beside Plugin Skins/)
os.makedirs(os.path.join(SRC, "..", "Content"), exist_ok=True)
shutil.copy(os.path.join(wdir, "LICENSE.txt"), os.path.join(SRC, "..", "Content", "WORLD-LICENSE.txt"))
print(f"copied {n} shared sources and the lyricore/ and world/ headers into {SRC}")
