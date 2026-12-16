#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Inventory publication candidates locally. Reports paths and categories, never matching text."""
import argparse
from collections import defaultdict
import hashlib
import io
from import_inventory import SCRIPTS
import json
from pathlib import Path, PurePosixPath
import re
import stat
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
RULES = {
    "local home path": rb"/Users/[A-Za-z0-9_.-]+/",
    "formatted product key": rb"(?<![0-9A-Za-z])(?:[0-9]{4}-[0-9]{7}-[0-9]{7}-[0-9]{4}|(?:[0-9A-Z]{4}-){4}[0-9A-Z]{4})(?![0-9A-Za-z])",
    "unformatted numeric product-key length": rb"(?<![0-9a-zA-Z])[0-9]{22}(?![0-9a-zA-Z])",
    "dense numeric table": rb"(?i)(?:0x(?:[0-9a-f]{8}u?|[0-9a-f]+\.[0-9a-f]+p[+-][0-9]+f)\s*,\s*){16}",
    "private key material": rb"-----BEGIN (?:RSA |EC |OPENSSH )?PRIVATE KEY-----",
    "provider token": rb"\b(?:gh[pousr]_[0-9A-Za-z]{30,}|github_pat_[0-9A-Za-z_]{50,}|sk-proj-[0-9a-zA-Z_-]{50,})",
    "instruction byte evidence": rb'(?i)"(?:instruction_bytes|bytes)"\s*:\s*"[0-9a-f ]{8,}"',
    "long encoded data": rb"(?<![0-9a-fA-F])[0-9a-fA-F]{160,}(?![0-9a-fA-F])",
    "possible decompiler output": rb"\b(?:uVar|iVar|pcVar|puVar)[0-9]+\b",
    "authored script excerpt": rb"(?im)^\s*(?:ObjectTemplate|GeometryTemplate)\.(?:create|addTemplate|setPosition|setRotation)\s",
}
PATTERNS = {label: re.compile(rule) for label, rule in RULES.items()}
MEDIA = set(".rfa .exe .dll .con .rs .sm .tm .skn .dds .tga .bik .wav .ogg .mp3 .raw .baf .ske .bsp .pcap .pcapng .gpr".split())

def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT)

