# SPDX-License-Identifier: GPL-3.0-or-later
"""Import the shared CE multiplayer aircraft gunner (original controller 59)."""
from codename_eagle_scenery import model_files, texture_writer
from codename_eagle_tables import vehicle_table
from codename_eagle_vehicle_weapons import add_weapon
from import_codename_eagle import decimal


def add_air_gunner(game, number, level, files, script, aircraft, controller):
    # 44db20 places the gunner controller, then 40fd80 offsets its root
    # nine units aft. Its second turret ring turns 180 degrees after linking
    # the holder and its twin barrels.
    if controller not in (40, 58, 60):
        return
    gunner = aircraft+'Gunner'
    origin = (0, -6, 26.5-9) if controller == 60 else (0, -10, -9)
    scale = level.scale
    def attach(child, ce_position):
        x,y,z = ce_position
        script.extend([f'ObjectTemplate.addTemplate {child}',
                       f'ObjectTemplate.setPosition {decimal((x*scale,-y*scale,z*scale))}'])

    resolve = texture_writer(game, number, files)
    for model in ('bptur','car2can'):
        path = 'ce/airgunner/'+model
        obj = model_files(game.mesh(number,model),scale,resolve,model,authored_sides=True,
                          contact_mesh=game.collision_mesh(number,model))
        if not obj:
            raise ValueError(f'Missing CE aircraft gunner model {model}')
        files['standardmesh/'+path+'.sm'], files['standardmesh/'+path+'.rs'] = obj[:2]
        script += [f'GeometryTemplate.create StandardMesh {gunner}_{model}', f'GeometryTemplate.file {path}']
    for part in ('LeftBarrel', 'RightBarrel'):
        script += [f'ObjectTemplate.create SimpleObject {gunner}{part}', f'ObjectTemplate.geometry {gunner}_car2can']
    script += [f'ObjectTemplate.create Camera {gunner}Camera',
               f'ObjectTemplate.create EntryPoint {gunner}Entry','ObjectTemplate.setEntryRadius 6',
               f'ObjectTemplate.create SimpleObject {gunner}Holder']
    # Draw flag 2 is cleared on the fixed ring and the barrel holder. Both
    # retain their local frames for the camera, entry, and moving gun parts.
    attach(gunner+'Camera',(0,1.5,1))
    # 40fb00/40fb40 replace the construction offsets on the first update.
    attach(gunner+'LeftBarrel',(-1,0,5))
    attach(gunner+'RightBarrel',(1,0,5))
    script += [f'ObjectTemplate.create SimpleObject {gunner}Turret',f'ObjectTemplate.geometry {gunner}_bptur']
    attach(gunner+'Holder',(0,0,0))
    health = vehicle_table(game.root)['my_planegun'].max_armor
    script += [f'ObjectTemplate.create PlayerControlObject {gunner}', 'ObjectTemplate.hasArmor 1',
               f'ObjectTemplate.hitpoints {health}', f'ObjectTemplate.maxhitpoints {health}',
               # The type-59 seat steers the ring with the ordinary look axes.
               'ObjectTemplate.setVehicleCategory VCLand', 'ObjectTemplate.setPrimaryAmmoBar ABNone',
               'ObjectTemplate.setCrossHairType CHTNone']
    attach(gunner+'Turret',(0,13,-1))
    script.append('ObjectTemplate.setRotation 180/0/0')
    attach(gunner+'Entry',(0,1.5,1))
    add_weapon(game,number,level,files,script,gunner,'planegun','car2can')
    script.append(f'ObjectTemplate.active {aircraft}')
    attach(gunner,origin)
