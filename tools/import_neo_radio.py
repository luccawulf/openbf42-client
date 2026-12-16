#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Install the owned Battlefield Vietnam vehicle playlist in a local Neo installation."""
import argparse
import hashlib
import io
from pathlib import Path, PurePosixPath
import re
import tempfile
import wave

from import_neo_mortar import Resources, child, key


def read_playlist(resources):
    read = getattr(resources, 'read', resources)
    folder = PurePosixPath("BfVietnam/game/Playlists")
    definition = read(folder / "playlists.con").decode("latin-1")
    script = None
    tracks = {}
    in_group = False
    for line in definition.splitlines():
        group = re.fullmatch(r'\s*musicManager\.createGroup\s+"([^"]+)"\s*', line, re.I)
        if group:
            in_group = group[1].casefold() == "us"
        if not in_group:
            continue
        sound = re.fullmatch(r'\s*musicManager\.loadSoundScript\s+"([^"/\\]+)"\s*', line, re.I)
        if sound:
            script = sound[1]
        song = re.fullmatch(r'\s*musicManager\.registerSong\s+(\d+)\s+"([^\t"]+)"\s+[\d.]+\s*', line, re.I)
        if song:
            index = int(song[1])
            if index in tracks:
                raise ValueError("Duplicate registered song index")
            tracks[index] = song[2]
    if not script or not tracks:
        raise ValueError("Missing US playlist registration in the selected game")
    patches = []
    for line in read(folder / script).decode("latin-1").splitlines():
        if line.strip().lower() == "newpatch":
            patches.append(None)
        stream = re.fullmatch(r"\s*stream\s+@ROOT/(Music/[\w./-]+\.wav)\s*", line, re.I)
        if stream:
            if not patches or patches[-1] is not None or ".." in PurePosixPath(stream[1]).parts:
                raise ValueError("Invalid music stream patch")
            patches[-1] = stream[1]
    if any(i >= len(patches) or not patches[i] for i in tracks):
        raise ValueError("Registered song is missing its sound patch")
    return [(tracks[i], patches[i]) for i in sorted(tracks)]


def digest(path):
    result = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            result.update(chunk)
    return result.digest()


def write_playlist(staged, read):
    """Write the original registered music and names into an empty staging folder."""
    rows = []
    staged.mkdir()
    for title, member in read_playlist(read):
        name = PurePosixPath(key(member)).name
        target = staged / name
        data = read(member)
        with wave.open(io.BytesIO(data)) as wav:
            if wav.getcomptype() != "NONE" or not wav.getnframes():
                raise ValueError("Invalid PCM music in " + member)
        if target.exists():
            raise ValueError("Duplicate music filename " + name)
        target.write_bytes(data)
        rows.append(title + "\t" + name)
    (staged / "playlist.tsv").write_text("\n".join(rows) + "\n", encoding="utf-8")
    return len(rows)


def install(vietnam, neo, reader):
    extensions = neo / "openbf42"
    if extensions.resolve() == (Path(__file__).resolve().parents[1] / "mods/DC_Neo/openbf42"):
        raise ValueError("Choose the private installed mod, not the source overlay")
    if extensions.is_symlink() or not (extensions / "manifest").is_file():
        raise ValueError("Choose an installed Desert Combat Neo folder")
    archives = child(vietnam, "Archives")
    game = child(child(archives, "BfVietnam"), "game.rfa")
    resources = Resources([game, child(archives, "music.rfa")], reader)
    radio = extensions / "radio"
    if radio.is_symlink():
        raise ValueError("The destination is a symbolic link")

    with tempfile.TemporaryDirectory(dir=extensions, prefix=".radio-import-") as temp:
        staged = Path(temp) / "radio"
        count = write_playlist(staged, resources.read)
        if radio.exists():
            for file in staged.iterdir():
                dest = radio / file.name
                if dest.is_symlink() or not dest.is_file() or digest(file) != digest(dest):
                    raise FileExistsError("Existing playlist differs: " + str(dest))
        else:
            staged.rename(radio)
    print(f"Installed {count} original vehicle-radio tracks in {radio}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("vietnam_mod", type=Path)
    parser.add_argument("installed_neo", type=Path)
    binary = parser.add_mutually_exclusive_group(required=True)
    binary.add_argument("--client", type=Path, help="OpenBF42 Client.app or bfview")
    binary.add_argument("--bfassets", type=Path, help="Development archive reader")
    args = parser.parse_args()
    if args.bfassets:
        reader = [args.bfassets.resolve(), "cat"]
    else:
        client = args.client.resolve()
        if client.suffix == ".app":
            client = client / "Contents/MacOS/bfview"
        reader = [client, "--read-archive-member"]
    install(args.vietnam_mod, args.installed_neo.resolve(), reader)


if __name__ == "__main__":
    main()
