# SPDX-License-Identifier: GPL-3.0-or-later
"""Project BFV's level and vehicle declarations onto OpenBF42's hosted bot runtime."""
import re


def mounted_camera_shake(body, base):
    # BFV supplies the oscillation axes; the host additionally requires a
    # duration for this named state when initializing the mounted weapon.
    from bfv_gameplay import script
    active = False
    for line in script(base('animations/animationstatescamerashakes.con')):
        words = line.split()
        command = words[0].lower()
        if command in ('animationstatemachine.createstate', 'animationstatemachine.setactivestate'):
            active = words[1].lower() == 'firemachinegunshake'
        if active and command == 'animationstatemachine.setcamerashaketimetoshake':
            return re.sub(rb'(?im)^(AnimationStateMachine\.createState[ \t]+FireMachineGunShake)[ \t]*\r?$',
                          lambda match: match[1] + b'\n' + line.encode('ascii'), body, count=1)
    raise ValueError('The stock mounted-weapon shake has no duration')


def soldier_repair_script(source):
    # The host stores these three fields on the soldier. BFV puts them on
    # the engineer's equipped wrench. Both factions author the same values.
    settings = re.compile(rb'(?im)^[ \t]*(ObjectTemplate\.(?:repairDistance|disarmMinesDistance|repairFactor))'
                          rb'[ \t]+([-+.\d]+)[ \t]*\r?$')
    wrenches = []
    for wrench in ('uswrench', 'nvawrench'):
        rows = settings.findall(source(f'objects/handweapons/{wrench}/objects.con'))
        wrenches.append({name.lower(): value for name, value in rows})
    if len(wrenches[0]) != 3 or wrenches[0] != wrenches[1]:
        raise ValueError('BFV wrenches cannot share the host soldier repair parameters')
    common = 'objects/soldiers/common/commonsoldierdata.inc'
    return {common: source(common) + b'\n' + b''.join(
        name + b' ' + value + b'\n' for name, value in wrenches[0].items())}


def mounted_ai_inputs(source):
    """Give each mounted gun's AI the trigger used by its actual firearm."""
    paths = [path for path in source.files if path.startswith(('objects/vehicles/', 'objects/stationary_weapons/'))
             and path.endswith(('/weapons.con', '/objects.con'))]
    ai_block = re.compile(rb'(?ims)^WeaponTemplate\.create[ \t]+(\S+).*?(?=^WeaponTemplate\.(?:create|active)\b|\Z)')
    trigger = re.compile(rb'(?im)^(WeaponTemplate\.weaponFire[ \t]+)(PI(?:Alt)?Fire)\b')
    templates = {}
    for path in paths:
        if '/ai/' in path:
            for declaration in ai_block.finditer(source(path)):
                binding = trigger.search(declaration[0])
                if binding:
                    templates[declaration[1].lower()] = (path, declaration[0], binding[2].lower())

    outputs, variants = {}, {}
    ai_name = re.compile(rb'(?im)^(ObjectTemplate\.aiTemplate[ \t]+)(\S+)')
    physical = re.compile(rb'(?im)^ObjectTemplate\.(?:set)?InputFire[ \t]+(?:c_)?(PI(?:Alt)?Fire)\b')
    def firearm(match):
        body = match[0]
        bound = ai_name.search(body)
        if not bound or bound[2].lower() not in templates:
            return body
        path, declaration, ai_input = templates[bound[2].lower()]
        control = physical.search(body)
        actual = b'PIAltFire' if control and control[1].lower() == b'pialtfire' else b'PIFire'
        if actual.lower() == ai_input:
            return body
        # One template can serve both a standalone primary gun and a coaxial
        # secondary. The host indexes its eight AI slots by the trigger.
        name = b'BFV_' + bound[2] + b'_' + actual
        original = ai_block.match(declaration)
        clone = declaration[:original.start(1)] + name + declaration[original.end(1):]
        variants[path, name] = trigger.sub(lambda row: row[1] + actual, clone)
        return ai_name.sub(lambda row: row[1] + name, body)
    for path in paths:
        if '/ai/' in path:
            continue
        original = source(path)
        converted = re.sub(rb'(?ims)^ObjectTemplate\.create[ \t]+FireArms\b.*?(?=^ObjectTemplate\.(?:create|active)\b|\Z)',
                           firearm, original)
        if converted != original:
            outputs[path] = converted
    for (path, _), clone in variants.items():
        if path not in outputs:
            outputs[path] = source(path)
        outputs[path] += b'\n' + clone + b'\n'
    return outputs


