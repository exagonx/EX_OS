#!/usr/bin/env python3
# =============================================================================
# tools/icone-cristallo.py - the icons of Exilla (a crystal fox) and Exbird
# (a crystal sparrow), the user's choice of 30 November 2026
#
#     python3 tools/icone-cristallo.py <cartella>
#
# Writes <cartella>/exilla-<lato>.png and exbird-<lato>.png for the sides
# Gecko's branding wants (16 22 24 32 48 64 128 256) and the 1024 master.
# Low-poly: every facet a translucent polygon with a light edge, lit from
# the upper left. Drawn at 1024 and reduced (the reduction is the
# antialiasing). The ExWin .ico come from tools/png2ico.py.
# =============================================================================
import os
import sys
from PIL import Image, ImageDraw

M = 1024
LATI = (16, 22, 24, 32, 48, 64, 128, 256)


def pt(p):
    return (p[0] * M, p[1] * M)


def specchio(p):
    return (1.0 - p[0], p[1])


def faccia(img, punti, colore, alfa=235, bordo=(255, 255, 255, 150), spessore=6):
    lay = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    pp = [pt(p) for p in punti]
    d.polygon(pp, fill=colore + (alfa,))
    if bordo:
        d.line(pp + [pp[0]], fill=bordo, width=spessore, joint="curve")
    img.alpha_composite(lay)


