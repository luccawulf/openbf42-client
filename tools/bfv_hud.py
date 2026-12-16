# SPDX-License-Identifier: GPL-3.0-or-later
"""Transfer authored panels between retail MemeFile 2.0 in-game menus."""
import struct


HEADER = struct.Struct('<IHH')


class Menu:
    """Offsets address data, and stay valid until a replacement changes its length."""
    def __init__(self, data):
        self.data = bytearray(data)
        self.names = []
        pos = 0
        while pos < len(data) and data[pos]:
            length = data[pos]
            self.names.append(data[pos+1:pos+1+length].decode('latin1'))
            pos += length + 1
        if not self.names or self.names[0] != 'MemeFile 2.0' or pos >= len(data):
            raise ValueError('Unsupported in-game menu format')
        self.payload = pos+1
        self.index()

    def index(self):
        self.records = {}
        # The outer root has a class index only. Nested objects have a byte
        # length, binding and class. Respect each parent's boundary and skip
        # whole siblings, so scalar bytes cannot straddle adjacent headers.
        pending = [(self.payload+2, len(self.data))]
        while pending:
            pos, end = pending.pop()
            while pos+8 <= end:
                size, name, kind = HEADER.unpack_from(self.data, pos)
                if size == 8 and name == kind == 0:
                    pos += 8
                elif (8 <= size <= end-pos and name < len(self.names) and kind < len(self.names)
                      and self.names[kind].startswith('dice::meme::')):
                    binding = self.names[name] if name else ''
                    classname = self.names[kind].split('::')[-1]
                    self.records[pos] = size, binding, classname
                    if size > 8 and classname not in ('FloatData', 'IntData', 'BoolData', 'StringData',
                                                       'WstringData', 'ColorEffect', 'Style'):
                        pending.append((pos+8, pos+size))
                    pos += size
                else:
                    pos += 1
        self.records = dict(sorted(self.records.items()))

    def after_next(self, offset):
        return offset + 8 + struct.unpack_from('<I', self.data, offset+8)[0]

    def outer_panel(self, binding, occurrence=0):
        targets = [p for p, (_, name, _) in self.records.items() if name == binding]
        if occurrence >= len(targets):
            raise ValueError(f'Missing in-game binding {binding} ({occurrence})')
        target = targets[occurrence]
        # next is serialized before the transform fields. A following sibling
        # is consequently inside the byte range but outside the transform.
        for p, (size, _, kind) in self.records.items():
            if kind == 'TransformNode' and p < target < p + size and self.after_next(p)+16 <= target:
                return p
        raise ValueError(f'Missing in-game panel around {binding}')

    def translate(self, donor, start, end):
        """Copy records and remap each dictionary index to this menu's dictionary."""
        out = bytearray(donor.data[start:end])
        indices = {name: i for i, name in enumerate(self.names)}
        for p, (length, _, _) in donor.records.items():
            if start <= p and p+length <= end:
                for field in (4, 6):
                    ref, = struct.unpack_from('<H', donor.data, p+field)
                    if ref:
                        name = donor.names[ref]
                        if name not in indices:
                            indices[name] = len(self.names)
                            self.names.append(name)
                        struct.pack_into('<H', out, p-start+field, indices[name])
        return bytes(out)

    def replace(self, start, end, body):
        delta = len(body) - (end-start)
        for p, (size, _, _) in self.records.items():
            if p < start and p+size >= end:
                struct.pack_into('<I', self.data, p, size+delta)
        self.data[start:end] = body
        self.index()

    def replace_panel(self, donor, binding, source_binding=None, occurrence=0):
        left = self.outer_panel(binding, occurrence)
        right = donor.outer_panel(source_binding or binding, occurrence)
        source = self.translate(donor, donor.after_next(right), right + donor.records[right][0])
        self.replace(self.after_next(left), left+self.records[left][0], source)

    def encode(self):
        table = bytearray()
        for name in self.names:
            raw = name.encode('latin1')
            table.append(len(raw))
            table.extend(raw)
        table.append(0)
        return bytes(table + self.data[self.payload:])


