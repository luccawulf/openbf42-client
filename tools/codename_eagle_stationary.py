# SPDX-License-Identifier: GPL-3.0-or-later
"""Import the original map markers and mission guards for stationary guns."""
import math
import re

from codename_eagle_scenery import instance_pose, model_files, texture_writer
from codename_eagle_routes import actor_routes, write_actor_route
from codename_eagle_script import event
from codename_eagle_terrain import _file
from codename_eagle_tables import vehicle_table
from codename_eagle_vehicle_weapons import add_weapon
from import_codename_eagle import decimal


def add_stationary(game, number, level, files, init, spawners, placements, bases):
    routes=actor_routes(game,number)
    for marker in ('aagun3','gggun','bunkers','bunkerg'):
        bunker={'bunkers':'bunker1','bunkerg':'bunkerd'}.get(marker)
        rows=[] if bunker else [row for row in level.placements if re.sub(r'_\d+$','',row[0].lower())==marker]
        campaign=[r for r in routes if r.actor==marker and r.initial]
        if rows:
            add_emplacement(game,number,level,files,init,spawners,placements,bases,rows,marker=='gggun',bunker=bunker)
        if campaign:
            add_emplacement(game,number,level,files,init,spawners,placements,bases,[],marker=='gggun',
                            bunker=bunker,campaign=campaign)


def entry_script(game,number,model):
    script=_file(game.dirs[number],model+'.scr') or _file(_file(game.root,'global'),model+'.scr')
    if not script:
        return False
    try:
        ops=event(script,b'entervehicle')
    except KeyError:
        return False
    return any(ops[i:i+3]==['v0','v1','REFChangeVehicle'] for i in range(len(ops)-2))


