# SPDX-License-Identifier: GPL-3.0-or-later
"""Convert authored CE weather into portable, map-local precipitation data."""
import hashlib
import re
import struct
from functools import lru_cache

from codename_eagle_terrain import _file

_WEATHER = re.compile(rb'\x07\x04\x00(.{4})\x08(.)\x00([^\x00]*)\x00\x10\x12\x00REFSetWeatherType\x00', re.S | re.I)
_FOLLOWING_SOUND = re.compile(rb'\x07\x04\x00(.{4})\x08(.)\x00([\w-]+)\x00'
    rb'\x07\x04\x00(.{4})\x07\x04\x00(.{4})\x07\x04\x00(.{4})\x10\x0a\x00REFPlayFX\x00', re.S | re.I)
_EXECUTABLE = 'd34d8e96057252b58b46cff1b7bb18308b0c0eb5952d1eacaaa241435b2f8232'


@lru_cache(maxsize=1)
def motion_frequencies(root):
    # The 1.43 snow and rain loops read sixteen single-precision values
    # starting at this RVA. Keep the retail table inside the owner's map.
    binary = _file(root, 'CE.EXE').read_bytes()
    if hashlib.sha256(binary).hexdigest() != _EXECUTABLE:
        raise ValueError('The weather motion table requires the supported Codename Eagle 1.43 executable')
    return binary[0xc66e8:0xc6728]


def weather_files(game, number, scale, encode_dds):
    code = _file(game.dirs[number], 'mainscr.scr').read_bytes()
    bindings = []
    ambience = set()
    for m in _WEATHER.finditer(code):
        mode, = struct.unpack('<f', m[1])
        if m[2][0] != len(m[3])+1 or mode not in (0, 1, 2):
            raise ValueError(f'Unsupported CE weather declaration in level {number}')
        bindings.append((int(mode), m[3].decode('ascii')))
        sound = _FOLLOWING_SOUND.match(code, m.end())
        if sound:
            owner, volume, _, loop = (struct.unpack('<f', sound[i])[0] for i in (1, 4, 5, 6))
            if owner == 0 and loop == 1 and sound[2][0] == len(sound[3]) + 1:
                ambience.add((sound[3].decode('ascii'), volume))
    if not bindings:
        return {}
    # The installed levels contain either one mode or duplicate identical
    # declarations. A later dynamic change needs its script trigger.
    if len(set(bindings)) != 1:
        raise ValueError(f'Timed weather transitions require the mission script on level {number}')
    mode, texture = bindings[0]
    if mode == 0:
        return {}
    texture = texture or ('snoflake.tga' if mode == 1 else 'rain_drk.tga')
    width, height, pixels = game.texture_rgba(number, texture)
    points = game.mesh(number, 'w512pts').vertices
    files = {
        'OpenBF42/Precipitation.bin': struct.pack('<4sIII f', b'PREC', 1, mode, len(points), scale) + motion_frequencies(game.root),
        'OpenBF42/Precipitation.dds': encode_dds(width, height, pixels, 4)
    }
    if len(ambience) > 1:
        raise ValueError(f'Changing weather ambience requires mission script execution on level {number}')
    if ambience:
        name, volume = ambience.pop()
        recording = _file(_file(_file(game.root, 'SOUNDS'), 'FX'), name + '.wav')
        files['Sound/CeWeather.wav'] = recording.read_bytes()
        files['Sounds/Weather.ssc'] = (
            f'newPatch\nload @ROOT/Sound/CeWeather.wav\nloop\nvolume {volume:.8g}\n').encode('ascii')
    return files
