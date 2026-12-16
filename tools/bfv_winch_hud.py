# SPDX-License-Identifier: GPL-3.0-or-later
"""Keep the helicopter lift indicator as an independent authored HUD panel."""
import struct

from bfv_deployment import NULL, record, rectangle


def winch_panel(menu):
    length = next(p for p, (_, name, _) in menu.records.items() if name == 'WinchRopeLength')
    root = next(p for p, (size, _, kind) in menu.records.items()
                if kind == 'CullNode' and p < length < p+size
                and menu.records.get(menu.after_next(p), (0, '', ''))[1] == 'ShowWinch')
    node = menu.data[root:root+menu.records[root][0]]
    panel = record(menu, 'TransformNode', NULL + struct.pack('<4f', *rectangle(menu, root)) + node)
    dictionary = b''.join(bytes([len(s)]) + s.encode('latin1') for s in menu.names) + b'\0'
    return dictionary + menu.data[menu.payload:menu.payload+2] + panel
