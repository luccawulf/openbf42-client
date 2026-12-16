# SPDX-License-Identifier: GPL-3.0-or-later
"""Bind BFV's authored rotor controls to OpenBF42's local propeller callback."""
import json
import re

from import_neo_huey import rotor_pivot
from pathlib import Path

from bfv_gameplay import declarations


def parts(block):
    """Read declarations in order, retaining each child's local transform."""
    settings = {}
    children = []
    for line in block[1:]:
        words = line.lower().split()
        if len(words) < 2 or not words[0].startswith('objecttemplate.'):
            continue
        name = words[0][15:]
        if name == 'addtemplate':
            children.append({'name': words[1]})
        elif name in ('setposition', 'setrotation') and children:
            children[-1][name[3:]] = [float(part) for part in words[1].split('/')]
        else:
            settings[name] = words[1]
    return settings, children


def rotor_axes(source):
    axes = {}
    for path in source.files:
        if not path.startswith('objects/vehicles/air/') or not path.endswith('/physics.con'):
            continue
        for block in declarations(source(path)):
            words = block[0].lower().split()
            if words[:2] != ['objecttemplate.create', 'engine']:
                continue
            settings, children = parts(block)
            axis = int(settings.get('proprotaxis', '2'))
            if axis in (0, 1):
                for child in children:
                    lod = child['name']
                    if axes.setdefault(lod, axis) != axis:
                        raise ValueError(f'Conflicting BFV rotor axes for {lod}')
    return axes


def align_rotor_lods(data, axes):
    # Asset variants can share a selector from another aircraft. Rewrite its
    # declaration once, wherever it lives, leaving engine/LOD placement intact.
    def align(match):
        lod = match[1].decode('ascii').lower()
        if lod not in axes:
            return match[0]
        definitions = []
        def blade(row):
            _, definition, attachment = rotor_pivot(lod, row[1].decode('ascii'), axes[lod])
            definitions.extend(definition)
            return rows(attachment)
        def rows(commands):
            return b'\n'.join(' '.join(command).encode('ascii') for command in commands)
        body = re.sub(rb'(?im)^[ \t]*ObjectTemplate\.addTemplate[ \t]+([^\s/]+)[ \t]*\r?$'
                      rb'(?:\n[ \t]*ObjectTemplate\.setRotation[ \t]+0/0/0[ \t]*\r?$)?',
                      blade, match[0])
        return rows(definitions) + b'\n' + body
    return re.sub(rb'(?ims)^[ \t]*ObjectTemplate\.create[ \t]+LodObject[ \t]+([^\s]+).*?'
                  rb'(?=^[ \t]*ObjectTemplate\.(?:create|active)\b|\Z)', align, data)


