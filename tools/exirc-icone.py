#!/usr/bin/env python3
# =============================================================================
# tools/exirc-icone.py - the icon of exirc (voce 166): two crystal speech
# bubbles, the front one with a "#" of light - a channel, the style of
# tools/risorse-icone.py
#
#     python3 tools/exirc-icone.py
#
# Writes exwin/icon/baseapp/exirc_64.ico and exirc_128.ico through
# tools/png2ico.py. Drawn at 1024 and reduced: the reduction is the
# antialiasing.
# =============================================================================
import os
import subprocess
import sys
import tempfile
from PIL import Image, ImageDraw

M = 1024
QUI = os.path.dirname(os.path.abspath(__file__))


def r(x0, y0, x1, y1):
    return (x0 * M, y0 * M, x1 * M, y1 * M)


def fumetto(img, box, coda, scuro, chiaro, alfa=235):
    """A rounded bubble with its tail, a lighter upper half (the facet)."""
    lay = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    d.rounded_rectangle(r(*box), radius=int(0.12 * M), fill=scuro + (alfa,))
    d.polygon([(x * M, y * M) for x, y in coda], fill=scuro + (alfa,))
    x0, y0, x1, y1 = box
    d.rounded_rectangle(r(x0 + 0.02, y0 + 0.02, x1 - 0.02, (y0 + y1) / 2), radius=int(0.10 * M),
                        fill=chiaro + (110,))
    d.rounded_rectangle(r(*box), radius=int(0.12 * M), outline=(255, 255, 255, 170), width=8)
    img.alpha_composite(lay)


def disegna():
    img = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    # the back bubble: green, upper right, tail to the right
    fumetto(img, (0.38, 0.10, 0.94, 0.52), [(0.78, 0.50), (0.90, 0.64), (0.66, 0.50)],
            (40, 150, 90), (150, 240, 180))
    # the front bubble: blue, lower left, tail to the left
    fumetto(img, (0.06, 0.32, 0.72, 0.82), [(0.18, 0.80), (0.10, 0.96), (0.34, 0.80)],
            (40, 90, 190), (140, 190, 255))
    # the "#" of light
    d = ImageDraw.Draw(img)
    cx, cy, s = 0.39, 0.57, 0.15
    for colore, w in (((20, 40, 100, 255), 62), ((235, 245, 255, 255), 40)):
        for dx in (-0.05, 0.05):
            d.line([((cx + dx + 0.02) * M, (cy - s) * M), ((cx + dx - 0.02) * M, (cy + s) * M)], fill=colore, width=w)
        for dy in (-0.055, 0.055):
            d.line([((cx - s) * M, (cy + dy) * M), ((cx + s) * M, (cy + dy) * M)], fill=colore, width=w)
    return img


def main():
    img = disegna()
    tmp = tempfile.mkdtemp()
    png = os.path.join(tmp, "exirc-1024.png")
    img.save(png)
    for lato in (64, 128):
        out = os.path.join(QUI, "..", "exwin", "icon", "baseapp", "exirc_%d.ico" % lato)
        subprocess.check_call([sys.executable, os.path.join(QUI, "png2ico.py"), png, out, str(lato)])
        print("scritta", os.path.normpath(out))


if __name__ == "__main__":
    main()
