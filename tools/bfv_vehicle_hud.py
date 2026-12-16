# SPDX-License-Identifier: GPL-3.0-or-later
"""Import the BFV vehicle instrument panels and pilot attitude display."""
import json
import struct
from pathlib import Path


def numbered_seats(menu):
    # BfOccupiedVehicleNode in BFV builds "menu/hud/p" + ordinal + ".tga"
    # at 0x563880. Its draw switch (0x563b46) tints the numeral according to
    # the live occupancy state. BF42 emits the same states but uses dots.
    def record(kind, data, binding=''):
        if binding and binding not in menu.names:
            menu.names.append(binding)
        name = menu.names.index(binding) if binding else 0
        return struct.pack('<IHH', 8+len(data), name, menu.names.index('dice::meme::'+kind)) + data

    panel = menu.outer_panel('Vehicle/VehicleIcon')
    lo, hi = menu.after_next(panel), panel + menu.records[panel][0]
    seats = [(p, size) for p, (size, _, kind) in menu.records.items()
             if kind == 'BfOccupiedVehicleNode' and lo <= p < hi]
    null = struct.pack('<IHH', 8, 0, 0)
    for p, size in reversed(seats):
        fields = menu.after_next(p)
        ordinal, = struct.unpack_from('<I', menu.data, fields)
        picture_name = f'menu/hud/p{ordinal+1}.tga'.encode('ascii')
        picture = record('PictureNode', null + bytes([len(picture_name)]) + picture_name)
        binding = f'Occupied/OccupiedData/{ordinal}'
        state = record('IntData', bytes(4), binding)
        # Retain original occupied-seat metadata for the BF42 equipment
        # subtree lookup. The BFV row supplies the entire picture itself.
        tree = record('CullNode', bytes(menu.data[p:p+size]) + record('BoolData', b'\0'))
        for value, rgba in [(1, (.0667, 166/255, 82/255, 1)), (2, (.0667, 166/255, 82/255, .5)),
                            (3, (150/255, 61/255, 46/255, 1)), (4, (150/255, 61/255, 46/255, 1))]:
            painted = record('EffectNode', picture + record('ColorEffect', struct.pack('<4f', *rgba)))
            condition = record('EqualData', state + record('IntData', struct.pack('<i', value)))
            tree = record('SplitNode', tree + record('CullNode', painted + condition))
        menu.replace(p, p+size, tree)


def vehicle_hud(target, donor):
    # Both menus bind the vehicle silhouette to the current PCO. BFV's
    # VariablePictureNode holds the string and two null optional records.
    # The native health panel looks for a BfVariablePictureNode with a
    # redraw binding. Keep the BF42 node, populated by the same live string.
    def silhouette(menu):
        picture, = (p for p, (_, name, _) in menu.records.items() if name == 'Vehicle/VehicleIcon')
        return next(p for p, (size, _, kind) in reversed(menu.records.items())
                    if kind in ('VariablePictureNode', 'BfVariablePictureNode')
                    and menu.after_next(p) == picture and picture < p+size)
    original = silhouette(target)
    end = original + target.records[original][0]
    picture = target.after_next(original)
    redraw = bytes(target.data[picture+target.records[picture][0]:end])
    picture_type = struct.unpack_from('<H', target.data, original+6)[0]
    for binding in ('Ammo/NumberOfWeaponIcons', 'Vehicle/ShowTurretIcon', 'Vehicle/ShowVehiclePlayers',
                    'Vehicle/VehicleIcon', 'Camera/CameraTimerText'):
        target.replace_panel(donor, binding)
    # BFV's seven secondary heat gauges are all paired with a primary reload
    # bar. The active BF42 heat channel contains the second mount in that case.
    for p, (_, binding, _) in target.records.items():
        if binding == 'Overheat/SecondaryOverHeat':
            struct.pack_into('<H', target.data, p+4, target.names.index('Overheat/OverHeat'))
    target.index()
    def direction_bar(menu):
        panel, = (p for p, (_, _, kind) in menu.records.items() if kind == 'CullNode'
                  and menu.records.get(menu.after_next(p), (0, '', ''))[1] == 'DirectionBar/ShowDirectionBar')
        return panel, panel + menu.records[panel][0]
    start, end = direction_bar(target)
    target.replace(start, end, target.translate(donor, *direction_bar(donor)))
    # Fill the donor's later silhouette in place, after the subtree transfer.
    # Its next sibling has to remain attached.
    node = silhouette(target)
    picture = target.after_next(node)
    sibling = bytes(target.data[node+8:picture])
    picture_fields = bytes(target.data[picture:picture+target.records[picture][0]]) + redraw
    length = 8 + len(sibling) + len(picture_fields)
    target.replace(node, node+target.records[node][0],
                   struct.pack('<IHH', length, 0, picture_type) + sibling + picture_fields)
    numbered_seats(target)
    # Replace only the default icon string here. Scope, ordinary handweapon
    # spread and the occupied PCO's explicit crosshair remain independent.
    binding = 'CrossHair/CrossHairIcon'
    original, = (p for p, (_, name, _) in target.records.items() if name == binding)
    authored, = (p for p, (_, name, _) in donor.records.items() if name == binding)
    end = authored + donor.records[authored][0]
    target.replace(original, original+target.records[original][0], target.translate(donor, authored, end))


def install_vehicle_hud(mod, source):
    from bfv_gameplay import declarations
    aircraft = []
    for path in source.files:
        if not path.startswith('objects/vehicles/air/') or not path.endswith('/objects.con') or '/ai/' in path:
            continue
        for block in declarations(source(path)):
            fields = block[0].lower().split()
            if (len(fields) == 3 and fields[:2] == ['objecttemplate.create', 'playercontrolobject']
                    and any(line.lower().split() == ['objecttemplate.hasgyroscope', '1'] for line in block)):
                aircraft.append(fields[2])
    directory = mod / 'openbf42'
    program = Path(__file__).with_name('bfv_vehicle_hud.js').read_text()
    (directory / 'vehicle-hud.js').write_text(program.replace('__BFV_GYROS__', json.dumps(sorted(aircraft))))
    with (directory / 'manifest').open('a') as manifest:
        manifest.write('module vehicle-hud.js\n')
        for part in ('blue', 'line', 'border'):
            data = source(f'menu/texture/menu/hud/gyro/attit_{part}.dds')
            if data[:4] != b'DDS ' or struct.unpack_from('<II', data, 12) != (64, 64):
                raise ValueError(f'Unknown BFV gyro {part} texture')
            filename = f'gyro-{part}.dds'
            (directory / filename).write_bytes(data)
            manifest.write(f'optional-image gyro{part.capitalize()} {filename}\n')
