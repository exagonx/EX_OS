#!/usr/bin/env python3
# =============================================================================
# tools/libreoffice-exos/icone.py - ExOffice's crystal icons and its splash
#
#     python3 tools/libreoffice-exos/icone.py <cartella>
#
# ! "LibreOffice" is The Document Foundation's trademark, and so are its
# logos: the build changed by us goes out as ExOffice (the user, 5 December
# 2026: "Chiamalo ExOffice"), like Exilla and Exbird. Same low-poly crystal
# as tools/icone-cristallo.py (its faccia() and mescola() are used here):
#
#     exoffice   a prism of three colours - the suite, and the Ufficio group
#     writer     a blue sheet with lines of text
#     calc       a green sheet with a grid
#     impress    an orange slide with a bar chart
#     draw       yellow shapes: a triangle over a circle
#     base       a violet cylinder
#     math       a teal sheet with a sigma
#
# Writes <nome>_64.ico and <nome>_128.ico (tools/png2ico.py, the ExWin icon
# format), <nome>-1024.png, and intro.png / intro-highres.png, the splash of
# soffice at the sizes and with the free strip that program/sofficerc gives
# its progress bar (ProgressPosition 30,145 and 30,200), and shell/: the
# logos of the About box and the Start Center (program/shell/*.svg, same
# names and sizes; the icon inside as PNG, the name as SVG text).
# =============================================================================
import base64
import importlib.util
import io
import os
import subprocess
import sys
from PIL import Image, ImageDraw, ImageFont

QUI = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location(
    "icone_cristallo", os.path.join(QUI, "..", "icone-cristallo.py"))
ic = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ic)
M, faccia, mescola = ic.M, ic.faccia, ic.mescola
BIANCO = (255, 255, 255)


def foglio(img, colore, x0=0.20, y0=0.08, x1=0.80, y1=0.92, piega=0.16):
    """a crystal sheet with its corner folded (upper right), lit from the left"""
    chiaro = mescola(colore, BIANCO, 0.45)
    scuro = mescola(colore, (0, 0, 0), 0.25)
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    faccia(img, [(x0, y0), (x1 - piega, y0), (cx, cy)], chiaro)
    faccia(img, [(x1 - piega, y0), (x1, y0 + piega), (cx, cy)], mescola(colore, BIANCO, 0.25))
    faccia(img, [(x1, y0 + piega), (x1, y1), (cx, cy)], scuro)
    faccia(img, [(x1, y1), (x0, y1), (cx, cy)], colore)
    faccia(img, [(x0, y1), (x0, y0), (cx, cy)], mescola(colore, BIANCO, 0.3))
    # the fold
    faccia(img, [(x1 - piega, y0), (x1 - piega, y0 + piega), (x1, y0 + piega)],
           mescola(colore, BIANCO, 0.7), alfa=250)


def lucida(img, punti):
    faccia(img, punti, BIANCO, alfa=110, bordo=None)


def writer():
    img = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    foglio(img, (40, 100, 210))
    for i, lung in enumerate((0.40, 0.48, 0.44, 0.48, 0.30)):
        y = 0.36 + i * 0.10
        faccia(img, [(0.29, y), (0.29 + lung, y), (0.29 + lung, y + 0.04), (0.29, y + 0.04)],
               BIANCO, alfa=235, bordo=None)
    lucida(img, [(0.24, 0.12), (0.42, 0.12), (0.27, 0.30)])
    return img


def calc():
    img = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    foglio(img, (30, 150, 70))
    for r in range(4):
        for c in range(3):
            x, y = 0.28 + c * 0.15, 0.36 + r * 0.12
            faccia(img, [(x, y), (x + 0.12, y), (x + 0.12, y + 0.09), (x, y + 0.09)],
                   BIANCO if r else mescola((30, 150, 70), BIANCO, 0.8),
                   alfa=230, bordo=None)
    lucida(img, [(0.24, 0.12), (0.42, 0.12), (0.27, 0.30)])
    return img


