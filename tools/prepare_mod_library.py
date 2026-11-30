#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Prepare an offline or HTTPS mod library from explicitly selected unpacked folders."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import tempfile

RESERVED = {"bf1942", "xpack1", "xpack2"}
ID = re.compile(r"[a-zA-Z0-9][a-zA-Z0-9_-]{0,79}")
SKIP = {"logs", "savegames", "screenshots", "__macosx"}
SUFFIX = {".exe", ".dll", ".sys", ".lnk", ".app", ".dylib"}

def include(relative):
    parts = [p.lower() for p in relative.parts]
    if any(p.startswith(".") or p in SKIP or p.startswith("cdkey") or Path(p).suffix in SUFFIX for p in parts):
        return False
    if "profiles" in parts:
        following = parts[parts.index("profiles") + 1:]
        if following and following[0] != "default":
            return False
    return True

def fingerprint(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()

def package(source, tree):
    if source.is_symlink() or not source.is_dir() or not ID.fullmatch(source.name) or source.name.lower() in RESERVED:
        raise ValueError(f"Expected an unpacked community mod folder: {source.name}")
    init = next((p for p in source.iterdir() if p.name.lower() == "init.con"), None)
    if not init or init.is_symlink():
        raise ValueError(f"Missing init.con in {source.name}")
    script = init.read_bytes().decode("latin-1")
    names = re.findall(r'(?im)^\s*game\.(?:set)?customgamename\s+(?:"([^"\r\n]+)"|([^\r\n/]+))', script)
    name = ("".join(names[-1]).strip() if names else "") or source.name
    refs = re.findall(r'(?im)^\s*(?:game\.addmodpath|run)\s+"?mods[/\\]([a-z0-9_-]+)(?=[/\\\s"])', script)
    deps = {}
    for ref in refs:
        if ref.lower() != source.name.lower():
            deps.setdefault(ref.lower(), ref)
    contents = []
    for root, dirs, filenames in os.walk(source):
        parent = Path(root)
        dirs[:] = sorted(d for d in dirs if include((parent / d).relative_to(source)))
        for entry in dirs + filenames:
            path = parent / entry
            rel = path.relative_to(source)
            if not include(rel):
                continue
            if path.is_symlink() or any(c in entry for c in "\\:%") or any(ord(c) < 32 for c in entry):
                raise ValueError(f"Unsupported file or link: {rel}")
        for filename in sorted(filenames):
            original = parent / filename
            rel = original.relative_to(source)
            if not include(rel):
                continue
            if not original.is_file():
                raise ValueError(f"Unexpected file type: {rel}")
            dest = tree / "Mods" / source.name / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(original, dest)
            contents.append({"path": rel.as_posix(), "size": dest.stat().st_size, "sha256": fingerprint(dest)})
    if len({f["path"].casefold() for f in contents}) != len(contents):
        raise ValueError(f"Case-insensitive path collision in {source.name}")
    print(f"{source.name}: {len(contents)} files, {sum(f['size'] for f in contents):,} bytes", flush=True)
    return {"id": source.name, "name": name, "requires": list(deps.values()), "files": contents}

def prepare(destination, sources):
    dest = destination.expanduser().absolute()
    if dest.exists() or dest.is_symlink():
        raise ValueError("Choose a new destination directory.")
    if len({p.name.lower() for p in sources}) != len(sources):
        raise ValueError("Duplicate mod folder name.")
    if any(p.resolve() in (dest.resolve(), *dest.resolve().parents) for p in sources):
        raise ValueError("Keep the library outside the source mods.")
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".openbf42-library-", dir=dest.parent) as tmp:
        tree = Path(tmp) / "library"
        mods = [package(p, tree) for p in sources]
        (tree / "catalog.json").write_text(json.dumps({"format": 1, "mods": mods}, indent=2) + "\n", encoding="utf8")
        (tree / ".gitignore").write_text("*\n")
        tree.rename(dest)
    print(dest / "catalog.json")

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    parser.add_argument("mod", nargs="+", type=Path)
    args = parser.parse_args()
    prepare(args.destination, args.mod)
