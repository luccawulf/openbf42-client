# SPDX-License-Identifier: GPL-3.0-or-later
"""Adapt the retail BFV deployment artwork and controls to the host's kit index."""
import struct

from bfv_hud import HEADER, Menu


NULL = HEADER.pack(8, 0, 0)


def kit_icon(team, slot):
    return f'bfv/kit_{team}_{slot}.dds'


def portrait(team, kind):
    return f'bfv/deploy_{team}_{kind}.dds'


def record(menu, kind, body, binding=''):
    def index(name):
        if name not in menu.names:
            menu.names.append(name)
        return menu.names.index(name)
    return HEADER.pack(8+len(body), index(binding) if binding else 0, index('dice::meme::'+kind)) + body


def default(menu, p):
    size, _, kind = menu.records[p]
    if kind == 'FloatData':
        return struct.unpack_from('<f', menu.data, p+8)[0]
    if kind in ('IntData', 'BoolData'):
        return int.from_bytes(menu.data[p+8:p+size], 'little', signed=True)
    if kind == 'AddData':
        return default(menu, p+8) + default(menu, p+8+menu.records[p+8][0])
    raise ValueError(f'Unrecognized BFV deployment coordinate {kind}')


def rectangle(menu, target):
    """Measure the donor bounds with its authored team-header height and nested transforms."""
    x, y, w, h = 0, 0, 800, 600
    for p, (size, _, kind) in menu.records.items():
        if not (p < target < p+size and kind in ('TransformNode', 'BfTransformNode', 'TranslateNode')):
            continue
        q = menu.after_next(p)
        if kind == 'TransformNode' and q+16 <= target:
            dx, dy, w, h = struct.unpack_from('<4f', menu.data, q)
        elif kind == 'BfTransformNode' and target > q:
            dx = default(menu, q)
            q += menu.records[q][0]
            dy = default(menu, q)
            q += menu.records[q][0]
            if q+8 > target:
                continue
            w, h = struct.unpack_from('<2f', menu.data, q)
        elif kind == 'TranslateNode' and target < q:
            dx, dy = default(menu, q), default(menu, q+menu.records[q][0])
        else:
            continue
        x += dx
        y += dy
    return x, y, w, h


def spawn_status(menu, donor):
    # Both the lost spawn and normal status share this authored BFV panel.
    # The host updates the countdown caption separately for round/spawn delays.
    menu.replace_panel(donor, 'SpawnText')
    timer = Menu(donor.encode())
    caption = next(p for p, (size, _, kind) in timer.records.items()
                   if kind == 'BfLocaleStringData' and b'TRIGGER_TIME' in timer.data[p:p+size])
    timer.replace(caption, caption+timer.records[caption][0], record(timer, 'WstringData', bytes(4), 'TimerText'))
    menu.replace_panel(timer, 'TimerText')


