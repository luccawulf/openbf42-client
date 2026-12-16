# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import sys
import zipfile

# Only converter source is public. All game inputs and generated data stay local.
IMPORT_TOOLS = """
bfv_assets.py bfv_audio.py bfv_coop.py
bfv_deployment.py bfv_feedback_hud.py bfv_flight.js
bfv_flight.py bfv_gameplay.py bfv_hud.py
bfv_map_hud.py bfv_terrain.py bfv_vehicle_hud.js
bfv_vehicle_hud.py bfv_winch_hud.py codename_eagle_air_gunner.py
codename_eagle_aircraft.py codename_eagle_airship.py codename_eagle_assemblies.py
codename_eagle_bake.cpp codename_eagle_campaign_train.py codename_eagle_ctf.py
codename_eagle_damage_smoke.py codename_eagle_handheld_assets.py codename_eagle_helicopter.py
codename_eagle_hud.py codename_eagle_landscape.py codename_eagle_lighting.py
codename_eagle_menu.py codename_eagle_pickups.py codename_eagle_routes.py
codename_eagle_scenery.py codename_eagle_script.py codename_eagle_soldier.py
codename_eagle_stationary.py codename_eagle_steering.py codename_eagle_tables.py
codename_eagle_terrain.py codename_eagle_train.py codename_eagle_underwater.cfg
codename_eagle_vehicle_audio.py codename_eagle_vehicle_weapons.py codename_eagle_vehicles.py
codename_eagle_water.py codename_eagle_weapon_pickups.py codename_eagle_weapons.py
codename_eagle_weather.py import_battlefield_vietnam.py import_codename_eagle.py
import_neo_huey.py import_neo_mortar.py import_neo_radio.py
rfa_import_reader.cpp game_import.py import_runner.c
""".split()

# Load only the pure Python modules for these two offline conversions.
# CPython's frozen bootstrap, C extensions and terrain baker are in the runner.
MODULES = """
__future__ _collections_abc _colorize _opcode_metadata _py_warnings _pydecimal _weakrefset
abc annotationlib argparse ast bisect codecs codeop collections
compression compression._common compression._common._streams contextlib contextvars
copy copyreg ctypes ctypes._endian ctypes._layout dataclasses decimal dis
enum fnmatch fractions functools genericpath gettext glob hashlib heapq hmac
importlib importlib._bootstrap importlib._bootstrap_external importlib.machinery importlib.util
inspect io json json.decoder json.encoder json.scanner keyword linecache locale
ntpath numbers opcode operator os pathlib pathlib._os pathlib._local pathlib.types posixpath
random re re._casefix re._compiler re._constants re._parser reprlib selectors shutil signal
stat statistics string struct subprocess sysconfig tempfile textwrap threading token tokenize
traceback types typing warnings wave weakref xml xml.etree xml.etree.ElementPath
xml.etree.ElementTree xml.parsers xml.parsers.expat zipimport
""".split()
SCRIPTS = [n for n in IMPORT_TOOLS if n.endswith(('.py','.js','.cfg'))]


def library(source, output):
    base = source / 'Lib'
    codecs = ('__init__','aliases','ascii','latin_1','utf_8','utf_8_sig','utf_16','utf_16_le',
              'utf_16_be','utf_32','utf_32_le','utf_32_be','cp1252','unicode_escape','raw_unicode_escape')
    members = [base / 'encodings' / (name+'.py') for name in codecs]
    for module in MODULES:
        path = base.joinpath(*module.split('.'))
        members.append(path / '__init__.py' if path.is_dir() else path.with_suffix('.py'))
    output.mkdir(exist_ok=True,parents=True)
    with zipfile.ZipFile(output / 'stdlib.zip', 'w') as z:
        for path in sorted(members):
            entry = zipfile.ZipInfo(path.relative_to(base).as_posix())
            z.writestr(entry, path.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
    (output/'LICENSE.txt').write_bytes((source/'LICENSE').read_bytes() + b'\n' +
        (source/'Doc/license.rst').read_bytes() + b'\n' +
        (source/'Modules/_hacl/Hacl_Hash_SHA2.c').read_bytes().split(b'*/',1)[0] + b'*/\n')


if __name__ == '__main__':
    if len(sys.argv) == 3:
        library(Path(sys.argv[1]),Path(sys.argv[2]))
    else:
        print(' '.join(SCRIPTS))
