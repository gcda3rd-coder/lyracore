#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
# Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
"""Checks the MPC desktop-software libraries that `build.py --desktop` made (they cannot be loaded on Linux):
every platform is listed in the built plugin.json, the file exists, it is the right format and CPU, it exports
VSTPluginMain, and (Windows) it needs no DLL beyond the system ones (no MinGW runtime to ship).

    python3 check_desktop_libs.py "<built plugin folder>"
Exit code 0 when all checks pass. Standard library only; uses llvm-nm for Mach-O exports when it is installed."""
import json
import os
import shutil
import struct
import subprocess
import sys

EXPECT = {  # plugin.json key: (format, machine)
    "macOS-arm64": ("macho", 0x0100000C),     # CPU_TYPE_ARM64
    "macOS-intel64": ("macho", 0x01000007),   # CPU_TYPE_X86_64
    "windows-intel64": ("pe", 0x8664),        # IMAGE_FILE_MACHINE_AMD64
    "windows-arm64": ("pe", 0xAA64),          # IMAGE_FILE_MACHINE_ARM64
}
MAX_MINOS = {"macOS-arm64": (11, 0), "macOS-intel64": (10, 15)}  # macOS refuses a library built for a newer macOS
SYSTEM_DLLS = ("kernel32.dll", "user32.dll", "ntdll.dll")  # plus api-ms-win-crt-* (the Universal CRT, part of Windows 10+)


def pe_info(data):
    """(machine, exported names, imported DLL names) of a PE file."""
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    assert data[pe:pe + 4] == b"PE\0\0", "not a PE file"
    machine, nsec = struct.unpack_from("<HH", data, pe + 4)
    opt_size = struct.unpack_from("<H", data, pe + 20)[0]
    opt = pe + 24
    assert struct.unpack_from("<H", data, opt)[0] == 0x20B, "not PE32+"
    dirs = opt + 112
    sections = []
    for i in range(nsec):
        s = opt + opt_size + 40 * i
        vsize, va, rsize, raw = struct.unpack_from("<IIII", data, s + 8)
        sections.append((va, max(vsize, rsize), raw))

    def off(rva):
        for va, size, raw in sections:
            if va <= rva < va + size:
                return rva - va + raw
        raise ValueError("RVA outside sections")

    def cstr(o):
        return data[o:data.index(b"\0", o)].decode("ascii", "replace")

    exports, imports = [], []
    exp_rva = struct.unpack_from("<I", data, dirs)[0]
    if exp_rva:
        e = off(exp_rva)
        n_names = struct.unpack_from("<I", data, e + 24)[0]
        names_rva = struct.unpack_from("<I", data, e + 32)[0]
        for i in range(n_names):
            exports.append(cstr(off(struct.unpack_from("<I", data, off(names_rva) + 4 * i)[0])))
    imp_rva = struct.unpack_from("<I", data, dirs + 8)[0]
    if imp_rva:
        d = off(imp_rva)
        while True:
            name_rva = struct.unpack_from("<I", data, d + 12)[0]
            if not name_rva:
                break
            imports.append(cstr(off(name_rva)))
            d += 20
    return machine, exports, imports


def macho_info(data):
    """(minimum macOS as (major, minor), install name) from a 64-bit Mach-O's load commands."""
    ncmds = struct.unpack_from("<I", data, 16)[0]
    o, minos, install = 32, None, None
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", data, o)
        if cmd == 0x32:      # LC_BUILD_VERSION
            v = struct.unpack_from("<I", data, o + 12)[0]
            minos = (v >> 16, (v >> 8) & 0xFF)
        elif cmd == 0x24:    # LC_VERSION_MIN_MACOSX
            v = struct.unpack_from("<I", data, o + 8)[0]
            minos = (v >> 16, (v >> 8) & 0xFF)
        elif cmd == 0x0D:    # LC_ID_DYLIB
            name_off = struct.unpack_from("<I", data, o + 8)[0]
            install = data[o + name_off:data.index(b"\0", o + name_off)].decode("utf-8", "replace")
        o += size
    return minos, install


def main():
    built = sys.argv[1]
    manifest = json.load(open(os.path.join(built, "plugin.json"), encoding="utf-8"))
    nm = shutil.which("llvm-nm")
    failed = 0
    for key, (fmt, machine) in EXPECT.items():
        problems = []
        rel = manifest.get(key)
        if not rel:
            print("FAIL %-16s not listed in plugin.json" % key)
            failed += 1
            continue
        path = os.path.join(built, rel)
        if fmt == "macho":
            path = os.path.join(path, "Contents", "MacOS", "lyricore")
        if not os.path.isfile(path):
            print("FAIL %-16s missing %s" % (key, path))
            failed += 1
            continue
        data = open(path, "rb").read()
        if fmt == "pe":
            m, exports, imports = pe_info(data)
            if m != machine:
                problems.append("machine 0x%x" % m)
            if "VSTPluginMain" not in exports:
                problems.append("VSTPluginMain not exported")
            extra = [d for d in imports if not d.lower().startswith("api-ms-win-crt-") and d.lower() not in SYSTEM_DLLS]
            if extra:
                problems.append("needs DLLs that Windows does not have: " + ", ".join(extra))
            detail = "%d imports (%s)" % (len(imports), ", ".join(sorted(set(i.lower() for i in imports if "crt" not in i.lower()))) or "-")
        else:
            magic, cpu = struct.unpack_from("<II", data, 0)
            if magic != 0xFEEDFACF:
                problems.append("not a 64-bit Mach-O")
            if cpu != machine:
                problems.append("cpu 0x%x" % cpu)
            minos, install = macho_info(data)
            if minos is None or minos > MAX_MINOS[key]:
                problems.append("minimum macOS %s (needs %d.%d or lower)" % (minos and "%d.%d" % minos, *MAX_MINOS[key]))
            if install and install.startswith("/"):
                problems.append("install name is a build-machine path: " + install)
            detail = "Mach-O, macOS %d.%d+" % minos if minos else "Mach-O"
            if nm:
                syms = subprocess.run([nm, "-gU", path], capture_output=True, text=True).stdout
                if "_VSTPluginMain" not in syms:
                    problems.append("VSTPluginMain not exported")
            else:
                detail += " (export not checked: no llvm-nm)"
            if not os.path.isfile(os.path.join(built, rel, "Contents", "Info.plist")):
                problems.append("bundle has no Info.plist")
        print("%s %-16s %s, %d KB, %s" % ("FAIL" if problems else "ok  ", key, rel, len(data) // 1024,
                                          "; ".join(problems) if problems else detail))
        failed += bool(problems)
    print("%d desktop libraries checked, %d failed" % (len(EXPECT), failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
