# SPDX-License-Identifier: GPL-3.0-or-later
"""Preserve a CE landscape's original faces for rendering and terrain queries."""
import math
import re
import struct
from collections import defaultdict
from functools import lru_cache
from itertools import product
from pathlib import Path


class SourceLand:
    def __init__(self, level, mesh, water_faces):
        self.points = [level.point(v) for v in mesh.vertices]
        self.mesh = mesh
        self.bins = defaultdict(list)
        self.cell = level.world_size / 128
        for face_id, face in enumerate(mesh.faces):
            for i in range(1, len(face.vertices)-1):
                corners = (0, i, i+1)
                a,b,c = [self.points[face.vertices[j]] for j in corners]
                dx,bz,cx,cz = b[0]-a[0],b[2]-a[2],c[0]-a[0],c[2]-a[2]
                determinant = dx*cz-cx*bz
                if abs(determinant) < 1e-12:
                    continue
                tri = (a, b[1]-a[1], c[1]-a[1], cz/determinant, -cx/determinant,
                       -bz/determinant, dx/determinant, face_id in water_faces)
                for iz in range(self.bin(min(a[2],b[2],c[2])), self.bin(max(a[2],b[2],c[2]))+1):
                    for ix in range(self.bin(min(a[0],b[0],c[0])), self.bin(max(a[0],b[0],c[0]))+1):
                        self.bins[ix,iz].append(tri)

    def bin(self, value):
        return math.floor(value/self.cell)

    def sample(self, x, z, include_water=False, only_water=False):
        hit = None
        for a,dy,ey,ux,uz,vx,vz,water in self.bins.get((self.bin(x),self.bin(z)), ()):
            if (water and not include_water) or (only_water and not water):
                continue
            rx, rz = x-a[0], z-a[2]
            u, v = ux*rx+uz*rz, vx*rx+vz*rz
            if u < -1.e-7 or v < -1.e-7 or u+v > 1.0000001:
                continue
            y = a[1]+u*dy+v*ey
            if hit is None or y > hit[0]:
                hit = (y,water)
        return hit

    def height(self, x, z):
        hit = self.sample(x,z)
        return hit[0] if hit else None


@lru_cache(maxsize=512)
def script_alignment(path):
    """Follow literal startup/self-event calls to REFAlignToLand in rigid prop scripts."""
    data = path.read_bytes()
    if b'REFAlignToLand\0' not in data:
        return None
    variables, count = struct.unpack_from('<II',data)
    if variables or count > 4096:
        raise ValueError(f'Unknown ground-alignment script layout in {path.name}')
    ends = 8+40*count
    entries = {name.partition(b'\0')[0].lower():start for name,start in
               struct.iter_unpack('<12s20xI4x',data[8:ends])}
    total, = struct.unpack_from('<I',data,ends)
    pos = ends+4
    ops = []
    for _ in range(total):
        kind,length = struct.unpack_from('<BH',data,pos)
        pos += 3
        if length > len(data)-pos:
            raise ValueError(f'Truncated event in {path.name}')
        ops.append((kind,data[pos:pos+length]))
        pos += length
    pending,visited = [b'startup'],set()
    offsets = sorted(set(entries.values())|{total})
    while pending:
        event=pending.pop()
        if event not in entries or event in visited:
            continue
        visited.add(event)
        start=entries[event]
        stop=next(i for i in offsets if i>start)
        for i in range(start,stop):
            if ops[i]==(16,b'REFAlignToLand\0') and i>start and ops[i-1][0]==7:
                return struct.unpack('<f',ops[i-1][1])[0]
            if (ops[i]==(16,b'REFCallScript\0') and i>=start+4 and ops[i-4]==(8,b'\0')
                    and ops[i-2][0]==8):
                pending.append(ops[i-2][1].partition(b'\0')[0].lower())
    return None


