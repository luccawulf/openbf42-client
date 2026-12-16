# SPDX-License-Identifier: GPL-3.0-or-later
"""Adapt the owner's BFV Conquest and infantry declarations to the BF1942 console."""
from collections import defaultdict
from pathlib import PurePosixPath
import re
import struct

from bfv_winch_hud import winch_panel
from bfv_deployment import kit_icon, portrait, spawn_panel
from bfv_audio import audio_assets, buffered_script, radio_directory
from bfv_map_hud import import_map_hud, map_hud_assets
from bfv_hud import Menu, faction_stances, infantry_hud
from bfv_vehicle_hud import vehicle_hud
from bfv_feedback_hud import import_feedback


def script(data):
    """Return executable CON lines, respecting the retail block-comment syntax."""
    block = False
    lines = []
    for raw in data.decode('latin1').splitlines():
        line = raw.strip()
        words = line.split()
        if not words:
            continue
        command = words[0].lower()
        if command in ('beginrem', 'endrem'):
            block = command == 'beginrem'
        elif not block and command != 'rem' and not command.startswith('//'):
            lines.append(line)
    return lines


def encode(lines):
    return ('\n'.join(lines) + '\n').encode('latin1')


def convert_gameplay(files, level, read, base):
    """Keep both BFV appearance choices and their original one-based team skin slots."""
    for path, data in files.items():
        if path.endswith('.ssc'):
            files[path] = buffered_script(data)
    teams = {}
    rebuilt = []
    for line in files['init.con'].decode('latin1').splitlines():
        words = line.split()
        if words and words[0].lower() == 'game.setteamskin':
            if len(words) != 4:
                raise ValueError(f'{level}: unexpected BFV team skin declaration {line}')
            team, slot, name = words[1:]
            rebuilt.append(line)
            if slot == '1':
                if team in teams:
                    raise ValueError(f'{level}: duplicate first skin for team {team}')
                teams[team] = name
            soldier = script(read('objects/soldiers/'+name.lower()+'/objects.con'))
            faction = next(line.split()[1] for line in soldier if re.fullmatch(
                r'include[ \t]+\.\./common/common\w+data\.inc', line, re.I))
            soldier += script(read('objects/soldiers/common/'+PurePosixPath(faction.lower()).name))
            for key, part in (('skinicon', 'body'), ('headicon', 'head'), ('selectscreenbigflagicon', 'flag')):
                if part == 'flag' and slot != '1':
                    continue
                icon = next(line.split(None, 1)[1].strip('"') for line in soldier
                            if line.split()[0].lower() == 'objecttemplate.'+key)
                resource = 'menu/texture/' + str(PurePosixPath(icon.lower()).with_suffix('.dds'))
                dest = portrait(team, part if part == 'flag' or slot == '1' else part+slot)
                files['menu/texture/' + dest] = read(resource)
        else:
            if words and words[0].lower() == 'game.setkit':
                team, slot, name = words[1:]
                faction, role = name.lower().split('_')[:2]
                path = f'objects/items/{faction}/{role}/objects.con'
                for group in declarations(read(path)):
                    if group[0].split()[-1].lower() != name.lower():
                        continue
                    icon = next((command.split(None, 2)[2].strip('"') for command in group
                                 if command.split()[0].lower() == 'objecttemplate.setkiticon'), None)
                    if icon:
                        resource = 'menu/texture/' + str(PurePosixPath(icon.lower()).with_suffix('.dds'))
                        files['menu/texture/' + kit_icon(team, slot)] = read(resource)
                        break
                else:
                    raise ValueError(f'{level}: no deployment icon for {name}')
            rebuilt.append(line)
    if set(teams) != {'1', '2'}:
        raise ValueError(f'{level}: missing BFV faction binding')
    files['init.con'] = encode(rebuilt)
    for name, data in files.items():
        if name.endswith('/controlpointtemplates.con'):
            # Wall-mounted tunnel flags use these short child-transform names.
            files[name] = re.sub(rb'(?im)^([ \t]*ObjectTemplate\.)(position|rotation|controlpointname)\b',
                                 rb'\1set\2', data)


def declarations(data):
    """Split object scripts at declarations, keeping any commands before the first."""
    groups = []
    current = []
    for line in script(data):
        if line.split()[0].lower() == 'objecttemplate.create' and current:
            groups.append(current)
            current = []
        current.append(line)
    if current:
        groups.append(current)
    return groups


