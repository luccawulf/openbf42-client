# SPDX-License-Identifier: GPL-3.0-or-later
"""Read tokenized events from an installed CE mission script."""
import struct


def event(path, name):
    data = path.read_bytes()
    _, count = struct.unpack_from('<II', data)
    pos = 8
    entries = {}
    for _ in range(count):
        label = data[pos:pos+32].split(b'\0')[0].lower()
        start, argc = struct.unpack_from('<HH', data, pos+32)
        entries[label] = start
        pos += 40 + argc*2
    total, = struct.unpack_from('<I', data, pos)
    pos += 4
    start = entries[name]
    end = min(i for i in (*entries.values(), total) if i > start)
    ops = []
    for i in range(end):
        op, size = struct.unpack_from('<BH', data, pos)
        raw = data[pos+3:pos+3+size]
        pos += 3 + size
        if i < start:
            continue
        if op == 6:
            value = 'v%d' % struct.unpack('<H', raw)
        elif op == 7:
            value, = struct.unpack('<f', raw)
        elif op in (8, 16):
            if not raw.endswith(b'\0'):
                raise ValueError(f'Invalid script name in {path}')
            value = raw[:-1].decode('latin1')
        elif op in (12, 13):
            target, = struct.unpack('<I', raw)
            value = ('jump' if op == 12 else 'unless', target-start)
        else:
            value = {4:'compare', 9:'equal', 10:'less', 11:'return'}.get(op, f'op{op}')
        ops.append(value)
    return ops
