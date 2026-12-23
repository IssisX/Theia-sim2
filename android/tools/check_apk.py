#!/usr/bin/env python3
"""Checks finished APKs: manifest, native libraries and 16 KB page alignment.

Usage: check_apk.py DEBUG_APK RELEASE_APK   (needs the Android SDK in ANDROID_HOME)
"""
import os
import pathlib
import struct
import subprocess
import sys
import zipfile

PAGE = 16384
problems = []


def newest_tool(name):
    tools = pathlib.Path(os.environ["ANDROID_HOME"], "build-tools").glob(f"*/{name}")
    return max(tools, key=lambda p: [int(n) for n in p.parent.name.split("-")[0].split(".")])


def expect(ok, what):
    print(("ok       " if ok else "PROBLEM  ") + what)
    if not ok:
        problems.append(what)


def load_alignments(elf):
    """Alignment of every PT_LOAD segment of a 64-bit little-endian ELF file."""
    offset = struct.unpack_from("<Q", elf, 32)[0]
    size, count = struct.unpack_from("<HH", elf, 54)
    for i in range(count):
        header = struct.unpack_from("<IIQQQQQQ", elf, offset + i * size)
        if header[0] == 1:
            yield header[7]


def check(apk, abis):
    print(apk)
    run = lambda *cmd: subprocess.run([str(c) for c in cmd], capture_output=True, text=True)
    badging = run(newest_tool("aapt2"), "dump", "badging", apk).stdout
    expect("package: name='com.issisx.theia'" in badging, "application id")
    expect("dkVersion:'33'" in badging, "minimum Android 13 (API 33)")
    expect("targetSdkVersion:'36'" in badging, "targets API 36")
    expect("launchable-activity: name='com.issisx.theia.MainActivity'" in badging, "launcher entry")
    expect("android.permission.VIBRATE" in badging, "vibration permission")
    expect("android.permission.INTERNET" not in badging, "no internet permission")
    tree = run(newest_tool("aapt2"), "dump", "xmltree", "--file", "AndroidManifest.xml", apk).stdout
    expect("android.hardware.vulkan.version" in tree and ("0x403000" in tree or str(0x403000) in tree), "requires Vulkan 1.3")
    print("\n".join(l for l in (badging + tree).splitlines() if "vulkan" in l or "version(" in l))

    with zipfile.ZipFile(apk) as z:
        libs = [n for n in z.namelist() if n.startswith("lib/") and n.endswith(".so")]
        expect({n.split("/")[1] for n in libs} == abis, f"ABIs {sorted(abis)}")
        for abi in sorted(abis):
            expect(f"lib/{abi}/libtheia.so" in libs, f"libtheia.so for {abi}")
        for n in libs:
            expect(all(a % PAGE == 0 for a in load_alignments(z.read(n))), f"16 KB segments in {n}")
    aligned = run(newest_tool("zipalign"), "-c", "-P", "16", "4", apk)
    expect(aligned.returncode == 0, "16 KB zip alignment")


check(sys.argv[1], {"arm64-v8a", "x86_64"})
check(sys.argv[2], {"arm64-v8a"})
if problems:
    print(f"::error title=APK check::{'; '.join(problems)}")
    sys.exit(1)
print("::notice title=APK check::manifest, ABIs and 16 KB alignment are right in both APKs")
