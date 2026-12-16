#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build local, drivable Conquest test maps from the owner's Codename Eagle installation."""
import argparse
import array
import math
import re
import struct
import sys
import tempfile
from pathlib import Path

from import_neo_mortar import Resources, child, encode_archive

MOD_ID = 'Codename_Eagle'
STAMP = b'OpenBF42 local Codename Eagle map import\n'


def dds(width, height, pixels, channels=3):
    if channels not in (3, 4) or len(pixels) != width * height * channels:
        raise ValueError('Invalid image for DDS')
    header = [124, 0x100f, height, width, width * channels, 0, 0] + [0] * 11
    rgba = channels == 4
    header += [32, 0x41 if rgba else 0x40, 0, channels * 8, 255, 65280,
               16711680, 0xff000000 if rgba else 0, 0x1000, 0, 0, 0, 0]
    return b'DDS ' + struct.pack('<31I', *header) + pixels


def map_images(level):
    size = level.color_side
    cells = level.side // 64
    rgb = level.color_rgb
    if size % cells or len(rgb) != size * size * 3:
        raise ValueError('Terrain colours do not cover the patch grid')
    edge = size // cells
    images = {}
    for z in range(cells):
        for x in range(cells):
            tile = bytearray()
            for row in range(z * edge, (z + 1) * edge):
                at = (row * size + x * edge) * 3
                tile.extend(rgb[at:at + edge * 3])
            images[f'Textures/Tx{x:02}x{z:02}.dds'] = dds(edge, edge, tile)
    # Terrain textures start at world Z=0. North is up on the menu and minimap.
    menu_edge = min(512, size)
    stride = size * 3
    menu = bytearray(menu_edge * menu_edge * 3)
    for y in range(menu_edge):
        row = (size - 1 - y * size // menu_edge) * stride
        for x in range(menu_edge):
            src = row + (x * size // menu_edge) * 3
            dst = (y * menu_edge + x) * 3
            index = (size-1-y*size//menu_edge)*level.side//size * level.side + x*level.side//menu_edge
            menu[dst:dst+3] = rgb[src:src+3] if level.coverage[index] else b'\x28\x2c\x29'
    preview = dds(menu_edge, menu_edge, menu)
    for name in ('Textures/IngameMap.dds', 'Menu/Thumbnail.dds', 'Menu/Briefing.dds'):
        images[name] = preview
    return images


def map_sky(game, number, level):
    mesh = game.mesh(number, level.sky_name)
    vertices = [(x, -y, z) for x, y, z in mesh.vertices]
    parts = {}
    for face in mesh.faces:
        if not face.texture or len(face.vertices) < 3:
            continue
        stream = parts.setdefault(face.texture, [])
        for j in range(1, len(face.vertices) - 1):
            for corner in (0, j, j + 1):
                stream.append((*vertices[face.vertices[corner]], 0, 0, 0, *face.uv[corner]))
    if not parts:
        raise ValueError(f'No textured sky faces in {level.sky_name}')
    lo, hi = (tuple(fn(v[i] for v in vertices) for i in range(3)) for fn in (min, max))
    headers = bytearray(struct.pack('<II6fIII', 9, 0, *lo, *hi, 0, 1, len(parts)))
    streams = bytearray()
    shaders = []
    files = {}
    for i, (name, rows) in enumerate(parts.items()):
        label = f'sky{i}'.encode()
        headers.extend(struct.pack('<I', len(label)) + label)
        headers.extend(struct.pack('<9I', 0, 0, 0, 4, 0, 32, len(rows), len(rows), 0))
        for row in rows:
            streams.extend(struct.pack('<8f', *row))
        streams.extend(struct.pack(f'<{len(rows)}H', *range(len(rows))))
        texture = f'texture/ce_sky/face{i}'
        width, height, rgb = game.texture(number, name)
        files[texture + '.dds'] = dds(width, height, rgb)
        shaders.append(f'subshader "{label.decode()}" "StandardMesh/Default" {{ lighting false; texture "{texture}"; }}')
    files['StandardMesh/ce/sky.sm'] = headers + streams + bytes(8)
    files['StandardMesh/ce/sky.rs'] = ('\n'.join(shaders) + '\n').encode()
    return files


def map_name(name):
    return 'CE_' + re.sub('[^A-Za-z0-9]+', '_', name.replace("'", '')).strip('_')


class BaseEnvironment:
    """Build the level around the installed host game's environment scripts."""
    def __init__(self, data, reader):
        folder = child(child(child(child(child(data, 'Mods'), 'BF1942'), 'Archives'), 'bf1942'), 'Levels')
        self.files = Resources([child(folder, 'Bocage.rfa')], reader)
        self.prefix = 'bf1942/levels/bocage/'
        self.assets = {}
        for path in self.files.files:
            relative = path.removeprefix(self.prefix)
            if relative == 'init/skyandsun.con' or re.fullmatch(r'textures/(?:detail\.dds|env_bocage_0[1-6]\.dds|envmap_g_\.rcm)', relative):
                self.assets[relative] = self.files.read(path)
        self.init = self.files.text(self.prefix + 'init.con')
        self.terrain = self.files.text(self.prefix + 'init/terrain.con')
        self.cp = self.files.text(self.prefix + 'conquest/controlpointtemplates.con')
        self.conquest = self.files.text(self.prefix + 'gametypes/conquest.con')

    def level_files(self, name, level):
        files = dict(self.assets)
        def rewrite(text):
            return re.sub(r'(?i)(bf1942[/\\]levels[/\\])bocage(?=[/\\])', lambda m: m[1]+name, text)
        def con(text):
            return (rewrite(text).strip()+'\n').encode('latin1')
        # Keep the native rendering setup and equipment. The original level's
        # cameras, environment recordings and integrity digest belong to Bocage.
        init = [rewrite(s) for s in self.init.splitlines() if not s.lower().strip().startswith(
            ('game.setbeforespawncameraposition', 'game.setlevelcheck', 'run sounds/'))]
        sky_script = files['init/skyandsun.con'].decode('latin1')
        sky_script = re.sub(r'(?im)^GeometryTemplate.file[^\r\n]+', 'GeometryTemplate.file ce/sky', sky_script)
        sky_script = re.sub(r'(?im)^Sky.setRotAngle[^\r\n]+', 'Sky.setRotAngle 0', sky_script)
        from codename_eagle_lighting import lighting
        ambient, diffuse, direction = lighting(level)
        sky_script += '\nSky.sunLightDirectionVec ' + decimal(direction)
        init.extend([f'Game.setViewDistance {max(1000.,level.view_distance):.6g}', 'renderer.vertexFogEnable 0',
                     'renderer.globalAmbientColor 0/0/0',
                     'renderer.ambientColor '+decimal(ambient),
                     'renderer.diffuseColor '+decimal(diffuse),
                     'renderer.specularColor 0/0/0'])
        files['openbf42/mesh-lighting'] = b'directional-rgb-v1\n'
        files['init/skyandsun.con'] = con(sky_script)
        if level.back_color:
            init = [('renderer.fogColorVec ' + decimal(v/255 for v in level.back_color))
                    if line.lower().strip().startswith('renderer.fogcolorvec ') else line for line in init]
        material_side = min(level.side, 1 << int(math.log2(level.world_size)))
        rows = {'geometrytemplate.worldsize': level.world_size, 'geometrytemplate.yscale': level.y_scale,
                'geometrytemplate.waterlevel': level.water_level, 'geometrytemplate.materialsize': material_side,
                'console.worldsize': level.world_size}
        terrain = []
        for line in self.terrain.splitlines():
            words = line.split()
            if words and words[0].lower() in rows:
                line = f'{words[0]} {rows[words[0].lower()]:.9g}'
            terrain.append(line)
        files['Init/Terrain.con'] = con('\n'.join(terrain))
        files['Heightmap.raw'] = level.height_raw
        # The terrain supplies its own colour. Use the base game's soil contact
        # material until CE surface material IDs have an established mapping.
        # Stock MaterialManagerDefine labels 4 as Dry dirt and 1 as Water.
        files['Materialmap.raw'] = bytes([4]) * (material_side**2)
        cpt = self.cp[:self.cp.lower().index('objecttemplate.create controlpoint broaxis_cpoint')]
        files['Conquest/ControlPointTemplates.con'] = con(cpt)
        files['Conquest.con'] = files['GameTypes/Conquest.con'] = con(self.conquest)
        files['Menu/Init.con'] = con('Game.setLocalized 0\nGame.setMapId Codename_Eagle\n'
            f'Game.setLoadPicture ../../Bf1942/Levels/{name}/Menu/Briefing.dds\n'
            'Game.setMultiplayerBriefingObjectives "Choose a side in Host Game. Press C on foot to cycle camera views."\n'
            'Game.setMultiplayerBriefingMapType "Codename Eagle"')
        return files, init


def decimal(v):
    return '/'.join(f'{n:.5f}' for n in v)


def put_object(name, position, yaw=0, group=None):
    lines = [f'Object.create {name}', f'Object.absolutePosition {decimal(position)}', f'Object.rotation {yaw:.4f}/0/0']
    if group is not None:
        lines += [f'Object.setOSId {group}', f'Object.setTeam {group}']
    return '\n'.join(lines)


def level_archive(game, number, base):
    from codename_eagle_scenery import build_scenery
    from codename_eagle_weather import weather_files
    level = game.terrain(number, side=512, color_side=2048)
    name = map_name(game.levels[number])
    prefix = f'bf1942/levels/{name}/'
    files, init = base.level_files(name,level)
    scenery, _ = build_scenery(game, number, level, prefix)
    files.update(scenery)
    from codename_eagle_ctf import add_ctf
    add_ctf(game,number,level,files)
    from codename_eagle_weapons import ground_sounds
    files.update(ground_sounds(game,number))
    files.update(map_images(level))
    from codename_eagle_hud import hud_files
    files.update(hud_files(game,number,level,dds))
    files.update(map_sky(game,number,level))
    from codename_eagle_water import water_files
    files.update(water_files(game,number,level,dds))
    files.update(weather_files(game,number,level.scale,dds))
    if 'Sounds/Weather.ssc' in files:
        init.append('EnvironmentSound.load Sounds/Weather.ssc')
    from codename_eagle_landscape import landscape_files
    files.update(landscape_files(game,number,level))
    from codename_eagle_weapons import weapon_loadout_files
    files.update(weapon_loadout_files(game,number))
    # CE 1.43 LoadWorld strips the instance suffix and appends XYZ only.
    # Odd team (blue) uses A, even team (red) uses B, falling back to A
    # on the original single-player maps which have only a Redstart.
    anchors={1:[],2:[]}
    for marker,position,*_ in level.placements:
        stem=re.split(r'[._]',marker.lower(),maxsplit=1)[0]
        if stem in ('teamapos','redstart'):
            anchors[2].append(position)
        elif stem=='teambpos':
            anchors[1].append(position)
    if not anchors[2] or any(len(points)>=48 for points in anchors.values()):
        raise ValueError(f'Invalid Codename Eagle spawn-marker bank on {name}')
    if not anchors[1]:
        anchors[1]=anchors[2]
    files['openbf42/deployment']=b'ce-team-v1\n'
    groups=[]; soldiers=[]; templates=[]; points=['rem Native CE map objectives only']; vehicles=[]
    bases={}
    for team in (2,1):
        bases[team]=anchors[team][0]
        x,y,z=anchors[team][0]
        init.append(f'Game.setBeforeSpawnCameraPosition {team} {decimal((x,y+8,z))}')
        groups.append(f'SpawnPointManager.group {team}\nSpawnPointManager.groupTeam {team}\nSpawnPointManager.groupIcon test1.tga')
        sp=f'CESoldier{team}'
        templates.append(f'ObjectTemplate.create SpawnPoint {sp}\nObjectTemplate.setSpawnRotation 0/0/0\n'
            f'ObjectTemplate.setSpawnPositionOffset 0/0/0\nObjectTemplate.setSpawnPreventionDelay 0\n'
            f'ObjectTemplate.setSpawnId {team}\nObjectTemplate.setGroup {team}')
        soldiers.extend(put_object(sp,position) for position in anchors[team])
    hq={}
    from codename_eagle_helicopter import add_helicopters
    add_helicopters(game, number, level, files, init, hq, vehicles, bases)
    from codename_eagle_airship import add_airships
    add_airships(game, number, level, files, init, hq, vehicles, bases)
    from codename_eagle_stationary import add_stationary
    add_stationary(game, number, level, files, init, hq, vehicles, bases)
    from codename_eagle_assemblies import add_vehicle_assemblies
    add_vehicle_assemblies(game, number, level, files)
    from codename_eagle_vehicles import add_trucks
    add_trucks(game, number, level, files, init, hq, vehicles, bases)
    from codename_eagle_aircraft import add_fighters
    add_fighters(game, number, level, files, init, hq, vehicles, bases)
    for path,lines in {'Init.con':[*init,'run Objects/CEScenery.con'],'Conquest/SpawnpointManagerSettings.con':groups,
        'Conquest/SoldierSpawnTemplates.con':templates,'Conquest/SoldierSpawns.con':soldiers,
        'Conquest/ControlPoints.con':points,
        'Conquest/ObjectSpawnTemplates.con':hq.values(),'Conquest/ObjectSpawns.con':vehicles}.items():
        files[path]=('\n'.join(lines)+'\n').encode('latin1')
    files['openbf42/ce-import']=STAMP
    return encode_archive({prefix+path:content for path,content in files.items()})

def write_gameplay_archives(game, data, mod, reader):
    from codename_eagle_hud import chat_font
    from codename_eagle_ctf import dialogue_files
    from codename_eagle_menu import front_files
    from codename_eagle_weapons import weapon_files
    archives = child(child(child(data, 'Mods'), 'BF1942'), 'Archives')
    assets = weapon_files(game, Resources([child(archives, 'Objects.rfa')], reader))
    assets['menu/ce/chat-font.dds'] = chat_font(game,dds)
    assets.update(dialogue_files(game))
    assets.update(front_files(game,dds))
    groups = {}
    for path, content in assets.items():
        group = 'bf1942/game' if path.lower().startswith('bf1942/game/') else path.partition('/')[0].lower()
        if group not in ('objects', 'sound', 'standardmesh', 'texture', 'animations', 'menu', 'bf1942/game'):
            raise ValueError(f'Unknown gameplay resource group: {path}')
        groups.setdefault(group, {})[path] = content
    for group, files in groups.items():
        destination = mod / 'Archives' / (group + '.rfa')
        destination.parent.mkdir(parents=True, exist_ok=True)
        marker = 'openbf42/ce-import/' + group
        if destination.exists():
            previous = Resources([destination], reader)
            if marker not in previous.files or previous.read(marker) != STAMP:
                raise ValueError(f'Unrecognized gameplay archive: {destination}')
        with tempfile.NamedTemporaryFile(dir=destination.parent, delete=False) as output:
            pending = Path(output.name)
        try:
            files[marker] = STAMP
            pending.write_bytes(encode_archive(files))
            pending.replace(destination)
        finally:
            pending.unlink(missing_ok=True)


def main():
    from codename_eagle_terrain import EagleGame
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('eagle',type=Path)
    cli.add_argument('data',type=Path,help='OpenBF42 Data folder containing Mods/BF1942')
    cli.add_argument('--mod-dir',type=Path,help='Alternate destination for staging')
    cli.add_argument('--level',type=int,action='append',help='Import only the specified CE level ID')
    cli.add_argument('--client',type=Path,default=Path('/Applications/OpenBF42/OpenBF42 Client.app'))
    args=cli.parse_args()
    client=args.client
    if client.suffix=='.app': client=client/'Contents/MacOS/bfview'
    reader=[str(client.resolve()),'--read-archive-member']
    mod=(args.mod_dir or args.data/'Mods'/MOD_ID).resolve()
    if mod.name!=MOD_ID or mod.is_relative_to(Path(__file__).resolve().parents[1]):
        raise ValueError('Choose a local Codename_Eagle folder outside the source checkout')
    init=b'game.addModPath Mods/Codename_Eagle/\nrun Mods/BF1942/init.con\ngame.setCustomGameName "Codename Eagle"\ngame.setCustomGameVersion 0.2\ngame.setCustomGameInfo "Explore Codename Eagle maps and equipment from your local installation."\n'
    if mod.exists() and not ((mod/'.openbf42-ce-import').is_file() and (mod/'.openbf42-ce-import').read_bytes()==STAMP):
        raise ValueError(f'Refusing to overwrite an existing unrelated mod: {mod}')
    level_dir=mod/'Archives/Bf1942/Levels'
    base=BaseEnvironment(args.data.resolve(),reader)
    game=EagleGame(args.eagle.resolve())
    level_dir.mkdir(parents=True,exist_ok=True)
    if not (mod/'.openbf42-ce-import').exists():
        (mod/'.openbf42-ce-import').write_bytes(STAMP)
    if getattr(sys, '_openbf42_import', False):
        print(f'Levels {len(game.levels)}')
    write_gameplay_archives(game, args.data.resolve(), mod, reader)
    for number in args.level or game.levels:
        dest=level_dir/(map_name(game.levels[number])+'.rfa')
        if dest.exists():
            old=Resources([dest],reader)
            marker=f'bf1942/levels/{dest.stem}/openbf42/ce-import'.lower()
            if marker not in old.files or old.read(marker)!=STAMP: raise ValueError(f'Unrecognized map: {dest}')
        payload=level_archive(game,number,base)
        with tempfile.NamedTemporaryFile(dir=level_dir,delete=False) as tmp:
            pending=Path(tmp.name)
        try:
            pending.write_bytes(payload)
            pending.replace(dest)
        finally: pending.unlink(missing_ok=True)
        del payload
        print(f'{number}: {dest.name}',flush=True)
    with tempfile.NamedTemporaryFile(dir=mod,delete=False) as tmp:
        tmp.write(init)
        pending=Path(tmp.name)
    pending.replace(mod/'init.con')
    profile=Path(__file__).with_name('codename_eagle_underwater.cfg')
    (mod/'openbf42').mkdir(exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=mod/'openbf42',delete=False) as tmp:
        tmp.write(profile.read_bytes())
        pending=Path(tmp.name)
    pending.replace(mod/'openbf42/underwater.cfg')


if __name__=='__main__': main()
