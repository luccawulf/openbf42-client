# SPDX-License-Identifier: GPL-3.0-or-later
"""Convert BFV's combat messages, damage indicators and classic radio strip."""
import struct

from bfv_hud import Menu


def sized_string(value):
    return bytes((len(value),)) + value


def scoreboard(donor):
    # The host lexicon and menu currently select English. BFV stores the two
    # pieces of each localized button path after its original click action.
    # Build 248 accepts a BfButtonNode with the two resolved picture names.
    root = donor.outer_panel('Scoreboard/MapName')
    lo, hi = donor.after_next(root), root + donor.records[root][0]
    work = Menu(donor.encode())
    for pos, (size, _, kind) in reversed(list(donor.records.items())):
        if lo <= pos < hi and kind == 'BfLocalePictureButtonNode':
            cursor = donor.after_next(pos)
            for _ in range(2):
                cursor += donor.data[cursor] + 1
            action_size, = struct.unpack_from('<I', donor.data, cursor)
            action = donor.data[cursor:cursor+action_size]
            cursor += action_size
            _, _, width, height = struct.unpack_from('<4f', donor.data, cursor)
            parts = [bytes(donor.data[p+12:p+s]) for p, (s, _, t) in donor.records.items()
                     if cursor < p < pos+size and t == 'StringData']
            filename, directory = parts
            texture = sized_string(directory + b'English/' + filename)
            sibling = work.data[pos+8:work.after_next(pos)]
            # The disabled version contains an empty action list and a zero
            # hitbox. Its parent controls visibility and tint.
            if width and height:
                body = sibling + texture + texture + action + struct.pack('<2f', width, height)
                kind = 'BfButtonNode'
            else:
                body = sibling + texture
                kind = 'PictureNode'
            header = struct.pack('<IHH', 8+len(body), 0, work.names.index('dice::meme::'+kind))
            work.replace(pos, pos+work.records[pos][0], header+body)
    # The supported host style centers single-line labels with the same font.
    # The retail word-wrapping variant appears on server and vote text.
    work.names[work.names.index('dice::meme::BfCenterStyle')] = 'dice::meme::CenterAlignedStyle'
    return work


def import_feedback(menu, donor):
    table = scoreboard(donor)
    for binding in ('Scoreboard/MapName', 'Scoreboard/ShowVoteMessageIngame'):
        menu.replace_panel(table, binding)
    for binding in ('Chat/ChatMessages', 'Chat/ChatBoxSayAll', 'KillMessage/KillMessage',
                    'ServerMessage/ServerMessage', 'Outside/OutsideText', 'CrossHair/HitIndicationTime'):
        menu.replace_panel(donor, binding)

    def damage_panel(m):
        (root,) = [p for p, (_, _, kind) in m.records.items() if kind == 'CullNode'
                   and m.records.get(m.after_next(p), (0, '', ''))[1] == 'HitFromDir/HitFromDir']
        return root, root+m.records[root][0]

    a, b = damage_panel(menu)
    menu.replace(a, b, menu.translate(donor, *damage_panel(donor)))


def radio_menu(source, base):
    """Use the Vietnam classic F-key strip with the host's live command groups."""
    donor = Menu(source('menu/radiomenu'))
    menu = Menu(base('menu/radiomenu'))
    # The retail menu contains three radio layouts. Layout 2 is the one with
    # eight BF1942-style command categories. Its subcommands differ by game.
    def classic_condition(pos):
        group = donor.after_next(pos)
        if donor.records[group][2] != 'EqualData':
            return False
        size, name, _ = donor.records[group+8]
        return name == 'Radio/RadioLayout' and struct.unpack_from('<i', donor.data, group+16+size)[0] == 2

    (classic,) = [p for p, (_, _, kind) in donor.records.items()
                  if kind == 'CullNode' and classic_condition(p)]
    limit = donor.after_next(classic)

    def rectangle(m, node):
        return struct.unpack_from('<4f', m.data, m.after_next(node))

    def localized_rects(m, lower, upper):
        by_key, by_node = {}, {}
        transforms = [(p, p+s, m.after_next(p)+16) for p, (s, _, kind) in m.records.items()
                      if kind == 'TransformNode']
        for p, (s, _, kind) in m.records.items():
            if kind != 'BfLocaleStringData' or not lower < p < upper:
                continue
            value = p+8
            for _ in range(2):
                value += m.records[value][0]
            _, _, value_kind = m.records[value]
            if value_kind != 'StringData':
                raise ValueError('Unknown localized radio command')
            key = bytes(m.data[value+12:p+s])
            parent = next(n for n, end, child in reversed(transforms) if child <= p < end)
            by_key.setdefault(key, rectangle(m, parent))
            by_node[parent] = key
        return by_key, by_node

    retail_text, _ = localized_rects(donor, classic, limit)
    _, host_text = localized_rects(menu, 0, len(menu.data))
    pictures = {bytes(donor.data[donor.after_next(p):p+s])
                for p, (s, _, k) in donor.records.items() if classic < p < limit and k == 'PictureNode'}
    (key_box,) = pictures
    # The retail F1–F8 columns have a 73-unit pitch. Heading groups have
    # four columns each. The second group and subcommands share those columns.
    geometry = {
        (30, 3, 432, 64): (5, 3, 545, 64),
        (300, 0, 260, 20): (292, 0, 260, 20),
        (0, 25, 60, 32): (0, 0, 600, 32),
        (0, 25, 600, 32): (0, 0, 600, 32),
        (5, 8, 40, 20): (4, -3, 40, 20),
        (10, 8, 40, 20): (4, -3, 40, 20),
        (0, 26, 64, 21): (0, 8, 64, 21),
        (0, 40, 64, 21): (0, 18, 64, 21),
    }
    for i, x in enumerate((0, 65, 130, 195, 300, 365, 430, 495)):
        geometry[(x, 0, 64, 32)] = (73*i, 0, 128, 40)
    for p, (_, _, kind) in reversed(list(menu.records.items())):
        if kind == 'TransformNode':
            q = menu.after_next(p)
            rect = rectangle(menu, p)
            mapped = retail_text.get(host_text.get(p), geometry.get(rect))
            if mapped:
                struct.pack_into('<4f', menu.data, q, *mapped)
        elif kind == 'PictureNode':
            q = menu.after_next(p)
            # The BFV background is common to each command. Keep the host
            # visibility gates so every displayed F-key still sends its label.
            end = p + menu.records[p][0]
            if bytes(menu.data[q+1:end]).lower().startswith(b'radio/icon_'):
                menu.replace(q, end, key_box)
    return menu.encode()


def install_fonts(archives, source):
    from import_neo_mortar import encode_archive
    fonts = {name: source(name) for name in source.files
             if name.startswith('font/') and not name.endswith('thumbs.db')}
    # The native player-name pass opens this conventional filename. The BFV
    # descriptor points to its original 256×128 atlas and supplies its metrics.
    fonts['font/bf1942.font'] = fonts['font/bfvietnam.font']
    (archives / 'font.rfa').write_bytes(encode_archive(fonts))