def align_placements(game, number, level):
    from codename_eagle_terrain import _file
    # Script banks are searched level first, then GLOBAL, like the object banks.
    files={}
    for directory in (_file(game.root,'global'), game.dirs[number]):
        files.update({p.stem.lower():p for p in directory.iterdir() if p.suffix.lower()=='.scr'})
    from codename_eagle_scenery import EXCLUDED_ACTORS, VEGETATION
    @lru_cache(None)
    def model(stem):
        try:
            return game.mesh(number,stem)
        except KeyError:
            return None
    def transformed(v,pos,forward,up,right):
        x,y,z=v
        return tuple(pos[i]+level.scale*(x*right[i]-y*up[i]+z*forward[i]) for i in range(3))
    # Imported rigid plants without an align event can already hang in the
    # source placements. Keep those on bridges, buildings or other scenery.
    supports=defaultdict(list)
    for name,pos,forward,up,right in level.placements:
        stem=re.sub(r'_\d+$','',name)
        if VEGETATION.match(stem) or stem in EXCLUDED_ACTORS or stem in level.landscape_names:
            continue
        mesh=model(stem)
        if not mesh or not mesh.vertices:
            continue
        corners=(transformed(v,pos,forward,up,right) for v in product(*[(min(axis),max(axis)) for axis in zip(*mesh.vertices)]))
        xmin,ymin,zmin=(float('inf'),)*3
        xmax,ymax,zmax=(-float('inf'),)*3
        for x,y,z in corners:
            xmin,ymin,zmin=min(xmin,x),min(ymin,y),min(zmin,z)
            xmax,ymax,zmax=max(xmax,x),max(ymax,y),max(zmax,z)
        box=(xmin,xmax,ymin,ymax,zmin,zmax)
        for iz in range(level.source_land.bin(zmin),level.source_land.bin(zmax)+1):
            for ix in range(level.source_land.bin(xmin),level.source_land.bin(xmax)+1):
                supports[ix,iz].append(box)
    for name,pos,forward,up,right in level.placements:
        stem=re.sub(r'_\d+$','',name)
        path=files.get(stem)
        # The world loader consumes these records directly as positions before
        # instantiating any actors; they never receive a script alignment event.
        if re.split(r'[._]',name,maxsplit=1)[0] in ('teamapos','teambpos','redstart'):
            yield name,pos,forward,up,right
            continue
        offset=script_alignment(path) if path else None
        if offset is not None:
            hit=level.source_land.sample(pos[0],pos[2],include_water=True)
            # REFAlignToLand is called with the water override off. It preserves
            # the placement if GetLandFace selected a water face.
            if hit and not hit[1]:
                pos=(pos[0],hit[0]-offset*level.scale,pos[2])
        elif VEGETATION.match(stem) and (mesh:=model(stem)) and mesh.vertices:
            # A repair for the exploration mod. Preserve X/Z, tilt and scale.
            # Lower only a wholly unsupported plant on dry source geometry.
            gaps=[]
            for vertex in mesh.vertices:
                x,y,z=transformed(vertex,pos,forward,up,right)
                hit=level.source_land.sample(x,z,include_water=True)
                if not hit or hit[1] or y<=hit[0]+.001:
                    break
                if any(xmin<=x<=xmax and zmin<=z<=zmax and ymax>=hit[0] and ymin<=y
                       for xmin,xmax,ymin,ymax,zmin,zmax in supports.get((level.source_land.bin(x),level.source_land.bin(z)),())):
                    break
                gaps.append(y-hit[0])
            else:
                pos=(pos[0],pos[1]-min(gaps),pos[2])
        yield name,pos,forward,up,right


def landscape_files(game, number, level):
    from codename_eagle_lighting import landscape_colors, detail_dds
    from import_codename_eagle import dds
    source=level.source_land
    mesh=source.mesh
    colors=landscape_colors(level,mesh)
    materials=defaultdict(bytearray)
    for index,face in enumerate(mesh.faces):
        if index in level.water_faces:
            continue
        for i in range(1,len(face.vertices)-1):
            material=materials[face.texture, level.detail_layers.get((face.material>>5)&7)]
            for k in (0,i,i+1):
                uv=face.uv[k] if face.uv else (0.,0.)
                rgb=[min(255,max(0,round(c*255))) for c in colors[index][k]]
                material.extend(struct.pack('<I2f4B',face.vertices[k],*uv,*rgb,255))
    blob=bytearray(struct.pack('<4sII',b'OLM2',len(source.points),len(materials)))
    for p in source.points:
        blob.extend(struct.pack('<3f',*p))
    files={}
    def put_path(path):
        encoded=path.encode('ascii')
        blob.extend(struct.pack('<I',len(encoded))+encoded)
    for (name,detail),rows in materials.items():
        path=''
        if name:
            path='texture/ce_land/'+Path(name).stem+'.dds'
            if path not in files:
                w,h,pixels=game.texture(number,name)
                files[path]=dds(w,h,pixels)
        put_path(path)
        detail_path,repeat='',0.
        if detail:
            image,repeat,levels=detail
            detail_path=f'texture/ce_detail/{Path(image).stem}_{levels}.dds'
            if detail_path not in files:
                files[detail_path]=detail_dds(game,number,image,levels,dds)
        put_path(detail_path)
        blob.extend(struct.pack('<fI',repeat,len(rows)//48)+rows)
    files['openbf42/landscape.bin']=blob
    return files
