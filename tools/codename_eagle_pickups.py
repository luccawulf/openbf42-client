# SPDX-License-Identifier: GPL-3.0-or-later
"""Read CE's compiled pickup events and emit a map-local contact description."""
import re
import struct
from dataclasses import dataclass
from functools import lru_cache

from codename_eagle_terrain import _file
from codename_eagle_script import event


@dataclass(frozen=True)
class Pickup:
    stat: int
    amount: int
    capacity: int
    sound: str
    volume: float
    text: str
    vehicle_sound: str = ""
    vehicle_volume: float = 0
    item_name: str = ""
    absorption: float = 0


@lru_cache(maxsize=128)
def read_pickup(path):
    # Match the actual branch targets as well as the native calls. A modified
    # script with another effect must not accidentally become a plain pickup.
    ops = event(path, b'hititem')
    startup = event(path, b'startup')
    flags = {tuple(startup[i-3:i]) for i,op in enumerate(startup) if op=='REFSetProjectVars'}
    required = {(-1, 8, 1), (-1, 3, 0), (-1, 4, 1), (-1, 5, 1)}
    if not required.issubset(flags):
        raise ValueError(f'Unsupported pickup startup in {path}')
    if ops[:5] != ['v2',2,'compare','equal',('unless', 6 if ops[5]=='return' else 10)]:
        raise ValueError(f'Unsupported pickup recipient branch in {path}')
    if ops[5] == 'return':
        if ops[6:18] != ['v3',0,'v0','REFReadPlayer',99,'v0','compare','less',('unless',16),'return','v3',0]:
            raise ValueError(f'Unsupported health pickup condition in {path}')
        amount, stat, cap = ops[18], 0, 100
        tail = 20
    else:
        stat, amount, cap = ops[6], ops[7], ops[15]
        if ops[5:29] != ['v1',stat,amount,'REFSetVehicleStat',('jump',28),
                'v3',stat,'v0','REFReadPlayer','v0',cap,'compare','equal',('unless',20),'return',
                'v3',stat,amount,'REFChangePlayer','v3',8,cap,'REFChangePlayer',-1] or stat != 1:
            raise ValueError(f'Unsupported bullet pickup condition in {path}')
        tail = 28
    if (ops[tail-1] != 'REFChangePlayer' or ops[tail:tail+4] != [-1,4,0,'REFSetProjectVars']
        or ops[tail+4:tail+9] not in ([-1,'REFRebirthItem',-1,0,'REFSetTTL'],
                                       [-1,0,'REFSetTTL',-1,'REFRebirthItem'])):
        raise ValueError(f'Unsupported pickup lifetime in {path}')
    f = tail+9
    if (ops[f:f+6] != ['v2',0,'compare','equal',('unless',len(ops)-1),0] or
        ops[f+10:f+11] != ['REFPlayFX'] or ops[f+9] != 0 or ops[-1]!='return'):
        raise ValueError(f'Unsupported pickup feedback in {path}')
    sound, volume = ops[f+6:f+8]
    text = ops[f+11:-1]
    if text and (len(text)!=2 or text[1]!='REFShowInfo'):
        raise ValueError(f'Unsupported pickup message in {path}')
    if not re.fullmatch(r'\w+',sound) or not (0 < volume <= 1 and 0 < amount <= cap):
        raise ValueError(f'Invalid pickup values in {path}')
    return Pickup(int(stat), int(amount), int(cap), sound.lower(), volume, text[0] if text else '')


def read_vehicle_supply(path):
    startup = event(path, b'startup')
    flags = {tuple(startup[i-3:i]) for i,op in enumerate(startup) if op=='REFSetProjectVars'}
    if not {(-1,3,0),(-1,4,1),(-1,5,1),(-1,8,1)}.issubset(flags):
        raise ValueError(f'Unsupported vehicle supply startup in {path}')
    hit = event(path, b'hititem')
    if hit[:2] == [-1, 'REFRebirthItem']:
        # Branch destinations in the script remain relative to the original event.
        start = 2
    else:
        start = 0
    def expect(actual, wanted):
        if actual != wanted:
            raise ValueError(f'Unsupported vehicle supply action in {path}')
    foot = hit[start+4][1]
    expect(hit[start:start+5], ['v2',2,'compare','equal',('unless',foot)])
    i = start+5
    stat, amount = hit[i+1], hit[i+12]
    expect(hit[i:i+14], ['v1',stat,'v0','REFReadVehicleStat','v0',1,'compare','equal',
                        ('unless',i+10),'return','v1',stat,amount,'REFSetVehicleStat'])
    i += 14
    use_sound, use_volume = '', 0
    if hit[i]=='v1':
        use_sound,use_volume=hit[i+1:i+3]
        expect(hit[i+4:i+6],[0,'REFPlayFX'])
        i+=6
    expect(hit[i:foot],[-1,4,0,'REFSetProjectVars',-1,0,'REFSetTTL','return'])
    name=hit[foot+1]
    expect(hit[foot:foot+13],['v3',name,'v0','REFPlayerHasItem','v0',1,'compare','equal',
                              ('unless',foot+10),'return','v3',-1,'REFAddItem'])
    i=foot+13
    expect(hit[i:i+9],[-1,4,0,'REFSetProjectVars','v2',0,'compare','equal',('unless',len(hit)-1)])
    target,sound,volume,_,zero,fx,message,show,ret=hit[i+9:]
    if target not in (0,'v1') or (zero,fx,show,ret)!=(0,'REFPlayFX','REFShowInfo','return'):
        raise ValueError(f'Invalid vehicle pickup feedback in {path}')
    use=event(path,b'itemactivated')
    end=len(use)-1
    expect(use[:33],['v4',-1,'compare','equal',('unless',6),'return','v5',1,'compare','equal',
        ('unless',end),'v4','v0','REFProIsVehicle','v0',1,'compare','equal',('unless',end),
        'v4',stat,'v0','REFReadVehicleStat','v0',1,'compare','equal',('unless',29),'return',
        'v4',stat,amount,'REFSetVehicleStat'])
    if use_sound:
        expect(use[33:39],['v4',use_sound,use_volume,hit[start+5+14+3],0,'REFPlayFX'])
    expect(use[39 if use_sound else 33:],[-1,4,0,'REFSetProjectVars',-1,0,'REFSetTTL','return'])
    if (stat not in (2,6) or amount<=0 or not amount.is_integer() or (stat==6 and amount!=1)
        or not re.fullmatch(r'\w+',name) or not re.fullmatch(r'\w+',sound) or not 0<volume<=1
        or (use_sound and (not re.fullmatch(r'\w+',use_sound) or not 0<use_volume<=1))):
        raise ValueError(f'Unknown vehicle resource in {path}')
    return Pickup(2 if stat==6 else 3,int(amount),1 if stat==6 else int(amount),
                  sound.lower(),volume,message,use_sound.lower(),use_volume,name.lower())


