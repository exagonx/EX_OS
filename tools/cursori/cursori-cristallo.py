#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# =============================================================================
# tools/cursori/cursori-cristallo.py - the crystal pointers, drawn smooth
# (voce 139, 30 November 2026)
#
#     python3 tools/cursori/cursori-cristallo.py <cartella-png> [lato]
#     python3 tools/cursori/png2c.py <cartella-png> drivers/wserver/cursori/ex_cursor_data.c
#
# The user's first example (exwin/icon/exos-cursori.zip, tools/cursori/
# gen_cursors.py) is pixel art: the same shapes, palette and frames here, but
# as polygons drawn 8 times larger and reduced - round joins, soft edges in
# the alpha, a blurred shadow - so they are not stepped ("se riesci a
# renderlo meno squadrato sarebbe bello"). Same file names as the example:
# png2c.py (the user's) turns them into ex_cursor_data.c. The C data is in
# the repository: the build machine has no PIL.
# =============================================================================
import math
import os
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

K = 8                                   # drawn K times larger, then reduced

# the user's palette (README of the example)
CONTORNO = (0x0C, 0x26, 0x38, 255)
RIFLESSO = (0xFF, 0xFF, 0xFF, 245)
CHIARO = (0xD6, 0xF5, 0xFF, 225)
MEDIO = (0x80, 0xD0, 0xF0, 215)
PROFONDO = (0x26, 0x92, 0xC6, 228)
VUOTO = (0xC8, 0xEE, 0xFF, 85)
SABBIA_LUCE = (0xFF, 0xEC, 0xA0, 255)
SABBIA = (0xF4, 0xC0, 0x46, 255)
SABBIA_OMBRA = (0xCC, 0x8A, 0x1E, 255)


def tela(lato):
    return Image.new("RGBA", (lato * K, lato * K), (0, 0, 0, 0))


def sc(punti, dx=0.0, dy=0.0, s=1.0):
    return [((x * s + dx) * K, (y * s + dy) * K) for x, y in punti]


def maschera(lato, punti):
    m = Image.new("L", (lato * K, lato * K), 0)
    ImageDraw.Draw(m).polygon(punti, fill=255)
    return m


def gradiente(lato, c1, c2, verticale=False):
    """c1 at the upper left, c2 at the lower right (or top -> bottom)"""
    g = Image.new("RGBA", (lato * K, lato * K))
    d = ImageDraw.Draw(g)
    n = lato * K
    for i in range(n * (1 if verticale else 2)):
        t = i / (n * (1 if verticale else 2) - 1)
        c = tuple(int(c1[j] + (c2[j] - c1[j]) * t) for j in range(4))
        if verticale:
            d.line([(0, i), (n, i)], fill=c)
        else:
            d.line([(i, 0), (0, i)], fill=c)       # diagonal bands
    return g


def riempi(img, m, colore_o_img):
    if isinstance(colore_o_img, tuple):
        src = Image.new("RGBA", img.size, colore_o_img)
    else:
        src = colore_o_img
    strato = Image.new("RGBA", img.size, (0, 0, 0, 0))
    strato.paste(src, (0, 0), m)
    a = ImageChops.multiply(strato.getchannel("A"), m)
    strato.putalpha(a)
    img.alpha_composite(strato)


def contorno(img, punti, spessore=1.15, colore=CONTORNO):
    """the outline with round joins: lines plus a disc at every vertex"""
    d = ImageDraw.Draw(img)
    w = spessore * K
    chiuso = punti + [punti[0]]
    for a, b in zip(chiuso, chiuso[1:]):
        d.line([a, b], fill=colore, width=int(round(w)))
    r = w / 2
    for x, y in punti:
        d.ellipse([x - r, y - r, x + r, y + r], fill=colore)


