# SPDX-License-Identifier: GPL-3.0-or-later
"""Recover the station contact and one-shot steam train from the installed mission."""
import re
import struct
from functools import lru_cache
from codename_eagle_script import event
from codename_eagle_terrain import _file


@lru_cache(None)
def train_route(game, number):
    directory=game.dirs[number]
    script=_file(directory,'train.scr')
    if script is None:
        return None
    # Other CE trains can be native AI. Only project this script's straight
    # line journey when its actual start, stop and contact chain agree.
    try:
        start=event(script,b'start')
        go=event(script,b'go')
        init=event(script,b'startup')
    except KeyError:
        return None
    source=_file(directory,'tstation.01')
    mainscr=_file(directory,'mainscr.scr')
    if not source or not mainscr:
        raise ValueError(f'No start trigger for {script}')
    touch = ['v0',1,'compare','equal',('unless',6),'return',0,'v1','REFGetPlayerInx',
        'v2','v1','compare','equal',('unless',21),'v0',1,'op5','mainscr',0,'StartTrain','REFCallScript','return']
    advance = ['v1','v2',0,0,'REFMoveProject','v1','v2',0,0,'REFSetSpeed','',0,'Go',0,'REFCallScript','return']
    if (event(source,b'touched') != touch
            or event(mainscr,b'starttrain')[-5:] != ['train',0,'start','REFCallScript','return']
            or go[-len(advance):] != advance):
        raise ValueError(f'Unsupported station contact or train update in {script}')
    speed_limit = go[5]
    # Speed is integrated before the two comparisons. A negative speed
    # calls the terminal event without moving the train again.
    if (go[:13] != ['v2','v2','v3','op3','op5',speed_limit,'v2','compare','less',('unless',13),'v2',speed_limit,'op5']
            or go[13:26] != ['v2',0,'compare','less',('unless',26),'v2',0,'op5','',0,'PatrolEnd','REFCallScript','return']):
        raise ValueError(f'Unsupported train speed control in {script}')
    distance=go.index('REFGetDistance')
    if (go[distance-3:distance+9]!=[-1,'v4','v5','REFGetDistance','v5',go[distance+2],'compare','less',('unless',57),'v3',go[distance+7],'op5']
            or start[9:16]!=['v3',start[10],'op5','',0,'Go','REFCallScript']
            or init[31:36]!=['v1','REFGetMyProjectInx','v2',0,'op5']):
        raise ValueError(f'Unsupported train acceleration or stop in {script}')
    if (go[26:40]!=['v9','v9',1,'compare','op5','v9',0,'compare','less',('unless',45),'v9',800,'op5',-1]
            or start[22:30]!=['v9',800,'op5','',0,'LoopFX',1,'REFCallScript']
            or init[-6:]!=['',0,'SteamFX',2,'REFCallScript','return']
            or event(script,b'steamfx')[-6:]!=['',0,'SteamFX',2,'REFCallScript','return']
            or event(script,b'patrolend')[6:9]!=[-1,'VLOCENG','REFStopFX']):
        raise ValueError(f'Unsupported train sound timing in {script}')
    stop=init.index('REFGetProjectNr')
    station,end_number=init[stop-3:stop-1]
    return ('tstation_01',f'{station}_{int(end_number):02}',speed_limit,start[10],go[distance+7],go[distance+2])


def write_train_route(game,number,level,files):
    route=train_route(game,number)
    if route is None:return
    trigger,station,*values=route
    placements={name.lower():pos for name,pos,*_ in level.placements}
    if trigger not in placements or station not in placements:
        raise ValueError('The scripted train requires both authored station platforms')
    target='cevehicle_strain'
    name='ceo_'+re.sub(r'_\d+$','',trigger)
    def string(value):
        text=value.encode();return struct.pack('<I',len(text))+text
    data=bytearray(b'CTRN'+struct.pack('<I',1)+string(target)+string(name)+
        struct.pack('<11f',*placements[trigger],*placements[station],level.scale,*values))
    for model in ('trainw','trainl'):
        data.extend(string('cet_'+model))
    script=_file(game.dirs[number],'train.scr')
    fx=_file(_file(game.root,'sounds'),'fx')
    for label in (b'steamfx', b'start', b'loopfx', b'go'):
        ops=event(script,label)
        call=ops.index('REFPlayFX')
        owner,sample,gain,reach,repeat=ops[call-5:call]
        if owner!=-1 or not re.fullmatch(r'\w+',sample) or repeat!=(label==b'loopfx') or min(reach,gain)<=0:
            raise ValueError(f'Unsupported train sound in {script}')
        wave='sound/ce_train_'+sample.lower()+'.wav'
        files[wave]=_file(fx,sample+'.wav').read_bytes()
        path='sounds/ce_train_'+label.decode()+'.ssc'
        patch=f'newPatch\nload @ROOT/{wave}\nvolume {gain:.8g}\n'
        if repeat:patch+='loop\n'
        # CE playback keeps the base recording rate. Voice +0x08 scales the
        # 8000-unit radius, and +0x10 sets the gain (0x484a60).
        radius=8000*level.scale*reach
        patch+=(f'minDistance {radius:.8g}\nBeginEffect\nControlDestination Volume\n'
                f'ControlSource Distance\nEnvelope Ramp\nParam 0\nParam {radius:.8g}\n'
                'Param 1\nParam -1\nParam 1\nParam 2\nEndEffect\n')
        files[path]=patch.encode('ascii')
        data.extend(string(path))
    files['openbf42/train.bin']=bytes(data)


def train_templates(game,number,level,files,resolve):
    from codename_eagle_scenery import model_files
    from import_codename_eagle import decimal
    out=[]
    def add(part,x,y,z,yaw=0):
        out.extend(['ObjectTemplate.addTemplate CET_'+part,'ObjectTemplate.setPosition '+decimal((x*level.scale,-y*level.scale,z*level.scale))])
        if yaw:out.append('ObjectTemplate.setRotation '+decimal((yaw,0,0)))
    for part in ('cwagon','edoor','trainfe','artifact','trainw','trainl','train'):
        result=model_files(game.mesh(number,part),level.scale,resolve,part,authored_sides=True,
                           collidable=part!='artifact',contact_mesh=game.collision_mesh(number,part))
        asset='ce/vehicles/assemblies/'+part
        files['standardmesh/'+asset+'.sm'],files['standardmesh/'+asset+'.rs']=result[:2]
        obj='CEVehicle_strain' if part=='train' else 'CET_'+part
        out.extend(['GeometryTemplate.create StandardMesh '+obj+'Mesh','GeometryTemplate.file '+asset,
                    'ObjectTemplate.create SimpleObject '+obj,'ObjectTemplate.geometry '+obj+'Mesh'])
        if result[4]:out.append('ObjectTemplate.hasCollisionPhysics 1')
        if part in ('trainw','trainl'):
            add('edoor',-6.5,-24.5,79.5,90)
            if part=='trainw':
                for x in (-19,19):add('trainfe',x,-7,-100)
        if part=='train':
            add('cwagon',0,0,-115)
            for i in range(9):add('trainw' if i<8 else 'trainl',0,9,-248-195*i)
            add('artifact',8,9-14,-248,90)
    return out
