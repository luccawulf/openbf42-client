# SPDX-License-Identifier: GPL-3.0-or-later
"""Read the installed game's editable gameplay definitions or their original caches."""
import math
from dataclasses import dataclass

from codename_eagle_terrain import _file


def table_lines(root, multiplayer, text_name, cache_name):
    prefix = 'm' if multiplayer else ''
    source = _file(root, prefix + text_name)
    if source:
        return source, source.read_text(encoding='latin1').splitlines()
    source = _file(root, prefix + cache_name)
    if not source:
        raise ValueError(f'Missing Codename Eagle table {prefix + text_name} or {prefix + cache_name}')
    # 4293f0 decodes the NUL-terminated prefix only. Record padding is indeterminate.
    data = source.read_bytes()
    if len(data) % 127:
        raise ValueError(f'Truncated gameplay table cache {source}')
    rows = []
    for offset in range(0, len(data), 127):
        encoded, end, _ = data[offset:offset+127].partition(b'\0')
        if not end:
            raise ValueError(f'Unterminated gameplay record at {offset} in {source}')
        rows.append(bytes((value-0x78) & 255 for value in encoded).decode('latin1'))
    return source, rows


@dataclass(frozen=True)
class VehicleDefinition:
    name: str
    armor_type: str
    max_armor: int
    fire_delay: float


def vehicle_table(root, multiplayer=True):
    source, rows = table_lines(root, multiplayer, 'aiinfo.dat', 'data3.bin')
    offset = 0
    definitions = {}

    def take(key):
        nonlocal offset
        if offset >= len(rows):
            raise ValueError(f'Missing {key} at end of {source}')
        field, sep, value = rows[offset].strip().partition(':')
        offset += 1
        if not sep or field.lower() != key or not value.strip():
            raise ValueError(f'Expected {key} in {source} row {offset}')
        return value.strip()

    while offset < len(rows):
        name = take('name').lower()
        # 4294c0 initializes class 2. If the next row is Health the loader
        # consumes that same row directly, as used by several campaign actors.
        armor = 'none'
        if offset < len(rows) and rows[offset].strip().lower().startswith('armor:'):
            armor = take('armor').lower()
        health = int(take('health'))
        delay = float(take('firedelay'))
        if armor not in ('heavy', 'light', 'none') or health < 0 or not math.isfinite(delay) or delay < 0:
            raise ValueError(f'Invalid actor definition for {name} in {source}')
        if name in definitions:
            raise ValueError(f'Duplicate actor definition {name} in {source}')
        definitions[name] = VehicleDefinition(name, armor, health, delay)
    return definitions


def bind_hull(files,root,name,record,multiplayer=True,controller=None):
    # 44dea0 reads the three ammunition rows against the target's Armor column.
    # An original controller without an AI row keeps its constructor armor.
    _,rows=table_lines(root,multiplayer,'wpninfo.dat','data4.bin')
    header=rows[0].strip().lower().split()
    if header!=['armor:','heavy','light','no']:
        raise ValueError('Unknown CE armor table layout')
    factors={}
    for line in rows[1:4]:
        kind,sep,values=line.strip().lower().partition(':')
        nums=[int(x) for x in values.split(',')]
        if not sep or len(nums)!=3 or min(nums)<0 or max(nums)>10000:
            raise ValueError(f'Invalid CE armor factor {line}')
        factors[kind]=nums
    if set(factors)!={'bullet','shell','gas'}:
        raise ValueError('Incomplete CE armor table')
    # 472322..472332 zeroes the entire controller. Only a matching row
    # changes byte +284 (429921..429987). Column zero is the heavy column.
    column={'heavy':0,'light':1,'none':2}[record.armor_type] if record else 0
    factors=[factors[k][column] for k in ('bullet','shell','gas')]
    exempt=controller in (0,40,57,58,60)
    breaks=controller not in (21,24,27,28,47,51,52)
    # 444c87..444d86 tests a live controller's original pivot against the
    # water face, in CE units (positive Y down). Source controller 26 bypasses this test.
    if controller is not None and controller != 26:
        depth = -5 if controller in (25,53) else 1 if breaks else 0
        water_path='openbf42/ce-water-damage'
        files[water_path]=files.get(water_path,b'')+f'{name} {depth}\n'.encode('ascii')
    path='openbf42/cehulls.con'
    files[path]=files.get(path,b'')+(' '.join(map(str,(name,*factors,int(exempt),int(breaks))))+'\n').encode('ascii')
    from codename_eagle_damage_smoke import write_hull_smoke
    write_hull_smoke(files,root,name,controller)