def add_emplacement(game,number,level,files,init,spawners,placements,bases,rows,single,station=None,
                    airship=False,bunker=None,campaign=()):
    name = station or {'bunker1':'CESnowBunkerGun','bunkerd':'CEBunkerGun'}.get(bunker) or ('CEFieldGun' if single else 'CEAntiAircraft')
    if campaign and not bunker:
        name='CECampaignFieldGun' if single else 'CECampaignAntiAircraft'
    barrel = 'car2can' if bunker else 'bspipe' if single else 'aacanon'
    root = bunker or 'aalegs'
    script = []
    resolve = texture_writer(game, number, files)
    radius = 0
    turret='zeppg' if airship else 'aasheld'
    for model in (root, turret, 'aabox', barrel):
        shape = game.mesh(number, model)
        contacts = game.collision_mesh(number, model)
        if model==root:
            radius = max(math.dist(v, (0,0,0)) for v in (*shape.vertices, *contacts.vertices))*1.01
        data = model_files(shape, level.scale, resolve, model, contact_mesh=contacts, authored_sides=True)
        if not data:
            raise ValueError(f'Missing CE AA geometry for {model} on level {number}')
        path = 'ce/emplacements/'+model
        files['standardmesh/'+path+'.sm'], files['standardmesh/'+path+'.rs'] = data[:2]
        script += [f'GeometryTemplate.create StandardMesh {name}_{model}', 'GeometryTemplate.file '+path]

    def attach(part, xyz):
        x,y,z = xyz
        script.extend([f'ObjectTemplate.addTemplate {name}{part}',
                       'ObjectTemplate.setPosition '+decimal((x*level.scale,-y*level.scale,z*level.scale))])

    script += [f'ObjectTemplate.create Camera {name}Camera', f'ObjectTemplate.create EntryPoint {name}Entry',
               'ObjectTemplate.setEntryRadius 6']
    barrels = [('Barrel',barrel)] if single or bunker else [('BarrelL',barrel),('BarrelR',barrel)]
    for part, model in barrels + [('Holder','aabox'), ('Turret',turret)]:
        script.append(f'ObjectTemplate.create SimpleObject {name}{part}')
        # The bunker retains the shield and box as aiming joints while its
        # constructor clears project bit 1 on both. Only the barrel is drawn.
        if not bunker or part not in ('Turret','Holder'):
            script.append(f'ObjectTemplate.geometry {name}_{model}')
        if part=='Holder':
            attach('Camera',(0,-7,0) if bunker else (0,-12.5,5))
            if bunker:
                attach('Barrel',(0,-3,3))
            elif single:
                attach('Barrel',(-2,-6,13))
            else:
                attach('BarrelL',(-2,-6,3))
                attach('BarrelR',(2,-6,3))
        if part=='Turret':
            attach('Holder',(0,-6,31) if bunker else (0,5,30) if airship else (0,-14,12))
    stats = vehicle_table(game.root,multiplayer=not campaign)
    actor = {'bunker1':'bunkers','bunkerd':'bunkerg'}.get(bunker) or ('zeppegun' if airship else 'gggun' if single else 'aagun3')
    # The campaign actor factory applies the unprefixed guard profile after
    # controller creation. A missing row leaves the previous armor in place.
    profile = stats.get(actor) if campaign else None
    profile = profile or stats.get('my_'+actor)
    from codename_eagle_tables import bind_hull
    controller=(48 if bunker=='bunker1' else 49) if bunker else 41 if single else 54
    bind_hull(files,game.root,name,profile,not campaign,controller)
    from codename_eagle_vehicle_audio import vehicle_audio_binding
    vehicle_audio_binding(game,number,files,name,controller)
    hp = profile.max_armor if profile else 50
    script += [f'ObjectTemplate.create PlayerControlObject {name}', f'ObjectTemplate.geometry {name}_{root}',
               'ObjectTemplate.hasCollisionPhysics 1', 'ObjectTemplate.hasArmor 1',
               f'ObjectTemplate.hitpoints {hp}', f'ObjectTemplate.maxhitpoints {hp}',
               'ObjectTemplate.setVehicleCategory VCLand', 'ObjectTemplate.setPrimaryAmmoBar ABNone',
               'ObjectTemplate.setCrossHairType CHTNone',
               f'ObjectTemplate.setSoldierExitLocation {decimal((radius*level.scale,0,0))} 0/0/0']
    if station:
        attach('Entry',(0,0,0))
    elif entry_script(game,number,root):
        attach('Entry',(0,-7,0) if bunker else (0,-12.5,5))
    attach('Turret',(-4,0,-5) if bunker else (0,0,0) if airship else (0,-6,0))
    kind='bunkergun' if bunker else 'airshipgun' if airship else 'fieldgun' if single else 'stationaryaa'
    add_weapon(game,number,level,files,script,name,kind,barrel,multiplayer=not campaign,allow_team_table=bool(campaign))
    path = 'Objects/'+name+'.con'
    files[path] = ('\n'.join(script)+'\n').encode()
    init.append('run '+path)
    if station:
        return
    spawn = name+'Spawn'
    spawners[spawn] = (f'ObjectTemplate.create ObjectSpawner {spawn}\nObjectTemplate.setObjectTemplate 1 {name}\n'
                       f'ObjectTemplate.setObjectTemplate 2 {name}\nObjectTemplate.SpawnDelayAtStart 0')
    poses=[]
    for marker, pos, forward, up, right in rows:
        pose = instance_pose((right, up, forward))
        if single:
            yaw = math.degrees(math.copysign(math.acos(max(-1,min(1,forward[2]))),forward[0]))
            rotation = (yaw,0,0)
        elif not pose or any(abs(v-1)>.001 for v in pose[1]):
            raise ValueError(f'Unsupported AA placement {marker} on level {number}')
        else:
            rotation = pose[0]
        poses.append((pos,rotation))
    for route in campaign:
        dx,_,dz=route.forward
        poses.append((level.point(route.points[0]),(math.degrees(math.atan2(dx,dz)),0,0)))
        write_actor_route(files,level,name,route)
    for pos,rotation in poses:
        team = min(bases, key=lambda t: math.dist(pos[::2], bases[t][::2]))
        placements.append(f'Object.create {spawn}\nObject.absolutePosition {decimal(pos)}\n'
                          f'Object.rotation {decimal(rotation)}\nObject.setOSId {team}\nObject.setTeam {team}')
