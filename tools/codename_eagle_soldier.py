# SPDX-License-Identifier: GPL-3.0-or-later
"""Import the installed CE player's two morph actors and their team materials."""
import math
import struct
from collections import defaultdict
from codename_eagle_terrain import _file


def morph_frames(game, name, vertices, hand_sockets=None):
    data = _file(_file(game.root, 'anm'), name + '.anm').read_bytes()
    count, children, points = struct.unpack_from('<3I', data)
    stride = 12 * (points + 4 * children + 1)
    if points != vertices or not 1 <= count <= 4096 or len(data) != 12 + count * stride:
        raise ValueError('Invalid CE soldier animation ' + name)
    result = []
    for frame in range(count):
        offset = 12 + frame * stride
        positions = struct.iter_unpack('<3f', data[offset:offset + points * 12])
        if hand_sockets is not None:
            if children < 1:
                raise ValueError('Missing CE hand attachment in ' + name)
            children_at = offset + points * 12
            pos, forward, up, right = struct.iter_unpack('<3f',data[children_at:children_at+48])
            def basis(v, scale):
                return (v[0]*scale, -v[1]*scale, v[2]*scale)
            matrix = (*basis(right,1),*basis(up,-1),*basis(forward,1),*basis(pos,.1))
            if not all(map(math.isfinite,matrix)):
                raise ValueError('Invalid CE hand transform')
            hand_sockets.append(matrix)
        origin = struct.unpack_from('<3f', data, offset + stride - 12)
        result.append((list(positions), origin))
    return result


def soldier_file(game, texture, files):
    from codename_eagle_scenery import model_files
    from codename_eagle_weapon_pickups import HANDHELDS
    hand_sockets = []
    payload = bytearray(b'CEH1')
    halves = []
    for name in ('redlower', 'redupper'):
        bank = next(b for b in game.common_models if name in b.entries)
        mesh = game._load_mesh(bank, name)
        poses = morph_frames(game, name, len(mesh.vertices), hand_sockets if name=="redupper" else None)
        halves.append((mesh, poses))
    count = len(halves[0][1])
    if len(halves[1][1]) != count:
        raise ValueError('CE player upper and lower animations are unsynchronized')
    # FUN_410ae0 loads consecutive start/end/loop/handle records, once per
    # actor. The 52-byte state rows follow the second table and its sentinel.
    # Extract these from the local executable only. Never package this table
    # or the character's geometry as a distributed client resource.
    executable = _file(game.root, 'ce.exe').read_bytes()
    marker = struct.pack('<8I', 0,17,1,0xffffffff,19,36,1,0xffffffff)
    lower = executable.rfind(marker)
    upper = executable.rfind(marker, 0, lower)
    if upper < 0 or lower <= upper or (lower-upper) % 16:
        raise ValueError('CE soldier animation directory not recognized')
    anims = (lower-upper)//16-1
    if not 1 <= anims <= 128 or executable[upper:lower] != executable[lower:lower+(lower-upper)]:
        raise ValueError('CE soldier upper/lower animation ranges differ')
    states = lower + (lower-upper)
    payload.extend(struct.pack('<2I', count, 64))
    for state in range(64):
        clip, duration, start, end, _, _, flags = struct.unpack_from('<IfffHHI', executable, states+52*state)
        if clip >= anims or not 0 < duration <= 30 or not (0 <= start <= 1 and 0 <= end <= 1):
            raise ValueError('Unsupported CE soldier animation state')
        a,b,_,_ = struct.unpack_from('<4I', executable, lower+16*clip)
        if not 0 <= a <= b < count:
            raise ValueError('CE soldier clip outside installed ANM')
        payload.extend(struct.pack('<2H3fI', a, b, duration, start, end, flags))
    for role,(mesh, poses) in enumerate(halves):
        groups = defaultdict(list)
        for face in mesh.faces:
            for i in range(1,len(face.vertices)-1):
                keys = tuple(texture(skin if face.texture=='kaka7.tga' else face.texture,
                                     face.color & 0xffffff, bool(face.material & 2))[0]+'.dds'
                             for skin in ('russian.tga','allied.tga'))
                groups[keys].extend((face.vertices[j],*face.uv[j]) for j in (0,i+1,i))
        payload.extend(struct.pack('<II', len(mesh.vertices), len(groups)))
        for keys, corners in sorted(groups.items()):
            for key in keys:
                path=key.encode('ascii')
                payload.extend(struct.pack('<I',len(path))+path)
            payload.extend(struct.pack('<I',len(corners)))
            for row in corners:
                payload.extend(struct.pack('<H2f',*row))
        for i, (vertices, origin) in enumerate(poses):
            # Upper vertices are hip-relative. Preserve the moving hip but
            # discard root translation, which already comes from gameplay.
            lower_origin = halves[0][1][i][1]
            anchor = tuple((x-y)*s for x,y,s in zip(origin,lower_origin,(.1,-.1,.1)))
            payload.extend(struct.pack('<3f',*anchor))
            for x,y,z in vertices:
                payload.extend(struct.pack('<3f', .1*x,-.1*y,.1*z))
    # 4116c0 attaches the inventory carrier to REDUPPER child zero. The
    # first DAT section contains a first-person hand; the middle section
    # is the external project with its pivot in this socket's coordinates.
    payload.extend(b'CEW1')
    for socket in hand_sockets:
        payload.extend(struct.pack('<12f',*socket))
    models = [(name,binding[0]) for name,binding in HANDHELDS.items()]+[('exppack',11)]
    payload.extend(struct.pack('<I',len(models)))
    for name,slot in models:
        bank = next(b for b in game.common_models if name in b.entries)
        source = game._load_mesh(bank,name,1)
        mesh,shader,*_ = model_files(source,.1,texture,name,collidable=False)
        path = 'standardmesh/ce/carried_'+name
        files[path+'.sm'],files[path+'.rs'] = mesh,shader
        key=(path+'.sm').encode('ascii')
        payload.extend(struct.pack('<II',slot,len(key))+key)
    return bytes(payload)


def parachute_files(game, files, texture):
    from codename_eagle_scenery import model_files
    from codename_eagle_terrain import Mesh
    bank = next(b for b in game.common_models if 'aparach' in b.entries)
    original = game._load_mesh(bank, 'aparach')
    poses = morph_frames(game,'aparach',len(original.vertices))
    for i, (vertices, _) in enumerate(poses):
        # 44cfe0 calls the ANM loader with scale 6. The object is attached to
        # the player at (0,-3,-1), independently of the animation root track.
        mesh, shader, *_ = model_files(Mesh(vertices, original.faces),.6,texture,'aparach',collidable=False)
        path = f'standardmesh/ce/parachute_{i}'
        files[path+'.sm'], files[path+'.rs'] = mesh, shader
