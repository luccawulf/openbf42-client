# SPDX-License-Identifier: GPL-3.0-or-later
"""Construct the map-local Huey from the player's Battlefield Vietnam and DC archives."""
import posixpath
import re
from pathlib import Path

from import_neo_mortar import Resources, archives, block_lines, child, key, opaque_diffuse


def declarations(source):
    blocks = {}
    current = None
    for line in source.splitlines():
        tokens = line.partition('//')[0].split()
        if not tokens or '.' not in tokens[0] or tokens[0].lower() == 'rem':
            continue
        command = tokens[0].lower()
        if command.endswith('.create'):
            current = []
            name = tokens[1] if command == 'weapontemplate.create' else tokens[2]
            blocks[name.lower()] = current
        if current is not None:
            current.append([command, *tokens[1:]])
    return blocks


def rotor_pivot(lod, blade, axis):
    # Spin the new parent's Z and cancel its rest rotation on the blade.
    # The host then rotates about BFV's local Y (0) or X (1).
    forward, inverse = {0: ('0/90/0', '0/-90/0'), 1: ('-90/0/0', '90/0/0')}[axis]
    pivot = lod + '_' + blade + '_pivot'
    return pivot, [
        ['objecttemplate.create', 'Bundle', pivot],
        ['objecttemplate.addtemplate', blade],
        ['objecttemplate.setrotation', inverse],
    ], [['objecttemplate.addtemplate', pivot], ['objecttemplate.setrotation', forward]]


def adapt_rotor_axes(objects, engines):
    for engine in engines.values():
        axis = next((int(r[1]) for r in engine if r[0] == 'objecttemplate.proprotaxis'), 2)
        if axis == 2:
            continue
        lod = next(r[1].lower() for r in engine if r[0] == 'objecttemplate.addtemplate')
        adapted = []
        for row in objects[lod]:
            if row[0] == 'objecttemplate.addtemplate':
                blade = row[1]
                pivot, definition, attachment = rotor_pivot(lod, blade, axis)
                objects[pivot.lower()] = definition
                adapted.extend(attachment)
            elif row[0] == 'objecttemplate.setrotation':
                if any(float(n) != 0 for n in row[1].split('/')):
                    raise ValueError(f'Expected an aligned BFV Huey rotor blade at {lod}/{blade}')
            else:
                adapted.append(row)
        objects[lod] = adapted


def huey_materials(vietnam, files, level, stem):
    path = 'standardmesh/' + stem.lower()
    dest = level + '/standardmesh/neohuey/' + stem.lower()
    files[dest + '.sm'] = vietnam.read(path + '.sm')
    sections = re.split(r'(?i)(?=\bsubshader\s+)', vietnam.text(path + '.rs'))
    for i, section in enumerate(sections):
        # The BF1942 lighting pass uses the mesh normals and diffuse colour.
        # BFV's extra per-pixel inputs are independent of glass/rotor coverage.
        transparent = re.search(r'(?i)\b(?:transparent|alphatest)\s+true', section)
        section = re.sub(r'(?im)^\s*(?:normalmap|worldspacenormal(?:mirrorvector)?|glossmapinalphadiffuse)\s+[^;]+;', '', section)
        def texture(match):
            name = key(match[1])
            filename = name if name.endswith('.dds') else name + '.dds'
            raw = vietnam.read(filename)
            private = 'texture/neohuey/' + Path(filename).name
            if not transparent and raw[84:88] == b'DXT5':
                private = private[:-4] + '_opaque.dds'
                raw = opaque_diffuse(raw)
            files[level + '/' + private] = raw
            return 'texture "' + private[:-4] + '"'
        sections[i] = re.sub(r'(?i)\btexture\s+"([^"]+)"', texture, section)
    files[dest + '.rs'] = ''.join(sections).encode('latin1')


