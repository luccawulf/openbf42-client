# SPDX-License-Identifier: GPL-3.0-or-later
"""Import each controller's sound-bank entries from a local CE 1.43 installation."""
import hashlib
import math
import re
import struct
from functools import lru_cache

from codename_eagle_terrain import _file


@lru_cache(maxsize=4)
def _image(root):
    path = _file(root, 'ce.exe')
    if not path:
        raise ValueError('CE.EXE is required to import the original vehicle sound banks')
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != 'd34d8e96057252b58b46cff1b7bb18308b0c0eb5952d1eacaaa241435b2f8232':
        raise ValueError('Unrecognized CE.EXE vehicle sound table (expected PC version 1.43)')
    pe, = struct.unpack_from('<I', data, 60)
    count, = struct.unpack_from('<H', data, pe+6)
    size, = struct.unpack_from('<H', data, pe+20)
    base, = struct.unpack_from('<I', data, pe+52)
    sections = []
    for i in range(count):
        start = pe+24+size+i*40
        va, length, raw = struct.unpack_from('<3I', data, start+12)
        sections.append((base+va, length, raw))

    def offset(address):
        for start, length, raw in sections:
            if start <= address < start+length:
                return raw+address-start
        raise ValueError(f'CE vehicle sound table address {address:x} lies outside a section')
    return data, offset


def vehicle_audio_binding(game, number, files, object_name, controller_type):
    data, offset = _image(game.root)
    if not 0 <= controller_type <= 60:
        return 0  # 0x44bfd2: later controller types select the silent bank.
    case = data[offset(0x44c0d8+controller_type)]
    target, = struct.unpack_from('<I', data, offset(0x44c088+4*case))
    at = offset(target)
    if data[at] == 0xb8:
        bank, = struct.unpack_from('<I', data, at+1)
    elif data[at:at+2] == b'\x33\xc0':
        bank = 0
    else:
        raise ValueError(f'Unknown CE sound bank dispatch for controller {controller_type}')
    if bank == 19:
        return 0
    entries = offset(0x4c6760+bank*244)
    delay, = struct.unpack_from('<H', data, entries+242)
    rows = [f'controller {object_name} {delay}']
    sounds = _file(_file(game.root, 'sounds'), 'fx')
    triggers, = struct.unpack_from('<H', data, entries+240)
    slots = [0, 1, 2, 3, 6, 9, 10, 11]
    if triggers & 1:
        slots.append(4)  # 44b930: damaged running engine
    if triggers & 0x40:
        slots.append(13)  # 44bbc0: unpowered moving vehicle wind loop.
    for slot in slots:
        ptr, volume, reach, flags = struct.unpack_from('<IffI', data, entries+16*slot)
        if volume == 0:
            continue  # unpopulated entries can contain a debug-fill pointer
        name = data[offset(ptr):offset(ptr)+128].split(b'\0',1)[0].decode('ascii').lower()
        match = re.fullmatch(r'sounds[\\/]fx[\\/]([\w-]+\.wav)', name)
        if not match or not (math.isfinite(volume) and volume>0 and math.isfinite(reach) and reach>0):
            raise ValueError(f'Invalid CE sound bank {bank} slot {slot}')
        stem = match[1]
        path = 'sound/ce_vehicles/'+stem
        if path not in files:
            source = _file(sounds,stem)
            if not source:
                continue  # 483cc0 returns -1 and 484460 omits this voice.
            files[path] = source.read_bytes()
        rows.append(f'recording {slot} {volume:.9g} {reach:.9g} {flags} {path}')
    key = 'openbf42/cevehicleaudio.con'
    files[key] = files.get(key,b'') + ('\n'.join(rows)+'\n').encode('ascii')
    return delay