def soldier_assets(source, base):
    from bfv_coop import soldier_repair_script
    result = soldier_repair_script(source)
    # The BFV soldier still adds SoldierEntry and SoldierCamera. BF1942
    # instantiates these via its global Objects.con while BFV comments them out.
    shared = 'objects/soldiers/common/objects.con'
    result[shared] = base(shared)
    old = 'objects/common/objects.con'
    old_declarations = [line.lower().split()[1:] for line in script(source(old))
                        if line.lower().startswith('objecttemplate.create ')]
    if old_declarations != [['entrypoint', 'soldierentry'], ['camera', 'soldiercamera']]:
        raise ValueError(f'Unexpected BFV shared soldier definitions in {old}')
    result[old] = base(old)
    icons = {
        'controlpointicon': 'setControlPointIcon',
        'ticketicon': 'setTicketIcon',
        'selectionflagicon': 'setTeamFlagIcon',
        'teamflagsmallicon': 'setMinimapIcon',
        'soldierstandingicon': 'setSoldierStandingIcon',
        'soldiercrouchicon': 'setSoldierCrouchIcon',
        'soldierproneicon': 'setSoldierProneIcon',
    }
    for path in source.files:
        if not re.fullmatch(r'objects/soldiers/[^/]+/objects\.con', path) or path == shared:
            continue
        lines = script(source(path))
        # SpawnMapProfile reads menu icons from the soldier's own declaration.
        # In BFV the faction-specific include owns those same texture bindings.
        for i, line in enumerate(lines):
            words = line.split()
            if words[0].lower() != 'include' or not re.fullmatch(
                    r'\.\./common/common\w+data\.inc', words[1], re.I):
                continue
            faction = 'objects/soldiers/common/' + PurePosixPath(words[1].lower()).name
            bindings = {}
            faction_script = script(source(faction))
            # The BFV soldier selects an SSC directly. The BF42 sound bank
            # selects its recording directory by the soldier's radio language.
            radio = next(line.split()[1].strip('"') for line in lines + faction_script
                         if line.lower().startswith('objecttemplate.setradiosounds '))
            bindings['setRadioLanguage'] = radio_directory(source(radio))
            for field in faction_script:
                key, _, value = field.partition(' ')
                name = key.lower().removeprefix('objecttemplate.')
                if name in icons:
                    bindings[icons[name]] = value
            if len(bindings) != len(icons) + 1:
                raise ValueError(f'Incomplete faction icons in {faction}')
            # BFV's named ticket and bleed pictures share the faction stem.
            ticket = bindings['setTicketIcon'].strip('"').lower()
            bleed = str(PurePosixPath(ticket).with_suffix(''))+'2.dds'
            if 'menu/texture/'+bleed not in source.files:
                raise ValueError(f'Missing BFV faction ticket bleed icon {bleed}')
            bindings['setTicketBleedIcon'] = '"'+bleed+'"'
            faction_stances(source, faction_script, bindings, result)
            lines[i+1:i+1] = [f'ObjectTemplate.{name} {value}' for name, value in bindings.items()]
            result[path] = encode(lines)
            break
    return result


def convert_handheld_lods(path, groups, source, result):
    """Convert the BFV first-person branch to BF1942's close/distant selector."""
    common = 'objects/handweapons/common/objects.con'
    selectors = {}
    selected = None
    for line in script(source(common)) + [line for group in groups for line in group]:
        words = line.lower().split()
        if words[0] == 'lodselectortemplate.create':
            selected = words[2]
            selectors[selected] = {}
        elif selected and words[0].startswith('lodselectortemplate.') and len(words) == 2:
            selectors[selected][words[0].split('.')[1]] = words[1]
    geo = str(PurePosixPath(path).with_name('geometries.con'))
    extra = []
    for group in groups:
        if not group[0].lower().startswith('objecttemplate.create lodobject '):
            continue
        binding = next((i for i, line in enumerate(group)
                        if line.lower().startswith('objecttemplate.lodselector ')), None)
        if binding is None:
            continue
        desc = selectors.get(group[binding].split()[1].lower(), {})
        if desc.get('hasfirstpersonlod') != '1':
            continue
        children = [i for i, line in enumerate(group) if line.lower().startswith('objecttemplate.addtemplate ')]
        if len(children) not in (3, 5) or children != list(range(children[0], children[0]+len(children))):
            raise ValueError(f'Unexpected BFV first-person LOD hierarchy in {path}')
        selector = 'BFV_Carry_' + group[0].split()[2]
        group[binding] = 'ObjectTemplate.lodSelector ' + selector
        # In BFV the third child receives weapon animations in first person.
        # In BF1942 the first child receives them. Keep BFV's far model past
        # the authored selector distance (the same mapping as DC Neo's mortar).
        group[children[0]:children[-1]+1] = [group[children[2]], group[children[0]]]
        extra.extend(['LodSelectorTemplate.create DistCompareSelector2 ' + selector,
                      'LodSelectorTemplate.addLodComparison ' + desc['addlodcomparison'],
                      'LodSelectorTemplate.addLodDistance ' + desc['addloddistance']])
    if extra:
        result[geo] = source(geo) + b'\n' + encode(extra)