def huey_sound(vietnam, files, level, source):
    """Keep SSC includes relative and give imported recordings map-local names."""
    base = level + '/objects/neohuey/bfv/'
    def copy(script):
        if base + script in files or script not in vietnam.files:
            return
        lines = vietnam.text(script).splitlines()
        files[base + script] = b''
        skipped = False
        for i, line in enumerate(lines):
            if '*/' in line or line.strip() == 'endSkip':
                skipped = False
            elif '/*' in line or line.strip() == 'beginSkip':
                skipped = True
            elif not skipped:
                fields = line.split()
                if len(fields) < 2:
                    continue
                cmd, path = fields[0].lower(), key(fields[1])
                if cmd == '#include':
                    copy(posixpath.normpath(posixpath.join(posixpath.dirname(script), path)))
                elif cmd in ('load','stream') and path.startswith('@root/sound/'):
                    concrete = path.removeprefix('@root/')
                    for quality in ('44khz','22khz','11khz'):
                        asset = concrete.replace('@rtd', quality)
                        if asset in vietnam.files:
                            dest = level + '/sound/neohuey/' + asset.removeprefix('sound/')
                            if dest not in files:
                                files[dest] = vietnam.read(asset)
                            lines[i] = line.replace(fields[1], '@ROOT/' + level + '/sound/neohuey/' +
                                                    fields[1].replace('\\','/').split('/',2)[2])
                            if cmd == 'stream':
                                # The 1942 mixer retains this PCM recording in memory.
                                lines[i] = re.sub(r'(?i)^([ \t]*)stream\b', r'\1load', lines[i])
        files[base + script] = block_lines(lines)
    copy(source)
    return 'bfv/' + source


def engine_sounds(vietnam, files, level, script):
    # The native engine mixer drives each SSC performance with the same engine
    # state. Preserve the Huey's independent startup and continuous rotor patches.
    alias = huey_sound(vietnam,files,level,script)
    directory = posixpath.dirname(alias)
    selected = False
    for line in vietnam.text(script).splitlines():
        words = line.lower().split()
        if not words: continue
        if words[0] == '#templatelevel':
            selected = words[1] == 'high'
        elif selected and words[0] == '#include':
            high = posixpath.normpath(directory + '/' + words[1])
            break
    else:
        raise ValueError('Missing original HIGH engine sound performance: ' + script)
    local = level + '/objects/neohuey/'
    preamble, patches = [], []
    skipped = False
    for line in files[local + high].decode('latin1').splitlines():
        if '*/' in line or line.strip() == 'endSkip':
            skipped = False
        elif '/*' in line or line.strip() == 'beginSkip':
            skipped = True
        elif not skipped and line.strip().lower() == 'newpatch':
            patches.append([])
        (patches[-1] if patches else preamble).append(line)
    if not patches:
        raise ValueError('Original engine has no sound patches: ' + script)
    names = []
    for index, patch in enumerate(patches):
        name = high.removesuffix('.ssc') + f'_patch{index}.ssc'
        files[local + name] = block_lines([*preamble, *patch])
        names.append(name)
    return names


