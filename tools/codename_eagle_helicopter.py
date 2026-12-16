# SPDX-License-Identifier: GPL-3.0-or-later
"""Import the 1.43 helicopter from each map's original placements."""
import math
import re

from codename_eagle_scenery import model_files, texture_writer
from codename_eagle_vehicle_audio import vehicle_audio_binding
from import_codename_eagle import decimal

# Offsets from the HeliBody origin, CE units with Y pointing down. The third
# top-blade model in the assembly is an invisible lift axis at (0,-18,-10).
PARTS = (
    ('LowerRotor', 'helitbla', (0, -27, 3.5)),
    ('UpperRotor', 'helitbla', (0, -33, 3.5)),
    ('TailRotor', 'helirbla', (-2.5, -12.5, -63.5)),
    ('RearWheel', 'airwfl', (0, 14, -20)),
    ('LeftWheel', 'airwfl', (-13.5, 14, 10)),
    ('RightWheel', 'airwfl', (13.5, 14, 10)),
)


def add_helicopters(game, number, level, files, init, spawners, placements, bases):
    authored = [entry for entry in level.placements if re.fullmatch(r'helicopter(?:_\d+)?', entry[0])]
    if not authored:
        return
    name = 'CEHelicopter'
    resolve = texture_writer(game, number, files)
    script = []
    for model in ('helibody', 'helitbla', 'helirbla', 'airwfl'):
        data = model_files(game.mesh(number, model), level.scale, resolve, model,
                           contact_mesh=game.collision_mesh(number, model), authored_sides=True)
        if not data or not data[4]:
            raise ValueError(f'Incomplete CE helicopter geometry for {model} in level {number}')
        path = f'ce/aircraft/helicopter/{model}'
        files[f'standardmesh/{path}.sm'], files[f'standardmesh/{path}.rs'] = data[:2]
        script.extend([f'GeometryTemplate.create StandardMesh {name}Mesh_{model}',
                       f'GeometryTemplate.file {path}'])
    for suffix, model, _ in PARTS:
        script.extend([f'ObjectTemplate.create SimpleObject {name}{suffix}',
                       f'ObjectTemplate.geometry {name}Mesh_{model}',
                       'ObjectTemplate.hasCollisionPhysics 1'])
    # No MY_helicopter row in the retail multiplayer table. 40a120 explicitly
    # assigns 80 hit points and a chassis contact mass of 700.
    script.extend([f'ObjectTemplate.create EntryPoint {name}Entry', 'ObjectTemplate.setEntryRadius 6',
                   f'ObjectTemplate.create Camera {name}Camera', f'ObjectTemplate.create PlayerControlObject {name}',
                   f'ObjectTemplate.geometry {name}Mesh_helibody', 'ObjectTemplate.hasMobilePhysics 1',
                   'ObjectTemplate.mass 700', 'ObjectTemplate.hasCollisionPhysics 1',
                   'ObjectTemplate.hasResponsePhysics 1', 'ObjectTemplate.hasArmor 1',
                   'ObjectTemplate.hitpoints 80', 'ObjectTemplate.maxhitpoints 80',
                   'ObjectTemplate.setVehicleCategory VCAir', 'ObjectTemplate.setToolTipType TTHelicopter',
                   'ObjectTemplate.setPrimaryAmmoBar ABNone', 'ObjectTemplate.setCrossHairType CHTNone'])
    for suffix in ('Entry', 'Camera'):
        script += [f'ObjectTemplate.addTemplate {name}{suffix}',
                   f'ObjectTemplate.setPosition {decimal((0, 14*level.scale, 32*level.scale))}']
    for suffix, _, (x,y,z) in PARTS:
        script += [f'ObjectTemplate.addTemplate {name}{suffix}',
                   f'ObjectTemplate.setPosition {decimal((x*level.scale, -y*level.scale, z*level.scale))}']
        if suffix == 'LowerRotor':
            script.append('ObjectTemplate.setRotation 180/0/0')
    from codename_eagle_air_gunner import add_air_gunner
    from codename_eagle_vehicle_weapons import add_weapon
    add_weapon(game, number, level, files, script, name, 'helirocket', 'helibody')
    add_air_gunner(game, number, level, files, script, name, 60)
    from codename_eagle_tables import bind_hull
    bind_hull(files,game.root,name,None,True,60)
    delay = vehicle_audio_binding(game, number, files, name, 60)
    files['Objects/CEHelicopter.con'] = ('\n'.join(script)+'\n').encode()
    files['OpenBF42/CEHelicopter.con'] = (' '.join([name, str(delay), *(name+p[0] for p in PARTS)])+'\n').encode()
    init.append('run Objects/CEHelicopter.con')
    spawn = name+'Spawn'
    spawners[spawn] = (f'ObjectTemplate.create ObjectSpawner {spawn}\n'
                       f'ObjectTemplate.setObjectTemplate 1 {name}\nObjectTemplate.setObjectTemplate 2 {name}\n'
                       'ObjectTemplate.SpawnDelayAtStart 0')
    for _, pos, dof, _, _ in authored:
        # 443090 adjusts the marker to one CE unit above dry ground. The
        # constructor then places the fuselage sixteen units above the marker.
        land = level.source_land.sample(pos[0], pos[2], include_water=True)
        height = land[0]+level.scale if land and not land[1] else pos[1]
        center = (pos[0], height+16*level.scale, pos[2])
        yaw = math.copysign(math.degrees(math.acos(max(-1., min(1., dof[2])))), dof[0])
        team = min(bases, key=lambda t:(bases[t][0]-pos[0])**2+(bases[t][2]-pos[2])**2)
        placements.append(f'Object.create {spawn}\nObject.absolutePosition {decimal(center)}\n'
                          f'Object.rotation {decimal((yaw, 0, 0))}\nObject.setOSId {team}\nObject.setTeam {team}')
