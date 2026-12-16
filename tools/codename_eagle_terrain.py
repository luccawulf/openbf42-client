# SPDX-License-Identifier: GPL-3.0-or-later
"""Read locally installed Codename Eagle terrain, object and texture banks."""
import ctypes as C
import math
import re
import struct
import subprocess
import tempfile
import sys
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path


def _file(directory, name):
    return next((p for p in directory.iterdir() if p.name.casefold() == name.casefold()), None)


def _name(field):
    return field.partition(b'\0')[0].decode('latin-1').lower()


class Bank:
    def __init__(self, path, models):
        self.data = path.read_bytes()
        count, = struct.unpack_from('<I', self.data)
        end = 4 + 17 * count
        if end > len(self.data):
            raise ValueError(f'Invalid resource directory in {path.name}')
        rows = [(_name(n), off) for n, off in struct.iter_unpack('<13sI', self.data[4:end])]
        limits = [off for _, off in rows] + [len(self.data)]
        if limits != sorted(limits) or limits[0] < end:
            raise ValueError(f'Invalid resource offsets in {path.name}')
        self.entries = {n: (off, limits[i+1]) for i,(n,off) in enumerate(rows)}
        self.textures = []
        if models:
            total, = struct.unpack_from('<I', self.data, end)
            if end + 4 + total * 13 != limits[0]:
                raise ValueError(f'Invalid object texture table in {path.name}')
            self.textures = [str(Path(_name(n)).with_suffix('.tga'))
                             if _name(n) else '' for (n,) in struct.iter_unpack(
                                 '<13s', self.data[end+4:limits[0]])]

    def read(self, name):
        start, end = self.entries[name]
        return memoryview(self.data)[start:end]


@dataclass
class Face:
    vertices: tuple
    texture: str
    uv: tuple
    material: int
    color: int


@dataclass
class Mesh:
    vertices: list
    faces: list


def _vertices(data, cursor, name):
    count, = struct.unpack_from('<I', data, cursor)
    start = cursor+4
    end = start+count*12
    if end > len(data):
        raise ValueError(f'Invalid model vertex count in {name}')
    vertices = list(struct.iter_unpack('<3f', data[start:end]))
    if not all(math.isfinite(x) for v in vertices for x in v):
        raise ValueError(f'Invalid model position in {name}')
    return vertices, end


def _mesh_section(bank, name, data, cursor, vertices):
    count = len(vertices)
    edges, = struct.unpack_from('<I', data, cursor)
    cursor += 4 + 5 * edges
    face_count, = struct.unpack_from('<I', data, cursor)
    cursor += 4
    faces = []
    for _ in range(face_count):
        n = data[cursor]
        if not 2 <= n <= 64:
            raise ValueError(f'Malformed face in {name}')
        indexes = struct.unpack_from(f'<{n}H', data, cursor + 1 + n * 2)
        if max(indexes) >= count:
            raise ValueError(f'Invalid face vertex in {name}')
        color, material, texture = struct.unpack_from('<IHH', data, cursor + 1 + n * 4)
        cursor += 9 + n * 4
        uv, tex = (), ''
        if texture != 0xffff:
            tex = bank.textures[texture]
            # CE stores increasing V toward the top of a TGA. The shared
            # reader exposes conventional top-left UVs alongside top-left images.
            uv = tuple((u,-v) for u,v in struct.iter_unpack('<2f', data[cursor:cursor + 8*n]))
            if len(uv) != n or not all(math.isfinite(x) for p in uv for x in p):
                raise ValueError(f'Invalid texture coordinates in {name}')
            cursor += 8*n
        faces.append(Face(indexes, tex, uv, material, color))
    return Mesh(vertices, faces), cursor


def _mesh(bank, name, collision=False, visual_lod=0):
    data = bank.read(name)
    vertices, cursor = _vertices(data, 0, name)
    mesh, cursor = _mesh_section(bank, name, data, cursor, vertices)
    if not collision:
        if visual_lod not in (0,1,2):
            raise ValueError(f'Invalid CE detail level {visual_lod}')
        for _ in range(visual_lod):
            mesh,cursor=_mesh_section(bank,name,data,cursor,vertices)
        return mesh
    # LoadObject builds three visual instances over shared vertices, then a
    # separate vertex table and fourth instance for terrain/object collision.
    for _ in range(2):
        _, cursor = _mesh_section(bank, name, data, cursor, vertices)
    vertices, cursor = _vertices(data, cursor, name)
    model, cursor = _mesh_section(bank, name, data, cursor, vertices)
    if cursor != len(data):
        raise ValueError(f'Unexpected trailing collision data in CE model {name}')
    return model