@lru_cache(maxsize=1024)
def pickup_for(game, number, stem):
    if stem in ('jacket1','jacket2'):
        path=_file(game.dirs[number],stem+'.scr') or _file(_file(game.root,'global'),stem+'.scr')
        ops=event(path,b'hititem')
        cap, fraction=ops[11],ops[28]
        if not (0<cap<=32767 and cap==int(cap) and 0<fraction<=1 and len(ops)==53
                and ops[:30]==['v2',2,'compare','equal',('unless',6),'return','v3',2,'v0','REFReadPlayer','v0',cap,
                    'compare','equal',('unless',16),'return',cap,'v0','compare','less',('unless',22),'return',
                    'v3',2,cap,'REFChangePlayer','v3',3,fraction,'REFChangePlayer']
                and ops[30:45]==[-1,4,0,'REFSetProjectVars',-1,'REFRebirthItem',-1,0,'REFSetTTL',
                    'v2',0,'compare','equal',('unless',52),0]
                and ops[48:50]==[0,'REFPlayFX'] and ops[51:]==['REFShowInfo','return']):
            raise ValueError(f'Unsupported armor grant in {path}')
        return Pickup(7,int(cap),int(cap),ops[45].lower(),ops[46],ops[50],absorption=fraction)
    if stem=='parachu':
        name=stem+'.scr'
        script=_file(game.dirs[number],name) or _file(_file(game.root,'global'),name)
        ops=event(script,b'hititem')
        if (len(ops)!=35 or ops[:29]!=['v2',2,'compare','equal',('unless',6),'return','v3',stem,'v0',
            'REFPlayerHasItem','v0',1,'compare','equal',('unless',16),'return','v3',-1,'REFAddItem',
            -1,4,0,'REFSetProjectVars','v2',0,'compare','equal',('unless',34),0]
            or ops[-3:]!=[0,'REFPlayFX','return']):
            raise ValueError(f'Unsupported parachute pickup action in {script}')
        return Pickup(6,1,1,ops[29].lower(),ops[30],'','oparaout',.7,stem)
    if stem not in ('amoclip','amopack','hpacksml','hpacklg','fueltank','repairk','toolbox'):
        from codename_eagle_weapon_pickups import read_weapon_pickup
        return read_weapon_pickup(game, number, stem)
    name = stem+'.scr'
    path = _file(game.dirs[number],name) or _file(_file(game.root,'global'),name)
    return read_vehicle_supply(path) if stem in ('fueltank','repairk','toolbox') else read_pickup(path)


def write_pickups(game, files, definitions):
    if not definitions:
        return
    def string(value):
        data = value.encode('utf8')
        return struct.pack('<I',len(data)) + data
    # CE 1.43 0x475f59..0x475f78. The hosted item rebirth queue uses
    # server seconds (default .data 0x4cf030 = 45) times 36.4 ticks/sec.
    data = bytearray(struct.pack('<4sIIf',b'PICK',3,len(definitions),45.))
    for key, p in sorted(definitions.items()):
        # Volumes can differ even when two items play the same recording.
        def recording(suffix, sound, volume):
            if not sound:
                return ''
            path = 'sounds/ce_pickup_'+key+suffix+'.ssc'
            wav = 'sound/ce_pickup_'+sound+'.wav'
            if wav not in files:
                files[wav] = _file(_file(_file(game.root,'sounds'),'fx'),sound+'.wav').read_bytes()
            files[path] = f'newPatch\nload @ROOT/{wav}\nvolume {volume:.8g}\n'.encode('ascii')
            return path
        sound = recording('',p.sound,p.volume)
        use = recording('_use',p.vehicle_sound,p.vehicle_volume)
        data.extend(string('ceo_'+key)+struct.pack('<III',p.stat,p.amount,p.capacity)+string(sound)+string(p.text)
                    +string(use)+string(p.item_name))
        if p.stat==7:
            data.extend(struct.pack('<f',p.absorption))
    files['openbf42/pickups.bin'] = bytes(data)
