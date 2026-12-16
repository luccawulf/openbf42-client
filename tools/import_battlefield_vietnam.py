#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build a local OpenBF42 mod from the owner's Battlefield Vietnam installation."""
import argparse
from contextlib import contextmanager
import ctypes
import fcntl
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from import_neo_mortar import child, encode_archive, key


ROOT = Path(__file__).resolve().parents[1]
MOD_ID = 'BFVietnam'
MARKER = '.openbf42-bfv-import'
STAMP = b'OpenBF42 local Battlefield Vietnam import\n'
PATCH = re.compile(r'_(\d+)$')
NAMESPACE = re.compile(rb'\bbfvietnam([/\\])(?=levels[/\\]|game[/\\])', re.I)


class Members:
    def __init__(self, process, catalogue, archives):
        self.process = process
        self.catalogue = catalogue
        self.files = {}
        self.original_files = {}
        for archive in archives:  # Base first, higher numbered patches last.
            for name in catalogue[archive]:
                member = archive, name
                self.files[key(name)] = member
                self.original_files.setdefault(key(name), member)

    def __call__(self, path):
        return self._read(*self.files[key(path)])

    def original(self, path):
        return self._read(*self.original_files[key(path)])

    def _read(self, archive, name):
        self.process.stdin.write(self.catalogue[archive][name])
        self.process.stdin.flush()
        line = self.process.stdout.readline()
        if not line:
            raise ValueError(f'Cannot read {archive.name} member {name}')
        length = int(line)
        data = self.process.stdout.read(length)
        if len(data) != length:
            raise ValueError(f'Truncated {archive.name} member {name}')
        return data