def impress():
    img = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    foglio(img, (230, 100, 20), x0=0.08, y0=0.18, x1=0.92, y1=0.80, piega=0.12)
    for i, h in enumerate((0.16, 0.30, 0.22, 0.38)):
        x = 0.24 + i * 0.14
        faccia(img, [(x, 0.70 - h), (x + 0.09, 0.70 - h), (x + 0.09, 0.70), (x, 0.70)],
               BIANCO, alfa=235, bordo=None)
    # the stand
    faccia(img, [(0.47, 0.80), (0.53, 0.80), (0.58, 0.95), (0.42, 0.95)], (120, 60, 20), alfa=240)
    lucida(img, [(0.12, 0.22), (0.32, 0.22), (0.15, 0.38)])
    return img


def draw():
    img = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    giallo, viola = (245, 195, 30), (150, 70, 190)
    # a circle of facets, then a triangle over it
    import math
    cx, cy, r, n = 0.58, 0.60, 0.30, 10
    pts = [(cx + r * math.cos(2 * math.pi * k / n), cy + r * math.sin(2 * math.pi * k / n)) for k in range(n)]
    for k in range(n):
        faccia(img, [(cx, cy), pts[k], pts[(k + 1) % n]],
               mescola(viola, BIANCO, 0.15 + 0.4 * ((k + 3) % n) / n))
    faccia(img, [(0.30, 0.08), (0.58, 0.62), (0.04, 0.62)], mescola(giallo, BIANCO, 0.25))
    faccia(img, [(0.30, 0.08), (0.30, 0.62), (0.04, 0.62)], giallo)
    lucida(img, [(0.30, 0.14), (0.38, 0.30), (0.30, 0.34)])
    return img


def base():
    img = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    viola = (110, 50, 170)
    for i in range(3):
        y = 0.20 + i * 0.22
        faccia(img, [(0.20, y + 0.08), (0.80, y + 0.08), (0.80, y + 0.24), (0.20, y + 0.24)],
               mescola(viola, BIANCO, 0.1 + 0.1 * i))
        faccia(img, [(0.50, y + 0.24), (0.80, y + 0.24), (0.80, y + 0.08), (0.50, y + 0.08)],
               mescola(viola, (0, 0, 0), 0.25), alfa=200)
    # the top: a flat hexagon
    faccia(img, [(0.20, 0.28), (0.35, 0.18), (0.65, 0.18), (0.80, 0.28), (0.65, 0.38), (0.35, 0.38)],
           mescola(viola, BIANCO, 0.55))
    lucida(img, [(0.25, 0.30), (0.40, 0.22), (0.38, 0.34)])
    return img


def math_():
    img = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    foglio(img, (20, 140, 150))
    # the sigma, as five strokes
    s = [(0.66, 0.34), (0.32, 0.34), (0.50, 0.55), (0.32, 0.76), (0.66, 0.76)]
    d = ImageDraw.Draw(img)
    d.line([ic.pt(p) for p in s], fill=BIANCO + (240,), width=60, joint="curve")
    lucida(img, [(0.24, 0.12), (0.42, 0.12), (0.27, 0.30)])
    return img


def exoffice():
    """a prism: three faces, Writer's blue, Calc's green, Impress's orange"""
    img = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    blu, verde, arancio = (40, 100, 210), (30, 150, 70), (230, 100, 20)
    alto, sin, des, giu, mezzo = (0.50, 0.05), (0.08, 0.32), (0.92, 0.32), (0.50, 0.95), (0.50, 0.42)
    faccia(img, [alto, sin, mezzo], mescola(blu, BIANCO, 0.45))
    faccia(img, [alto, mezzo, des], mescola(arancio, BIANCO, 0.35))
    faccia(img, [sin, (0.08, 0.68), mezzo], blu)
    faccia(img, [(0.08, 0.68), giu, mezzo], mescola(verde, BIANCO, 0.2))
    faccia(img, [mezzo, giu, (0.92, 0.68)], verde)
    faccia(img, [mezzo, (0.92, 0.68), des], arancio)
    lucida(img, [(0.47, 0.10), (0.20, 0.30), (0.44, 0.36)])
    return img


