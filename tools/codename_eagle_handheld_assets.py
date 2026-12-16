# SPDX-License-Identifier: GPL-3.0-or-later
"""Bind CE project and weapon table records to locally generated soldier equipment."""
import re
import struct
import math
from collections import Counter, defaultdict
from pathlib import PurePosixPath
from dataclasses import replace

from codename_eagle_script import event
from codename_eagle_scenery import model_files
from codename_eagle_terrain import Mesh, _file, _mesh
from codename_eagle_weapon_pickups import HANDHELDS
from import_neo_mortar import Resources, child


RESOURCES = {'bullet': (1, 200), 'shell': (4, 50), 'gas': (5, 100)}


def table_record(game, stem, table, level=None):
    name = stem + '.scr'
    operand = _file(game.dirs[level], name) if level is not None else None
    source = operand or child(child(game.root, 'global'), name)
    ops = event(source, b'startup')
    ids = [ops[i-1] for i, op in enumerate(ops) if op == 'REFSetProjectVars' and ops[i-3:i-1] == [-1., 17.]]
    if len(ids) != 1 or not ids[0].is_integer() or not 0 <= ids[0] < len(table):
        raise ValueError(f'Unsupported CE weapon table selection in {source}')
    return table[int(ids[0])]


def object_block(text, kind, name):
    match = re.search(r'(?im)^ObjectTemplate\.create[ \t]+' + kind + r'[ \t]+' + re.escape(name) +
                      r'[ \t]*\n[\s\S]*?(?=^ObjectTemplate\.create |\Z)', text)
    if not match:
        raise ValueError(f'Missing {kind} {name}')
    return match


