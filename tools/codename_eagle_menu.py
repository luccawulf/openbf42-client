# SPDX-License-Identifier: GPL-3.0-or-later
from codename_eagle_terrain import Bank, _file, _image


def front_files(game, dds):
    source=Bank(_file(_file(game.root,'menu'),'menupics.dat'),False)
    files={}
    for name in ('m_main','mp_main','hg_main','sp_main','hg_ctf','hg_dm','hg_team'):
        w,h,pixels=_image(source,name+'.tga')
        row=w*4
        image=b''.join(pixels[y*row:(y+1)*row] for y in reversed(range(h)))
        files['menu/ce/front/'+name+'.dds']=dds(w,h,image,4)
    # The two rows of three square source textures contain a 640x480 image.
    w,h=640,480;pixels=bytearray(w*h*4)
    for i in range(6):
        key=f'load{i}.tga'
        bank=next(bank for bank in game.common_images if key in bank.entries)
        sw,sh,src=_image(bank,key)
        if (sw,sh)!=(256,256): raise ValueError('Unsupported CE loading texture size')
        x,y=i%3*sw,i//3*sh
        width=min(w-x,sw)
        for j in range(min(h-y,sh)):
            a=((y+j)*w+x)*4;b=(sh-1-j)*sw*4
            pixels[a:a+width*4]=src[b:b+width*4]
    files['menu/ce/front/loading.dds']=dds(w,h,pixels,4)
    return files