def _image(bank, name):
    data = bank.read(name)
    _, _, w, h, bits, desc = struct.unpack_from('<4HBB', data)
    stride = bits // 8
    if bits not in (24, 32) or not w or not h or w > 8192 or h > 8192 or len(data) != 10 + w*h*stride:
        raise ValueError(f'Invalid CE texture {name}')
    # The packed format retains the last ten bytes of the TGA header. Return
    # top-left, RGBA to callers regardless of the source descriptor and depth.
    pixels = data[10:].tobytes()
    row = w*stride
    if not desc & 32:
        pixels = b''.join(pixels[i:i+row] for i in range((h-1)*row,-1,-row))
    rgba = bytearray(w*h*4)
    rgba[0::4], rgba[1::4], rgba[2::4] = pixels[2::stride], pixels[1::stride], pixels[::stride]
    rgba[3::4] = pixels[3::stride] if stride == 4 else b'\xff'*(w*h)
    return w, h, bytes(rgba)


class EagleGame:
    def __init__(self, root):
        self.root = Path(root)
        catalog = _file(self.root, 'levels.nfo')
        if not catalog:
            raise ValueError('Select the installed Codename Eagle directory containing LEVELS.NFO')
        self.levels = {}
        self.dirs = {}
        for row in catalog.read_text(encoding='latin1').splitlines():
            match = re.fullmatch(r'Name:(.+?)\s+Val:(\d+)\s*', row, re.I)
            if not match:
                if row.strip():
                    raise ValueError('Unexpected level catalog row: ' + row)
                continue
            name, number = match[1].strip(), int(match[2])
            directory = _file(self.root, 'level'+str(number))
            if not directory or number in self.levels:
                raise ValueError(f'Invalid Codename Eagle level {number}')
            self.levels[number], self.dirs[number] = name, directory
        self.common_models = self._banks(self.root, ('objects2.dat','objects.dat'), True)
        self.common_images = self._banks(_file(self.root, '24bits'), ('texsec.dat','textures.dat'), False)
        self.local_models, self.local_images = {}, {}
        self.temp = None

    @staticmethod
    def _banks(root, names, models):
        return [Bank(f,models) for name in names if (f := _file(root, name)) is not None]

    def _lookup(self, level, name, model):
        name = name.lower()
        table = self.local_models if model else self.local_images
        if level not in table:
            table[level] = self._banks(self.dirs[level], ('objects.dat',) if model else ('leveltex.bin',), model)
        common = self.common_models if model else self.common_images
        for bank in (*table[level],*common):
            if name in bank.entries:
                return bank
        raise KeyError(name)

    def mesh(self, level, name, visual_lod=0):
        name = name.lower()
        return self._load_mesh(self._lookup(level,name,True), name, visual_lod)

    @lru_cache(maxsize=128)
    def _load_mesh(self, bank, name, visual_lod=0):
        return _mesh(bank,name,visual_lod=visual_lod)

    def collision_mesh(self, level, name):
        name = name.lower()
        return _mesh(self._lookup(level, name, True), name, collision=True)

    def texture_rgba(self, level, name):
        key = str(Path(name.lower()).with_suffix('.tga'))
        return self._load_image(self._lookup(level,key,False), key)

    @lru_cache(maxsize=96)
    def _load_image(self, bank, name):
        return _image(bank,name)

    def texture(self, level, name):
        w,h,rgba = self.texture_rgba(level,name)
        rgb = bytearray(w*h*3)
        for n in range(3):
            rgb[n::3] = rgba[n::4]
        return w,h,bytes(rgb)

    def terrain(self, number, side=256, color_side=1024):
        return _terrain(self,number,side,color_side)


class _Corner(C.Structure):
    _fields_ = [(n,C.c_float) for n in ('x','y','z','u','v')]


class _Triangle(C.Structure):
    _fields_ = [('corners',_Corner*3), ('image',C.c_int), ('color',C.c_uint32)]


class _Texture(C.Structure):
    _fields_ = [('rgba',C.c_char_p), ('width',C.c_int), ('height',C.c_int)]