def bind_handheld_grip(mesh, skeleton, stock_mesh):
    # The single right hand on these CE models was authored with the weapon.
    # Its open cuff is the largest connected outer loop. Match that wrist
    # to the actual host weapon socket before discarding the hand surface.
    edges = Counter()
    for face in mesh.faces:
        if face.texture != 'fphand.tga':
            continue
        loop = [mesh.vertices[i] for i in face.vertices]
        edges.update(tuple(sorted((loop[i-1],v))) for i,v in enumerate(loop))
    adjacent = defaultdict(set)
    for (a,b), count in edges.items():
        if count == 1:
            adjacent[a].add(b)
            adjacent[b].add(a)
    components = []
    remaining = set(adjacent)
    while remaining:
        connected = set()
        todo = [remaining.pop()]
        while todo:
            v = todo.pop()
            if v not in connected:
                connected.add(v)
                todo.extend(adjacent[v] - connected)
        remaining.difference_update(connected)
        components.append(connected)
    cuff = max(components, key=len)
    wrist = tuple(sum(v[i] for v in cuff)/len(cuff) for i in range(3))
    version, count = struct.unpack_from('<II',skeleton)
    if version != 1 or count < 2:
        raise ValueError('Unsupported host hand socket skeleton')
    offset = 8
    for index in range(2):
        length, = struct.unpack_from('<H',skeleton,offset)
        name = skeleton[offset+2:offset+2+length].lower().rstrip(b'\0')
        offset += 2+length
        parent, *matrix = struct.unpack_from('<H12f',skeleton,offset)
        offset += 50
        if index == 0 and (name != b'bip01 r hand' or parent != 0xffff):
            raise ValueError('Host equipment has no root wrist')
        if index == 1 and parent != 0:
            raise ValueError('Host equipment main bone has no wrist parent')
    # animatedBundleMainRoot(identity, mainBone) = mainBone * diag(-1,1,-1).
    # Invert its rigid transform to express the wrist in model coordinates.
    socket = [sum(matrix[row*4+axis]*matrix[row*4+3] for row in range(3)) *
              (-1 if axis==1 else 1) for axis in range(3)]
    def subtract(a,b):
        return tuple(x-y for x,y in zip(a,b))
    def dot(a,b):
        return sum(x*y for x,y in zip(a,b))
    def cross(a,b):
        return (a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])
    def normalized(v):
        length = math.sqrt(dot(v,v))
        if length < 1e-8:
            raise ValueError('Degenerate handheld grip basis')
        return tuple(x/length for x in v)
    def frame(tip, cuff):
        along = normalized(tip)
        side = normalized(cross(along,cuff))
        return (along,side,cross(along,side))
    def bf(v):
        return (v[0]*.1,-v[1]*.1,v[2]*.1)
    def triangles(hand):
        for face in mesh.faces:
            if (face.texture=='fphand.tga') == hand:
                vs=[bf(mesh.vertices[i]) for i in face.vertices]
                for i in range(1,len(vs)-1):
                    yield vs[0],vs[i],vs[i+1]
    hand_faces = list(triangles(True))
    weapon_faces = list(triangles(False))
    # The authored finger/handle intersections locate the grasp without
    # assuming that every knife and grenade has the same origin or roll.
    def contacts(edges_of, faces):
        edges = {tuple(sorted((triangle[i-1],v))) for triangle in edges_of for i,v in enumerate(triangle)}
        for a,b in edges:
            direction=subtract(b,a)
            for t0,t1,t2 in faces:
                edge1,edge2=subtract(t1,t0),subtract(t2,t0)
                p=cross(direction,edge2);det=dot(edge1,p)
                if abs(det)<1e-12:
                    continue
                delta=subtract(a,t0);u=dot(delta,p)/det
                q=cross(delta,edge1);v=dot(direction,q)/det
                h=dot(edge2,q)/det
                if 0<=u and 0<=v and u+v<=1 and 0<=h<=1:
                    yield tuple(a[i]+h*direction[i] for i in range(3))
    touch = list(contacts(hand_faces,weapon_faces))+list(contacts(weapon_faces,hand_faces))
    if not touch:
        raise ValueError('CE hand surface does not touch its weapon')
    grasp = tuple(sum(x)/len(touch) for x in zip(*touch))
    tip = max((v for t in weapon_faces for v in t),key=lambda v:math.dist(v,grasp))
    source_axes = frame(subtract(tip,grasp),subtract(bf(wrist),grasp))
    version, = struct.unpack_from('<I',stock_mesh)
    if version not in (9,10):
        raise ValueError('Unsupported host weapon model')
    bounds = struct.unpack_from('<6f',stock_mesh,8)
    axis = max(range(3),key=lambda i:bounds[i+3]-bounds[i])
    grip = [(bounds[i]+bounds[i+3])*.5 for i in range(3)]
    direction=[0.,0.,0.]
    direction[axis] = 1. if grip[axis]>=socket[axis] else -1.
    grip[axis] = max(bounds[axis],min(socket[axis],bounds[axis+3]))
    target_axes=frame(direction,subtract(socket,grip))
    result=[]
    for vertex in mesh.vertices:
        local = subtract(bf(vertex),grasp)
        projected = [dot(v,local) for v in source_axes]
        transformed = [grip[i]+sum(projected[j]*target_axes[j][i] for j in range(3)) for i in range(3)]
        result.append((10*transformed[0],-10*transformed[1],10*transformed[2]))
    return result


def sniper_optics(game, files):
    from import_codename_eagle import dds
    for name in ('snipemod', 'target'):
        source = name + '.tga'
        bank = next(b for b in game.common_images if source in b.entries)
        width, height, rgba = game._load_image(bank, source)
        pixels = bytearray(rgba)
        pixels[3::4] = bytes(255 if r or g or b else 0
                              for r, g, b in zip(rgba[0::4], rgba[1::4], rgba[2::4]))
        files['menu/texture/ce/' + name + '.dds'] = dds(width, height, pixels, 4)
    return ('ObjectTemplate.useScope 1\n'
            'ObjectTemplate.setScopeIcon menu/texture/ce/snipemod.dds\n'
            'ObjectTemplate.setSightIcon menu/texture/ce/target.dds\n')


