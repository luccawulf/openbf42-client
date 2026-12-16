# SPDX-License-Identifier: GPL-3.0-or-later
"""Build the fixed-wing aircraft from the installed CE model and placement banks."""
import math
import re

from codename_eagle_scenery import model_files, texture_writer
from codename_eagle_script import event
from codename_eagle_terrain import _file
from codename_eagle_tables import vehicle_table
from codename_eagle_routes import actor_routes, write_actor_route
from import_codename_eagle import decimal

# PC 1.43, 0x40dbb0. The third Se5Whee is a hidden tail contact.
# Offsets are original CE units (Y down); rotation is local forward-axis roll.
SCOUT_PARTS = (
    ('Prop', 'se5prop', (0, -4, 19.5), 0),
    ('Rudder', 'se5bfla', (-.0625, -5.9, -41.25), 0),
    ('LeftAileron', 'se5lflp', (-20.9, -13.25, 1.2), -7.5),
    ('RightAileron', 'se5rflp', (20.9, -13.25, 1.2), 7.5),
    ('Elevator', 'se5flps', (0, -3.85, -41.225), 0),
    ('LeftWheel', 'se5whee', (-7, 10.5, 5.5), 0),
    ('RightWheel', 'se5whee', (7, 10.5, 5.5), 0),
)


# Same seven moving roles as the scout, followed by the second propeller.
# 0x40f090 assembles types 40/58 with a one-radian phase on the second shaft.
BOMBER_PARTS = (
    ('Prop', 'airprop', (-21, -4, -6), 0),
    ('Rudder', 'airrbak', (0, -6.5, -65.75), 0),
    ('LeftAileron', 'airrfl', (-63, -14.75, 2), 0),
    ('RightAileron', 'airrfr', (63, -14.75, 2), 0),
    ('Elevator', 'airrhb', (-.4, -9.3, -68.2), 0),
    ('LeftWheel', 'airwfl', (-18.5, 16, 8), 0),
    ('RightWheel', 'airwfl', (18.5, 16, 8), 0),
    ('RightProp', 'airprop', (21, -4, -6), math.degrees(1)),
)

# CE 1.43 livery tables consumed by 0x44d0e0.
BOMBER_SKINS = (
    ('aireng', 'aireng2'), ('airbot', 'airbot2'), ('airpbjbe', 'airpbjb2'),
    ('airpbot', 'airpbot2'), ('feng', 'feng2'), ('wing', 'wing2'), ('wingljb', 'wingljb2'),
)