def _baker(game):
    if not hasattr(game, 'library'):
        if getattr(sys, '_openbf42_import', False):
            game.library = C.CDLL(None)
        else:
            game.temp = tempfile.TemporaryDirectory(prefix='openbf42-ce-bake-')
            path = Path(game.temp.name)/'terrain.dylib'
            subprocess.run(['c++','-std=c++17','-O2','-shared','-fPIC',
                            str(Path(__file__).with_name('codename_eagle_bake.cpp')),'-o',str(path)],check=True)
            game.library = C.CDLL(str(path))
        game.library.bake_ce_terrain.argtypes = [C.POINTER(_Triangle),C.c_int,C.POINTER(_Texture),
                C.c_int,C.c_float,C.POINTER(C.c_float),C.POINTER(C.c_uint8),C.POINTER(C.c_uint8)]
        game.library.bake_ce_terrain.restype = C.c_int
    return game.library.bake_ce_terrain


@dataclass
class Terrain:
    side: int
    color_side: int
    world_size: int
    origin: tuple
    scale: float
    landscape_names: tuple
    height_raw: bytes = b''
    color_rgb: bytes = b''
    source_land: object = None
    water_faces: frozenset = frozenset()
    coverage: bytes = b''
    y_scale: float = 0
    water_level: float = 0
    placements: tuple = ()
    back_color: tuple = ()
    ambient_color: tuple = ()
    light_color: tuple = ()
    light_direction: tuple = ()
    view_distance: float = 0
    detail_layers: object = None

    @property
    def sky_name(self):
        return self.landscape_names[1]

    def point(self, position):
        x,y,z = position
        ox,oy,oz = self.origin
        return (x-ox)*self.scale,(oy-y)*self.scale,(z-oz)*self.scale


_LAND = re.compile(rb'\x08([\x01-\xff])\x00([a-zA-Z0-9_.-]+)\x00'
                   rb'\x08([\x01-\xff])\x00([a-zA-Z0-9_.-]*)\x00'
                   rb'\x07\x04\x00....\x07\x04\x00(.{4})\x10\x10\x00REFSetLandscape\x00',re.I|re.S)


def fortress_factories(directory, terrain, names):
    """Restore the four individually numbered factory placements in the Fortress editor file."""
    world = _file(directory, 'world.dat')
    if not world:
        return []
    rows = world.read_text(encoding='latin1').splitlines()
    factories = []
    # The editor also saved five subsequent deleted experiments all named
    # fact_01, some overlapping fact_04. Keep the original numbered layout.
    wanted = {f'fact_{index:02}' for index in range(1, 5)} - names
    for i, row in enumerate(rows):
        kind, _, name = row.lower().partition(':')
        if kind != 'dele' or name not in wanted:
            continue
        def vector(label, offset):
            key, _, raw = rows[i+offset].partition(':')
            values = tuple(float(v) for v in raw.replace(',', ' ').split())
            if key.lower()!=label or len(values)!=3 or not all(map(math.isfinite,values)):
                raise ValueError(f'Invalid editor transform for {name}')
            return values
        position = vector('translation',1)
        x, y, z = vector('dof',2)
        ux, uy, uz = vector('up',3)
        rx, ry, rz = vector('right',4)
        factories.append((name,terrain.point(position),(rx,-ry,rz),(-ux,uy,-uz),(x,-y,z)))
        wanted.remove(name)
    return factories


