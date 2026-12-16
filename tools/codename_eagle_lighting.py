# SPDX-License-Identifier: GPL-3.0-or-later
"""Decode the original map lighting and construct its per-vertex daylight."""
import math
import re
import struct


def script_vector(code, command):
    # MAINSCR is a postfix instruction stream. Some maps author channels as
    # ratios (e.g. 193 / 255), interleaved with ordinary literal arguments.
    marker = bytes((16, len(command)+1, 0)) + command.encode() + b'\0'
    offset = code.lower().find(marker.lower())
    if offset < 0:
        return ()
    def operand(end):
        if end >= 7 and code[end-7:end-4] == b'\x07\x04\0':
            return struct.unpack_from('<f', code, end-4)[0], end-7
        if end >= 3 and code[end-3:end] == b'\x02\0\0':
            denominator, before = operand(end-3)
            numerator, before = operand(before)
            return numerator / denominator, before
        raise ValueError('Unsupported Codename Eagle expression for '+command)
    result = []
    for _ in range(3):
        value, offset = operand(offset)
        if not math.isfinite(value):
            raise ValueError('Invalid Codename Eagle vector for '+command)
        result.append(value)
    return tuple(reversed(result))


def unit(v, default):
    size = math.hypot(*v)
    return tuple(x / size for x in v) if size else default


def lighting(level):
    # Script commands accept either normalized RGB or byte RGB for the whole
    # triple. The runtime truncates REFLightMin to integer channel values.
    minimum = level.ambient_color or (10.,)*3
    scale = 255 if max(minimum) <= 1 else 1
    minimum = tuple(int(x*scale)/255 for x in minimum)
    color = level.light_color or (1.,)*3
    scale = 255 if max(color) > 1 else 1
    diffuse = tuple((1-a)*c/scale for a,c in zip(minimum,color))
    x,y,z = level.light_direction or (0.,-1.,1.)
    return minimum, diffuse, unit((x,-y,z), (0.,0.,0.))


def smooth_normals(vertices, faces, reverse=False):
    # CE 0x481890 accumulates one unit normal per polygon into each original
    # vertex. UV splits and polygon triangulation take place afterwards.
    sums = [[0.,0.,0.] for _ in vertices]
    for face in faces:
        indices = face.vertices
        if len(indices) < 3:
            continue
        a,b,c = (vertices[i] for i in indices[:3])
        u,v = (tuple(q-p for q,p in zip(end,a)) for end in (b,c))
        normal = unit((u[1]*v[2]-u[2]*v[1], u[2]*v[0]-u[0]*v[2],
                       u[0]*v[1]-u[1]*v[0]), (0.,0.,0.))
        for i in indices:
            for k in range(3):
                sums[i][k] += normal[k]
    if reverse:
        return [unit((-x,-y,-z), (0.,1.,0.)) for x,y,z in sums]
    return [unit(v, (0.,-1.,0.)) for v in sums]


def landscape_colors(level, mesh):
    # InitLandscape (0x46f160) sets face RGB to white, sets flag 4 and
    # clears 0x200. Its draw (0x45eac2..0x45ed62) therefore uses white face
    # modulation for the authored terrain images, even on slopes.
    return [((1.,1.,1.),)*len(face.vertices) for face in mesh.faces]

def landscape_detail(code):
    # Original hardware terrain stage uses (material >> 5) & 7. Each script
    # assignment names a texture, a slot, a UV repeat factor and a mip count.
    cmd = b'\x10\x13\x00REFSetNoiceTexture\x00'
    pattern = (rb'\x08([\x01-\xff])\x00([a-z0-9_.-]+)\x00'
               + rb'\x07\x04\x00(.{4})'*3 + re.escape(cmd))
    matches = list(re.finditer(pattern, code, re.I|re.S))
    if len(matches) != code.lower().count(cmd.lower()):
        raise ValueError('Unsupported REFSetNoiceTexture arguments')
    slots = {}
    for m in matches:
        slot, repeat, levels = (struct.unpack('<f', arg)[0] for arg in m.groups()[2:])
        if (m[1][0] != len(m[2])+1 or not slot.is_integer() or not 0<=slot<8 or
                not math.isfinite(repeat) or not levels.is_integer() or not 0<=levels<=32):
            raise ValueError('Invalid REFSetNoiceTexture arguments')
        slots[int(slot)] = m[2].decode().lower(), repeat, int(levels)
    return slots


def detail_dds(game, number, name, levels, dds):
    # The native DDS loader accepts complete uncompressed mip chains. Box
    # filter the original detail tile as CE's installed 24-bit texture loader
    # does before sampling its smaller levels.
    w,h,image = game.texture(number,name)
    data = bytearray(dds(w,h,image))
    count = 1
    while count < levels and (w>1 or h>1):
        nw,nh=max(1,w//2),max(1,h//2)
        pixels=bytearray(nw*nh*3)
        for y in range(nh):
            for x in range(nw):
                start=3*(y*nw+x)
                offsets=[3*(min(h-1,2*y+dy)*w+min(w-1,2*x+dx)) for dx,dy in ((0,0),(1,0),(0,1),(1,1))]
                for c in range(3):
                    pixels[start+c]=sum(image[offset+c] for offset in offsets)//4
        data.extend(pixels)
        w,h,image=nw,nh,pixels
        count+=1
    if count>1:
        struct.pack_into('<I',data,8,0x2100f)
        struct.pack_into('<I',data,28,count)
        struct.pack_into('<I',data,108,0x401008)
    return data
