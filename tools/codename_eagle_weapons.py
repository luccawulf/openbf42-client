# SPDX-License-Identifier: GPL-3.0-or-later
"""Import the owner's CE sidearm and its multiplayer weapon definition."""
import math
import re
from dataclasses import dataclass
from pathlib import PurePosixPath

from codename_eagle_handheld_assets import HANDHELDS, RESOURCES, expand_handhelds, first_person_project, table_record
from codename_eagle_tables import table_lines
from codename_eagle_script import event
from codename_eagle_scenery import model_files, texture_writer
from codename_eagle_terrain import Mesh, _file
from import_neo_mortar import Resources, child


@dataclass(frozen=True)
class Weapon:
    index: int
    name: str
    speed: float
    delay: float
    damage: float
    ammo: str
    length: float
    sound: str


def weapon_table(root, multiplayer=True):
    source, rows = table_lines(root, multiplayer, 'wpninfo.dat', 'data4.bin')
    keys = ('name', 'ammospeed', 'firedelay', 'damage', 'ammotype', 'weaponlength', 'sound')
    if len(rows) < 11 or (len(rows)-4) % len(keys):
        raise ValueError(f'Incomplete weapon table in {source}')
    weapons = []
    for offset in range(4, len(rows), len(keys)):
        fields = []
        for key, row in zip(keys, rows[offset:offset+len(keys)]):
            k, sep, value = row.strip().partition(':')
            if not sep or k.lower() != key:
                raise ValueError(f'Expected {key} in {source} row {offset+len(fields)+1}')
            fields.append(value.strip())
        ident, sep, name = fields[0].partition('-')
        if not sep or int(ident) != len(weapons):
            raise ValueError(f'Out-of-order CE weapon {fields[0]}')
        speed, delay, damage, length = map(float, (fields[1], fields[2], fields[3], fields[5]))
        if not all(math.isfinite(v) and v >= 0 for v in (speed, delay, damage, length)):
            raise ValueError(f'Invalid CE weapon properties for {name}')
        weapons.append(Weapon(int(ident), name.lower(), speed, delay, damage,
                              fields[4].lower(), length, fields[6].replace('\\', '/')))
    return weapons


def weapon_loadout_files(game, number):
    # The native importer hosts these levels as multiplayer arenas. A campaign
    # mission's scripted inventory (for example a pre-issued automatic rifle)
    # belongs to its single-player scenario. Use No Man's Land's retail MP
    # PlayerCreated event for converted campaign arenas, while preserving
    # every actual multiplayer map's own grants and map-local definitions.
    grant_level = 128 if number < 128 else number
    path = _file(game.dirs[grant_level], 'red.scr')
    if not path:
        return {}
    try:
        ops = event(path, b'playercreated')
    except KeyError:
        return {}
    table = weapon_table(game.root)
    slots = []
    for stem, (slot, *_) in HANDHELDS.items():
        if stem=='knife':
            continue  # The player constructor creates this project separately.
        local = table_record(game, stem, table, number)
        if local != table_record(game, stem, table):
            raise ValueError(f'Level-specific handheld definition for {stem} in {path}')
        slots.append(f'weapon {slot} {RESOURCES[local.ammo][0]}')
    counts = {1: 0, 4: 0, 5: 0}
    for i, op in enumerate(ops):
        if op == 'REFChangePlayer' and i >= 3 and isinstance(ops[i-3], str):
            stat, value = ops[i-2:i]
            if stat not in (1, 4, 5):
                continue
            resource, capacity = {1: (1,200), 5: (4,50), 4: (5,100)}[stat]
            if not isinstance(value, float) or not value.is_integer() or not 0 <= value <= capacity:
                raise ValueError(f'Invalid player ammunition grant in {path}')
            counts[resource] = min(capacity, counts[resource] + int(value))
        if op == 'REFAddItem' and i >= 6:
            dest, stem = ops[i-6:i-4]
            if ops[i-4:i] == [0., 'REFGetProject', -1., dest] and stem in HANDHELDS:
                slots.append(f'grant {HANDHELDS[stem][0]} 1')
    rows = [f'ammo {key} {value}' for key, value in counts.items()] + slots
    return {'openbf42/loose-rounds-v1': f"colt {counts[1]}\nwalterp38 {counts[1]}\n".encode(),
            'openbf42/loose-shells-v1': f"{counts[4]}\n".encode(),
            'openbf42/ce-inventory-v1': ('\n'.join(rows)+'\n').encode()}


