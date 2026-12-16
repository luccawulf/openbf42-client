# SPDX-License-Identifier: GPL-3.0-or-later
"""Import the airship controllers and gun stations from both CE actor lists."""
import math
import re

from codename_eagle_scenery import model_files, texture_writer
from codename_eagle_routes import actor_routes, write_actor_route
from codename_eagle_stationary import add_emplacement
from codename_eagle_vehicle_weapons import add_weapon
from import_codename_eagle import decimal


def add_airships(game, number, level, files, init, spawners, placements, bases):
    markers = [p for p in level.placements if re.fullmatch(r'zeppelin(?:_\d+)?', p[0])]
    routes=[r for r in actor_routes(game,number) if r.actor in ('zeppelip','zeppelin')]
    actors=[]
    if markers:
        actors.append(('CEZeppelin','zeppe',markers,[]))
    for marker,mesh in (('zeppelin','zeppe'),('zeppelip','zeppov')):
        matching=[r for r in routes if r.actor==marker]
        if matching:
            actors.append(('CECampaign'+marker.title(),mesh,[],matching))
    for name,mesh,placed,paths in actors:
        add_airship(game,number,level,files,init,spawners,placements,bases,name,mesh,placed,paths)


def add_airship(game,number,level,files,init,spawners,placements,bases,name,mesh_name,markers,routes):
    from codename_eagle_tables import bind_hull, vehicle_table
    profile=vehicle_table(game.root,False)[routes[0].actor] if routes else None
    controller=53 if mesh_name=='zeppov' else 25
    bind_hull(files,game.root,name,profile,not routes,controller)
    from codename_eagle_vehicle_audio import vehicle_audio_binding
    vehicle_audio_binding(game,number,files,name,controller)
    health=profile.max_armor if profile else 1000
    gunner = name+'Gunner'
    add_emplacement(game,number,level,files,init,spawners,placements,bases,[],False,station=gunner,airship=True)
    mesh = game.mesh(number,mesh_name)
    contacts = game.collision_mesh(number,mesh_name)
    texture=texture_writer(game,number,files)
    data = model_files(mesh,level.scale,texture,mesh_name,
                       contact_mesh=contacts,authored_sides=True)
    if not data or not data[4]:
        raise ValueError(f'Missing original Zeppelin hull or contact geometry on level {number}')
    asset = 'ce/vehicles/airship/'+mesh_name
    files['standardmesh/'+asset+'.sm'],files['standardmesh/'+asset+'.rs'] = data[:2]
    radius = max(math.dist(v,(0,0,0)) for v in [*mesh.vertices,*contacts.vertices])*1.01*level.scale
    script = [f'GeometryTemplate.create StandardMesh {name}Mesh','GeometryTemplate.file '+asset,
              f'ObjectTemplate.create EntryPoint {name}Entry','ObjectTemplate.setEntryRadius 6',
              f'ObjectTemplate.create Camera {name}Camera',f'ObjectTemplate.create PlayerControlObject {name}',
              f'ObjectTemplate.geometry {name}Mesh','ObjectTemplate.hasMobilePhysics 1',
              'ObjectTemplate.mass 10000','ObjectTemplate.hasCollisionPhysics 1','ObjectTemplate.hasResponsePhysics 1',
              'ObjectTemplate.hasArmor 1',f'ObjectTemplate.hitpoints {health}',f'ObjectTemplate.maxhitpoints {health}',
              'ObjectTemplate.setVehicleCategory VCAir','ObjectTemplate.setPrimaryAmmoBar ABNone',
              'ObjectTemplate.setCrossHairType CHTNone',f'ObjectTemplate.setSoldierExitLocation {radius:g}/0/0 0/0/0']
    # EnterVehicle belongs to the hull touch script in CE. Project the
    # hosted entry onto an actual contact vertex below the pilot's eye.
    def attach(child,xyz):
        x,y,z=xyz
        script.extend(['ObjectTemplate.addTemplate '+child,
                       'ObjectTemplate.setPosition '+decimal((x*level.scale,-y*level.scale,z*level.scale))])
    attach(name+'Camera',(-1.5,-15,178))
    eye=(-1.5,-15,178)
    underside=[v for v in contacts.vertices if v[1]>=eye[1]]
    entry=min(underside,key=lambda v:(v[0]-eye[0])**2+(v[2]-eye[2])**2)
    attach(name+'Entry',entry)
    # 44db20 attaches station type 54. Its multiplayer constructor moves the
    # gun assembly down 85 and aft/forward-axis +10 after building its parts.
    if routes:
        attach(gunner,(0,72,-10))
        part='zhatch'
        hatch=model_files(game.mesh(number,part),level.scale,texture,part,authored_sides=True,
                          contact_mesh=game.collision_mesh(number,part))
        if not hatch:
            raise ValueError(f'Missing campaign airship hatch on {number}')
        path='ce/vehicles/airship/'+part
        files['standardmesh/'+path+'.sm'],files['standardmesh/'+path+'.rs']=hatch[:2]
        script += [f'GeometryTemplate.create StandardMesh {name}HatchMesh','GeometryTemplate.file '+path,
                   f'ObjectTemplate.create SimpleObject {name}Hatch',f'ObjectTemplate.geometry {name}HatchMesh',
                   f'ObjectTemplate.active {name}']
        attach(name+'Hatch',(0,38,-147))
    else:
        attach(gunner,(0,75,10))
        add_weapon(game,number,level,files,script,name,'airshipbomb',mesh_name,True)
    template='Objects/'+name+'.con'
    files[template]=('\n'.join(script)+'\n').encode()
    key='openbf42/ceairships.con'
    files[key]=files.get(key,b'')+(name+'\n').encode()
    init.append('run '+template)
    spawn = name+'Spawn'
    spawners[spawn]=(f'ObjectTemplate.create ObjectSpawner {spawn}\nObjectTemplate.setObjectTemplate 1 {name}\n'
                     f'ObjectTemplate.setObjectTemplate 2 {name}\nObjectTemplate.SpawnDelayAtStart 0')
    def place(pos,forward):
        x,y,z=pos
        yaw=math.degrees(math.atan2(forward[0],forward[2]))
        side=min(bases,key=lambda t:(x-bases[t][0])**2+(z-bases[t][2])**2)
        placements.append(f'Object.create {spawn}\nObject.absolutePosition {decimal((x,y,z))}\n'
                          f'Object.rotation {decimal((yaw,0,0))}\nObject.setOSId {side}\nObject.setTeam {side}')
    for _,(x,y,z),forward,_,_ in markers:
        ground=level.source_land.sample(x,z,include_water=True)
        if ground and not ground[1]:
            y=ground[0]+100*level.scale
        place((x,y,z),forward)
    for route in routes:
        write_actor_route(files,level,name,route)
        if route.initial:
            place(level.point(route.points[0]),route.forward)