def flight_profiles(source):
    profiles = {}
    # Cargo/transport variants use rotor art declared by the armed airframe.
    lod_objects = set()
    for path in source.files:
        if path.startswith('objects/vehicles/air/') and '/ai/' not in path and path.endswith('/objects.con'):
            for block in declarations(source(path)):
                fields = block[0].lower().split()
                if len(fields) == 3 and fields[:2] == ['objecttemplate.create', 'lodobject']:
                    if 'lodselector' in parts(block)[0]:
                        lod_objects.add(fields[2])
    for path in source.files:
        if not path.startswith('objects/vehicles/air/') or not path.endswith('/physics.con'):
            continue
        rotors = {}
        for block in declarations(source(path)):
            words = block[0].lower().split()
            if len(words) != 3 or words[:2] != ['objecttemplate.create', 'engine']:
                continue
            values, children = parts(block)
            if values.get('enginetype') != 'c_ethelicopter':
                continue
            axis = lambda key: float(values[key].split('/')[-1])
            scalar = lambda key, default: float(values.get(key, default))
            rotors[words[2]] = dict(name=words[2], input=values['inputtoroll'].removeprefix('c_pi'),
                limit=axis('maxrotation'), rate=axis('maxspeed'), acceleration=axis('acceleration'),
                torque=scalar('torque', 60), differential=scalar('differential', 10),
                slip=scalar('nopropellereffectatspeed', 100), airflow=scalar('airflowaffect', 1),
                windmill=scalar('spinwhennoengineinair', 0), collective=scalar('maxangleofattack', 20),
                neutral=scalar('defaultangleofattack', 0), slew=scalar('attackspeed', 0),
                ceiling=scalar('flightceiling', 2000), damping=scalar('horizontaldampangle', 0),
                horizontal=scalar('horizontalspeedmagnifier', 1), lift=not scalar('purerotational', 0),
                reset=bool(scalar('automaticreset', 0)), decrease=bool(scalar('decreaseangletozero', 0)),
                children=[child['name'] for child in children])
        if not rotors:
            continue
        objects = path.rsplit('/', 1)[0] + '/objects.con'
        tree = {}
        for declaration in declarations(source(objects)):
            words = declaration[0].lower().split()
            if len(words) == 3 and words[0] == 'objecttemplate.create':
                tree[words[2]] = (words[1], *parts(declaration))
        for block in declarations(source(objects)):
            words = block[0].lower().split()
            if len(words) != 3 or words[:2] != ['objecttemplate.create', 'playercontrolobject']:
                continue
            settings, children = parts(block)
            if 'regulatepitch' not in settings:
                continue
            mounted = []
            def engine_children(placements, visited):
                for child in placements:
                    if child['name'] in rotors:
                        yield child
                    elif child['name'] in tree and child['name'] not in visited:
                        kind, _, nested = tree[child['name']]
                        if kind not in ('lodobject', 'bundle'):
                            continue
                        for engine in engine_children(nested[:1] if kind == 'lodobject' else nested,
                                                      visited | {child['name']}):
                            if any(child.get('position', [])) or any(child.get('rotation', [])):
                                raise ValueError(f'Transformed BFV parent for rotor {engine["name"]}')
                            yield engine
            # The forward vectors of the four cardinal rotations used by these
            # rotor assemblies, in OpenBF42's yaw/pitch/roll convention.
            axes = {(0, 270, 0): [0, 1, 0], (270, 0, 0): [-1, 0, 0],
                    (0, 0, 0): [0, 0, 1], (90, 0, 0): [1, 0, 0]}
            for child in engine_children(children, {words[2]}):
                if child['name'] in rotors:
                    rotor = dict(rotors[child['name']])
                    rotor['point'] = child['position']
                    rotor['axis'] = axes[tuple(child['rotation'])]
                    mounted.append(rotor)
            if not mounted:
                continue
            if len(mounted) != len(rotors):
                raise ValueError(f'Incomplete BFV rotor assembly in {objects}')
            for rotor in mounted:
                # The visual callback accepts an actual engine comparison LOD,
                # reachable as the engine child. Other helpers are nonvisual.
                rotor['visual'] = any(child in lod_objects for child in rotor.pop('children'))
            profile = [float(x) for key in ('regulatepitch', 'regulateyaw', 'regulateroll', 'regulateverticalpos')
                       for x in settings[key].split('/')]
            profile.extend(float(settings[key]) for key in ('maxvertregangle', 'novertregangle'))
            profiles[words[2]] = {'rotors': mounted, 'control': profile}
    return profiles


def install_flight(mod, source):
    profiles = flight_profiles(source)
    if not profiles:
        return
    output = mod / 'openbf42'
    output.mkdir(exist_ok=True)
    template = Path(__file__).with_name('bfv_flight.js').read_text()
    rounds = {}
    for path in source.files:
        if '/ai/' in path or not (path.startswith('objects/vehicles/') and path.endswith('/weapons.con')
                                  or path.startswith('objects/handweapons/') and path.endswith('/objects.con')):
            continue
        for block in declarations(source(path)):
            words = block[0].lower().split()
            if len(words) != 3 or words[:2] != ['objecttemplate.create', 'projectile']:
                continue
            values, _ = parts(block)
            if values.get('isheatseeking') == '1':
                rounds[words[2]] = dict(ground=float(values['heatmaxturnforce']), air=float(values['heatmaxturnforcevsair']))
    template = template.replace('__BFV_AIRFRAMES__', json.dumps(profiles, allow_nan=False))
    (output / 'flight.js').write_text(template.replace('__BFV_PROJECTILES__', json.dumps(rounds, allow_nan=False)))
    (output / 'manifest').write_text('openbf42-api 1\nmodule flight.js\n')