def add_fighters(game, number, level, files, init, spawners, placements, bases):
    variants = {'plane': ('CEFighter', 0), 'plane3': ('CEFighter3', 57),
                'plane2': ('CEBomber', 40), 'plane4': ('CEBomber4', 58)}
    authored = [(m[1], entry) for entry in level.placements
                if (m := re.fullmatch(r'(plane[234]?)(?:_\d+)?', entry[0]))]
    routes = [r for r in actor_routes(game, number) if r.actor in variants]
    if not authored and not routes:
        return
    from codename_eagle_vehicle_audio import vehicle_audio_binding
    from codename_eagle_vehicle_weapons import add_aircraft_armament
    from codename_eagle_air_gunner import add_air_gunner

    resolve = texture_writer(game, number, files)
    script, manifest = [], []
    def template(marker, campaign):
        name = variants[marker][0]
        return 'CECampaign'+name[2:] if campaign else name
    types = dict.fromkeys([(m, False) for m, _ in authored] + [(r.actor, True) for r in routes])
    tables = {campaign:vehicle_table(game.root, not campaign) for campaign in {c for _,c in types}}
    for marker, campaign in types:
        name, controller = template(marker, campaign), variants[marker][1]
        bomber = controller in (40, 58)
        parts = BOMBER_PARTS if bomber else SCOUT_PARTS
        fuselage = 'airplan' if bomber else 'kropp'
        wheel = parts[5][1]
        entry = (0, 14, 32) if bomber else (0, 11, 22)
        pairs = BOMBER_SKINS if bomber else (('siml', 'siml2'),)
        skins = {(a if controller in (57, 58) else b)+'.tga':
                 (b if controller in (57, 58) else a)+'.tga' for a,b in pairs}

        def texture(source, color, masked):
            return resolve(skins.get(source, source), color, masked)

        for model in dict.fromkeys((fuselage, *(part[1] for part in parts))):
            data = model_files(game.mesh(number, model), level.scale, texture, model,
                               contact_mesh=game.collision_mesh(number, model), authored_sides=True)
            if not data or ((model in (fuselage, wheel)) != data[4]):
                raise ValueError(f'Unexpected CE aircraft geometry for {model} on level {number}')
            path = f'ce/aircraft/{marker}/{model}'
            files[f'standardmesh/{path}.sm'], files[f'standardmesh/{path}.rs'] = data[:2]
            script += [f'GeometryTemplate.create StandardMesh {name}Mesh_{model}',
                       f'GeometryTemplate.file {path}']
        for suffix, model, _, _ in parts:
            script += [f'ObjectTemplate.create SimpleObject {name}{suffix}',
                       f'ObjectTemplate.geometry {name}Mesh_{model}']
            if model == wheel:
                script.append('ObjectTemplate.hasCollisionPhysics 1')
        from codename_eagle_tables import bind_hull
        armor=tables[campaign][marker if campaign else 'my_' + marker]
        bind_hull(files,game.root,name,armor,not campaign,controller)
        health=armor.max_armor
        script += [f'ObjectTemplate.create EntryPoint {name}Entry', 'ObjectTemplate.setEntryRadius 6',
                   f'ObjectTemplate.create Camera {name}Camera',
                   f'ObjectTemplate.create PlayerControlObject {name}',
                   f'ObjectTemplate.geometry {name}Mesh_{fuselage}', 'ObjectTemplate.hasMobilePhysics 1',
                   f'ObjectTemplate.mass {700 if bomber else 400}', 'ObjectTemplate.hasCollisionPhysics 1',
                   'ObjectTemplate.hasResponsePhysics 1', 'ObjectTemplate.hasArmor 1',
                   f'ObjectTemplate.hitpoints {health}', f'ObjectTemplate.maxhitpoints {health}',
                   'ObjectTemplate.setVehicleCategory VCAir', 'ObjectTemplate.setVehicleType '+('VTBomber' if bomber else 'VTFighter'),
                   'ObjectTemplate.setPrimaryAmmoBar ABNone', 'ObjectTemplate.setCrossHairType CHTNone']
        entry_open = True
        if campaign:
            source = _file(game.dirs[number], fuselage+'.scr') or _file(_file(game.root,'global'), fuselage+'.scr')
            try:
                admission = event(source,b'entervehicle') if source else []
            except KeyError:
                admission = []
            # 4752f0 delegates admission to the hull. Some campaign models
            # gate it on a later mission event, including Eagle's Flight.
            entry_open = len(admission)>=3 and admission[2]=='REFChangeVehicle'
        for suffix in (('Entry', 'Camera') if entry_open else ('Camera',)):
            script += [f'ObjectTemplate.addTemplate {name}{suffix}',
                       f'ObjectTemplate.setPosition {decimal(tuple(v*level.scale for v in entry))}']
        for suffix, _, (x, y, z), roll in parts:
            script += [f'ObjectTemplate.addTemplate {name}{suffix}',
                       f'ObjectTemplate.setPosition {decimal((x*level.scale,-y*level.scale,z*level.scale))}']
            if roll:
                script += [f'ObjectTemplate.setRotation 0/0/{roll}']
        manifest.append(' '.join((name, *(name+part[0] for part in parts[:7]),
                                  *(('bomber', name+'RightProp') if bomber else ()))))
        spawners[name+'Spawn'] = (f'ObjectTemplate.create ObjectSpawner {name}Spawn\n'
            f'ObjectTemplate.setObjectTemplate 1 {name}\nObjectTemplate.setObjectTemplate 2 {name}\n'
            'ObjectTemplate.SpawnDelayAtStart 0')
        add_aircraft_armament(game, number, level, files, script, name, controller, multiplayer=not campaign)
        if not campaign:  # Only the marker constructor adds the independent station (44db20).
            add_air_gunner(game, number, level, files, script, name, controller)
        vehicle_audio_binding(game, number, files, name, controller)

    for marker, (_, pos, dof, _, _) in authored:
        bomber = variants[marker][1] in (40, 58)
        # 44db20 passes only the marker's forward axis to 44dd20. Even
        # scaled or reflected marker meshes spawn a full-sized upright plane.
        yaw = math.copysign(math.acos(max(-1., min(1., dof[2]))), dof[0])
        rotation = (math.degrees(yaw), math.degrees(-.22439943 if bomber else -.26179934), 0)
        # 443090 aligns aircraft markers to their dry landscape face; a
        # selected water face keeps the marker at its source height.
        land = level.source_land.sample(pos[0], pos[2], include_water=True)
        if land and not land[1]:
            pos = (pos[0], land[0]+level.scale*(18 if bomber else 12), pos[2])
        team = min(bases, key=lambda t:(bases[t][0]-pos[0])**2 + (bases[t][2]-pos[2])**2)
        placements.append(f'Object.create {variants[marker][0]}Spawn\nObject.absolutePosition {decimal(pos)}\n'
                          f'Object.rotation {decimal(rotation)}\nObject.setOSId {team}\nObject.setTeam {team}')
    for route in routes:
        name = template(route.actor, True)
        write_actor_route(files, level, name, route)
        if route.initial:
            pos = level.point(route.points[0])
            dx, _, dz = route.forward
            yaw = math.degrees(math.atan2(dx, dz))
            team = min(bases, key=lambda t:(bases[t][0]-pos[0])**2 + (bases[t][2]-pos[2])**2)
            placements.append(f'Object.create {name}Spawn\nObject.absolutePosition {decimal(pos)}\n'
                              f'Object.rotation {yaw:.5f}/0/0\nObject.setOSId {team}\nObject.setTeam {team}')
    files['Objects/CEFighters.con'] = ('\n'.join(script)+'\n').encode()
    files['OpenBF42/CEFighters.con'] = ('\n'.join(manifest)+'\n').encode()
    init.append('run Objects/CEFighters.con')
