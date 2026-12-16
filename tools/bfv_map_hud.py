# SPDX-License-Identifier: GPL-3.0-or-later
"""Import Battlefield Vietnam's tactical map and ticket artwork."""
import struct

from bfv_deployment import NULL, record, rectangle


def import_map_hud(menu, donor):
    def placed(node, draw):
        return record(menu, 'TransformNode', NULL + struct.pack('<4f', *rectangle(donor, node)) + draw)

    def replace(binding, body):
        panel = menu.outer_panel(binding)
        start = menu.after_next(panel)
        menu.replace(start, panel+menu.records[panel][0], struct.pack('<4f', 0, 0, 800, 600) + body)

    def condition(binding):
        return record(menu, 'BoolData', b'\x01', binding)

    # BFV puts ShowTicket on an empty sibling beside its two independently
    # positioned flag stacks. The host uses this condition as the paint root.
    sides = []
    panel = donor.outer_panel('ShowTicket')
    for team in ('Axis', 'Allied'):
        flag = next(p for p, (_, name, _) in donor.records.items()
                    if panel < p < panel+donor.records[panel][0] and name == team+'TicketFlag')
        stack = next(p for p, (size, _, kind) in donor.records.items()
                     if kind == 'SplitNode' and panel < p < flag < p+size and
                     rectangle(donor, p)[2:] == (32, 64))
        sides.append(placed(stack, menu.translate(donor, stack, stack+donor.records[stack][0])))
    body = record(menu, 'SplitNode', sides[0]+sides[1])
    replace('ShowTicket', record(menu, 'CullNode', body+condition('ShowTicket')+bytes(8)))

    # Keep the original capture-count thresholds, two rows and icon textures.
    control = next(p for p, (_, _, kind) in donor.records.items()
                   if kind == 'CullNode' and donor.records.get(donor.after_next(p), (0, ''))[1] == 'ControlPoint/ShowControlPoints')
    replace('ControlPoint/ShowControlPoints', placed(control, menu.translate(donor, control, control+donor.records[control][0])))


def map_hud_assets(source, donor):
    # The original compass is drawn in a 256-square texture with transparent
    # right/bottom padding. Keep the map aperture at its authored origin.
    path = 'menu/texture/menu/hud/minimap.dds'
    data = source(path)
    if data[:4] != b'DDS ' or struct.unpack_from('<2I', data, 12) != (256, 256):
        raise ValueError('Unexpected BFV minimap frame')
    picture = next(p for p, (sz, _, kind) in donor.records.items() if kind == 'PictureNode' and
                   b'menu/hud/minimap.tga' in donor.data[donor.after_next(p):p+sz].lower())
    x, y, w, h = rectangle(donor, picture)
    if (w, h) != (256, 256) or len(data) != 128+256*256*4:
        raise ValueError('Unexpected BFV compass texture placement')
    # The authored textured quad includes transparent padding to its right
    # and bottom. Opposite compass points bound the 180-unit map diamond.
    layout = f'{x:g} {y:g} 180 {w:g} {path}\n'
    return {'menu/compact-map-diamond.layout': layout.encode('ascii')}