def unique_skeleton_names(data):
    # The host looks up a bone by its first matching name. Preserve that
    # binding, every parent index and every transform while assigning distinct
    # labels to later duplicates (M16 mag and Mossberg chamberflap).
    version, count = struct.unpack_from('<II', data)
    if version != 1:
        raise ValueError(f'Unexpected BFV handheld skeleton version {version}')
    result = bytearray(data[:8])
    offset = 8
    seen = set()
    for i in range(count):
        length, = struct.unpack_from('<H', data, offset)
        name = data[offset+2:offset+2+length]
        offset += 2+length
        if not name.endswith(b'\x00') or offset+50 > len(data):
            raise ValueError('Malformed BFV handheld skeleton')
        if name.lower() in seen:
            name = name[:-1] + f'_bfv_{i}'.encode('ascii') + b'\x00'
        seen.add(name.lower())
        result.extend(struct.pack('<H', len(name)) + name + data[offset:offset+50])
        offset += 50
    if offset != len(data):
        raise ValueError('Unexpected BFV skeleton trailer')
    return bytes(result)


def infantry_assets(source, base):
    """Return the replacement shared CON members. Binary art stays in the source archives."""
    result = soldier_assets(source, base)
    result.update(audio_assets(source, base))
    donor = Menu(source('menu/ingame'))
    result['menu/bfv/winch'] = winch_panel(donor)
    hud = Menu(spawn_panel(base('menu/ingame'), donor))
    infantry_hud(hud, donor)
    vehicle_hud(hud, donor)
    import_feedback(hud, donor)
    import_map_hud(hud, donor)
    result.update(map_hud_assets(source, donor))
    result['menu/ingame'] = hud.encode()
    menu_init = source('bfvietnam/game/init/menu.con')
    result['bf1942/game/init/menu.con'] = re.sub(
        rb'(?im)^(\s*Game\.)(CrossHair(?:Radius|Size))\b', rb'\1set\2', menu_init)

    for name in ('animations/m16.ske', 'animations/m16s.ske', 'animations/mberg500.ske'):
        result[name] = unique_skeleton_names(source(name))
    handweapons = {}
    weapon_scripts = {}
    for path in source.files:
        if not path.startswith('objects/handweapons/') or not path.endswith('/objects.con'):
            continue
        groups = declarations(source(path))
        for group in groups:
            words = group[0].split()
            if len(words) != 3 or [w.lower() for w in words[:2]] != ['objecttemplate.create', 'handfirearms']:
                continue
            explicit = next((int(line.split()[1]) for line in group
                             if line.split()[0].lower() == 'objecttemplate.itemindex'), None)
            handweapons[words[2].lower()] = path, group, explicit
            weapon_scripts[path] = groups

    # The host requires an itemIndex on each weapon template. BFV kits list
    # their ordinary hand weapons in selection order. A given weapon can be
    # fourth in one kit and fifth in another, so preserve both bindings.
    variants = defaultdict(dict)
    first_slot = {}
    rows = {'scout': 0, 'recon': 0, 'assault': 1, 'heavyassault': 2, 'engineer': 3}
    for path in source.files:
        if not path.startswith('objects/items/') or not path.endswith('/objects.con'):
            continue
        class_name = PurePosixPath(path).parent.name
        if class_name not in rows:
            continue
        output = []
        groups = declarations(source(path))
        alternate_name = next((line.split(None, 2)[2] for group in groups if group[0].lower().endswith('_alt')
                               for line in group if line.split()[0].lower() == 'objecttemplate.setkitname'), None)
        for group in groups:
            words = group[0].split()
            if len(words) != 3 or words[1].lower() != 'kit':
                output.extend(group)
                continue
            row = rows[class_name] + (4 if words[2].lower().endswith('_alt') else 0)
            ordinal = 0
            for line in group:
                tokens = line.split()
                cmd = tokens[0].lower()
                if cmd == 'objecttemplate.addtemplate' and tokens[1].lower() == 'ccombat_dummy':
                    # Two heavy kits reserve this Custom Combat placeholder.
                    # The retail 1.2 object archive declares no such template.
                    continue
                if cmd == 'objecttemplate.addtemplate' and tokens[1].lower() in handweapons:
                    ordinal += 1
                    weapon = tokens[1].lower()
                    script_path, original, explicit = handweapons[weapon]
                    slot = explicit if explicit is not None else ordinal
                    # Land/upper-body animation states use the template name
                    # as a suffix. Keep it for the regular binding, including
                    # every primary rifle. Only a different slot needs a clone.
                    root = original[0].split()[2]
                    alias = root if slot == first_slot.setdefault(weapon, slot) else f'BFV_{weapon}_{slot}'
                    variants[script_path][alias] = (original, slot)
                    line = 'ObjectTemplate.addTemplate ' + alias
                elif cmd in ('objecttemplate.setkiticon', 'objecttemplate.setkitname', 'objecttemplate.setkitactivename'):
                    value = alternate_name if row < 4 and cmd == 'objecttemplate.setkitactivename' else line.split(None, 2)[2]
                    if value is None:
                        raise ValueError(f'Missing alternate BFV loadout label in {path}')
                    line = f'{tokens[0]} {row} {value}'
                elif cmd in ('objecttemplate.type', 'objecttemplate.healthbaricon',
                             'objecttemplate.healthbarfullicon', 'objecttemplate.hascollisionphysics'):
                    line = line.replace('.', '.set', 1)
                output.append(line)
        result[path] = encode(output)

    for path, bindings in variants.items():
        convert_handheld_lods(path, weapon_scripts[path], source, result)
        primary = {}
        extra = []
        for alias, (original, slot) in bindings.items():
            lines = [f'ObjectTemplate.create HandFireArms {alias}', f'ObjectTemplate.itemIndex {slot}']
            for line in original[1:]:
                words = line.split()
                cmd = words[0].lower()
                if cmd == 'objecttemplate.itemindex':
                    continue
                if not cmd.startswith('objecttemplate.') and alias.lower() != original[0].split()[2].lower():
                    continue
                # BFV adds a fourth, zoomed deviation coefficient. The host
                # exposes the first three (standing, crouching, prone).
                if cmd == 'objecttemplate.setdevmod' and len(words) == 5:
                    line = ' '.join(words[:4])
                elif cmd == 'objecttemplate.setmiscdev' and words[1:] == ['1.5.5', '2.5', '0.1']:
                    # The source's M19/TT33 share a malformed decimal. Preserve
                    # the readable numeric prefix in each argument.
                    line = f'{words[0]} 1.5 2.5 0.1'
                elif cmd.removeprefix('objecttemplate.') in {
                        'ammobar', 'ammobarfill', 'ammobarsize', 'ammobarposx', 'ammobarposy',
                        'ammobartextposx', 'ammobartextposy', 'ammoicon', 'crosshairtype', 'hasmag', 'hudammotype',
                        'addrootspeed', 'blastammocount', 'inputfire'}:
                    line = line.replace('.', '.set', 1)
                lines.append(line)
            if alias.lower() == original[0].split()[2].lower():
                primary[id(original)] = lines
            else:
                extra.extend(lines)
        # A later SimpleObject named RPD collides with the root HandFireArms.
        # Original ordered construction retains the first declaration; the
        # handheld model reader needs that same surviving tree.
        lines = []
        seen = set()
        for group in weapon_scripts[path]:
            words = group[0].lower().split()
            if words[0] == 'objecttemplate.create':
                if words[2] in seen:
                    continue
                seen.add(words[2])
            lines.extend(primary.get(id(group), group))
        result[path] = re.sub(rb'(?im)^(ObjectTemplate\.create )AnimatedBund ',
                              rb'\1AnimatedBundle ', encode(lines + extra))
    return result
