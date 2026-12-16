# SPDX-License-Identifier: GPL-3.0-or-later
"""Recover CTF flags and their two base triggers from the installed map."""
import re
import struct

from codename_eagle_script import event
from codename_eagle_scenery import instance_pose, model_files, texture_writer
from codename_eagle_terrain import _file
from import_codename_eagle import decimal


def dialogue_files(game):
    names=('sbrhas','srbhas','sbrlost','srblost','sbrcaptu','srbcaptu')
    catalog=_file(game.root,'dialogue.dat').read_text(encoding='latin1')
    clips=_file(_file(game.root,'sounds'),'dialogue')
    files={};lines=[]
    # 4735ef..473640 reads frag, score and minute limits before the map rotation field.
    saved=_file(game.root,'servinfo.dat')
    if saved:
        data=saved.read_bytes()
        if len(data)<16: raise ValueError('Truncated Codename Eagle servinfo.dat')
        frags,score,minutes,_=struct.unpack_from('<4i',data)
        files['menu/ce/server-limits.txt']=f'{max(0,frags)} {max(0,score)} {max(0,minutes)}'.encode('ascii')
    for name in names:
        match=re.search(r'(?im)^Filename:\s*'+name+r'\s*\nEng:\s*"([^"\n]+)"',catalog)
        if not match: raise ValueError(f'Missing flag dialogue {name}')
        source=_file(clips,name+'.wav')
        if not source: raise ValueError(f'Missing recorded flag dialogue {name}')
        path='sound/ce/ctf/'+name
        files[path+'.wav']=source.read_bytes()
        files[path+'.ssc']=f'newPatch\nload @ROOT/{path}.wav\nvolume 1\n'.encode()
        lines.append(name+' '+match[1])
    files['menu/ce/ctf-dialogue.txt']=('\n'.join(lines)+'\n').encode('latin1')
    return files


