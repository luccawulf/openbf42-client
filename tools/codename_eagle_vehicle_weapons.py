# SPDX-License-Identifier: GPL-3.0-or-later
"""Build local vehicle mounts from the CE controller and its per-level project script."""
from functools import lru_cache
from pathlib import PurePosixPath

from codename_eagle_scenery import model_files, texture_writer
from codename_eagle_script import event
from codename_eagle_terrain import Mesh, _file
from codename_eagle_weapons import weapon_table
from import_codename_eagle import dds, map_name


def project_weapon(game, number, model, multiplayer=True, allow_team_table=False):
    script = _file(game.dirs[number], model+'.scr') or _file(_file(game.root, 'global'), model+'.scr')
    index = 0  # Default project weapon byte at 482d1e, before startup sets field 17.
    if script:
        try:
            ops = event(script, b'startup')
        except KeyError:
            ops = []
        for i, op in enumerate(ops):
            if op == 'REFSetProjectVars' and ops[i-3:i-1] == [-1., 17.]:
                index = ops[i-1]
    table = weapon_table(game.root, multiplayer)
    if not isinstance(index,(int,float)) or int(index)!=index or index<0:
        raise ValueError(f'Invalid projectile table binding for {model} on level {number}')
    # A common patched project can explicitly bind a later multiplayer row
    # missing from the old campaign table. These maps are played in team mode.
    if index>=len(table) and not multiplayer and allow_team_table:
        table=weapon_table(game.root,True)
    if index>=len(table):
        raise ValueError(f'Missing projectile table row {index:g} for {model} on level {number}')
    return table[int(index)]


def add_flame_mount(game,number,level,files,script,name):
    # 430800 creates an invisible FireColl point on alternate source ticks.
    # The atlas quad is a separate Smoke project.
    for model,key in [('smoke','ceblast_smoke'),('bsmoke','cetrail_smoke')]:
        face=game.mesh(number,model).faces[0]
        width,height,pixels=game.texture_rgba(number,face.texture)
        files['openbf42/'+key+'.dds']=dds(width,height,pixels,4)
    probe=name+'FireColl'
    mount=name+'FlameMount'
    script += [f'ObjectTemplate.create Projectile {probe}','ObjectTemplate.invisible 1',
               'ObjectTemplate.hasPointPhysics 1','ObjectTemplate.hasCollisionPhysics 1',
               'ObjectTemplate.drag 0','ObjectTemplate.gravityModifier 0','ObjectTemplate.material 0',
               'ObjectTemplate.hasCollisionEffect 1','ObjectTemplate.dieAtObjectHit 0',
               'ObjectTemplate.dieAfterColl 0','ObjectTemplate.timeToLive CRD_NONE/1.26373626/0/0',
               f'ObjectTemplate.create FireArms {mount}',f'ObjectTemplate.projectileTemplate {probe}',
               'ObjectTemplate.magSize 1','ObjectTemplate.numOfMag 1',f'ObjectTemplate.active {name}',
               f'ObjectTemplate.addTemplate {mount}']
    key='openbf42/ceweaponmounts.con'
    row=f'{name} {mount} flame {8*level.scale*36.4:g} 1 0 {13*level.scale:g}\n'
    files[key]=files.get(key,b'')+row.encode()


