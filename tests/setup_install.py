#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the shipping helper with isolated install destinations, including failed downloads."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]

def run(args):
    return subprocess.run(args, text=True, capture_output=True, env={**os.environ, "OPENBF42_TEST_SILENT": "1"})

def check(args, good=True):
    p = run(args)
    assert (p.returncode == 0) == good, (args, p.stdout, p.stderr)
    return p.stdout.strip()

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--retail", type=Path, help="Also import a real installed game into a temporary library")
    parser.add_argument("--mac-image", type=Path, help="Also mount, import and detach the original Mac image")
    args = parser.parse_args()
    helper = ROOT / "build/OpenBF42Setup"
    client = ROOT / "build/bfview"
    with TemporaryDirectory(prefix="openbf42-setup-test-") as tmp:
        tmp = Path(tmp)
        data = tmp / "User data"
        (data / "Mods/BF1942").mkdir(parents=True)
        (data / "Mods/BF1942/init.con").touch()
        src = tmp / "Original mods"
        for mod, script in {"Mine":"game.addModPath Mods/Mine/\nrun Mods/Common/init.con\n",
                            "Common":"game.addModPath Mods/Common/\ngame.addModPath Mods/BF1942/\n"}.items():
            d = src / mod
            d.mkdir(parents=True)
            (d / "init.con").write_text(script)
            (d / "archives").mkdir()
            (d / "archives/untouched.rfa").write_bytes(b"\0\x81\x83\xff")
            (d / "cdkeys.txt").write_text("private-settings-fixture")
        lib = tmp / "Mod Library"
        check([sys.executable, ROOT / "tools/prepare_mod_library.py", lib, src / "Mine", src / "Common"])
        index = lib / "catalog.json"
        install = [helper, "install-library", index, data, "Mine"]
        assert check(install) == "Installed: Common, Mine"
        assert check(install) == "Installed:"
        assert (data / "Mods/Mine/archives/untouched.rfa").read_bytes() == b"\0\x81\x83\xff"
        assert not list(lib.rglob("cdkeys.txt"))
        fresh = tmp / "Other data"
        (fresh / "Mods/BF1942").mkdir(parents=True)
        (fresh / "Mods/BF1942/init.con").touch()
        broken = [helper, "install-library", index, fresh, "Mine"]
        orig = index.read_bytes()
        encoded = json.loads(orig)
        encoded["mods"][0]["files"][0]["path"] = "../outside"
        index.write_text(json.dumps(encoded))
        check(broken, False)
        assert not (fresh / "Mods/outside").exists()
        encoded = json.loads(orig)
        encoded["mods"][1]["requires"] = ["Mine"]
        index.write_text(json.dumps(encoded))
        check(broken, False)
        index.write_bytes(orig)
        (lib / "Mods/Common/archives/untouched.rfa").write_bytes(b"oops")
        check(broken, False)
        assert sorted(p.name for p in (fresh / "Mods").iterdir()) == ["BF1942"]
        check([helper, "import-mod", src / "Common", fresh])
        check([helper, "import-mod", src / "Common", fresh], False)
        assert not (fresh / "Mods/Common/cdkeys.txt").exists()
        (src / "Mine/escape").symlink_to(tmp / "Other data")
        check([helper, "import-mod", src / "Mine", fresh], False)
        assert not (fresh / "Mods/Mine").exists()

        feed = tmp / "releases.json"
        def release(n, platform=""):
            name = f"OpenBF42-Client-{n}{platform}-arm64.zip"
            return {"tag_name":"v0.50.46", "draft":False, "prerelease":True, "assets":[{
                "name":name, "digest":"sha256:"+"0"*64, "size":1024,
                "browser_download_url":f"https://github.com/Toresu45/openbf42-client/releases/download/v0.50.46/{name}"}]}
        hidden = release(999); hidden["draft"] = True
        foreign = release(1000); foreign["assets"][0]["browser_download_url"] = "https://example.invalid/update"
        feed.write_text(json.dumps([release(191), release(194), hidden, foreign]))
        assert check([helper, "release-check", feed, "193"]) == "194"
        assert check([helper, "release-check", feed, "194"]) == "current"
        feed.write_text(json.dumps([release(215), release(248, "-macOS"), release(250, "-iOS"),
                                    release(251, "-macOS-x86_64"), hidden, foreign]))
        assert check([helper, "release-check", feed, "215"]) == "248"
        assert check([helper, "release-check", feed, "248"]) == "current"
        for n, source in enumerate(filter(None, [args.retail, args.mac_image])):
            target = tmp / f"imported-{n}/Data"
            check([helper, "import-game", source, target, client])
            check([client, "--verify-install-data", target])
            assert not any(p.name.lower() in {"fh", "desertcombat"} for p in (target / "Mods").iterdir())
            if source == args.mac_image:
                assert (target / "Battlefield 1942.app/Contents/MacOS/Battlefield 1942").is_file()
            print("Verified imported game archives and original gameplay data from", source.name)
        print("Passed setup, dependency, integrity, rollback, folder import and update selection checks.")

if __name__ == "__main__":
    main()
