# SPDX-License-Identifier: GPL-3.0-or-later
"""Read the damage effects configured by the CE 1.43 project update callbacks."""
import struct
from codename_eagle_vehicle_audio import _image

# Addresses of the first PUSH for each direct call to 433d00 or 433b40.
# The latter uses a larger, independently configured set of ship/airship outlets.
ROOTS = {
    0: (0x40db81,), 57: (0x40db81,), 40: (0x40e591,0x40e5b0), 58: (0x40e591,0x40e5b0),
    48:(0x403980,),49:(0x403980,),41:(0x4076f0,),54:(0x40faf0,),
    60: (0x409770,), 1: (0x404536,),31:(0x404536,),8:(0x4205ea,),45:(0x40bd19,),
    2: (0x41a181,),30:(0x41a181,),39:(0x41b9b1,),21:(0x421a41,),
}
LARGE = {
    25:(0x422ec1,0x422ef4,0x422f24),53:(0x422ec1,0x422ef4,0x422f24),
    47:(0x41c8e0,),28:(0x402581,0x4025b1,0x4025e1),
    51:(0x402581,0x4025b1,0x4025e1),52:(0x402581,0x4025b1,0x4025e1),
}


def write_hull_smoke(files,root,name,controller):
    large=controller in LARGE
    calls=(LARGE if large else ROOTS).get(controller,())
    if not calls:
        return
    image,offset=_image(root)
    rows=[]
    for addr in calls:
        cursor=offset(addr)
        values=[]
        while len(values)<(6 if large else 3):
            op=image[cursor]
            if op==0x68:
                values.append(struct.unpack_from('<f',image,cursor+1)[0]);cursor+=5
            elif image[cursor:cursor+2]==b'\x6a\x00':
                values.append(0.0);cursor+=2
            else:
                raise ValueError(f'Unrecognized CE damage-emitter operands at {addr:#x} for {name}')
        x,y,z,*settings=reversed(values)
        life,radius,growth=settings if large else (36.4,5.,1.04)
        rows.append(f'{name} {x*.1:.7g} {-y*.1:.7g} {z*.1:.7g} {int(life)} {radius*.1:.7g} {growth:.8g} {int(large)}')
    key='openbf42/cehullemissions.con'
    files[key]=files.get(key,b'')+('\n'.join(rows)+'\n').encode('ascii')
