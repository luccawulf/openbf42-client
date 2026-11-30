#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Archive and verify the installed local native build before replacing its ZIP."""
import filecmp
import plistlib
import re
import subprocess
import tempfile
from pathlib import Path

from audit_release import ROOT, bundle as audit_bundle

def uuid(path):
    return subprocess.check_output(["dwarfdump", "--uuid", path], text=True).split()[1]

def version_parts(value):
    parts = tuple(map(int, value.split(".")))
    return parts + (0,) * (3 - len(parts))

def archive():
    app = ROOT.parent / "OpenBF42 Client.app"
    info = plistlib.loads((app / "Contents/Info.plist").read_bytes())
    if info != plistlib.loads((ROOT / "Info.plist").read_bytes()):
        raise ValueError("Installed app and source versions differ")
    version = info["CFBundleVersion"]
    if not version.isdecimal():
        raise ValueError("Expected a numeric CFBundleVersion")
    destination = ROOT.parent / f"OpenBF42-Client-{version}-arm64.zip"
    # Create alongside the destination so the verified file can be renamed atomically.
    # iCloud/Finder may attach forbidden metadata to extracted bundles under
    # Documents. Verify the archive in a native temporary directory.
    with tempfile.TemporaryDirectory(prefix=".openbf42-zip-", dir=destination.parent) as temp, \
         tempfile.TemporaryDirectory(prefix="openbf42-verify-") as verify:
        stage = Path(temp)
        zipped = stage / destination.name
        subprocess.run(["ditto", "-c", "-k", "--keepParent", "--norsrc", "--noextattr",
                        "--noqtn", app, zipped], check=True)
        audit_bundle(zipped)
        restored = Path(verify) / app.name
        subprocess.run(["ditto", "-x", "-k", "--noextattr", zipped, restored.parent], check=True)
        subprocess.run(["codesign", "--verify", "--deep", "--strict", restored], check=True)
        for name, source in (("MacOS/bfview", "bfview"), ("MacOS/OpenBF42Setup", "OpenBF42Setup"),
                             ("Frameworks/libOpenBF42Movie.dylib", "libOpenBF42Movie.dylib")):
            executable = restored / "Contents" / name
            if subprocess.check_output(["lipo", "-archs", executable], text=True).strip() != "arm64":
                raise ValueError("Unexpected binary architecture: " + name)
            build = subprocess.check_output(["xcrun", "vtool", "-show-build", executable], text=True)
            minimum = re.search(r"^\s*minos\s+(\S+)", build, re.MULTILINE)
            if not minimum or version_parts(minimum[1]) != version_parts(info["LSMinimumSystemVersion"]):
                raise ValueError("Binary and Info.plist minimum macOS versions differ: " + name)
            if not filecmp.cmp(executable, app / "Contents" / name, shallow=False):
                raise ValueError("Archive differs from signed app: " + name)
            if uuid(executable) != uuid(ROOT / "build" / source):
                raise ValueError("Signed binary differs from the current build: " + name)
        zipped.replace(destination)
    print(destination)

if __name__ == "__main__":
    archive()
