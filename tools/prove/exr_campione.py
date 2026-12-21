#!/usr/bin/env python3
# tools/prove/exr_campione.py FILE.exr [W H R G B] - a flat-colour OpenEXR
# picture for the tests (voce 186): scanline, uncompressed, three HALF
# channels B G R, the 8-bit sRGB colour turned into linear light as EXR
# stores it. Nothing on the build machine writes EXR; the format is small.
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
import struct, sys

def lineare(c):
    c /= 255.0
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4

def attr(nome, tipo, dati):
    return nome.encode() + b"\0" + tipo.encode() + b"\0" + struct.pack("<i", len(dati)) + dati

f = sys.argv[1]
w, h, r, g, b = (int(x) for x in (sys.argv[2:7] or (40, 30, 30, 160, 60)))
canali = b"".join(n + b"\0" + struct.pack("<iBBBBii", 1, 0, 0, 0, 0, 1, 1) for n in (b"B", b"G", b"R")) + b"\0"
testa = b"\x76\x2f\x31\x01" + struct.pack("<I", 2)
testa += attr("channels", "chlist", canali)
testa += attr("compression", "compression", b"\0")
testa += attr("dataWindow", "box2i", struct.pack("<iiii", 0, 0, w - 1, h - 1))
testa += attr("displayWindow", "box2i", struct.pack("<iiii", 0, 0, w - 1, h - 1))
testa += attr("lineOrder", "lineOrder", b"\0")
testa += attr("pixelAspectRatio", "float", struct.pack("<f", 1.0))
testa += attr("screenWindowCenter", "v2f", struct.pack("<ff", 0.0, 0.0))
testa += attr("screenWindowWidth", "float", struct.pack("<f", 1.0))
testa += b"\0"
riga = b"".join(struct.pack("<e", lineare(c)) * w for c in (b, g, r))
inizio = len(testa) + 8 * h
blocco = 8 + len(riga)
tavola = b"".join(struct.pack("<Q", inizio + y * blocco) for y in range(h))
corpo = b"".join(struct.pack("<ii", y, len(riga)) + riga for y in range(h))
open(f, "wb").write(testa + tavola + corpo)
