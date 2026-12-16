# SPDX-License-Identifier: GPL-3.0-or-later
"""Assemble vehicle models and their separate contact geometry at CE map markers."""
from dataclasses import replace
import math
import re

from codename_eagle_scenery import model_files, texture_writer
from codename_eagle_terrain import Mesh
from codename_eagle_train import train_templates, write_train_route
from import_codename_eagle import decimal


# Visible parts in their neutral pose. Coordinates are relative to the body,
# in CE units, before the map conversion. Constraint anchors, duplicate
# invisible aiming pivots and hidden suspension contacts have no render mesh.
PARTS = {
    'strain': [],  # constructed as independently collidable coaches
}

# 443090 calls 471340 with these marker offsets. Only boats also align to water.
ALIGN = {'strain':9}


def geometry(fetch, parts):
    result = Mesh([], [])
    for name, x, y, z in parts:
        source = fetch(name)
        start = len(result.vertices)
        result.vertices.extend((vx+x,vy+y,vz+z) for vx,vy,vz in source.vertices)
        result.faces.extend(replace(face,vertices=tuple(i+start for i in face.vertices))
                            for face in source.faces)
    return result


def add_vehicle_assemblies(game, number, level, files):
    templates, instances = [], []
    loaded = set()
    resolve = texture_writer(game, number, files)
    for marker, (x,y,z), forward, _, _ in level.placements:
        kind = re.sub(r'_\d+$', '', marker.lower())
        if kind not in PARTS:
            continue
        name = 'CEVehicle_'+kind
        if kind=='strain' and kind not in loaded:
            templates.extend(train_templates(game,number,level,files,resolve))
            loaded.add(kind)
        if kind not in loaded:
            parts = PARTS[kind]
            shape = geometry(lambda part:game.mesh(number,part), parts)
            contacts = geometry(lambda part:game.collision_mesh(number,part), parts)
            asset = 'ce/vehicles/assemblies/'+kind
            result = model_files(shape,level.scale,resolve,kind,contact_mesh=contacts,authored_sides=True)
            if not result:
                raise ValueError(f'Empty CE vehicle {kind} on level {number}')
            files['standardmesh/'+asset+'.sm'], files['standardmesh/'+asset+'.rs'] = result[:2]
            templates += ['GeometryTemplate.create StandardMesh '+name+'Mesh', 'GeometryTemplate.file '+asset,
                          'ObjectTemplate.create SimpleObject '+name, 'ObjectTemplate.geometry '+name+'Mesh']
            if result[4]:
                templates.append('ObjectTemplate.hasCollisionPhysics 1')
            loaded.add(kind)
        if kind in ALIGN:
            ground = level.source_land.sample(x,z,include_water=True)
            if ground and (not ground[1] or kind in ('torpboat','battleshipa')):
                y = ground[0]+ALIGN[kind]*level.scale
        if kind == 'strain':
            x += 200*level.scale   # Native type 29 constructor, world X.
        yaw = math.degrees(math.copysign(math.acos(max(-1,min(1,forward[2]))),forward[0]))
        instances += ['Object.create '+name, 'Object.absolutePosition '+decimal((x,y,z)),
                      'Object.rotation '+decimal((yaw,0,0))]
    if 'strain' in loaded:
        write_train_route(game,number,level,files)
    from codename_eagle_campaign_train import campaign_train_assembly
    rail, actors = campaign_train_assembly(game,number,level,files,resolve)
    templates.extend(rail)
    instances.extend(actors)
    if instances:
        files['Objects/CEScenery.con'] += ('\n'.join(templates)+'\n').encode()
        files['StaticObjects.con'] += ('\n'.join(instances)+'\n').encode()