def ground_sounds(game, number):
    # 443ae1 sets the defaults. REFSetGroundSounds at 48d184 can replace
    # the terrain and solid-project footfalls in a level's startup script.
    script=_file(game.dirs[number],'mainscr.scr')
    commands=event(script,b'startup')
    names=('CrunRoad','CrunConc')
    for index,command in enumerate(commands):
        if command=='REFSetGroundSounds':
            names=commands[index-2:index]
            if len(names)!=2 or not all(isinstance(n,str) and re.fullmatch(r'[a-zA-Z0-9_]+',n) for n in names):
                raise ValueError(f'Invalid footstep sound pair in {script}')
    result={}
    for name,role,volume in zip(names,('terrain','solid'),(.4,.7)):
        wav=f'openbf42/steps/{role}.wav'
        result[wav]=_file(_file(_file(game.root,'sounds'),'fx'),name+'.wav').read_bytes()
        result[f'openbf42/steps/{role}.ssc']=f'newPatch\nload @ROOT/{wav}\nvolume {volume}\n'.encode()
    return result


def weapon_files(game, base_objects):
    table = weapon_table(game.root)
    setup = event(child(child(game.root, 'global'), 'gun.scr'), b'startup')
    # Project field 17 chooses the weapon-table index. Multiplayer's entry 0
    # is a dummy; searching by the first pistol sound would select that dummy.
    indices = [setup[i-1] for i, op in enumerate(setup) if op == 'REFSetProjectVars'
               and setup[i-3:i-1] == [-1., 17.]]
    if len(indices) != 1 or not indices[0].is_integer() or not 0 <= indices[0] < len(table):
        raise ValueError('Unsupported CE pistol table binding')
    gun = table[int(indices[0])]
    if gun.ammo != 'bullet' or gun.delay <= 0 or not gun.sound:
        raise ValueError('Unsupported sidearm record in multiplayer weapon table')
    files = {}
    # At mod scope the pistol resolves from the two common model/texture
    # banks. Do not borrow a level-local replacement for the other maps.
    class CommonBank:
        def texture_rgba(self, number, name):
            bank = next(b for b in game.common_images if name in b.entries)
            return game._load_image(bank, name)
    bank = next(b for b in game.common_models if gun.name in b.entries)
    source = game._load_mesh(bank, gun.name)
    # Keep the world mesh independent from the camera-only hand geometry.
    mesh = Mesh(source.vertices, [face for face in source.faces if face.texture != 'fphand.tga'])
    texture = texture_writer(CommonBank(), None, files)
    first_person_project(game, files, 'handgun', source, texture, 'gun')
    result = model_files(mesh, .1, texture, gun.name, collidable=False)
    if not result:
        raise ValueError('Missing CE handheld pistol geometry')
    files['standardmesh/ce/handgun.sm'], files['standardmesh/ce/handgun.rs'] = result[:2]
    sound = game.root
    for part in PurePosixPath(gun.sound).parts:
        if part in ('/', '..', '.') or ':' in part:
            raise ValueError('Invalid CE weapon sound path')
        sound = child(sound, part)
    files['sound/ce/handgun.wav'] = sound.read_bytes()
    files['sound/ce/handgun_action.wav'] = child(sound.parent, 'wgunrel.wav').read_bytes()
    # 44e3c3..44e3ce: delay in original ticks. 44e74d/44e801 store
    # the truncated positive count. World dimensions are .1 BF units per CE unit.
    tick_rate = 36.4
    interval = int(gun.delay * tick_rate)
    if interval < 1:
        raise ValueError('Invalid CE sidearm firing period')
    common_weapons = 'objects/handweapons/common/weapons.con'
    projectiles = base_objects.text(common_weapons)
    materials = set()
    direct='objects/handweapons/common/ce-direct.cfg'
    files[direct]=b''
    for alias in ('Colt', 'WalterP38'):
        root = 'objects/handweapons/' + alias.lower() + '/'
        projectile = 'ColtProjectile' if alias == 'Colt' else 'P38Projectile'
        # Reuse each soldier hand animation's registered slot and skeleton.
        # The entire CE mesh is attached to the main bone at both display LODs.
        def adjacent_block(name, text):
            return re.search(r'(?im)^ObjectTemplate\.create Projectile '+name+
                             r'[ \t]*\n[\s\S]*?(?=^ObjectTemplate\.create |\Z)', text)
        match = adjacent_block(projectile, projectiles)
        if not match:
            raise ValueError('Missing sidearm projectile ' + projectile)
        block = match[0]
        files[direct]+=f'{projectile} {int(gun.damage)}\n'.encode()
        materials.add(int(re.search(r'(?im)^ObjectTemplate\.material\s+(\d+)', block)[1]))
        block = re.sub(r'(?im)^ObjectTemplate\.(?:minDamage|distToStartLoseDamage|distToMinDamage)\b[^\n]*\n', '', block)
        projectiles = projectiles[:match.start()] + block + projectiles[match.end():]
        # The firing input enters once per CE cooldown while held (44e74d).
        skeleton = f'animations/{alias}.ske'
        files[root+'objects.con'] = f"""ObjectTemplate.create HandFireArms {alias}
ObjectTemplate.networkableInfo HandFireArmsInfo
ObjectTemplate.itemIndex 2
ObjectTemplate.projectileTemplate {projectile}
ObjectTemplate.projectilePosition 0/0/0
ObjectTemplate.magSize 200
ObjectTemplate.numOfMag 1
ObjectTemplate.magType 0
ObjectTemplate.ammoType 1
ObjectTemplate.roundOfFire {tick_rate/interval:.9g}
ObjectTemplate.velocity {gun.speed*.1*tick_rate:.9g}
ObjectTemplate.addRootSpeed 1
ObjectTemplate.setMinDev 0
ObjectTemplate.setFireDev 0 0 0
ObjectTemplate.fireInCameraDof 1
ObjectTemplate.soldierCameraPosition 0.02/-0.05/0.2
ObjectTemplate.setCrossHairType CHTCrossHair
ObjectTemplate.loadSoundScript Sounds/CEGun.ssc
ObjectTemplate.createSkeleton {skeleton}
ObjectTemplate.useSkeletonPartAsMain {alias}
ObjectTemplate.addTemplate {alias}Lod

ObjectTemplate.create LodObject {alias}Lod
ObjectTemplate.lodselector HandWeaponLodSelector
ObjectTemplate.addTemplate {alias}Complex
ObjectTemplate.addTemplate {alias}Simple

ObjectTemplate.create AnimatedBundle {alias}Complex
ObjectTemplate.createSkeleton {skeleton}
ObjectTemplate.geometry {alias}

ObjectTemplate.create SimpleObject {alias}Simple
ObjectTemplate.geometry {alias}
""".encode()
        files[root+'geometries.con'] = f'GeometryTemplate.create StandardMesh {alias}\nGeometryTemplate.file ce/handgun\n'.encode()
        files[root+'sounds/cegun.ssc'] = (b'newPatch\nload @ROOT/Sound/ce/handgun.wav\ndopplerOff\n'
            b'load @ROOT/Sound/ce/handgun_action.wav\nvolume .2\ndopplerOff\n')
    files[common_weapons] = projectiles.encode('latin1')
    # Replace pistol contact strength only in the local CE mod. BF vehicle
    # materials still govern contacts until their CE armour types are imported.
    base_archive = base_objects.files[common_weapons][0]
    game_archive = child(child(base_archive.parent, 'bf1942'), 'Game.rfa')
    resources = Resources([game_archive], base_objects.command)
    materials_path = 'bf1942/game/materialmanagerdefine.con'
    material_script = resources.text(materials_path)
    for material in sorted(materials):
        material_script += f'\nMaterialManager.material {material}\nMaterialManager.materialDamage {gun.damage:g}\n'
    files[materials_path] = material_script.encode('latin1')
    from codename_eagle_soldier import parachute_files, soldier_file
    files['animations/ce/player.bin'] = soldier_file(game, texture, files)
    parachute_files(game, files, texture)
    voices=_file(_file(_file(game.root,'sounds'),'charfx'),'red')
    for kind in ('grhit','grdies'):
        for number in range(1,4):
            name=kind+str(number)
            wav='sound/ce_player/'+name+'.wav'
            files[wav]=_file(voices,name+'.wav').read_bytes()
            files['objects/ce/player/'+name+'.ssc']=f'newPatch\nload @ROOT/{wav}\nvolume 0.7\n'.encode('ascii')
    for name,directory,loop in (('grfall',voices,False),('pust',voices,False),
                                ('cswim',_file(_file(game.root,'sounds'),'fx'),True)):
        wav='sound/ce_player/'+name+'.wav'
        files[wav]=_file(directory,name+'.wav').read_bytes()
        patch=f'newPatch\nload @ROOT/{wav}\nvolume 0.7\n'
        if loop:patch+='loop\n'
        files['objects/ce/player/'+name+'.ssc']=patch.encode('ascii')
    return expand_handhelds(game, base_objects, files, table, texture)