def shared_ai_script(name, body):
    if name.startswith(('objects/vehicles/', 'objects/stationary_weapons/')):
        # These BFV controllers are attached scene nodes. The current host
        # has no in-vehicle music, sling-load or rotor-wash simulation. Its
        # server can still update their transforms as ordinary attachments
        # while a bot drives. Retain their names, positions and parameters.
        body = re.sub(rb'(?im)^(ObjectTemplate\.create[ \t]+)(?:MusicPlayer|Hook|Turbulence)\b',
                      rb'\1SimpleObject', body)
    if name == 'objects/items/basekit/ai/objects.con':
        # Both loadouts of a class have the same BFV tactical profile and
        # physical kit type. Keep their named profiles in the host registry.
        body = re.sub(rb'(?im)^(kitTemplate\.create[ \t]+\w+_Alt[ \t]+)(Scout|Assault|AT|Engineer)Alt\b',
                      rb'\1\2', body)
        # BF1942 has no Structure tactical strength category.
        body = re.sub(rb'(?im)^kitTemplate\.setBattleStrength[ \t]+Structure\b[^\r\n]*', b'', body)
    if name.startswith('objects/vehicles/') and name.endswith('/ai/objects.con'):
        def mobile(match):
            block = match[0]
            if re.search(rb'(?im)^aiTemplate\.addType[ \t]+ITMobile\b', block):
                # The host tracks mobile vehicles through their own primary
                # Real record. Its shared knowledge records are stationary.
                return re.sub(rb'(?im)^(aiTemplate\.commonKnowledge[ \t]+)1\b', rb'\g<1>0', block)
            return block
        body = re.sub(rb'(?ims)^aiTemplate\.create\b.*?(?=^aiTemplate\.(?:create|active)\b|\Z)',
                      mobile, body)
    if name in ('objects/effects/e_rocketfume/effects.con', 'objects/effects/e_rocketfume02/effects.con'):
        # These smoke and flame emitters have no physics. The BFV editor serialized
        # their unused inertia as the smallest single-precision subnormal.
        body = re.sub(rb'(?im)^ObjectTemplate\.inertiaModifier[ \t]+'
                      rb'1\.4013e-045/1\.4013e-045/1\.4013e-045[ \t]*\r?$', b'', body)
    if name in ('objects/vehicles/air/f4phantom/weapons.con', 'objects/vehicles/air/a1skyraider/weapons.con'):
        # ClusterProjectile has no host projectile initializer. Bots can
        # operate the other aircraft guns without binding the napalm rack.
        body = re.sub(rb'(?im)^ObjectTemplate\.aiTemplate[ \t]+(?:Phantom|A1Skyraider)Napalm[ \t]*\r?$', b'', body)
    if (re.fullmatch(r'objects/objects_(?:us|nva)/o_airtower_(?:us|nva)[1-3]/objects.con', name)
            or name == 'objects/vehicles/land/o_ditch/objects.con'):
        # BFV spawns these structures through vehicle spawners. Their AI
        # plugin is a static Structure target and has no vehicle Unit. Keep
        # the structure, collision, destructible parts and soldier spawns.
        body = re.sub(rb'(?im)^ObjectTemplate\.aiTemplate[ \t]+(?:O_AirTower_(?:US|NVA)[1-3]AI|O_Ditch)\b[^\r\n]*', b'', body)
    return body


def convert_coop(files, level, source, base):
    # BFV passes "host" to the level init. BF1942 passes it to the mode
    # entry point, including both team-specific single-player scripts.
    startup = re.search(rb'(?im)^if[ \t]+v_arg1[ \t]+==[ \t]+host[ \t]*\r?\n'
                        rb'[ \t]*Game\.spawnPlayers[ \t]+1[ \t]*\r?\n[ \t]*endIf[ \t]*\r?$',
                        files['init.con'])
    if startup:
        files['init.con'] = files['init.con'][:startup.start()] + files['init.con'][startup.end():]
        for mode in ('conquest', 'ctf', 'coop', 'singleplayeraxis', 'singleplayerallied',
                     'challengeengineer', 'challengescout'):
            path = mode + '.con'
            if path in files:
                files[path] = startup[0] + b'\n' + files[path]
    if 'aipathfinding.con' not in files:
        return
    # BFV's final arguments describe generation of its optional second
    # layer. BF1942 expects the first and last precomputed map LOD here.
    # Use the level files present for this named grid, retaining search type,
    # clearance settings and the map-to-vehicle index.
    def map_command(match):
        words = match.group().split()
        stem = words[1].decode('ascii').lower()
        levels = [i for i in range(25) if f'pathfinding/{stem}level{i}map.raw' in files]
        if len(words) < 9 or not levels or levels != list(range(levels[0], levels[-1] + 1)):
            raise ValueError(f'{level}: incomplete AI search map {stem}')
        return b' '.join(words[:9] + [str(levels[0]).encode(), str(levels[-1]).encode()])
    files['aipathfinding.con'] = re.sub(rb'(?im)^ai\.addSearchMap[ \t]+[^\r\n]+',
                                        map_command, files['aipathfinding.con'])
