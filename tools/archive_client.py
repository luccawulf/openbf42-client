#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Archive and verify the installed local native build before replacing its ZIP."""
import filecmp
import plistlib
import re
import subprocess
import tempfile
import zipfile
from pathlib import Path

from audit_release import ROOT, bundle as audit_bundle

def uuid(path):
    return subprocess.check_output(["dwarfdump", "--uuid", path], text=True).split()[1]

def version_parts(value):
    parts = tuple(map(int, value.split(".")))
    return parts + (0,) * (3 - len(parts))

def archive_tree(directory, destination):
    """Copy only file bytes and the executable bit, never Finder metadata, IDs or timestamps."""
    seen = set()
    with zipfile.ZipFile(destination, "x", compression=zipfile.ZIP_DEFLATED) as output:
        for path in sorted(directory.rglob("*")):
            if path.is_symlink():
                raise ValueError("Release trees must not contain links")
            if path.is_dir():
                continue
            name = path.relative_to(directory.parent).as_posix()
            if not path.is_file() or name.casefold() in seen:
                raise ValueError("Unexpected file or duplicate ZIP member")
            seen.add(name.casefold())
            entry = zipfile.ZipInfo(name)
            entry.create_system = 3
            entry.external_attr = (0o100755 if path.stat().st_mode & 0o111 else 0o100644) << 16
            output.writestr(entry, path.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)

def archive():
    app = ROOT.parent / "OpenBF42 Client.app"
    info = plistlib.loads((app / "Contents/Info.plist").read_bytes())
    if info != plistlib.loads((ROOT / "Info.plist").read_bytes()):
        raise ValueError("Installed app and source versions differ")
    version = info["CFBundleVersion"]
    if not version.isdecimal():
        raise ValueError("Expected a numeric CFBundleVersion")
    destination = ROOT.parent / f"OpenBF42-Client-{version}-macOS-arm64.zip"
    # Create alongside the destination so the verified file can be renamed atomically.
    # iCloud/Finder may attach forbidden metadata to extracted bundles under
    # Documents. Verify the archive in a native temporary directory.
    with tempfile.TemporaryDirectory(prefix=".openbf42-zip-", dir=destination.parent) as temp, \
         tempfile.TemporaryDirectory(prefix="openbf42-verify-") as verify:
        stage = Path(temp)
        zipped = stage / destination.name
        archive_tree(app, zipped)
        audit_bundle(zipped)
        restored = Path(verify) / app.name
        subprocess.run(["ditto", "-x", "-k", "--noextattr", zipped, restored.parent], check=True)
        subprocess.run(["codesign", "--verify", "--deep", "--strict", restored], check=True)
        for name, source in (("MacOS/bfview", "bfview"), ("MacOS/OpenBF42Setup", "OpenBF42Setup"),
                             ("MacOS/OpenBF42Import", "OpenBF42Import"), ("MacOS/OpenBF42Archive", "rfa-import-reader"),
                             ("Frameworks/libOpenBF42Movie.dylib", "libOpenBF42Movie.dylib")):
            executable = restored / "Contents" / name
            if subprocess.check_output(["lipo", "-archs", executable], text=True).strip() != "arm64":
                raise ValueError("Unexpected binary architecture: " + name)
            if name in ("MacOS/OpenBF42Import", "MacOS/OpenBF42Archive"):
                linked = subprocess.check_output(["otool","-L",executable],text=True).splitlines()[1:]
                if not linked or not all(row.strip().startswith(("/usr/lib/","/System/Library/")) for row in linked):
                    raise ValueError("Import helper requires external libraries")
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