DISEGNI = (("exoffice", exoffice), ("writer", writer), ("calc", calc), ("impress", impress),
           ("draw", draw), ("base", base), ("math", math_))


def carattere(lato, grassetto=True):
    for d in (os.path.expanduser("~/ex_os/cross_build/qt5-exos64/exos/qt5/lib/fonts"),
              "/usr/share/fonts/truetype/dejavu"):
        f = os.path.join(d, "DejaVuSans-Bold.ttf" if grassetto else "DejaVuSans.ttf")
        if os.path.exists(f):
            return ImageFont.truetype(f, lato)
    return ImageFont.load_default()


def intro(prisma, larg, alt, barra_y, out):
    """the splash: name and icon above the strip of the progress bar"""
    img = Image.new("RGBA", (larg, alt), (250, 250, 252, 255))
    d = ImageDraw.Draw(img)
    for y in range(alt):                     # a light vertical gradient
        t = y / alt
        d.line([(0, y), (larg, y)], fill=(int(250 - 20 * t), int(250 - 12 * t), 255, 255))
    lato = barra_y - 24
    icona = prisma.resize((lato, lato), Image.LANCZOS)
    img.alpha_composite(icona, (larg - lato - 24, 10))
    f = carattere(int(lato * 0.55))
    d.text((30, 14), "ExOffice", font=f, fill=(30, 50, 110, 255))
    d.text((32, 14 + int(lato * 0.62)), "per EX-OS", font=carattere(int(lato * 0.22), False),
           fill=(80, 90, 120, 255))
    img.save(out)


def png_in_svg(img, lato):
    b = io.BytesIO()
    img.resize((lato, lato), Image.LANCZOS).save(b, "PNG")
    return base64.b64encode(b.getvalue()).decode("ascii")


def logo_svg(prisma, colore):
    """345.611 x 71.5, as LibreOffice's logo.svg: the prism, then the name"""
    return ('<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" '
            'width="345.611" height="71.5" viewBox="0 0 345.611 71.5">\n'
            '  <image x="2" y="2" width="67" height="67" xlink:href="data:image/png;base64,%s"/>\n'
            '  <text x="82" y="54" font-family="DejaVu Sans, sans-serif" font-weight="bold" '
            'font-size="50" fill="%s">ExOffice</text>\n</svg>\n' % (png_in_svg(prisma, 134), colore))


def about_svg(prisma):
    """the About box's picture: the prism, large, on its own"""
    return ('<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" '
            'width="372.72406mm" height="354.72815mm" viewBox="0 0 372.72406 354.72815">\n'
            '  <image x="18" y="9" width="336" height="336" xlink:href="data:image/png;base64,%s"/>\n'
            '</svg>\n' % png_in_svg(prisma, 512))


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    png2ico = os.path.join(QUI, "..", "png2ico.py")
    for nome, fai in DISEGNI:
        img = fai()
        p = os.path.join(out, "%s-1024.png" % nome)
        img.save(p)
        for lato in (64, 128):
            img.resize((lato * 2, lato * 2), Image.LANCZOS).save(os.path.join(out, "_t.png"))
            subprocess.run([sys.executable, png2ico, os.path.join(out, "_t.png"),
                            os.path.join(out, "%s_%d.ico" % (nome, lato)), str(lato)], check=True)
        os.remove(os.path.join(out, "_t.png"))
    prisma = exoffice()
    intro(prisma, 644, 199, 145, os.path.join(out, "intro.png"))
    intro(prisma, 990, 254, 200, os.path.join(out, "intro-highres.png"))
    sh = os.path.join(out, "shell")
    os.makedirs(sh, exist_ok=True)
    for nome, colore in (("logo.svg", "#1e326e"), ("logo-sc.svg", "#1e326e"),
                         ("logo_inverted.svg", "#ffffff"), ("logo-sc_inverted.svg", "#ffffff")):
        with open(os.path.join(sh, nome), "w") as f:
            f.write(logo_svg(prisma, colore))
    with open(os.path.join(sh, "about.svg"), "w") as f:
        f.write(about_svg(prisma))
    print("icone di ExOffice in", out)


if __name__ == "__main__":
    main()
