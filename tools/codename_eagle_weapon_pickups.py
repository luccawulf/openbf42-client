# SPDX-License-Identifier: GPL-3.0-or-later
"""Original CE handheld inventory and the resource grants in HitItem handlers."""
from codename_eagle_script import event
from codename_eagle_terrain import _file

# Slots belong to OpenBF42's equipment controls. The source project name,
# weapon-table index and player resource remain independent.
# project: slot, soldier animation binding, skeleton, hand bone, HUD icon.
HANDHELDS = {
    'knife': (10,'KnifeAllies','KnifeAllies','Base','alliesknife'),
    'grenade': (1,'GrenadeAxis','GrenadeAxis','Base','grenadeaxis'),
    'gun': (2,'Colt','Colt','Colt','colt'),
    'rifle1': (3,'No4','No4','No4','no4'),
    'kpist': (4,'Thompson','Thompson','Thompson','thompson'),
    'snipegun': (5,'K98Sniper','K98','K98','m98_scope'),
    'bazooka': (6,'Bazooka','Bazooka','Bazooka','bazooka'),
    'flamew': (7,'Bar1918','Bar1918','Bar1918','bar1918'),
    'gasw': (8,'Mp40','Mp40','Mp40','mp40'),
    'detonat': (9,'ExpPack','ExpPack','base','demokit'),
}

def read_weapon_pickup(game,number,stem):
    from codename_eagle_pickups import Pickup
    if stem not in HANDHELDS and stem not in ('rockets','gasamo'):
        return None
    path=_file(game.dirs[number],stem+'.scr') or _file(_file(game.root,'global'),stem+'.scr')
    if not path:
        return None
    ops=event(path,b'hititem')
    if stem == 'knife':
        if ops[:15] != ['v3', 2, 'compare', 'equal', ('unless', 6), 'return', -1, 'REFRebirthItem',
                        'v4', -1, 'REFAddItem', -1, 4, 0, 'REFSetProjectVars'] or ops[15:21] != [
                        'v3',0,'compare','equal',('unless',28),0] or ops[24:] != [0,'REFPlayFX','Picked up knife','REFShowInfo','return']:
            raise ValueError(f'Unsupported knife pickup in {path}')
        return Pickup(26,0,0,ops[21].lower(),ops[22],ops[26])
    if stem in HANDHELDS:
        if len(ops)<43 or ops[:7]!=['v2',2,'compare','equal',('unless',6),'return','v3']:
            raise ValueError(f'Unsupported handheld recipient in {path}')
        stat,cap,amount=ops[14],ops[18],ops[25]
        if ops[8:31]!=['v0','REFPlayerHasItem','v3',-1,'REFAddItem','v3',stat,'v0','REFReadPlayer','v0',cap,
                        'compare','equal',('unless',23),'return','v3',stat,amount,'REFChangePlayer','v3',
                        {1:8,5:9,4:10}[stat],cap,'REFChangePlayer']:
            raise ValueError(f'Unsupported weapon grant in {path}')
        resource=16+HANDHELDS[stem][0]
        tail=31
    else:
        stat,amount=ops[6:8]
        if ops[:10]!=['v2',2,'compare','equal',('unless',10),'v1',stat,amount,'REFSetVehicleStat',('jump',28)]:
            raise ValueError(f'Unsupported ammunition recipient in {path}')
        cap=ops[15] if stat==5 else ops[14]
        test=['v0',cap,'compare','equal'] if stat==5 else [cap,'v0','compare','less']
        if ops[10:31]!=['v3',stat,'v0','REFReadPlayer',*test,('unless',20),'return',
                        'v3',stat,amount,'REFChangePlayer','v3',{5:9,4:10}[stat],cap,
                        'REFChangePlayer',-1,0,'REFSetTTL']:
            raise ValueError(f'Unsupported ammunition grant in {path}')
        resource={5:4,4:5}[stat]
        tail=31
    if ops[tail:tail+6]!=['v2',0,'compare','equal',('unless',len(ops)-1),0] or ops[tail+9:]!=[0,'REFPlayFX','return']:
        raise ValueError(f'Unsupported ammunition feedback in {path}')
    if not amount.is_integer() or not cap.is_integer() or not 0<amount<=cap:
        raise ValueError(f'Invalid ammunition quantities in {path}')
    return Pickup(resource,int(amount),int(cap),ops[tail+6].lower(),ops[tail+7],'')
