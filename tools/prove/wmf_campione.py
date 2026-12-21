#!/usr/bin/env python3
# tools/prove/wmf_campione.py FILE.wmf [W H R G B] - a Windows Metafile for
# the tests (voce 186): placeable header, a window of W x H, a null pen and
# a solid brush filling it. The size GIMP gives it depends on the resolution
# it loads at; the colour does not.
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
import struct, sys
from functools import reduce

f = sys.argv[1]
w, h, r, g, b = (int(x) for x in (sys.argv[2:7] or (40, 30, 30, 160, 60)))

def rec(fun, *par, fmt=None):
    corpo = struct.pack("<" + (fmt or "h" * len(par)), *par)
    return struct.pack("<IH", 3 + len(corpo) // 2, fun) + corpo

colore = r | g << 8 | b << 16
recs = [rec(0x020B, 0, 0),                                  # SETWINDOWORG y x
        rec(0x020C, h, w),                                  # SETWINDOWEXT y x
        rec(0x02FA, 5, 0, 0, 0, fmt="HhhI"),                # CREATEPENINDIRECT, PS_NULL
        rec(0x012D, 0),                                     # SELECTOBJECT pen
        rec(0x02FC, 0, colore, 0, fmt="HIH"),               # CREATEBRUSHINDIRECT, solid
        rec(0x012D, 1),                                     # SELECTOBJECT brush
        rec(0x041B, h + 1, w + 1, -1, -1),                  # RECTANGLE b r t l
        rec(0x0000)]                                        # EOF
corpo = b"".join(recs)
testa = struct.pack("<HHHIHIH", 1, 9, 0x0300, (18 + len(corpo)) // 2, 2,
                    max(len(x) for x in recs) // 2, 0)
aldus = struct.pack("<IHhhhhHI", 0x9AC6CDD7, 0, 0, 0, w, h, 96, 0)
somma = reduce(lambda a, x: a ^ x, struct.unpack("<10H", aldus))
open(f, "wb").write(aldus + struct.pack("<H", somma) + testa + corpo)