def con_ombra(img):
    """the user's shadow (+1,+1 alpha 72, +2,+2 alpha 30), blurred"""
    a = img.getchannel("A")
    om = Image.new("RGBA", img.size, (0, 0, 0, 0))
    nero = Image.new("RGBA", img.size, (0, 0, 0, 255))
    m = a.point(lambda v: v * 80 // 255)
    m = ImageChops.offset(m, int(1.3 * K), int(1.3 * K)).filter(ImageFilter.GaussianBlur(0.9 * K))
    om.paste(nero, (0, 0), m)
    om.alpha_composite(img)
    return om


def riduci(img, lato):
    # ! BOX, NOT LANCZOS: Lanczos rings, and left pixels of alpha 1-4 around
    # every shape - invisible, but they change the screen under them, and
    # tools/qemu_drive.py finds the pointer by the first changed pixel
    r = img.resize((lato, lato), Image.BOX)
    r.putalpha(r.getchannel("A").point(lambda v: 0 if v < 8 else v))
    return r


# --- the arrow -----------------------------------------------------------------
FRECCIA = [(1.5, 1.5), (1.5, 21.0), (6.3, 16.6), (9.6, 24.2), (12.6, 22.9),
           (9.4, 15.6), (15.8, 15.6)]


def freccia(lato=32, dx=0.0, dy=0.0, s=1.0):
    img = tela(lato)
    p = sc(FRECCIA, dx, dy, s)
    m = maschera(lato, p)
    riempi(img, m, gradiente(lato, CHIARO, PROFONDO))
    # the facet: the left half lighter, as light from the upper left
    fac = sc([(1.5, 1.5), (1.5, 21.0), (6.3, 16.6), (5.2, 9.0)], dx, dy, s)
    riempi(img, ImageChops.multiply(m, maschera(lato, fac)), (255, 255, 255, 120))
    # the glint along the left edge
    gl = sc([(2.6, 4.2), (2.6, 15.0), (3.6, 13.4), (3.6, 5.6)], dx, dy, s)
    riempi(img, maschera(lato, gl), RIFLESSO)
    contorno(img, p, 1.2 * s)
    return img


# --- the text beam ---------------------------------------------------------------
def ibeam(lato=32):
    img = tela(lato)
    cx = 15.5
    # stem and the two curved serifs, as one outline
    p = []
    for t in range(0, 11):                       # top serif, left to right
        a = math.pi * (1 - t / 10)
        p.append((cx + 4.2 * math.cos(a), 6.0 - 1.6 * math.sin(a) * 0.0 + (0 if 0 < t < 10 else 0)))
    forma = [(cx - 4.6, 5.0), (cx - 1.6, 6.2), (cx + 1.6, 6.2), (cx + 4.6, 5.0),
             (cx + 4.6, 7.4), (cx + 1.4, 8.0), (cx + 1.4, 23.0), (cx + 4.6, 23.6),
             (cx + 4.6, 26.0), (cx + 1.6, 24.8), (cx - 1.6, 24.8), (cx - 4.6, 26.0),
             (cx - 4.6, 23.6), (cx - 1.4, 23.0), (cx - 1.4, 8.0), (cx - 4.6, 7.4)]
    q = sc(forma)
    m = maschera(lato, q)
    riempi(img, m, gradiente(lato, CHIARO, MEDIO, verticale=True))
    riempi(img, maschera(lato, sc([(cx - 0.9, 8.2), (cx - 0.1, 8.2), (cx - 0.1, 22.8), (cx - 0.9, 22.8)])),
           RIFLESSO)
    contorno(img, q, 1.1)
    return img


# --- the hourglass -------------------------------------------------------------------
def clessidra(lato=32, sopra=1.0, angolo=0.0, s=1.0, dx=0.0, dy=0.0):
    """sopra: how much sand is still in the top bulb (1 = all, 0 = none)"""
    img = tela(lato)
    c = 16.0
    # the glass: two bulbs meeting at the neck, drawn as a smooth outline
    def bulbo(su):
        pts = []
        for i in range(0, 21):
            t = i / 20.0                         # 0 = cap, 1 = neck
            y = 7.0 + 8.2 * t if su else 25.0 - 8.2 * t
            w = 6.4 * (1 - t) ** 0.8 + 1.0 * t
            pts.append((c - w, y))
        dx_ = [(2 * c - x, y) for x, y in reversed(pts)]
        return pts + dx_
    vetro = bulbo(True)[:21] + list(reversed(bulbo(False)[:21])) + \
        [(2 * c - x, y) for x, y in bulbo(False)[:21]] + \
        list(reversed([(2 * c - x, y) for x, y in bulbo(True)[:21]]))
    sab = []
    # top sand: from the neck up to a level
    if sopra > 0.02:
        liv = 15.2 - 8.0 * sopra
        pts = [(x, y) for x, y in bulbo(True)[:21] if y >= liv]
        sab.append(pts + [(2 * c - x, y) for x, y in reversed(pts)])
    if sopra < 0.98:
        liv = 25.0 - 7.6 * (1 - sopra)
        pts = [(x, y) for x, y in bulbo(False)[:21] if y >= liv]
        pts = [(x, y) for x, y in pts]
        sab.append(pts + [(2 * c - x, y) for x, y in reversed(pts)])
    corpo = tela(lato)
    vm = maschera(lato, sc(vetro))
    riempi(corpo, vm, VUOTO)
    for p in sab:
        if len(p) >= 3:
            riempi(corpo, ImageChops.multiply(vm, maschera(lato, sc(p))),
                   gradiente(lato, SABBIA_LUCE, SABBIA_OMBRA, verticale=True))
    if 0.02 < sopra < 0.98:                      # the falling thread
        ImageDraw.Draw(corpo).line(sc([(c, 15.4), (c, 24.6)]), fill=SABBIA, width=int(0.9 * K))
    riempi(corpo, maschera(lato, sc([(c - 5.0, 8.4), (c - 4.0, 8.4), (c - 1.6, 13.6), (c - 2.4, 13.8)])),
           (255, 255, 255, 150))
    contorno(corpo, sc(vetro), 1.0)
    # the caps
    for y in (5.2, 25.0):
        cap = sc([(c - 8.2, y), (c + 8.2, y), (c + 8.2, y + 1.9), (c - 8.2, y + 1.9)])
        riempi(corpo, maschera(lato, cap), gradiente(lato, CHIARO, PROFONDO))
        contorno(corpo, cap, 1.0)
    if angolo:
        corpo = corpo.rotate(-angolo, resample=Image.BICUBIC, center=(c * K, c * K))
    if s != 1.0:
        n = int(lato * K * s)
        corpo = corpo.resize((n, n), Image.LANCZOS)
        img.alpha_composite(corpo, (int(dx * K), int(dy * K)))
        return img
    img.alpha_composite(corpo)
    return img


def occupato(lato=32):
    img = freccia(lato)
    img.alpha_composite(clessidra(lato, 0.55, s=0.5, dx=15.0, dy=14.5))
    return img


# --- shapes the first example did not have: the hand, the resize arrows -----
def bordo_maschera(img_l, spessore):
    """the outline of any mask: grown by the thickness, minus the mask"""
    n = int(spessore * K) | 1
    return ImageChops.subtract(img_l.filter(ImageFilter.MaxFilter(n)), img_l)


def tondo(m, x0, y0, x1, y1, r):
    ImageDraw.Draw(m).rounded_rectangle([x0 * K, y0 * K, x1 * K, y1 * K], radius=r * K, fill=255)


def mano(lato=32):
    """the pointing hand of the links: the hot spot is the tip of the finger"""
    m = Image.new("L", (lato * K, lato * K), 0)
    tondo(m, 9.0, 1.5, 13.4, 18.0, 2.2)          # the index finger, up
    tondo(m, 13.0, 9.6, 17.2, 19.0, 2.1)         # the other three, curled
    tondo(m, 16.8, 10.6, 21.0, 19.6, 2.1)
    tondo(m, 20.6, 12.0, 24.4, 20.6, 1.9)
    tondo(m, 8.6, 15.0, 24.4, 27.5, 4.0)         # the palm
    th = Image.new("L", m.size, 0)               # the thumb, leaning out
    tondo(th, 5.4, 13.5, 9.8, 24.0, 2.2)
    th = th.rotate(28, resample=Image.BICUBIC, center=(9.0 * K, 24.0 * K))
    m = ImageChops.lighter(m, th)
    img = tela(lato)
    riempi(img, m, gradiente(lato, CHIARO, PROFONDO))
    riempi(img, maschera(lato, sc([(10.2, 3.6), (11.0, 3.2), (11.0, 15.0), (10.2, 15.0)])), RIFLESSO)
    # the creases between the fingers
    d = ImageDraw.Draw(img)
    for x in (13.2, 17.0, 20.8):
        d.line(sc([(x, 13.0 if x > 14 else 11.5), (x, 18.6)]), fill=CONTORNO[:3] + (150,), width=int(0.8 * K))
    riempi(img, bordo_maschera(m, 1.25), CONTORNO)
    return img


def doppia(lato=32, angolo=0.0):
    """a double arrow across the centre, turned by angolo (0 = left-right)"""
    c = 16.0
    p = [(3.0, c), (9.0, c - 6.0), (9.0, c - 2.2), (23.0, c - 2.2), (23.0, c - 6.0),
         (29.0, c), (23.0, c + 6.0), (23.0, c + 2.2), (9.0, c + 2.2), (9.0, c + 6.0)]
    img = tela(lato)
    q = sc(p)
    m = maschera(lato, q)
    riempi(img, m, gradiente(lato, CHIARO, MEDIO, verticale=True))
    riempi(img, maschera(lato, sc([(9.5, c - 1.4), (22.5, c - 1.4), (22.5, c - 0.5), (9.5, c - 0.5)])), RIFLESSO)
    contorno(img, q, 1.15)
    if angolo:
        img = img.rotate(angolo, resample=Image.BICUBIC, center=(c * K, c * K))
    return img


def main():
    global K
    out = sys.argv[1] if len(sys.argv) > 1 else "png"
    misura = int(sys.argv[2]) if len(sys.argv) > 2 else 32
    os.makedirs(out, exist_ok=True)
    # (3/12/2026, voce 139 D14: 48 px on large screens) the drawings are in
    # 32-pixel units: a larger pointer is the same drawing with a larger K,
    # reduced to its size - at 32 nothing changes (byte for byte)
    if misura % 32 and (8 * misura) % 32:
        sys.exit("la misura deve essere un multiplo di 4")
    K = 8 * misura // 32
    lato = 32
    forme = {
        "arrow": freccia(lato), "ibeam": ibeam(lato), "busy": occupato(lato),
        "load_f0": clessidra(lato, 1.0), "load_f1": clessidra(lato, 0.62),
        "load_f2": clessidra(lato, 0.25), "load_f3": clessidra(lato, 0.0),
        "load_r45": clessidra(lato, 0.0, 45), "load_r90": clessidra(lato, 0.0, 90),
        "load_r135": clessidra(lato, 0.0, 135),
        "hand": mano(lato), "size_we": doppia(lato, 0), "size_ns": doppia(lato, 90),
        "size_nwse": doppia(lato, -45), "size_nesw": doppia(lato, 45),
    }
    for n, img in forme.items():
        riduci(con_ombra(img), misura).save(os.path.join(out, n + ".png"))
    print("cursori in", out)


if __name__ == "__main__":
    main()
