#!/usr/bin/env python3
# tools/prove/qoi_campione.py FILE.qoi [W H R G B] - a flat-colour QOI picture
# for the tests (voce 186): one QOI_OP_RGB, then runs of at most 62.
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
import struct, sys

f = sys.argv[1]
w, h, r, g, b = (int(x) for x in (sys.argv[2:7] or (40, 30, 30, 160, 60)))
d = bytearray(b"qoif" + struct.pack(">IIBB", w, h, 3, 0))
d += bytes([0xFE, r, g, b])
resto = w * h - 1
while resto:
    n = min(resto, 62)
    d.append(0xC0 | (n - 1))
    resto -= n
d += b"\0" * 7 + b"\1"
open(f, "wb").write(bytes(d))
