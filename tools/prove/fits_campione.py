#!/usr/bin/env python3
# tools/prove/fits_campione.py FILE.fits [W H R G B] - an RGB FITS picture for
# the tests (voce 186): BITPIX 8, three planes R G B. GIMP stretches FITS
# data between its smallest and largest value, so column 0 is black and
# white on alternate rows: the rest keeps the colour as it is.
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
import sys

f = sys.argv[1]
w, h, r, g, b = (int(x) for x in (sys.argv[2:7] or (40, 30, 30, 160, 60)))

def carta(k, v):
    return ("%-8s= %20s" % (k, v)).ljust(80)

testa = "".join([carta("SIMPLE", "T"), carta("BITPIX", 8), carta("NAXIS", 3),
                 carta("NAXIS1", w), carta("NAXIS2", h), carta("NAXIS3", 3),
                 "END".ljust(80)])
testa = testa.ljust(-(-len(testa) // 2880) * 2880).encode("ascii")
dati = bytearray()
for c in (r, g, b):
    for y in range(h):
        dati += bytes([255 if y % 2 else 0]) + bytes([c]) * (w - 1)
dati += b"\0" * (-len(dati) % 2880)
open(f, "wb").write(testa + bytes(dati))