def first_person_project(game, files, name, source, texture, clip):
    from codename_eagle_soldier import morph_frames
    # A project contains its authored grip, including any fphand surfaces.
    # Keep these camera-only faces out of dropped and third-person meshes.
    result = model_files(source, .1, texture, name, collidable=False)
    if not result:
        raise ValueError(f'Empty first-person CE project {name}')
    path = 'standardmesh/ce/first_' + name
    files[path+'.sm'], files[path+'.rs'] = result[:2]
    # 410ae0 registers the 3WS/3FS carriers, 4148fd..414b67 selects
    # the slot. Child zero of these ANMs positions the visible project.
    pose = bytearray(b'CFP1')
    for kind in ('ws','fs'):
        keys = []
        morph_frames(game,clip+'3'+kind,0,keys)
        pose.extend(struct.pack('<I',len(keys)))
        for matrix in keys:
            pose.extend(struct.pack('<9f',*matrix[9:],*matrix[6:9],*matrix[3:6]))
    files[path+'.pose'] = bytes(pose)


def expand_handhelds(game, objects, files, table, texture):
    common = 'objects/handweapons/common/weapons.con'
    projectiles = files[common].decode('latin1')
    material_path = 'bf1942/game/materialmanagerdefine.con'
    materials = files[material_path].decode('latin1')

    archives = objects.files[common][0].parent
    rigs = Resources([child(archives,'animations.rfa'),child(archives,'standardmesh.rfa')], objects.command)
    def geometry(model, name, translucent=False, cuff_skeleton=None, solid=False):
        bank = next(b for b in game.common_models if model in b.entries)
        source = game._load_mesh(bank, model)
        vertices = source.vertices
        if cuff_skeleton:
            declarations = objects.text('objects/handweapons/'+cuff_skeleton.lower()+'/geometries.con')
            main_mesh = re.search(r'(?im)^GeometryTemplate\.create StandardMesh '+cuff_skeleton+
                                  r'[ \t]*\nGeometryTemplate\.file[ \t]+(\S+)',declarations)[1]
            vertices = bind_handheld_grip(source,rigs.read('animations/'+cuff_skeleton+'.ske'),
                                          rigs.read('standardmesh/'+main_mesh+'.sm'))
        mesh = Mesh(vertices, [face for face in source.faces if face.texture != 'fphand.tga'])
        if name in HANDHELDS or name == 'throw_charge':
            clips={'knife':'kni','grenade':'gre','rifle1':'sho','snipegun':'sni','kpist':'mgu',
                   'bazooka':'baz','gasw':'gas','flamew':'fla','detonat':'det','throw_charge':'exp'}
            first_person_project(game, files, 'held_'+name, source, texture, clips[name])
        path = 'ce/held_' + name
        contacts = _mesh(bank,model,collision=True) if solid else None
        out = model_files(mesh, .1, texture, name, collidable=solid, contact_mesh=contacts, translucent=translucent)
        if not out:
            raise ValueError(f'Empty CE handheld geometry {model}')
        files['standardmesh/'+path+'.sm'], files['standardmesh/'+path+'.rs'] = out[:2]
        return path

    tick = 36.4
    for stem, (slot, alias, skeleton, hand, _) in HANDHELDS.items():
        if stem == 'gun':
            continue
        # Knife item activation goes through the project's script. The host
        # short-range contact projectile provides reach and collision.
        knife = stem == 'knife'
        row = None if knife else table_record(game, stem, table)
        if stem == 'detonat':
            row = replace(table_record(game,'exppack',table),sound='Sounds/FX/wdythrow.wav')
        elif stem == 'grenade':
            row = replace(row,sound='Sounds/FX/wgrfire.wav')
        if knife:
            knife_ops = event(child(child(game.root,'global'),'knife.scr'),b'itemactivated')
            direct = knife_ops.index('REFDamageProject')
            if knife_ops[direct-2] != 'v5' or not isinstance(knife_ops[direct-1],float):
                raise ValueError('Unsupported scripted knife hit')
            damage = knife_ops[direct-1]
        else:
            _, cap = RESOURCES[row.ammo]
            damage = row.damage
        root = 'objects/handweapons/'+skeleton.lower()+'/'
        source = objects.text(root+'objects.con')
        original = object_block(source, 'HandFireArms', alias)
        binding = re.search(r'(?im)^ObjectTemplate\.projectileTemplate\s+(\S+)', original[0])[1]
        camera = re.search(r'(?im)^ObjectTemplate\.soldierCameraPosition[ \t]+(\S+)', original[0])
        camera_line = 'ObjectTemplate.soldierCameraPosition '+camera[1]+'\n' if camera else ''
        sound_line = ''
        recording = 'Sounds/FX/WknUse.wav' if knife else row.sound
        if recording:
            path = game.root
            for part in PurePosixPath(recording).parts:
                path = child(path, part)
            wave = path.name.lower()
            files['sound/ce/'+wave] = path.read_bytes()
            files[root+'sounds/cefire.ssc'] = f'newPatch\nload @ROOT/Sound/ce/{wave}\ndopplerOff\n'.encode()
            if stem in ('grenade','detonat'):
                blast=child(child(game.root,'sounds'),'rakexplo.wav')
                files['sound/ce/rakexplo.wav']=blast.read_bytes()
                files[root+'sounds/cefire.ssc'] += b'newPatch\nload @ROOT/Sound/ce/rakexplo.wav\nvolume 0.8\n'
            sound_line = 'ObjectTemplate.loadSoundScript Sounds/CEFire.ssc\n'
        # The handhelds retain hosted rig bindings. Meshes and their texture
        # coordinates come directly from the named CE project.
        meshname = 'CEHeld'+stem
        proj = 'CEProjectile'+stem
        if not knife and row.ammo=='bullet':
            files['objects/handweapons/common/ce-direct.cfg']+=f'{proj} {int(damage)}\n'.encode()
        model = geometry(stem, stem, cuff_skeleton=skeleton if stem in ('grenade','knife') else None)
        if stem=='detonat':
            geometry('exppack','throw_charge',cuff_skeleton=skeleton)
        geo = objects.text(root+'geometries.con') + f'\nGeometryTemplate.create StandardMesh {meshname}\nGeometryTemplate.file {model}\n'
        # The CE throw helper chooses grenade2/ExpPack2. Flame, gas and
        # rocket controllers each allocate their own projectile visual.
        projectile_mesh = {'grenade':'grenade2','detonat':'exppack2','bazooka':'stshot',
                           'flamew':'flame2','gasw':'gasamo'}.get(stem)
        if projectile_mesh:
            path = geometry(projectile_mesh, stem+'_projectile', stem == 'flamew', solid=stem in ('gasw','grenade','detonat'))
            geo += f'GeometryTemplate.create StandardMesh {proj}Mesh\nGeometryTemplate.file {path}\n'
        files[root+'geometries.con'] = geo.encode('latin1')
        # Positive delays truncate to CE ticks. Zero-delay records can be
        # dispatched once per original controller update.
        interval = max(1, int(row.delay*tick)) if row else None
        def host_value(name):
            return re.search(r'(?im)^ObjectTemplate\.'+name+r'[ \t]+(\S+)',original[0])[1]
        rate = host_value('roundOfFire') if knife else f'{tick/interval:.9g}'
        velocity = host_value('velocity') if knife else f'{row.speed*.1*tick:.9g}'
        if stem=='flamew':
            velocity=f'{8*.1*tick:.9g}'  # 44fa30 overrides table speed
        block = f'''ObjectTemplate.create HandFireArms {alias}
ObjectTemplate.networkableInfo HandFireArmsInfo
ObjectTemplate.itemIndex {slot}
ObjectTemplate.projectileTemplate {proj}
ObjectTemplate.projectilePosition {"0/.02/1" if stem == "gasw" else "0/0/0"}
ObjectTemplate.magSize {host_value("magSize") if knife else cap}
ObjectTemplate.numOfMag {host_value("numOfMag") if knife else 1}
ObjectTemplate.magType 0
ObjectTemplate.ammoType 1
ObjectTemplate.roundOfFire {rate}
ObjectTemplate.velocity {velocity}
ObjectTemplate.addRootSpeed 1
ObjectTemplate.setMinDev 0
ObjectTemplate.setFireDev 0 0 0
ObjectTemplate.fireInCameraDof 1
ObjectTemplate.setCrossHairType {"CHTNone" if stem == "snipegun" else "CHTCrossHair"}
{sniper_optics(game, files) if stem == "snipegun" else ""}{camera_line}{sound_line}ObjectTemplate.createSkeleton animations/{skeleton}.ske
ObjectTemplate.useSkeletonPartAsMain {hand}
ObjectTemplate.addTemplate {meshname}Lod

'''
        new_source = source[:original.start()]+block+source[original.end():]
        new_source += f'''
ObjectTemplate.create LodObject {meshname}Lod
ObjectTemplate.lodselector HandWeaponLodSelector
ObjectTemplate.addTemplate {meshname}Near
ObjectTemplate.addTemplate {meshname}Far
ObjectTemplate.create AnimatedBundle {meshname}Near
ObjectTemplate.createSkeleton animations/{skeleton}.ske
ObjectTemplate.geometry {meshname}
ObjectTemplate.create SimpleObject {meshname}Far
ObjectTemplate.geometry {meshname}
'''
        # Retain collision and end-effect support of the corresponding host
        # class. CE-specific gas clouds, radial falloff and flame particles
        # require their own runtime dispatch.
        template = object_block(source if re.search(r'(?im)^ObjectTemplate\.create Projectile '+binding+r'\b',source)
                                else projectiles, 'Projectile', binding)[0]
        template = re.sub(r'(?im)^ObjectTemplate\.create Projectile \S+', 'ObjectTemplate.create Projectile '+proj, template)
        if projectile_mesh:
            template = re.sub(r'(?im)^ObjectTemplate\.geometry\s+\S+', 'ObjectTemplate.geometry '+proj+'Mesh', template)
            template = re.sub(r'(?im)^ObjectTemplate\.invisible[ \t]+1\b', 'ObjectTemplate.invisible 0', template)
        # 44fdda/44fe19 queue the same detonation callback at different
        # source ticks for the live grenade and a placed charge.
        life = {'rifle1':109,'snipegun':109,'kpist':72,'bazooka':364,'gasw':163,
                'grenade':91,'detonat':6552}.get(stem)
        if life:
            template=re.sub(r'(?im)^ObjectTemplate\.timeToLive[^\n]+',
                            f'ObjectTemplate.timeToLive CRD_NONE/{life/tick:.9g}/0/0',template)
        template = re.sub(r'(?im)^ObjectTemplate\.(?:minDamage|distToStartLoseDamage|distToMinDamage)\b[^\n]*\n','',template)
        mat = re.search(r'(?im)^ObjectTemplate\.material[ \t]+(\d+)',template)
        if knife or row.ammo == 'bullet' or stem in ('flamew','gasw','bazooka'):
            materials += f'\nMaterialManager.material {mat[1]}\nMaterialManager.materialDamage {damage:g}\n'
        # Keep relative sounds in their original directory for local grenade
        # projectiles. Common projectile sounds resolve relative to common.
        if stem=='flamew':
            template = (f'ObjectTemplate.create Projectile {proj}\nObjectTemplate.invisible 1\n'
                'ObjectTemplate.hasPointPhysics 1\nObjectTemplate.hasCollisionPhysics 1\n'
                'ObjectTemplate.hasCollisionEffect 1\nObjectTemplate.dieAtObjectHit 0\nObjectTemplate.dieAfterColl 0\n'
                'ObjectTemplate.material 0\nObjectTemplate.drag 0\nObjectTemplate.gravityModifier 0\n'
                f'ObjectTemplate.timeToLive CRD_NONE/{26/tick:.9g}/0/0\n')
        if stem=='gasw':
            template = (f'ObjectTemplate.create Projectile {proj}\nObjectTemplate.geometry {proj}Mesh\n'
                'ObjectTemplate.hasMobilePhysics 1\nObjectTemplate.hasPointPhysics 0\nObjectTemplate.hasCollisionPhysics 1\n'
                'ObjectTemplate.hasResponsePhysics 1\nObjectTemplate.dieAtObjectHit 0\nObjectTemplate.dieAfterColl 0\n'
                'ObjectTemplate.material 0\nObjectTemplate.gravityModifier 1\nObjectTemplate.loadSoundScript Sounds/cegaseject.ssc\n'
                f'ObjectTemplate.timeToLive CRD_NONE/{163/tick:.9g}/0/0\n')
            wave=child(child(child(game.root,'sounds'),'fx'),'wgacho.wav')
            files['sound/ce/wgacho.wav']=wave.read_bytes()
            files['objects/handweapons/common/sounds/cegaseject.ssc']=b'newPatch\nload @ROOT/Sound/ce/wgacho.wav\nvolume .49\ndopplerOff\n'
        if binding.lower() in ('grenadeaxisprojectile','exppackprojectile'):
            new_source += '\n'+template+'\n'
        else:
            projectiles += '\n'+template+'\n'
        files[root+'objects.con'] = new_source.encode('latin1')
    # CE's player constructor adds a knife, bullets and gas before invoking
    # PlayerCreated (0x472a00). The fire controller debits the number of
    # rounds below at dispatch, independent of its later presentation timer.
    files['objects/handweapons/common/ce-equipment.cfg'] = (
        b'ammo 1 10\nammo 5 150\nknife 10 0\n'
        b'cost 3 2\ncost 8 4\ncost 9 2\nremote 9 1\n')
    files['objects/handweapons/common/ce-rounds.cfg']=(
        f'CEProjectileflamew flame\nCEProjectilegasw gas\n'
        f'CEProjectilegrenade grenade {int(table_record(game,"grenade",table).damage)}\n'
        f'CEProjectiledetonat charge {int(table_record(game,"exppack",table).damage)}\n').encode()
    from import_codename_eagle import dds
    for source,target in [('smoke','ceblast_smoke'),('bsmoke','cetrail_smoke'),('stflar1','ceblast_flash')]:
        bank=next(b for b in game.common_models if source in b.entries)
        texture_name=game._load_mesh(bank,source).faces[0].texture
        bank=next(b for b in game.common_images if texture_name in b.entries)
        w,h,pixels=game._load_image(bank,texture_name)
        files['texture/ce/'+target+'.dds']=dds(w,h,pixels,4)
    bank=next(b for b in game.common_images if 'dripp.tga' in b.entries)
    w,h,pixels=game._load_image(bank,'dripp.tga')
    files['texture/ce/ceripple.dds']=dds(w,h,pixels,4)
    water_sound=_file(_file(_file(game.root,'sounds'),'fx'),'crjuwatl.wav')
    if water_sound:
        files['sound/ce/crjuwatl.wav']=water_sound.read_bytes()
    files[common] = projectiles.encode('latin1')
    files[material_path] = materials.encode('latin1')
    ordered = sorted(HANDHELDS.values(),key=lambda entry:entry[0])
    icons = ''.join('ObjectTemplate.addWeaponIcon "Weapon/Icon_'+record[-1]+'.tga"\n' for record in ordered)
    children = ''.join('ObjectTemplate.addTemplate '+record[1]+'\n' for record in
                       sorted(ordered, key=lambda record:record[0]!=2))
    original_items = set()
    for path in objects.files:
        if path.startswith('objects/handweapons/') and path.endswith('/objects.con'):
            original_items.update(name.lower() for name in re.findall(
                r'(?im)^ObjectTemplate\.create[ \t]+HandFireArms[ \t]+(\S+)',objects.text(path)))
    for faction in ('uskit','gerkit'):
        for role in ('scout','assault','antitank','medic','engineer'):
            path = f'objects/items/{faction}/{role}/objects.con'
            script = objects.text(path)
            script = re.sub(r'(?im)^ObjectTemplate\.addWeaponIcon[^\n]*\n','',script)
            script = re.sub(r'(?im)^ObjectTemplate\.addTemplate[ \t]+(\S+)[ \t]*\n',
                lambda m: '' if m[1].lower() in original_items else m[0],script)
            kit = re.search(r'(?im)^ObjectTemplate\.create Kit[ \t]+\S+[^\n]*\n',script)
            if not kit:
                raise ValueError(f'Missing held item parent in {path}')
            files[path] = (script[:kit.end()] + icons + children + script[kit.end():]).encode('latin1')
    return files
