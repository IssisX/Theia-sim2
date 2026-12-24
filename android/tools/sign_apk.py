#!/usr/bin/env python3
"""Turns an unsigned build into an update of the app that is already on the phone, or refuses.

An update keeps saved runs and settings only if Android takes it as the same app: same id, same key, higher version.
So the APK handed out last is compared with the new one before anything is written.

Usage: THEIA_KEYSTORE_PASSWORD=... sign_apk.py NEW.apk HANDED_OUT_LAST.apk KEYSTORE OUT.apk
Needs apksigner and aapt or aapt2, from the Android SDK or as packages of Ubuntu. The key belongs to the owner
of the app and never into this repository.
"""
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

# The key of every APK handed out so far. A fingerprint is public: each APK shows it.
CERTIFICATE = "cbdb95ac912701908b5f60f456a39974e6c2fa67903e93a7406a1cdb6e1fb4b7"


def tool(*names):
    sdk = os.environ.get("ANDROID_HOME")
    for name in names:
        found = sorted(pathlib.Path(sdk, "build-tools").glob(f"*/{name}")) if sdk else []
        if path := shutil.which(name) or (found and str(found[-1])):
            return path
    sys.exit(f"{' or '.join(names)} is missing")


def output(*cmd):
    done = subprocess.run([str(c) for c in cmd], capture_output=True, text=True)
    if done.returncode:
        sys.exit(f"{cmd[0]} failed: {done.stderr.strip() or done.stdout.strip()}")
    return done.stdout


def identity(apk):
    found = re.search(r"package: name='([^']+)' versionCode='(\d+)'", output(tool("aapt2", "aapt"), "dump", "badging", apk))
    return found[1], int(found[2])


def certificates(apk):
    return set(re.findall(r"certificate SHA-256 digest: (\w+)", output(tool("apksigner"), "verify", "--print-certs", apk)))


def aligned(apk):
    """Whether every native library begins at a multiple of 16 KB, or Android 15 and up may refuse to load it."""
    with zipfile.ZipFile(apk) as z, open(apk, "rb") as f:
        for entry in z.infolist():
            if entry.filename.endswith(".so") and entry.compress_type == zipfile.ZIP_STORED:
                f.seek(entry.header_offset + 26)
                if (entry.header_offset + 30 + sum(struct.unpack("<HH", f.read(4)))) % 16384:
                    return False
    return True


def main(new, last, keystore, out):
    (app, version), (last_app, last_version) = identity(new), identity(last)
    if certificates(last) != {CERTIFICATE}:
        sys.exit("The APK handed out last has another key. Find out which one is on the phone before going on.")
    if app != last_app:
        sys.exit(f"{app} is another app than {last_app}")
    if version <= last_version:
        sys.exit(f"Version {version} is not above {last_version}: Android would refuse it, or lose track of what is newer")
    with tempfile.TemporaryDirectory(dir=pathlib.Path(out).resolve().parent) as folder:
        signed = pathlib.Path(folder, "signed.apk")
        output(tool("apksigner"), "sign", "--ks", keystore, "--ks-pass", "env:THEIA_KEYSTORE_PASSWORD",
               "--v1-signing-enabled", "false", "--out", signed, new)
        if certificates(signed) != {CERTIFICATE}:
            sys.exit("That is not the key of the APKs handed out so far")
        if not aligned(signed):
            sys.exit("The native libraries lost their 16 KB alignment")
        os.replace(signed, out)
    print(f"{out}: {app}, version {last_version} -> {version}, same key. It installs over the app and keeps its data.")


if len(sys.argv) != 5:
    sys.exit(__doc__)
main(*sys.argv[1:])