@contextmanager
def archive_reader(paths):
    if getattr(sys, '_openbf42_import', False):
        reader = Path(sys.executable).with_name('OpenBF42Archive')
    else:
        subprocess.run(['make', '-s', 'build/rfa-import-reader'], cwd=ROOT, check=True)
        reader = ROOT / 'build/rfa-import-reader'
    with subprocess.Popen([reader, *paths],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
        try:
            catalogue = {}
            for i, path in enumerate(paths):
                count = process.stdout.readline()
                if not count:
                    raise ValueError(f'Cannot index {path.name}')
                names = {}
                for j in range(int(count)):
                    name = process.stdout.readline().removesuffix(b'\n').decode('latin1')
                    if not name:
                        raise ValueError(f'Missing member name in {path.name}')
                    names[name] = f'{i} {j}\n'.encode()
                catalogue[path] = names
            yield lambda group: Members(process, catalogue, group)
            process.stdin.close()
            if process.wait():
                raise ValueError('Archive reader failed')
        finally:
            if process.poll() is None:
                process.kill()


def archive_groups(directory):
    groups = {}
    for archive in sorted(directory.iterdir(), key=lambda p: p.name.casefold()):
        if not archive.is_file() or archive.suffix.lower() != '.rfa':
            continue
        match = PATCH.search(archive.stem)
        group = (archive.stem[:match.start()] if match else archive.stem).lower()
        number = int(match[1]) if match else -1
        patches = groups.setdefault(group, {})
        if number in patches:
            raise ValueError(f'Ambiguous RFA patch for {group}')
        patches[number] = archive
    for group, patches in groups.items():
        if -1 not in patches:
            raise ValueError(f'Missing base RFA for {group}')
    return {group: [patches[n] for n in sorted(patches)] for group, patches in groups.items()}


def shared_archives(root, namespace):
    groups = archive_groups(root)
    groups.update(archive_groups(child(root, namespace)))
    return [archive for patches in groups.values() for archive in patches]


def write_level(destination, archives, members, source, base, read_level):
    from bfv_assets import convert_standard_mesh, project_level_materials
    from bfv_coop import convert_coop
    from bfv_gameplay import convert_gameplay
    from bfv_terrain import convert_terrain

    level = archives[0].stem
    prefix = f'bfvietnam/levels/{level.lower()}/'
    local = members(archives)
    files, spellings = {}, {}
    for path, (_, name) in local.files.items():
        if not path.startswith(prefix):
            raise ValueError(f'Unexpected member in {level}: {name}')
        relative = path[len(prefix):]
        data = local(path)
        if relative.endswith(('.con', '.inc', '.wst', '.rs', '.cfg')):
            data = NAMESPACE.sub(rb'Bf1942\1', data)
        files[relative] = data
        spellings[relative] = name.replace('\\', '/')[len(prefix):]
    convert_terrain(files, level, source, base, read_level)
    convert_gameplay(files, level, source, base)
    convert_coop(files, level, source, base)
    project_level_materials(files, level, source)
    for name, data in files.items():
        if name.endswith('.sm'):
            files[name] = convert_standard_mesh(data)
    result = {f'Bf1942/Levels/{level}/{spellings.get(k, k)}': data for k, data in files.items()}
    (destination / f'{level}.rfa').write_bytes(encode_archive(result))
    print(f'Imported {level}', flush=True)


def link_host_assets(stage, base_mod):
    # BF1942 mod roots contribute both shared archives and every map beneath
    # them. Give BFV a fallback root with just the shared resources, so the
    # player never starts a stock 1942 level against Vietnam's templates.
    support = stage / 'Host'
    support.mkdir()
    archives = child(base_mod, 'Archives')
    namespace = child(archives, 'Bf1942')
    shared = shared_archives(archives, namespace.name)
    assets = shared + [child(base_mod, name) for name in ('Settings', 'Music', 'lexiconAll.dat')]
    for asset in assets:
        relative = asset.relative_to(base_mod)
        link = support / relative
        link.parent.mkdir(parents=True, exist_ok=True)
        # Use the installed Mods layout even when building in a temporary
        # sibling directory. The mod can move with the player's Data folder.
        installed_parent = Path(MOD_ID) / 'Host' / relative.parent
        link.symlink_to(os.path.relpath(Path(base_mod.name) / relative, installed_parent))


def build(game, data, stage):
    from bfv_assets import build_assets

    mod = child(child(game, 'Mods'), 'BfVietnam')
    root = child(mod, 'Archives')
    base_root = child(child(child(data, 'Mods'), 'BF1942'), 'Archives')
    shared = shared_archives(root, 'BfVietnam')
    base_shared = shared_archives(base_root, 'Bf1942')
    levels = archive_groups(child(child(root, 'BfVietnam'), 'Levels'))
    if not levels:
        raise ValueError('No BFV level archives found')
    bocage = archive_groups(child(child(base_root, 'Bf1942'), 'Levels'))['bocage']
    destination = stage / 'Archives/Bf1942/Levels'
    destination.mkdir(parents=True)
    level_archives = [p for patches in levels.values() for p in patches]
    paths = shared + base_shared + bocage + level_archives
    if getattr(sys, '_openbf42_import', False):
        print(f'Levels {len(levels)}')
    with archive_reader(paths) as members:
        source = members(shared)
        base = members(base_shared + bocage)
        read_level = members(level_archives)
        build_assets(stage / 'Archives', source, base)
        (stage / 'serverInfo.dds').write_bytes(source('menu/texture/serverinfo.dds'))
        for archives in levels.values():
            write_level(destination, archives, members, source, base, read_level)
    shutil.copyfile(child(mod, 'lexiconAll.dat'), stage / 'lexiconAll.dat')
    music = child(mod, 'Music')
    (stage / 'Music').mkdir()
    for file in music.iterdir():
        if file.is_file() and file.suffix.lower() == '.bik':
            shutil.copyfile(file, stage / 'Music' / file.name)
    link_host_assets(stage, base_root.parent)
    # BFV's loose music settings take priority over the host's loading track.
    original_init = child(mod, 'init.con').read_text('latin1')
    music_lines = [s.strip() for s in original_init.splitlines()
                   if re.match(r'^\s*game\.set\w+musicfilename\s', s, re.I)]
    # BFV permits a Bink stem here. The host resolves the supplied filename.
    music_lines = [re.sub(r'("music/[^".]+)"$', r'\1.bik"', s, flags=re.I) for s in music_lines]
    (stage / 'Movies').mkdir()
    shutil.copyfile(child(child(mod, 'Movies'), 'background.bik'), stage / 'Movies/background.bik')
    shutil.copyfile(child(child(game, 'Movies'), 'Intro.bik'), stage / 'Movies/Intro.bik')
    version = re.search(r'(?im)^game\.(?:set)?customgameversion\s+"?([\w.-]+)', original_init)
    if not version:
        raise ValueError('Missing BFV custom game version')
    (stage / 'init.con').write_text('\n'.join([
        f'game.addModPath Mods/{MOD_ID}/', f'game.addModPath Mods/{MOD_ID}/Host/',
        'game.setCustomGameName "Battlefield Vietnam"',
        'game.setCustomGameVersion ' + version[1],
        'Game.setLoadMusicFilename "music/vehicle4.bik"',
        'game.setCustomGameInfo "Battlefield Vietnam local map and equipment port."',
        f'Menu.setIntroMoviePath {MOD_ID} Mods/{MOD_ID}/Movies/Intro.bik',
        *music_lines, '']), encoding='ascii')
    (stage / MARKER).write_bytes(STAMP)


def check_destination(mod):
    if mod.is_symlink() or (mod.exists() and
            (not (mod / MARKER).is_file() or (mod / MARKER).read_bytes() != STAMP)):
        raise ValueError('The destination already contains an unrelated mod')


def install(game, data, mod):
    if any(mod.is_relative_to(root) for root in (ROOT, game)):
        raise ValueError('Choose a mod destination outside the retail game and the source checkout')
    check_destination(mod)
    mod.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.bfv-import-', dir=mod.parent) as tmp:
        stage = Path(tmp) / MOD_ID
        build(game, data, stage)
        # Serialise the final check and rename. On macOS RENAME_SWAP publishes
        # an entire update atomically, leaving the old generated mod in tmp.
        lock = os.open(mod.parent, os.O_RDONLY)
        try:
            fcntl.flock(lock, fcntl.LOCK_EX)
            check_destination(mod)
            if mod.exists():
                libc = ctypes.CDLL(None, use_errno=True)
                if libc.renamex_np(os.fsencode(stage), os.fsencode(mod), 2):
                    raise OSError(ctypes.get_errno(), 'Could not exchange the generated mod directories')
            else:
                stage.rename(mod)
        finally:
            os.close(lock)
    print('Installed Battlefield Vietnam')


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('vietnam', type=Path, help='Battlefield Vietnam installation folder')
    cli.add_argument('data', type=Path, help='OpenBF42 Data folder containing Mods/BF1942')
    cli.add_argument('--mod-dir', type=Path, help='Alternate output folder named BFVietnam')
    args = cli.parse_args()
    mod = args.mod_dir or args.data / 'Mods' / MOD_ID
    if mod.name != MOD_ID or mod.is_symlink():
        cli.error(f'Choose a local {MOD_ID} folder')
    install(args.vietnam.resolve(), args.data.resolve(), mod.resolve())


if __name__ == '__main__':
    main()
