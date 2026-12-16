# SPDX-License-Identifier: GPL-3.0-or-later
"""Build the distinct type-18 patrol locomotive and its coupled rolling stock."""
import math
from codename_eagle_routes import actor_routes, write_actor_route
from codename_eagle_scenery import model_files
from codename_eagle_script import event
from codename_eagle_terrain import _file
from import_codename_eagle import decimal


def campaign_train_assembly(game, number, level, files, resolve):
    routes = [r for r in actor_routes(game, number) if r.initial and r.actor == 'train1']
    if not routes:
        return [], []
    objects, placements = [], []
    scale = level.scale
    def mount(name, xyz):
        x,y,z=xyz
        objects.extend(('ObjectTemplate.addTemplate '+name,
                        'ObjectTemplate.setPosition '+decimal((x*scale,-y*scale,z*scale))))
    for model in ('car2whe','cwagon','gwagon','train'):
        name = 'CET18_'+model
        source = game.mesh(number,model)
        contact = game.collision_mesh(number,model)
        mesh = model_files(source,scale,resolve,model,authored_sides=True,
                           collision_only=model=='car2whe',contact_mesh=contact)
        if not mesh or not mesh[4]:
            raise ValueError(f'Incomplete campaign train project {model} on level {number}')
        asset = 'ce/vehicles/rail/'+model
        files['standardmesh/'+asset+'.sm'],files['standardmesh/'+asset+'.rs'] = mesh[:2]
        objects += ['GeometryTemplate.create StandardMesh '+name+'Mesh',
                    'GeometryTemplate.file '+asset,'ObjectTemplate.create SimpleObject '+name,
                    'ObjectTemplate.geometry '+name+'Mesh','ObjectTemplate.hasCollisionPhysics 1']
        if model=='train':
            seats=[(x,4,z) for z in (50,-50,0) for x in (-8,8)]
        elif model=='cwagon':
            seats=[(x,6,0) for x in (-8,8)]
        elif model=='gwagon':
            seats=[(x,4,z) for z in (25,-25) for x in (-4,4)]
        else:
            seats=[]
        for seat in seats:
            mount('CET18_car2whe',seat)
        if model=='train':
            # 468120 places the two anchors at the same world point.
            # The constructor initially stages all cars 1000 units behind
            # the locomotive until the first constraint pass.
            mount('CET18_cwagon',(0,0,-63-43))
            mount('CET18_gwagon',(0,0,-106-25-82))
            mount('CET18_gwagon',(0,0,-213-63-82))
    for route in routes:
        script=_file(game.dirs[number],route.actor+'.scr')
        if script is None or event(script,b'touched')[0]!='return':
            raise ValueError(f'Unknown train contact script on level {number}')
        position=level.point(route.points[0])
        dx,_,dz=route.forward
        placements.extend(('Object.create CET18_train','Object.absolutePosition '+decimal(position),
                           'Object.rotation '+decimal((math.degrees(math.atan2(dx,dz)),0,0))))
        write_actor_route(files,level,'CET18_train',route)
    return objects,placements