def spawn_panel(data, donor):
    menu = Menu(data)
    spawn_status(menu, donor)
    # The five host class rows have a common next chain, followed by the
    # still-live host team tabs. Preserve the sibling and the submit controls.
    templates = {}
    for p, (size, _, kind) in menu.records.items():
        if kind != 'SetVariableAction' or menu.records[p+8][1] != 'Kit/SelectedKit':
            continue
        value = p+8+menu.records[p+8][0]
        slot = default(menu, value)
        ancestors = [a for a, (n, _, _) in menu.records.items() if a < p < a+n]
        for a in ancestors:
            if menu.records[a][2] != 'TransformNode' or menu.after_next(a)+16 > p:
                continue
            if struct.unpack_from('<4f', menu.data, menu.after_next(a)) == (5, 127+83*slot, 200, 80):
                event = max(q for q in ancestors if menu.records[q][2] == 'CullEventActionNode')
                templates[slot] = a, event, value+8-event
    if sorted(templates) != list(range(5)):
        raise ValueError('Unrecognized host kit selector layout')
    first = templates[0][0]
    sibling = templates[4][0]+8
    preserved = bytes(menu.data[sibling:sibling+menu.records[sibling][0]])
    panel_origin = rectangle(menu, first)
    # The row anchor is expressed in its parent's coordinate system.
    def at(bounds, child):
        x, y, w, h = bounds
        return record(menu, 'TransformNode', NULL + struct.pack('<4f', x-panel_origin[0], y-panel_origin[1], w, h) + child)

    def picture(name):
        raw = name.encode('latin1')
        return record(menu, 'PictureNode', NULL + bytes([len(raw)]) + raw)

    def split(*children):
        result = children[-1]
        for child in reversed(children[:-1]):
            result = record(menu, 'SplitNode', result + child)
        return result

    def equals(binding, value):
        return record(menu, 'EqualData', record(menu, 'IntData', bytes(4), binding) +
                      record(menu, 'IntData', struct.pack('<i', value)))

    def when(condition, child):
        return record(menu, 'CullNode', child + condition)

    def action(slot):
        _, p, field = templates[0]
        out = bytearray(menu.data[p:p+menu.records[p][0]])
        struct.pack_into('<i', out, field, slot)
        return bytes(out)

    # Read original positions and texture names from the donor. In BFV its
    # two loadout slots share one set of transforms for all four roles.
    role_hits, weapon_hits, bindings, art = {}, {}, {}, {}
    appearance_buttons = {}
    for p, (size, bound, kind) in donor.records.items():
        if bound:
            bindings.setdefault(bound, p)
        if kind == 'SetVariableAction':
            _, binding, _ = donor.records[p+8]
            if binding in ('Kit/SelectedKit', 'Kit/SelectedMainWeapon'):
                dest = role_hits if binding == 'Kit/SelectedKit' else weapon_hits
                dest[default(donor, p+8+donor.records[p+8][0])] = rectangle(donor, p)
            elif binding in ('Kit/SelectedSkin', 'Kit/SelectedHead'):
                value = default(donor, p+8+donor.records[p+8][0])
                event = max(q for q, (n, _, ty) in donor.records.items()
                            if ty == 'CullEventActionNode' and q < p < q+n)
                body = donor.after_next(event)
                press = record(menu, 'CullEventActionNode', NULL + menu.translate(donor, body, event+donor.records[event][0]))
                appearance_buttons[binding, value] = (rectangle(donor, p), press)
        elif kind == 'PictureNode':
            q = donor.after_next(p)
            name = donor.data[q+1:q+1+donor.data[q]].decode('latin1')
            if name.lower().startswith('menu/selectscreen/'):
                art.setdefault(name.lower(), (rectangle(donor, p), name))
    if sorted(role_hits) != [0, 1, 2, 3] or sorted(weapon_hits) != [1, 2]:
        raise ValueError('Unrecognized BFV class/weapon select actions')
    layers = []
    for team, flag in ((1, 'AxisSelectionScreenBigFlag'), (2, 'AlliedSelectionScreenBigFlag')):
        layers.append(when(equals('Kit/ShowKit', team), at(rectangle(donor, bindings[flag]), picture(portrait(team, 'flag')))))
    bounds, name = art['menu/selectscreen/part_002.tga']
    layers.append(at(bounds, picture(name)))
    for skin in (1, 2):
        for head in (1, 2):
            slot = (skin-1)*2 + head
            selected_appearance = record(menu, 'AndData', equals('Kit/SelectedSkin', skin) + equals('Kit/SelectedHead', head))
            for team in (1, 2):
                drawings = []
                for part, binding in (('body', 'Locks/BodyIcon'), ('head', 'Locks/HeadIcon')):
                    texture = portrait(team, part if slot == 1 else part+str(slot))
                    bounds = rectangle(donor, bindings[binding+str(slot-1)])
                    drawings.append(at(bounds, picture(texture)))
                layers.append(when(equals('Kit/ShowKit', team), when(selected_appearance, split(*drawings))))
    for (binding, value), (bounds, press) in appearance_buttons.items():
        part = 'body' if binding == 'Kit/SelectedSkin' else 'head'
        box, name = art[f'menu/selectscreen/overlays/{part}_{value}.tga']
        layers.extend((at(bounds, press), when(equals(binding, value), at(box, picture(name)))))
    selected = 'Kit/SelectedKit'
    for row, icon in enumerate(('scout', 'assault', 'antitank', 'engineer')):
        active = record(menu, 'OrData', equals(selected, row) + equals(selected, row+4))
        bounds, name = art[f'menu/selectscreen/overlays/{icon}_selected.tga']
        layers.append(when(active, at(bounds, picture(name))))
        # Preserve the selected first/second weapon when changing roles.
        alternate = record(menu, 'LessData', record(menu, 'IntData', struct.pack('<i', 3)) +
                            record(menu, 'IntData', bytes(4), selected))
        layers.append(at(role_hits[row], split(when(alternate, action(row+4)),
                                               when(record(menu, 'NotData', alternate), action(row)))))
        for variant in (0, 1):
            slot = row+4*variant
            text_index = bindings['Kit/Names/KitName'+str(slot)]
            parent = next(p for p, (n, _, kind) in donor.records.items()
                          if kind == 'TextNode' and p < text_index < p+n and donor.after_next(p)==text_index)
            style = text_index+donor.records[text_index][0]
            host_name = ('ActiveKitName' if variant else 'KitName') + str(row+1)
            # The host publishes the kit's two strings independently. For BFV
            # they are the original primary and alternate loadout lexicon keys.
            locale = record(menu, 'BfLocaleStringData', NULL + NULL +
                            record(menu, 'StringData', bytes(4), 'Kit/Strings/'+host_name))
            label = record(menu, 'TextNode', NULL + locale + menu.translate(donor, style, parent+donor.records[parent][0]))
            box = rectangle(donor, bindings['Kit/Icons/KitIcon'+str(slot)])
            drawings = []
            for team in (1, 2):
                tex = picture(kit_icon(team, slot))
                # BFV uses black silhouettes for inactive equipment and the
                # source's normal picture tint for its selected weapon.
                dark = record(menu, 'EffectNode', tex + record(menu, 'ColorEffect', struct.pack('<4f', 0, 0, 0, 1)))
                drawings.append(when(equals('Kit/ShowKit', team), at(box, split(
                    when(equals(selected, slot), tex), when(record(menu, 'NotData', equals(selected, slot)), dark)))))
            layers.append(when(active, split(*drawings, at(rectangle(donor, text_index), label),
                                              at(weapon_hits[variant+1], action(slot)))))
    menu.replace(first, first+menu.records[first][0], split(preserved, *layers))
    return menu.encode()