def _terrain(game,number,side,color_side):
    from array import array
    from statistics import median
    import sys
    if side < 64 or side>2048 or side&(side-1) or not 64<=color_side<=4096:
        raise ValueError('Invalid output raster dimensions')
    directory = game.dirs[number]
    code = _file(directory,'mainscr.scr').read_bytes()
    call = _LAND.search(code)
    if not call or call[1][0] != len(call[2])+1 or call[3][0] != len(call[4])+1:
        raise ValueError(f'Missing literal landscape binding for level {number}')
    ground,sky = call[2].decode().lower(),call[4].decode().lower()
    model = game.mesh(number,ground)
    cache = _file(directory,'wcache.bin').read_bytes()
    version, source_count, wet, corners, border = struct.unpack_from('<5I',cache)
    if version!=3 or source_count!=len(model.faces) or corners!=3*wet or len(cache)!=4*(5+2*wet+corners+border):
        raise ValueError(f'Invalid landscape water cache on {number}')
    surfaces = set()
    wet_heights = []
    for i in range(wet):
        surface, floor = struct.unpack_from('<II',cache,20+i*8)
        if max(surface,floor)>=source_count or surface in surfaces:
            raise ValueError(f'Invalid water face on {number}')
        v = model.faces[surface].vertices
        cached = struct.unpack_from('<3I',cache,20+wet*8+i*12)
        if set(v)!=set(cached):
            raise ValueError(f'Water cache references a different landscape on {number}')
        surfaces.add(surface)
        wet_heights.extend(model.vertices[index][1] for index in v)
    x,y,z = zip(*model.vertices)
    scale = 0.1
    # The native water grid requires a power-of-two world extent. Centre the
    # source footprint in that extent without changing object or terrain scale.
    extent = math.ceil(max(max(x)-min(x),max(z)-min(z))*scale)
    world = max(256, side, 1 << (max(1,extent)-1).bit_length())
    if not 0 < world <= 100000:
        raise ValueError(f'Landscape extent exceeds BF1942 terrain limits on {number}')
    origin = ((min(x)+max(x)-world/scale)*.5, max(y)+100, (min(z)+max(z)-world/scale)*.5)
    terrain = Terrain(side,color_side,world,origin,scale,(ground,sky))
    terrain.view_distance = struct.unpack('<f',call[5])[0]*scale
    if not math.isfinite(terrain.view_distance) or terrain.view_distance <= 0:
        raise ValueError(f'Invalid landscape visibility on level {number}')
    from codename_eagle_lighting import landscape_detail, script_vector
    terrain.detail_layers = landscape_detail(code)
    for attr,cmd in (('back_color','REFBackColor'),('ambient_color','REFLightMin'),
                     ('light_color','REFLightColor'),('light_direction','REFLightDirection')):
        setattr(terrain,attr,script_vector(code,cmd))
    points = [terrain.point(v) for v in model.vertices]
    terrain.y_scale = (max(p[1] for p in points)+1)*256/65535
    terrain.water_level = (origin[1]-median(wet_heights))*scale if wet else min(p[1] for p in points)-8
    placements = _file(directory,'data1.bin').read_bytes()
    def reflected(v):
        return v[0],-v[1],v[2]
    def up_column(v):
        # DATA1 stores the Z element of the Up vector with reversed sign.
        # Removing that convention and reflecting world/local Y yields this
        # column. Ordinary tilted placements otherwise acquire severe shear.
        return -v[0], v[1], v[2]
    # data1 stores the local X, Y, Z columns under the CE display names
    # Dof, Up and Right. Reflect the world and local Y axes together,
    # then expose the BF order forward (Z), up (Y), right (X).
    terrain.placements = tuple((_name(name),terrain.point(v[:3]),reflected(v[9:12]),
                                up_column(v[6:9]),reflected(v[3:6]))
                               for name,*v in struct.iter_unpack('<32s12f',placements))
    if number==133:
        terrain.placements += tuple(fortress_factories(directory, terrain, {row[0] for row in terrain.placements}))
    from codename_eagle_landscape import SourceLand, align_placements
    terrain.water_faces = frozenset(surfaces)
    terrain.source_land = SourceLand(terrain, model, terrain.water_faces)
    terrain.placements = tuple(align_placements(game, number, terrain))
    images = []
    ids = {}
    data = []
    for index,face in enumerate(model.faces):
        if index in surfaces:
            continue
        image = -1
        if face.texture:
            if face.texture not in ids:
                w,h,rgba = game.texture_rgba(number,face.texture)
                ids[face.texture]=len(images)
                images.append(_Texture(rgba,w,h))
            image = ids[face.texture]
        uv = face.uv or ((0.,0.),)*len(face.vertices)
        verts = [_Corner(*points[vid],*coord) for vid,coord in zip(face.vertices,uv)]
        for i in range(2,len(verts)):
            data.append(_Triangle((_Corner*3)(verts[0],verts[i-1],verts[i]),image,face.color))
    tris = (_Triangle*len(data))(*data)
    tex = (_Texture*len(images))(*images)
    bake = _baker(game)
    for n,colors in ((side,False),(color_side,True)):
        heights = (C.c_float*(n*n))()
        cover = (C.c_uint8*(n*n))()
        rgb = (C.c_uint8*(n*n*3))() if colors else None
        if not bake(tris,len(data),tex,n,world,heights,rgb,cover):
            raise ValueError(f'Empty terrain mesh on {number}')
        if colors:
            terrain.color_rgb=bytes(rgb)
        else:
            raw = array('H',(round(q*256/terrain.y_scale) for q in heights))
            if sys.byteorder!='little':
                raw.byteswap()
            terrain.height_raw = raw.tobytes()
            terrain.coverage = bytes(cover)
    return terrain
