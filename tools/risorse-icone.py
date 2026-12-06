#!/usr/bin/env python3
# =============================================================================
# tools/risorse-icone.py - the icon of Gestione risorse (voce 143): a crystal
# chip with a green graph line across it, the style of icone-cristallo.py
#
#     python3 tools/risorse-icone.py
#
# Writes exwin/icon/baseapp/risorse_64.ico and risorse_128.ico through
# tools/png2ico.py (the PNG master in the scratch folder given by TMPDIR).
# Drawn at 1024 and reduced: the reduction is the antialiasing.
# =============================================================================
import os
import subprocess
import sys
import tempfile
from PIL import Image, ImageDraw

M = 1024
QUI = os.path.dirname(os.path.abspath(__file__))


def pt(p):
    return (p[0] * M, p[1] * M)


def faccia(img, punti, colore, alfa=235, bordo=(255, 255, 255, 150), spessore=6):
    lay = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    pp = [pt(p) for p in punti]
    d.polygon(pp, fill=colore + (alfa,))
    if bordo:
        d.line(pp + [pp[0]], fill=bordo, width=spessore, joint="curve")
    img.alpha_composite(lay)


def chip():
    img = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    # the pins: four per side, silver
    for i in range(4):
        c = 0.29 + i * 0.14
        for x0, y0, x1, y1 in ((c - 0.03, 0.06, c + 0.03, 0.20), (c - 0.03, 0.80, c + 0.03, 0.94),
                               (0.06, c - 0.03, 0.20, c + 0.03), (0.80, c - 0.03, 0.94, c + 0.03)):
            d.rounded_rectangle((x0 * M, y0 * M, x1 * M, y1 * M), radius=14,
                                fill=(200, 210, 225, 255), outline=(110, 120, 140, 255), width=6)
    # the body: blue crystal facets lit from the upper left
    a, b = 0.17, 0.83
    cen = (0.5, 0.5)
    faccia(img, [(a, a), (b, a), cen], (90, 150, 230))          # top, light
    faccia(img, [(a, a), cen, (a, b)], (60, 115, 205))          # left
    faccia(img, [(b, a), (b, b), cen], (35, 75, 160))           # right, dark
    faccia(img, [(a, b), cen, (b, b)], (25, 55, 130))           # bottom, darkest
    faccia(img, [(0.30, 0.30), (0.70, 0.30), (0.70, 0.70), (0.30, 0.70)],
           (20, 35, 70), alfa=215, bordo=(170, 210, 255, 200), spessore=8)
    # the graph: a green line with its light
    linea = [(0.32, 0.62), (0.40, 0.55), (0.46, 0.60), (0.53, 0.41), (0.59, 0.50), (0.68, 0.36)]
    d = ImageDraw.Draw(img)
    d.line([pt(p) for p in linea], fill=(60, 230, 110, 255), width=34, joint="curve")
    d.line([pt(p) for p in linea], fill=(190, 255, 205, 255), width=10, joint="curve")
    # the shine on the upper left edge
    faccia(img, [(a, a), (0.42, a), (a, 0.42)], (255, 255, 255), alfa=70, bordo=None)
    return img


def main():
    img = chip()
    tmp = tempfile.mkdtemp()
    png = os.path.join(tmp, "risorse-1024.png")
    img.save(png)
    for lato in (64, 128):
        out = os.path.join(QUI, "..", "exwin", "icon", "baseapp", "risorse_%d.ico" % lato)
        subprocess.check_call([sys.executable, os.path.join(QUI, "png2ico.py"), png, out, str(lato)])
        print("scritta", os.path.normpath(out))


if __name__ == "__main__":
    main()