def mescola(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


# --- the fox: front, amber crystal --------------------------------------------
def volpe():
    img = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    scuro, medio, chiaro, bianco = (150, 50, 10), (235, 110, 30), (255, 175, 80), (255, 238, 210)
    blu = (30, 40, 90)
    P = {
        "punta": (0.17, 0.06), "esterno": (0.10, 0.44), "interno": (0.38, 0.29),
        "orecchio": (0.25, 0.33), "fronte": (0.50, 0.30), "centro": (0.50, 0.55),
        "occhio": (0.33, 0.53), "guancia": (0.04, 0.58), "mandibola": (0.24, 0.74),
        "muso": (0.41, 0.70), "naso": (0.50, 0.85), "mento": (0.50, 0.95),
    }

    def lato(p, destro):
        return specchio(p) if destro else p

    for destro in (False, True):
        k = 0.18 if destro else 0.0          # the right side a little darker
        f = lambda *n: [lato(P[x], destro) for x in n]
        c = lambda a, b, t: mescola(a, b, min(1.0, t + k))
        faccia(img, f("punta", "esterno", "interno"), c(chiaro, medio, 0.1))
        faccia(img, f("punta", "orecchio", "interno"), c(scuro, blu, 0.2), alfa=245)
        faccia(img, f("interno", "fronte", "centro"), c(chiaro, medio, 0.0))
        faccia(img, f("esterno", "interno", "occhio"), c(medio, chiaro, 0.4))
        faccia(img, f("interno", "centro", "occhio"), c(chiaro, bianco, 0.15))
        faccia(img, f("esterno", "occhio", "guancia"), c(medio, scuro, 0.15))
        faccia(img, f("guancia", "occhio", "mandibola"), c(medio, scuro, 0.45))
        faccia(img, f("occhio", "centro", "muso"), c(medio, chiaro, 0.55))
        faccia(img, f("occhio", "muso", "mandibola"), c(bianco, chiaro, 0.25))
        faccia(img, f("mandibola", "muso", "mento"), c(bianco, chiaro, 0.45))
        faccia(img, f("centro", "muso", "naso"), c(bianco, chiaro, 0.05))
        faccia(img, f("muso", "naso", "mento"), c(bianco, chiaro, 0.3))
        # the eye: a dark almond, with a glint
        ex, ey = lato(P["occhio"], destro)
        dx = 0.035 if not destro else -0.035
        faccia(img, [(ex + dx - 0.055, ey - 0.005), (ex + dx, ey - 0.03),
                     (ex + dx + 0.05, ey + 0.01), (ex + dx, ey + 0.022)],
               blu, alfa=250, bordo=None)
        faccia(img, [(ex + dx - 0.012, ey - 0.012), (ex + dx + 0.004, ey - 0.02),
                     (ex + dx + 0.002, ey - 0.004)], (255, 255, 255), alfa=230, bordo=None)
    faccia(img, [(0.455, 0.83), (0.545, 0.83), (0.50, 0.885)], blu, alfa=250,
           bordo=(255, 255, 255, 90), spessore=3)
    # a shine across the forehead
    faccia(img, [(0.42, 0.33), (0.50, 0.31), (0.47, 0.45)], (255, 255, 255), alfa=110, bordo=None)
    return img


# --- the sparrow: side view facing left, blue crystal --------------------------
def passero():
    img = Image.new("RGBA", (M, M), (0, 0, 0, 0))
    scuro, medio, chiaro, bianco = (20, 60, 150), (50, 130, 220), (120, 195, 250), (225, 245, 255)
    oro = (250, 190, 60)
    P = {
        "becco": (0.07, 0.40), "becco_su": (0.21, 0.33), "becco_giu": (0.21, 0.45),
        "bocca": (0.20, 0.395), "testa": (0.33, 0.17), "nuca": (0.50, 0.21),
        "occhio": (0.31, 0.32), "gola": (0.29, 0.53), "petto": (0.36, 0.72),
        "ventre": (0.56, 0.82), "dorso": (0.63, 0.36), "spalla": (0.47, 0.42),
        "ala": (0.86, 0.60), "ala_giu": (0.66, 0.66), "coda_su": (0.98, 0.58),
        "coda_giu": (0.95, 0.76), "coda": (0.74, 0.70), "sotto": (0.68, 0.80),
    }
    f = lambda *n: [P[x] for x in n]
    faccia(img, f("becco", "becco_su", "bocca"), oro, alfa=245)
    faccia(img, f("becco", "bocca", "becco_giu"), mescola(oro, (180, 110, 20), 0.5), alfa=245)
    faccia(img, f("becco_su", "testa", "occhio"), mescola(chiaro, bianco, 0.3))
    faccia(img, f("testa", "nuca", "occhio"), chiaro)
    faccia(img, f("nuca", "spalla", "occhio"), mescola(medio, chiaro, 0.5))
    faccia(img, f("becco_su", "occhio", "becco_giu"), mescola(chiaro, bianco, 0.5))
    faccia(img, f("occhio", "spalla", "gola"), mescola(bianco, chiaro, 0.4))
    faccia(img, f("becco_giu", "occhio", "gola"), bianco)
    faccia(img, f("nuca", "dorso", "spalla"), medio)
    faccia(img, f("gola", "spalla", "petto"), mescola(bianco, chiaro, 0.6))
    faccia(img, f("petto", "spalla", "ventre"), mescola(chiaro, medio, 0.3))
    faccia(img, f("ventre", "spalla", "ala_giu"), mescola(medio, scuro, 0.2))
    faccia(img, f("ventre", "ala_giu", "sotto"), mescola(medio, scuro, 0.5))
    faccia(img, f("sotto", "ala_giu", "coda"), scuro)
    faccia(img, f("coda", "coda_su", "coda_giu"), mescola(scuro, (10, 30, 80), 0.3))
    # the wing over the body: three feathers of crystal
    faccia(img, f("spalla", "dorso", "ala"), mescola(medio, chiaro, 0.25))
    faccia(img, f("spalla", "ala", "ala_giu"), mescola(scuro, medio, 0.4))
    faccia(img, [P["dorso"], (0.80, 0.47), P["ala"]], mescola(chiaro, bianco, 0.2), alfa=200)
    # the eye
    ex, ey = P["occhio"]
    faccia(img, [(ex - 0.03, ey), (ex, ey - 0.03), (ex + 0.03, ey), (ex, ey + 0.03)],
           (15, 25, 60), alfa=250, bordo=None)
    faccia(img, [(ex - 0.012, ey - 0.012), (ex + 0.002, ey - 0.02), (ex, ey - 0.002)],
           (255, 255, 255), alfa=230, bordo=None)
    # the legs
    d = ImageDraw.Draw(img)
    for a, b in (((0.47, 0.81), (0.45, 0.93)), ((0.54, 0.83), (0.55, 0.94))):
        d.line([pt(a), pt(b)], fill=mescola(oro, (180, 110, 20), 0.4) + (255,), width=16)
    # a shine on the head
    faccia(img, [(0.30, 0.21), (0.38, 0.19), (0.33, 0.27)], (255, 255, 255), alfa=120, bordo=None)
    return img


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    for nome, fai in (("exilla", volpe), ("exbird", passero)):
        img = fai()
        img.save(os.path.join(out, "%s-1024.png" % nome))
        for l in LATI:
            img.resize((l, l), Image.LANCZOS).save(os.path.join(out, "%s-%d.png" % (nome, l)))
    print("icone in", out)


if __name__ == "__main__":
    main()
