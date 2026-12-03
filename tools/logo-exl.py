#!/usr/bin/env python3
# =============================================================================
# tools/logo-exl.py - the boot logo in a form the kernel reads by itself:
# /boot/logo.exl (voce 150, the user, 3 December 2026: "il kernel non legge il
# png, crea un formato che possa essere letto dal kernel durante l'avvio")
#
#     python3 tools/logo-exl.py [PNG [OUT]]
#         PNG  default ex_os_logo/exos_logo_trasparente.png (the one WITH the
#              writing EX-OS, the user's choice)
#         OUT  default $EXOS_FUORI/build/logo.exl
#     LOGO_ALTEZZA=N  reduce the picture to N rows first (the kernel never
#                     enlarges: at 800x600 it wants 312)
#     LOGO_COLORI=N   N colours instead of 256
#     The boot floppy has a lighter copy (the user: "il logo sul floppy non e'
#     indispensabile, puoi scendere la qualita'"): Makefile, logo-floppy.exl.
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The format, the contract with kernel/arch/x86/vga_logo.c:
#     +0   'EXLOGO1\0'
#     +8   width, height                    16 bit little endian each
#     +12  colour of the screen around it   0x00RRGGBB, 32 bit
#     +16  colours in the palette (1..256)  16 bit
#     +18  0                                16 bit, for later
#     +20  0                                32 bit, for later
#     +24  the palette, 3 bytes (R, G, B) per colour
#     then one EXLZ block (tools/lz4exos.py, the same as rdboot.lz4): width
#          times height bytes, one palette index per pixel, row after row.
#
# ! THE TRANSPARENCY IS RESOLVED HERE, NOT IN THE KERNEL: the picture is laid
# on the screen colour before it is reduced to 256 colours, so the kernel
# copies colours and never mixes alpha. The glow around the crystal fades into
# the same colour the kernel fills the screen with: no edge where it ends.
# ! CROPPED TO THE DRAWING: the empty border of the PNG would only be bytes
# on a boot floppy that has about 100 KB to spare.
# =============================================================================
import os
import struct
import subprocess
import sys

try:
    from PIL import Image
except ImportError:
    sys.exit("logo-exl.py: serve Pillow (python3-pil)")

SCHERMO = (6, 10, 24)          # the screen around the logo: night blue

radice = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
png = sys.argv[1] if len(sys.argv) > 1 else os.path.join(radice, "ex_os_logo", "exos_logo_trasparente.png")
fuori = os.environ.get("EXOS_FUORI", os.path.expanduser("~/ex_os"))
out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(fuori, "build", "logo.exl")

im = Image.open(png).convert("RGBA")
box = im.getchannel("A").point(lambda a: 255 if a > 4 else 0).getbbox()
if box is None:
    sys.exit("logo-exl.py: %s e' tutto trasparente" % png)
im = im.crop(box)
fondo = Image.new("RGBA", im.size, SCHERMO + (255,))
fondo.alpha_composite(im)
fondo = fondo.convert("RGB")
alt = int(os.environ.get("LOGO_ALTEZZA", "0") or 0)
if 0 < alt < fondo.size[1]:
    fondo = fondo.resize((max(1, fondo.size[0] * alt // fondo.size[1]), alt), Image.LANCZOS)
colori = max(2, min(256, int(os.environ.get("LOGO_COLORI", "256") or 256)))
q = fondo.quantize(colors=colori, method=Image.MEDIANCUT, dither=Image.NONE)
w, h = q.size
tav = q.getpalette()[:768]
ncol = max(q.getdata()) + 1
indici = q.tobytes()

tmp = out + ".indici"
os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
open(tmp, "wb").write(indici)
r = subprocess.run([sys.executable, os.path.join(radice, "tools", "lz4exos.py"), tmp, tmp + ".lz"],
                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
if r.returncode != 0:
    sys.exit("logo-exl.py: lz4exos.py: " + r.stdout.decode(errors="replace"))
blocco = open(tmp + ".lz", "rb").read()
os.remove(tmp); os.remove(tmp + ".lz")

colore = (SCHERMO[0] << 16) | (SCHERMO[1] << 8) | SCHERMO[2]
testa = b"EXLOGO1\0" + struct.pack("<HHIHHI", w, h, colore, ncol, 0, 0)
with open(out, "wb") as f:
    f.write(testa + bytes(tav[:ncol * 3]) + blocco)
print("[OK] %s: %dx%d, %d colori, %d byte" % (out, w, h, ncol, os.path.getsize(out)))
