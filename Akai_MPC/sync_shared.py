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
print(f"copied {n} shared sources and the lyricore/ headers into {SRC}")