def add_ctf(game, number, level, files):
    bases = {name.lower(): (position, (right, up, forward))
             for name, position, forward, up, right in level.placements
             if name.lower() in ('flagbase_1', 'flagbase_2')}
    if not bases:
        return
    if len(bases)!=2:
        raise ValueError(f'Incomplete flag bases in CE level {number}')
    global_dir = _file(game.root,'global')
    def script(name):
        return _file(game.dirs[number],name) or _file(global_dir,name)
    texture = texture_writer(game,number,files)
    definitions,placements,profile = [],[],[]
    map_icons = []
    markers = _file(game.dirs[number], 'mobjs.dat')
    marker_types = dict(re.findall(r'(?im)^Name:([^\r\n]+)\s+Type:([^\r\n]+)', markers.read_text(encoding='latin1').lower())) if markers else {}
    from codename_eagle_vehicle_audio import _image
    exe, offset = _image(game.root)
    # 446797..446857 maps the authored Type field to its MAPMARK sprite.
    marker_ids = {'bombthis': 14, 'team1flag': 19, 'team2flag': 20}
    for index in (1,2):
        base = script('flagbase.'+str(index))
        create = event(base,b'createflag')
        flag = create[1]
        if create != ['v0',flag,0,'REFGetProject',-1,'v0',0,0,0,'REFAlignProject','return']:
            raise ValueError(f'Unknown base flag creation in {base}')
        flag_script=script(flag+'.scr')
        take,home=event(flag_script,b'hititem'),event(base,b'touched')
        if (take[0:6]!=['v2',2,'compare','equal',('unless',6),'return'] or
                take[8]!='REFIsTeamA' or take[18:22]!=['REFSetScore','v3',-1,'REFAddItem'] or
                'REFFindWorldProject' not in home or 'REFSetTTL' not in home):
            raise ValueError(f'Unsupported CTF objective script for {flag}')
        # CE Team A is blue (native team 2). A player on the flag's own
        # team returns from HitItem before receiving it.
        team=2 if take[10]==1 else 1
        gain=home.index('REFSetScore')
        if home[gain-3:gain-1]!=['v1',0] or take[15:17]!=['v3',0]:
            raise ValueError(f'Unsupported CTF scoring for {flag}')
        position,axes=bases['flagbase_'+str(index)]
        pose=instance_pose(axes)
        if not pose: raise ValueError(f'Unrepresentable CTF base transform in {number}')
        yaw,scale=pose
        for moving, project in ((0,'flagbase.'+str(index)),(1,flag)):
            marker_id=marker_ids.get(marker_types.get(project.lower()))
            if marker_id:
                sprite=struct.unpack_from('<8f',exe,offset(0x4c2d50+marker_id*32))
                map_icons.append(' '.join(map(str,(team,moving,*sprite))))
        startup=event(flag_script,b'startup')
        replacement={}
        for n,op in enumerate(startup):
            if op=='REFReplaceTextures': replacement[startup[n-2]]=startup[n-1]
        mesh=game.mesh(number,flag)
        from codename_eagle_soldier import morph_frames
        from codename_eagle_scenery import smooth_normals
        anim=startup.index('REFAddAnimation')
        path,first,last,loop,seconds=startup[anim-5:anim]
        if int(loop)!=1 or not 0 < seconds <= 60:
            raise ValueError(f'Unsupported flag clip {path}')
        source=path.replace(chr(92),'/').split('/')[-1].rsplit('.',1)[0]
        poses=morph_frames(game,source,len(mesh.vertices))
        def local(points):
            return [(x*level.scale,-y*level.scale,z*level.scale) for x,y,z in points]
        wave=bytearray(struct.pack('<IIf',len(mesh.vertices),int(last-first)+1,seconds))
        for point in local(mesh.vertices): wave.extend(struct.pack('<3f',*point))
        for frame in range(int(first),int(last)+1):
            vertices=local(poses[frame][0])
            normals=smooth_normals(vertices,mesh.faces,reverse=True)
            for point,normal in zip(vertices,normals):
                wave.extend(struct.pack('<6f',*point,*normal))
        files[f'openbf42/ce-ctf-wave-{team}']=bytes(wave)
        name='ctf_'+flag
        sm,rs,_,_,_=model_files(mesh,level.scale,
            lambda n,c,m:texture(replacement.get(n,n),c,m),name,collidable=False)
        files['standardmesh/ce/'+name+'.sm']=sm
        files['standardmesh/ce/'+name+'.rs']=rs
        definitions.extend([f'GeometryTemplate.create StandardMesh CEG_{name}',
            f'GeometryTemplate.file ce/{name}',f'ObjectTemplate.create SimpleObject CEO_{name}',
            f'ObjectTemplate.geometry CEG_{name}'])
        placements.extend([f'Object.create CEO_{name}',f'Object.absolutePosition {decimal(position)}',
            f'Object.rotation {decimal(yaw)}',f'Object.geometry.scale {decimal(scale)}'])
        # Local coordinates use the same axis conversion and geometric scale as model_files.
        base_vertices=game.mesh(number,'flagbase').vertices
        corners=[(x*level.scale,-y*level.scale,z*level.scale) for x,y,z in base_vertices]
        low,high=([op(v[i] for v in corners) for i in range(3)] for op in (min,max))
        profile.append(f'ceo_{name} {team} {int(take[17])} {int(home[gain-1])} '+
                       ' '.join(str(v) for v in [*low,*high]))
    if map_icons: files['openbf42/ce-ctf-map']=('\n'.join(map_icons)+'\n').encode('ascii')
    files['openbf42/ce-ctf']=('\n'.join(profile)+'\n').encode()
    files['StaticObjects.con']+=('\n'.join(placements)+'\n').encode()
    files['Objects/CEScenery.con']+=('\n'.join(definitions)+'\n').encode()
    # The BF host supplies shared actors and collision. CE's flag scripts and
    # scoring run separately when the user selects the CTF mode.
    files['GameTypes/CTF.con']=files['GameTypes/Conquest.con']

