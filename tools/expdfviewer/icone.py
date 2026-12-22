#!/usr/bin/env python3
# =============================================================================
# tools/expdfviewer/icone.py - the icon of ExPdfViewer (voce 188): a sheet of
# light-blue crystal with its corner folded, red "PDF" on it and a lens of
# light over the lines of text, the style of tools/exirc-icone.py
#
#     python3 tools/expdfviewer/icone.py
#
# Writes tools/expdfviewer/expdfviewer_64.ico and _128.ico through
# tools/png2ico.py (su-cd.sh puts them in /exos/share/expdfviewer with the
# poppler package). Drawn at 1024 and reduced: the reduction is the
# antialiasing.
# =============================================================================
import os
import subprocess
import sys
import tempfile
from PIL import Image, ImageDraw, ImageFont

M = 1024
QUI = os.path.dirname(os.path.abspath(__file__))
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"


def p(x, y):
    return (x * M, y * M)


def disegna():
    img = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    lay = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    # the sheet, the corner folded at the top right
    foglio = [p(0.16, 0.06), p(0.64, 0.06), p(0.84, 0.26), p(0.84, 0.94), p(0.16, 0.94)]
    d.polygon(foglio, fill=(200, 225, 255, 235))
    d.polygon([p(0.16, 0.06), p(0.64, 0.06), p(0.58, 0.40), p(0.16, 0.50)], fill=(240, 248, 255, 120))
    d.polygon([p(0.64, 0.06), p(0.64, 0.26), p(0.84, 0.26)], fill=(150, 185, 230, 255))
    d.line(foglio + [foglio[0]], fill=(255, 255, 255, 200), width=14, joint="curve")
    img.alpha_composite(lay)
    d = ImageDraw.Draw(img)
    # the red band with PDF
    d.rounded_rectangle((0.22 * M, 0.30 * M, 0.78 * M, 0.50 * M), radius=int(0.04 * M), fill=(200, 40, 40, 255))
    f = ImageFont.truetype(FONT, int(0.16 * M))
    w = d.textlength("PDF", font=f)
    d.text(((M - w) / 2, 0.315 * M), "PDF", font=f, fill=(255, 255, 255, 255))
    # the lines of text
    for i, y in enumerate((0.58, 0.66, 0.74, 0.82)):
        d.rounded_rectangle((0.24 * M, y * M, (0.76 - (0.14 if i == 3 else 0)) * M, (y + 0.035) * M),
                            radius=int(0.015 * M), fill=(70, 100, 150, 255))
    # the lens
    lente = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    l = ImageDraw.Draw(lente)
    cx, cy, r = 0.62, 0.72, 0.17
    l.line([p(cx + r * 0.7, cy + r * 0.7), p(0.95, 0.97)], fill=(60, 60, 70, 255), width=int(0.07 * M))
    l.ellipse(((cx - r) * M, (cy - r) * M, (cx + r) * M, (cy + r) * M), fill=(180, 230, 255, 110),
              outline=(40, 70, 130, 255), width=int(0.035 * M))
    l.ellipse(((cx - r * 0.6) * M, (cy - r * 0.7) * M, (cx - r * 0.05) * M, (cy - r * 0.25) * M), fill=(255, 255, 255, 150))
    img.alpha_composite(lente)
    return img


def main():
    img = disegna()
    tmp = tempfile.mkdtemp()
    png = os.path.join(tmp, "expdfviewer-1024.png")
    img.save(png)
    for lato in (64, 128):
        out = os.path.join(QUI, "expdfviewer_%d.ico" % lato)
        subprocess.check_call([sys.executable, os.path.join(QUI, "..", "png2ico.py"), png, out, str(lato)])
        print("scritta", os.path.normpath(out))


if __name__ == "__main__":
    main()
