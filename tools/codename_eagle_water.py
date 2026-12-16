# SPDX-License-Identifier: GPL-3.0-or-later
"""Export finite water faces, anchored boundary vertices and their original textures."""
from collections import defaultdict
import re
import struct

from codename_eagle_terrain import _file


def water_files(game, number, terrain, encode_dds):
    level = game.dirs[number]
    mesh_name = terrain.landscape_names[0]
    model = game.mesh(number, mesh_name)
    cache = _file(level, 'wcache.bin').read_bytes()
    _, _, count, corners, boundaries = struct.unpack_from('<5I', cache)
    pairs = list(struct.iter_unpack('<II', cache[20:20+count*8]))
    anchored = set()
    raw = game._lookup(number, mesh_name, True).read(mesh_name)
    at = 4 + len(model.vertices)*12
    edges, = struct.unpack_from('<I', raw, at)
    for (index,) in struct.iter_unpack('<I', cache[20+count*8+corners*4:]):
        if index >= edges:
            raise ValueError('Water cache has an invalid shoreline edge')
        anchored.update(struct.unpack_from('<HH', raw, at+4+index*5))

    amplitude = 0.
    if count:
        script = _file(level, 'mainscr.scr').read_bytes()
        binding = re.search(rb'\x07\x04\x00(.{4})\x07\x04\x00(.{4})\x10\x0c\x00REFSetWater\x00',script,re.S|re.I)
        if not binding:
            raise ValueError('Missing original water amplitude on level '+str(number))
        # The bytecode pushes the two literals in source order. The handler
        # loads the second argument into the second stack slot at 0x46e4d0.
        amplitude = struct.unpack('<f',binding[2])[0]*terrain.scale
    files = {}
    parts = defaultdict(list)
    for surface, _ in pairs:
        face = model.faces[surface]
        if len(face.vertices)!=3 or len(face.uv)!=3 or not face.texture:
            raise ValueError('Unsupported water face on level '+str(number))
        for index, uv in zip(face.vertices, face.uv):
            point = model.vertices[index]
            # Object-space Y increases downward in CE. A negative phase is
            # reserved for shoreline vertices, which the cache pins in place.
            phase = -1 if index in anchored else int(point[0]) & 255
            parts[face.texture].append((*terrain.point(point), *uv, phase, face.color & 0xffffff))
    output = bytearray(struct.pack('<4sfI', b'FWS1', amplitude, len(parts)))
    for i, (name, vertices) in enumerate(sorted(parts.items())):
        path = f'texture/ce_water/face{i}.dds'
        files[path] = encode_dds(*game.texture(number,name))
        path = path.encode('ascii')
        output.extend(struct.pack('<I',len(path))+path+struct.pack('<I',len(vertices)))
        for row in vertices:
            output.extend(struct.pack('<5fiI',*row))
    if parts:
        files['texture/ce_water/noise.dds'] = encode_dds(*game.texture(number,'water.tga'))
    files['OpenBF42/Water.mesh'] = bytes(output)
    return files