def add_weapon(game, number, level, files, script, name, kind, model, is_bomb=False, muzzle=None, recoil=0, multiplayer=True, allow_team_table=False):
    gun = project_weapon(game, number, model, multiplayer, allow_team_table)
    tick_rate = 36.4
    cannon = kind in ('fieldgun','tankgun','shipgun')
    shell = kind=='helirocket' or cannon
    if gun.ammo != ('shell' if shell else 'bullet') or gun.speed <= 0 or gun.delay <= 0:
        raise ValueError(f'Unsupported CE mounted firearm record on {name}')
    tracer = 'gunshot2' if gun.index == 9 else 'gunshot'
    projectile_model = 'bomb' if is_bomb else 'stshot' if shell else tracer
    projectile = name+('Bomb' if is_bomb else 'Rocket' if kind=='helirocket' else 'Round')
    mount = projectile+'Mount'
    resolve = texture_writer(game, number, files)
    mesh = game.mesh(number,projectile_model)
    if not (is_bomb or shell):
        # 44f010 rewrites the longitudinal vertices of this instance before
        # drawing it. A short unmodified quad makes the tracer hard to see.
        mesh = Mesh([(x,y,-2*gun.speed if z>=0 else 0.) for x,y,z in mesh.vertices],mesh.faces)
    output = model_files(mesh,level.scale,resolve,projectile_model,collidable=False,translucent=not (is_bomb or shell))
    if not output:raise ValueError(f'Missing CE projectile geometry {projectile_model}')
    geometry = 'ce/vehicleweapons/'+projectile.lower()
    files[f'standardmesh/{geometry}.sm'],files[f'standardmesh/{geometry}.rs'] = output[:2]
    recording = ('sounds/fx/obomb.wav' if is_bomb else 'sounds/fx/vtanfire.wav' if cannon
                 else 'sounds/fx/vairgun.wav' if model in ('kropp','airplan') else gun.sound)
    source = game.root
    for part in PurePosixPath(recording).parts:
        source = _file(source,part)
        if source is None:raise ValueError(f'Missing CE weapon recording {recording}')
    wave = 'ce_'+source.name.lower()
    # Patch WAVs resolve from the mod Sound root. Archive members local to a
    # map need its complete VFS level path in the SSC.
    files['sound/'+wave] = source.read_bytes()
    ssc = mount.lower()+'.ssc'
    sound_root = '@ROOT/bf1942/levels/'+map_name(game.levels[number])+'/sound/'
    patches = 'newPatch\nload '+sound_root+wave+'\nvolume '+('0.7' if is_bomb or shell else '0.8')+'\n'
    if shell:
        face = game.mesh(number,'bsmoke').faces[0]
        width,height,pixels = game.texture_rgba(number,face.texture)
        files['openbf42/cetrail_smoke.dds'] = dds(width,height,pixels,4)
    if is_bomb or shell:
        # 435c80 attaches the explosion recording to a new object at contact.
        if 'sound/ce_rakexplo.wav' not in files:
            files['sound/ce_rakexplo.wav'] = _file(_file(game.root,'sounds'),'rakexplo.wav').read_bytes()
            for model_name, sprite in [('stflar1','flash'),('smoke','smoke')]:
                face = game.mesh(number,model_name).faces[0]
                width,height,pixels = game.texture_rgba(number,face.texture)
                files['openbf42/ceblast_'+sprite+'.dds'] = dds(width,height,pixels,4)
        patches += 'newPatch\nload '+sound_root+'ce_rakexplo.wav\nvolume 0.8\n'
    files['Objects/'+ssc] = patches.encode()
    if not (is_bomb or kind=='helirocket'):
        flash = 'flm_airg' if gun.index==9 else 'flm_mgun' if gun.index==3 else 'flame2'
        path = 'ce/vehicleweapons/'+flash+('_cannon' if cannon else '')
        # CE 435900/44ea20 retain the graded alpha from the flame texture
        # and multiply it by per-instance alpha. Scope that opacity to the
        # effect's texture so other materials sharing it remain independent.
        alpha = 254 if cannon else 225
        @lru_cache(None)
        def flash_texture(texture, color, masked):
            w,h,pixels = game.texture_rgba(number,texture)
            rgba = bytearray(pixels)
            rgba[3::4] = rgba[3::4].translate(bytes((i*alpha+127)//255 for i in range(256)))
            material = f'texture/ce/weaponfx/{PurePosixPath(texture).stem}_{alpha}'
            files[material+'.dds'] = dds(w,h,rgba,4)
            return material,True
        rendered = model_files(game.mesh(number,flash),level.scale,flash_texture,flash,collidable=False,translucent=True)
        if not rendered:raise ValueError(f'Missing CE muzzle flash {flash}')
        files[f'standardmesh/{path}.sm'],files[f'standardmesh/{path}.rs'] = rendered[:2]
        script += [f'GeometryTemplate.create StandardMesh {mount}FlashMesh',f'GeometryTemplate.file {path}',
                   f'ObjectTemplate.create SimpleObject {mount}Flash',f'ObjectTemplate.geometry {mount}FlashMesh']
    script += [f'GeometryTemplate.create StandardMesh {projectile}Mesh', f'GeometryTemplate.file {geometry}',
               f'ObjectTemplate.create Projectile {projectile}', f'ObjectTemplate.geometry {projectile}Mesh',
               'ObjectTemplate.hasPointPhysics 1', 'ObjectTemplate.hasCollisionPhysics 1',
               f'ObjectTemplate.gravityModifier {1 if is_bomb or kind in ("tankgun","shipgun") else 1.01 if kind=="fieldgun" else .5 if shell else 0}', 'ObjectTemplate.drag 0',
               'ObjectTemplate.hasCollisionEffect 1', 'ObjectTemplate.dieAfterColl 1',
               'ObjectTemplate.dieAtObjectHit 1', f'ObjectTemplate.timeToLive CRD_NONE/{(728 if is_bomb else 364 if shell else 109 if kind in ("stationaryaa","bunkergun") else 72)/tick_rate:.9g}/0/0',
               f'ObjectTemplate.damageType {1 if is_bomb else 2}', 'ObjectTemplate.material 0',
               f'ObjectTemplate.create FireArms {mount}', f'ObjectTemplate.projectileTemplate {projectile}',
               'ObjectTemplate.magSize 1','ObjectTemplate.numOfMag 1',
               f'ObjectTemplate.loadSoundScript {ssc}', f'ObjectTemplate.active {name}',
               f'ObjectTemplate.addTemplate {mount}']
    row = f'{name} {mount} {kind} {gun.speed*level.scale*tick_rate:.9g} {int(gun.delay*tick_rate)} {80 if is_bomb else int(gun.damage)}'
    if muzzle is not None:
        row += f' {muzzle:g} {recoil:g}'
    key='openbf42/ceweaponmounts.con'
    files[key]=files.get(key,b'')+(row+'\n').encode()


def add_aircraft_armament(game, number, level, files, script, name, controller, multiplayer=True):
    if controller in (0,57,40,58):
        scout = controller in (0,57)
        model = 'kropp' if scout else 'airplan'
        kind = 'scout' if scout else 'bomber'
        add_weapon(game,number,level,files,script,name,kind+'gun',model,multiplayer=multiplayer)
        add_weapon(game,number,level,files,script,name,kind+'bomb',model,True,multiplayer=multiplayer)