def build_huey(vietnam_mod, data_root, archive_reader, level_prefix):
    """Return private RFA members. Run Objects/NeoHuey/Objects.con from map Init.con."""
    level = key(level_prefix).rstrip('/')
    local = level + '/objects/neohuey'
    vietnam_mod = Path(vietnam_mod)
    media = sorted(f for f in child(vietnam_mod, 'Archives').iterdir()
                   if re.fullmatch(r'(?:sound|menu)(?:_\d+)?\.rfa', f.name, re.I))
    bfv = Resources([*archives(vietnam_mod), *media], archive_reader)
    mods = Path(data_root) / 'Mods'
    dc = Resources([a for m in ('BF1942', 'DesertCombat', 'DC_Final')
                    for a in archives(child(mods, m))], archive_reader)
    def vehicle(res, name, file):
        return declarations(res.text('objects/vehicles/air/' + name + '/' + file + '.con'))
    objects = vehicle(bfv, 'uh1assault', 'objects')
    physics = vehicle(bfv, 'uh1assault', 'physics')
    adapt_rotor_axes(objects, physics)
    guns = vehicle(bfv, 'uh1assault', 'weapons')
    geometry = vehicle(bfv, 'uh1assault', 'geometries')
    apache = vehicle(dc, 'ah64', 'objects')
    apache_guns = vehicle(dc, 'ah64', 'weapons')
    apache_weapon_ai = vehicle(dc, 'ah64', 'ai/weapons')
    fighter = vehicle(dc, 'f16', 'objects')['f16']
    donor_engines = vehicle(dc, 'uh-60l', 'physics')
    result = {}
    lines = []
    def emit(tokens):
        lines.append(' '.join(tokens))
    def name(token):
        return 'Neo_' + token
    def begin(block):
        emit([*block[0][:2], name(block[0][2])])
    def physics_key(command):
        return command.partition('.')[2].removeprefix('set')
    def geometry_mesh(alias, stem):
        lines.extend(['GeometryTemplate.create StandardMesh ' + name(alias),
                      'GeometryTemplate.file neohuey/' + stem.lower()])
        huey_materials(bfv, result, level, stem)
    for block in geometry.values():
        stem = next(row[1] for row in block if row[0]=='geometrytemplate.file')
        geometry_mesh(block[0][2], stem)
    geometry_mesh('ve_nullwheel_m1', 've_nullwheel_m1')

    # Keep the original hierarchy, seat offsets, articulated weapon mounts and
    # per-camera LODs. The game-specific components below use DC equivalents.
    skip_nodes = {'uh1winch', 'uh1assaultmusicplayer', 'uh1_assaultpitchengine',
                  'uh1_assaultrollengine', 've_hueywreck_tail_m1', 've_hueywreck_door_m1'}
    aliases = {'uh1pilotseat':'AH64Seat', 'e_scrapmetalsmoke':'e_ScrapMetalSmoke'}
    # Neo's alternate-fire Sidewinders use the Huey's missile attachment points.
    for ident, block in objects.items():
        if ident in skip_nodes: continue
        begin(block)
        if ident in ('uh1assault','copilot_pco'):
            donor = apache['ah64' if ident=='uh1assault' else 'ah64m230control']
            for row in donor[1:]:
                if physics_key(row[0]) in {'addtemplate','position','rotation','minimapicon','vehicleicon',
                                          'vehicleiconpos','secondaryammoicon'}: continue
                emit(row)
            for row in block[1:]:
                prop = physics_key(row[0])
                if prop in ('vehicleicon','minimapicon'):
                    original = 'menu/texture/' + key(row[1])
                    target = posixpath.dirname(key(row[1])) + '/neo_' + posixpath.basename(key(row[1]))
                    result[level + '/menu/texture/' + target] = bfv.read(original)
                    emit(['ObjectTemplate.set' + prop, target])
                elif prop == 'vehicleiconpos':
                    emit(['ObjectTemplate.setVehicleIconPos', *row[1:]])
            for row in (fighter if ident == 'uh1assault' else donor):
                if physics_key(row[0]) == 'secondaryammoicon': emit(row)
            if ident=='uh1assault':
                for row in block:
                    if physics_key(row[0]) in {'mass','drag','inertiamodifier'}: emit(row)
        ignore_pose = False
        for row in block[1:]:
            cmd, *args = row
            prop = physics_key(cmd)
            if prop=='addtemplate':
                target = key(args[0])
                ignore_pose = target in skip_nodes
                if not ignore_pose:
                    mapped = aliases.get(target, name(args[0]))
                    emit([cmd, mapped])
                continue
            if prop in ('position','rotation') and not ignore_pose:
                emit(row)
            elif prop=='geometry' or prop=='lodselector':
                emit([cmd, name(args[0])])
            elif cmd.startswith('lodselectortemplate.'):
                emit(row)
            elif prop in {'entryradius','seatflags','minrotation','maxrotation','maxspeed','acceleration',
                          'inputtopitch','inputtoyaw','inputtoroll','automaticreset','togglemouselook',
                          'outsidehudoffset','soldierexitlocation','addskeletonik'}:
                if prop in {'minrotation','maxrotation','maxspeed','acceleration','inputtopitch',
                            'inputtoyaw','inputtoroll','automaticreset'}:
                    emit(['ObjectTemplate.set'+prop,*args])
                else:
                    emit(row)
            elif prop in {'hasmobilephysics','hascollisionphysics','hasdynamicshadow'} and ident not in ('uh1assault','copilot_pco'):
                emit(row)
        if ident=='uh1_assaultcomplex':
            emit(['ObjectTemplate.addTemplate','Neo_HueySidewinderRack'])
        if ident=='copilot_seat':
            emit(['ObjectTemplate.seatFlags','c_SeatShowFullBodySoldier'])
    # The plane engine objects drive visual rotation and the native aircraft
    # input/audio path. Neo's UH-1 rotor force model supplies lift and steering.
    for original, equivalent in [('uh1_assaultmainengine','uh-60ldummyengine'),
                                 ('uh1_assaulttailengine','uh-60ldummyrearengine')]:
        imported = physics[original]
        begin(imported)
        for row in donor_engines[equivalent][1:]:
            prop = physics_key(row[0])
            if prop in ('addtemplate','position','rotation'): continue
            if prop!='loadsoundscript': emit(row)
        ignore = False
        for row in imported[1:]:
            prop = physics_key(row[0])
            if prop=='addtemplate':
                ignore = key(row[1]) == 'uh1assaultturbulence'
                if not ignore: emit([row[0],name(row[1])])
            elif prop=='loadsoundscript':
                script = 'objects/vehicles/air/uh1assault/' + key(row[1])
                for sound in engine_sounds(bfv,result,level,script):
                    emit([row[0], sound])
            elif prop in ('position','rotation') and not ignore:
                emit(row)
    wheel = physics['uh1_assaultwheel']
    begin(wheel)
    for row in wheel[1:]:
        prop = physics_key(row[0])
        if prop == 'geometry': emit([row[0],name(row[1])])
        elif prop in ('strength','damping'): emit(['ObjectTemplate.set'+prop,*row[1:]])
        else: emit(row)

    for ident, donor, projectile in [('uh1_rocketlaunchers','ah64hydrarack','HydraRocket'),
                                    ('uh1_grenadelauncher','ah64hydrarack','M203projectile'),
                                    ('uh1_autocannon','m230cannon','25mmChaingunProjectile')]:
        block = guns[ident]
        donor_ai = next(r[1] for r in apache_guns[donor] if physics_key(r[0]) == 'aitemplate')
        ai_rows = apache_weapon_ai[donor_ai.lower()]
        ai_trigger = next(r[1] for r in ai_rows if r[0] == 'weapontemplate.weaponfire')
        fire_control = next((r[1] for r in block if physics_key(r[0]) == 'inputfire'), 'c_PIFire')
        trigger = fire_control.removeprefix('c_')
        if trigger.lower() != ai_trigger.lower():
            # Preserve the imported gun's player control and the Apache's AI tuning.
            # Armament assigns weapon slots by the AI trigger, including alternate fire.
            donor_ai = name(ident) + '_AI'
            emit(['weaponTemplate.create', donor_ai])
            for row in ai_rows[1:]:
                emit([row[0], trigger] if row[0] == 'weapontemplate.weaponfire' else row)
        begin(block)
        emit(['ObjectTemplate.setNetworkableInfo','PlaneFireArmInfo'])
        emit(['ObjectTemplate.aiTemplate', donor_ai])
        emit(['ObjectTemplate.projectileTemplate',projectile])
        for row in block[1:]:
            prop = physics_key(row[0])
            if prop == 'loadsoundscript':
                script = 'objects/vehicles/air/uh1assault/' + key(row[1])
                emit([row[0], huey_sound(bfv,result,level,script)])
            if prop in {'magsize','numofmag','velocity','roundoffire','autoreload','reloadtime',
                        'addfirearmsposition','fireonce','asynchronyfire','ammotype','inputfire',
                        'heataddwhenfire','cooldownpersec','timedelayonoverheat'}:
                emit(['ObjectTemplate.set'+prop,*row[1:]] if prop in ('asynchronyfire','inputfire') else row)
        if ident == 'uh1_rocketlaunchers':
            for row in apache_guns[donor]:
                if physics_key(row[0]) == 'visiblebarreltemplate': emit(row)
    rack = vehicle(dc, 'f16','weapons')['f16missilerack']
    emit(['ObjectTemplate.create','FireArms','Neo_HueySidewinderRack'])
    for row in rack[1:]:
        if physics_key(row[0]) not in {'addfirearmsposition','visibledummyprojectiletemplate','projectileposition'}:
            emit(row)
    rocket_sound = next(row for row in guns['uh1_rocketlaunchers'] if physics_key(row[0])=='loadsoundscript')
    emit([rocket_sound[0], huey_sound(bfv,result,level,'objects/vehicles/air/uh1assault/'+key(rocket_sound[1]))])
    for row in guns['uh1_rocketlaunchers']:
        if physics_key(row[0])=='addfirearmsposition': emit(row)
    result[local + '/objects.con'] = block_lines(lines)
    return result