def history():
    # -m includes merge resolutions. Include all names even for identical blobs at different paths.
    entries = git("log", "--all", "--full-history", "-m", "--raw", "--no-renames",
                  "--no-abbrev", "--format=", "-z").split(b"\0")
    names = defaultdict(set)
    findings = defaultdict(set)
    for header, raw_path in zip(entries[::2], entries[1::2]):
        _, mode, _, oid, change = header.strip().split()
        if change == b"D":
            continue
        path = raw_path.decode("utf-8", "surrogateescape")
        if mode not in (b"100644", b"100755"):
            findings["unreviewed special file"].add(path)
            if mode == b"160000":
                continue
        names[oid].add(path)
    with subprocess.Popen(["git", "cat-file", "--batch"], cwd=ROOT, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as stream:
        for oid, paths in names.items():
            stream.stdin.write(oid + b"\n")
            stream.stdin.flush()
            actual, kind, length = stream.stdout.readline().split()
            if actual != oid or kind != b"blob":
                raise ValueError("Unexpected Git object")
            data = stream.stdout.read(int(length))
            if len(data) != int(length) or stream.stdout.read(1) != b"\n":
                raise ValueError("Incomplete Git object")
            for path in paths:
                if PurePosixPath(path).suffix.lower() in MEDIA:
                    findings["game asset, executable or capture extension"].add(path)
                is_icon = path == "resources/OpenBF42.icns" and data[:4] == b"icns"
                is_readme_icon = (path == "resources/OpenBF42.png" and hashlib.sha256(data).hexdigest()
                                  == "d7e73904eac80938cdf7e773c3cb40c5f5ce3e07b7430495293385ff570b28ca")
                if b"\0" in data and not (is_icon or is_readme_icon):
                    findings["unreviewed binary blob"].add(path)
            if b"\0" not in data:
                for label, pattern in PATTERNS.items():
                    if pattern.search(data):
                        findings[label].update(paths)
        stream.stdin.close()
        if stream.wait():
            raise ValueError("Git history read failed")
    # Commit/tag messages and contributor email become public along with branch history.
    metadata = git("log", "--all", "-z", "--format=%H%x00%B").split(b"\0")
    records = list(zip(metadata[::2], metadata[1::2]))
    for ref in git("for-each-ref", "--format=%(objecttype) %(objectname)", "refs/tags").splitlines():
        kind, object_id = ref.split()
        if kind == b"tag":
            records.append((object_id, git("cat-file", "tag", object_id)))
    for object_id, message in records:
        for label, pattern in PATTERNS.items():
            if pattern.search(message):
                findings[label].add("Git metadata " + object_id[:12].decode("ascii"))
    addresses = set(git("log", "--all", "--format=%ae%n%ce").splitlines())
    personal = sum(1 for value in addresses if value and not value.lower().endswith(b"@users.noreply.github.com"))
    print(json.dumps({"reachable_commits": int(git("rev-list", "--count", "--all")),
                      "distinct_contributor_emails_outside_github_noreply": personal,
                      "unique_blobs": len(names), "tracked_paths_at_head": len(git("ls-tree", "-r", "-z", "--name-only", "HEAD").split(b"\0")) - 1,
                      "paths_for_review": {k: sorted(v) for k, v in sorted(findings.items())}}, indent=2))
    return bool(findings)

# Every distributed resource is matched against a named source, including the
# exact FFmpeg tarball verified by the build recipe. Signatures can vary by build.
RESOURCES = {
    "Info.plist": "Info.plist",
    "Resources/OpenBF42.icns": "resources/OpenBF42.icns",
    "Resources/Licenses/LICENSE": "LICENSE",
    "Resources/Licenses/THIRD_PARTY.md": "THIRD_PARTY.md",
    "Resources/Licenses/Blender-reference-MIT.txt": "vendor/blender_reference/LICENSE",
    "Resources/Licenses/miniLZO-header.txt": "vendor/minilzo/minilzo.h",
    "Resources/FFmpeg/NOTICE.txt": "vendor/front_movie/NOTICE.txt",
    "Resources/FFmpeg/COPYING.LGPLv2.1": "vendor/front_movie/COPYING.LGPLv2.1",
    "Resources/FFmpeg/build_front_movie.sh": "tools/build_front_movie.sh",
    "Resources/FFmpeg/front_movie_codec.c": "tools/front_movie_codec.c",
    "Resources/FFmpeg/front_movie_codec.h": "src/front_movie_codec.h",
}
FFMPEG = "Resources/FFmpeg/ffmpeg-7.1.5.tar.xz"
FFMPEG_SHA = "de668509caf9e35e3cd162473441fdb29538c6d96ed080292b3cf9e6fc5d558f"
RESOURCES.update({"Resources/Import/"+name:"tools/"+name for name in SCRIPTS})
PYTHON_LICENSE = "Resources/Python/LICENSE.txt"
PYTHON_LIB = "Resources/Python/stdlib.zip"
SIGNED = {"MacOS/OpenBF42Import","MacOS/OpenBF42Archive","MacOS/bfview", "MacOS/OpenBF42Setup", "Frameworks/libOpenBF42Movie.dylib", "_CodeSignature/CodeResources"}

def bundle(archive):
    prefix = "OpenBF42 Client.app/Contents/"
    expected = {prefix + p for p in set(RESOURCES) | SIGNED | {FFMPEG, PYTHON_LICENSE, PYTHON_LIB}}
    directories = {str(d) + "/" for p in expected for d in PurePosixPath(p).parents if str(d) != "."}
    with zipfile.ZipFile(archive) as files:
        seen = set()
        for item in files.infolist():
            path = item.filename
            mode = stat.S_IFMT(item.external_attr >> 16)
            if path in seen or path not in (directories if item.is_dir() else expected):
                raise ValueError("Unexpected or duplicate ZIP member: " + path)
            seen.add(path)
            if mode not in (0, stat.S_IFDIR if item.is_dir() else stat.S_IFREG):
                raise ValueError("Unexpected file type: " + path)
            if item.is_dir():
                continue
            name = path[len(prefix):]
            data = files.read(item)
            if name in RESOURCES and data != (ROOT / RESOURCES[name]).read_bytes():
                raise ValueError("Resource differs from source: " + path)
            if name == FFMPEG and hashlib.sha256(data).hexdigest() != FFMPEG_SHA:
                raise ValueError("FFmpeg source digest differs")
            if name == PYTHON_LICENSE and hashlib.sha256(data).hexdigest() != "5bb6b58469c3cf7e8e39b9db1e3bff1ce18998d37395fd15ce68008991c83656":
                raise ValueError("Python notices do not match the pinned runtime")
            if name == PYTHON_LIB:
                # Different build hosts may use different DEFLATE implementations.
                # Pin the ordered names and uncompressed bytes of the standard library modules.
                with zipfile.ZipFile(io.BytesIO(data)) as lib:
                    if lib.comment or any(i.extra or i.comment for i in lib.infolist()):
                        raise ValueError("Unexpected Python library metadata")
                    digest = hashlib.sha256(b"".join(i.filename.encode()+b"\0"+hashlib.sha256(lib.read(i)).digest()
                                                   for i in lib.infolist())).hexdigest()
                    if digest != "282a67508d41a8696715e3a3b278a296c5ed926df8dc144c0df35c8b7c68806d":
                        raise ValueError("Unreviewed Python library content")
            if name in SIGNED:
                for label in ("formatted product key", "unformatted numeric product-key length", "provider token", "private key material", "local home path"):
                    if PATTERNS[label].search(data):
                        raise ValueError(label + " in " + path)
        if expected - seen:
            raise ValueError("Missing ZIP members: " + ", ".join(sorted(expected - seen)))
    print(f"Verified all {len(expected)} package files, bundled source and license notices.")
    return False

if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    ops = args.add_mutually_exclusive_group(required=True)
    ops.add_argument("--history", action="store_true")
    ops.add_argument("--zip", type=Path)
    options = args.parse_args()
    try:
        sys.exit(int(history() if options.history else bundle(options.zip)))
    except (OSError, ValueError, zipfile.BadZipFile, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
