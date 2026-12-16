# SPDX-License-Identifier: GPL-3.0-or-later
"""Entry point for the app's isolated importer. Setup owns staging and publication."""
from pathlib import Path
import sys


def convert():
    executable, game, source, data, target = sys.argv
    if game == 'ce':
        import import_codename_eagle as importer
        args = ['--client', str(Path(executable).with_name('bfview'))]
    elif game == 'bfv':
        import import_battlefield_vietnam as importer
        args = []
    else:
        raise ValueError('Unknown game')
    if Path(target).name != importer.MOD_ID or Path(target).exists():
        raise ValueError('Expected a new staging folder')
    sys.argv = [executable, source, data, '--mod-dir', target, *args]
    importer.main()