def soldier_ammo(donor):
    """Project Vietnam's optional two-weapon HUD onto the host's active weapon."""
    # The original soldier ammo graph has independent primary and secondary
    # magazine readouts for BFV's dual weapons. BF42 supplies only the primary
    # soldier weapon and reserves the secondary-ammo bindings for vehicles.
    panel = donor.outer_panel('Ammo/AmmoType')
    start, end = donor.after_next(panel), panel+donor.records[panel][0]
    edits = []
    for p, (size, _, kind) in donor.records.items():
        if not start <= p < end:
            continue
        q = donor.after_next(p) if kind in ('CullNode', 'BfVariablePictureNode') else None
        if kind == 'BfVariablePictureNode' and donor.data[q:q+8] == HEADER.pack(8, 0, 0):
            # This BFV dynamic picture has no image-string source. Retain its
            # next sibling. The visible active slot icon is a separate BFV row.
            edits.append((p, p+size, donor.data[p+8:q]))
        elif kind == 'CullNode':
            _, binding, condition = donor.records[q]
            variables = {b for off, (_, b, _) in donor.records.items() if q <= off < p+size and b}
            if 'Ammo/HasSecondarySoldierAmmo' not in variables:
                continue
            if binding == 'Ammo/HasSecondarySoldierAmmo' or condition == 'AndData':
                edits.append((p, p+size, HEADER.pack(8, 0, 0)))
            elif condition == 'OrData':
                # The single-weapon icon group ends its disjunction with
                # !HasSecondarySoldierAmmo. Preserve all six authored slots.
                edits.append((p, p+size, donor.data[p+8:q]))
    for start, end, body in reversed(edits):
        donor.replace(start, end, body)


def infantry_hud(target, donor):
    donor = Menu(donor.encode())
    soldier_ammo(donor)
    # The BFV flag and stance occupy two adjacent 16-pixel squares. BF42
    # updates the stance binding whenever the local faction or posture changes.
    # Its texture contains the two original pictures side by side.
    binding = next(p for p, (_, name, _) in donor.records.items() if name == 'Soldier/SoldierIcon')
    placements = [donor.after_next(p) for p, (size, _, kind) in donor.records.items()
                  if kind == 'TransformNode' and p < binding < p+size and donor.after_next(p)+16 <= binding]
    last = placements[-1]
    x, y, w, h = struct.unpack_from('<4f', donor.data, last)
    if (w, h) != (16, 16):
        raise ValueError('Unexpected BFV stance icon dimensions')
    struct.pack_into('<4f', donor.data, last, x-w, y, 2*w, h)
    panel = donor.outer_panel('Soldier/SoldierHitPoints')
    first, end = donor.after_next(panel), panel+donor.records[panel][0]
    flags = [p for p, (_, _, kind) in donor.records.items()
             if first <= p < end and kind == 'VariablePictureNode' and
             donor.records[donor.after_next(p)][1] in ('AlliedHudFlag', 'AxisHudFlag')]
    if len(flags) != 2:
        raise ValueError('Unexpected BFV infantry HUD flag bindings')
    for p in reversed(flags):
        donor.replace(p, p+donor.records[p][0], donor.data[p+8:donor.after_next(p)])
    for binding in ('Soldier/SoldierHitPoints', 'Ammo/AmmoType', 'Weapon/SelectingWeapon'):
        target.replace_panel(donor, binding)


def faction_stances(source, faction, bindings, result):
    """Place the native faction flag and stance icon in one 32x16 BGRA surface."""
    definition = dict(line.lower().split(None, 1) for line in faction if line.lower().startswith('objecttemplate.') and ' ' in line)
    flag = definition['objecttemplate.hudflagicon'].strip('"')
    path = 'menu/texture/' + flag
    flag_image = source(path)
    for key in ('setSoldierStandingIcon', 'setSoldierCrouchIcon', 'setSoldierProneIcon'):
        pose = bindings[key].strip('"').lower().rsplit('.', 1)[0]
        name = 'bfv/' + flag.rsplit('/', 1)[-1].rsplit('.', 1)[0] + '_' + pose.rsplit('/', 1)[-1] + '.dds'
        member = 'menu/texture/' + name
        if member not in result:
            silhouette = source('menu/texture/' + pose + '.dds')
            for data in (flag_image, silhouette):
                if (data[:4] != b'DDS ' or len(data) != 128+16*16*4
                        or struct.unpack_from('<2I', data, 12) != (16, 16)
                        or struct.unpack_from('<6I', data, 84) != (0, 32, 0xff0000, 0xff00, 0xff, 0xff000000)):
                    raise ValueError(f'Unexpected BFV soldier HUD texture in {path} or {pose}')
            header = bytearray(silhouette[:128])
            struct.pack_into('<2I', header, 16, 32, 32*16*4)
            result[member] = bytes(header) + b''.join(image[row:row+64] for row in range(128, len(silhouette), 64)
                                                       for image in (flag_image, silhouette))
        bindings[key] = '"' + name + '"'
