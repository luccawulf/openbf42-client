# SPDX-License-Identifier: GPL-3.0-or-later
"""Resolve a CE level's original HUD and paper map from the owner's texture banks."""
import math
import struct

from codename_eagle_script import event
from codename_eagle_terrain import _file


def chat_font(game, dds):
    # 43d170 selects an 8x8 sheet with bits 3 and 7 of the character.
    # Join the four common sheets in code-point order for one HUD binding.
    pixels = bytearray(256*256*4)
    for i in range(4):
        name = f'font_{i+1}.tga'
        bank = next(bank for bank in game.common_images if name in bank.entries)
        w,h,rgba = game._load_image(bank,name)
        if (w,h)!=(128,128):
            raise ValueError(f'Unexpected CE glyph sheet size for {name}')
        for y in range(h):
            dst = 4*((y+(i//2)*128)*256+(i%2)*128)
            src = 4*(h-1-y)*w
            pixels[dst:dst+w*4] = rgba[src:src+w*4]
    return dds(256,256,pixels,4)


def hud_files(game, number, level, dds):
    startup = event(_file(game.dirs[number], 'mainscr.scr'), b'startup')
    # CE 1.43 446c70: explicit map replacement wins. User maps in this
    # interval use map333 tiles when the script doesn't choose another set.
    texture_id = 333 if 132 < number < 248 else number
    for i, op in enumerate(startup):
        if op == 'REFUseMapNumber':
            value = startup[i - 1]
            if i == 0 or not isinstance(value, float) or not value.is_integer():
                raise ValueError(f'Invalid map override in CE level {number}')
            texture_id = int(value)
    matrix = struct.unpack('<9f', _file(game.dirs[number], 'mapmtx.dat').read_bytes())
    if not all(math.isfinite(v) for v in matrix) or level.scale <= 0:
        raise ValueError(f'Invalid map transform in CE level {number}')
    sx, _, sz = level.origin
    # Compose the map matrix with the inverse of Terrain.point once. The
    # renderer can now use the pose of an actor or its occupied vehicle.
    rows = []
    for a,b,c in (matrix[:3], matrix[3:6]):
        rows.extend((a/level.scale, b/level.scale, a*sx + b*sz + c))
    prefix = 'openbf42/ce-hud/'
    files = {prefix+'map-v1': struct.pack('<6f', *rows)}
    item_cells = []
    # The item selector resolves each project script's REFSetItemTextureNr.
    for stem in ('fueltank','repairk','toolbox','parachu'):
        script = _file(game.dirs[number],stem+'.scr') or _file(_file(game.root,'global'),stem+'.scr')
        if script:
            code = event(script,b'startup')
            for i,op in enumerate(code):
                if op != 'REFSetItemTextureNr':
                    continue
                if i<2 or code[i-2] != -1 or not isinstance(code[i-1],float) or not code[i-1].is_integer() or not 0 <= code[i-1] < 32:
                    raise ValueError(f'Invalid item texture in {script}')
                item_cells.append(f'{stem} {int(code[i-1])}')
    files[prefix+'items'] = ('\n'.join(item_cells)+'\n').encode()
    textures = [(f'map{n}', f'map{texture_id}{n}') for n in range(4)]
    textures += [(name,name) for name in ('mapmark','interfc1','interfc2','target')]
    for dest,source in textures:
        w,h,rgba = game.texture_rgba(number,source)
        # CE binds UV (0,0) to the first scanline of its bottom-origin TGA.
        # The terrain importer provides normalized top-origin RGBA instead.
        row = 4*w
        data = b''.join(rgba[y*row:(y+1)*row] for y in reversed(range(h)))
        if dest == 'target':
            # Additive reticle in 4380b0: pure black contributes no light.
            data = bytearray(data)
            for off in range(0,len(data),4):
                if data[off:off+3] == b'\0\0\0':
                    data[off+3] = 0
        files[prefix+dest+'.dds'] = dds(w,h,data,4)
    return files
