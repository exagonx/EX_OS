#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Genera i cursori cristallo 32x32 ARGB (PNG) + fotogrammi animazione clessidra.

Uso:  python3 tools/gen_cursors.py png
I disegni sono le tabelle ASCII qui sotto (ARROW, IBEAM, MINI, clessidra):
ogni lettera e' un colore della palette PAL, '.' e' trasparente.
L'ombra viene aggiunta in automatico (offset 1,1 alfa 72 e 2,2 alfa 30).
"""
import math, sys
from PIL import Image

OUT = sys.argv[1] if len(sys.argv) > 1 else "png"
N = 32

PAL = {
    'K': (12, 38, 56, 255),     # contorno blu notte
    'W': (255, 255, 255, 245),  # riflesso
    'L': (214, 245, 255, 225),  # cristallo chiaro
    'C': (128, 208, 240, 215),  # cristallo medio
    'D': (38, 146, 198, 228),   # cristallo profondo
    'E': (200, 238, 255, 85),   # vetro vuoto (trasparente)
    'Y': (255, 236, 160, 255),  # sabbia luce
    'G': (244, 192, 70, 255),   # sabbia
    'H': (204, 138, 30, 255),   # sabbia ombra
}

def blank():
    return [[None] * N for _ in range(N)]

def stamp(g, rows, ox, oy):
    for y, r in enumerate(rows):
        for x, ch in enumerate(r):
            if ch != '.' and ch != ' ':
                g[oy + y][ox + x] = ch

def to_rgba(g):
    return [[(PAL[c] if c else (0, 0, 0, 0)) for c in row] for row in g]

def add_shadow(px):
    out = [row[:] for row in px]
    for y in range(N):
        for x in range(N):
            if px[y][x][3] == 0:
                if x >= 1 and y >= 1 and px[y-1][x-1][3] > 0:
                    out[y][x] = (0, 0, 0, 72)
                elif x >= 2 and y >= 2 and px[y-2][x-2][3] > 0:
                    out[y][x] = (0, 0, 0, 30)
    return out

def save(px, name):
    im = Image.new('RGBA', (N, N))
    im.putdata([p for row in px for p in row])
    im.save(f"{OUT}/{name}.png")
    return im

# ---------- 1. Freccia cristallo (bordo sinistro inclinato di 1 px dalla riga 10)
ARROW = [
    "K",
    "KK",
    "KWK",
    "KWLK",
    "KWLCK",
    "KWLLCK",
    "KWLLCDK",
    "KWLLCCDK",
    "KWLWLCDDK",
    "KWLLLCCDDK",
    ".KWLLWCCDDK",
    ".KWLLLLCCDDK",
    ".KWLLLLCCDDDK",
    ".KWLLLCCDKKKKK",
    ".KWLLKLCDK",
    ".KWLK.KWCDK",
    ".KWK..KLCDK",
    ".KK....KLCDK",
    ".K.....KWCDK",
    "........KLCDK",
    "........KLCDK",
    ".........KKK",
]

# ---------- 2. I-beam romana
IBEAM = (["KKKKKKKKKKKK",
          "KWLLLLLCCCDK",
          ".KKKKWCKKKK."]
         + ["....KWCK...."] * 7
         + ["....KLDK...."] * 7
         + [".KKKKLDKKKK.",
            "KWLLLLLCCCDK",
            "KKKKKKKKKKKK"])

# ---------- 3. Mini clessidra (accanto alla freccia)
MINI = [
    "KKKKKKKKK",
    "KWLLLLCDK",
    "KKKKKKKKK",
    ".KWEEEEK.",
    ".KYGGGHK.",
    "..KYGHK..",
    "...KGK...",
    "...KGK...",
    "..KEGEK..",
    ".KEYGHEK.",
    ".KYGGGHK.",
    "KKKKKKKKK",
    "KWLLLLCDK",
    "KKKKKKKKK",
]

# ---------- 4. Clessidra grande (simmetrica per rotazione di 180°)
def rot180(g):
    return [[g[N-1-y][N-1-x] for x in range(N)] for y in range(N)]

LEFT = {8: 9, 9: 9, 10: 10, 11: 11, 12: 12, 13: 13, 14: 14, 15: 14}

def glass_top():
    g = blank()
    for x in range(9, 23):
        g[5][x] = 'K'
    g[6][8] = g[6][23] = 'K'
    for x in range(9, 23):
        g[6][x] = 'W' if x == 9 else 'L' if x <= 16 else 'C' if x <= 20 else 'D'
    for x in range(8, 24):
        g[7][x] = 'K'
    for y, l in LEFT.items():
        r = N - 1 - l
        g[y][l] = g[y][r] = 'K'
        for x in range(l + 1, r):
            g[y][x] = 'E'
    return g

def merge(a, b):
    return [[b[y][x] if b[y][x] else a[y][x] for x in range(N)] for y in range(N)]

GLASS = merge(glass_top(), rot180(glass_top()))
HI_TOP = {(10, 8), (10, 9), (11, 10), (12, 11)}
HI = HI_TOP | {(N-1-x, N-1-y) for (x, y) in HI_TOP}

def interior(y):
    if 8 <= y <= 15:
        l = LEFT[y]
    elif 16 <= y <= 23:
        l = LEFT[N - 1 - y]
    else:
        return []
    return list(range(l + 1, N - 1 - l))

def sand_col(x):
    d = abs(x - 15.5)
    return 'Y' if d <= 1.5 else 'G' if d <= 4.5 else 'H'

def hourglass(top_from, bot_from, stream):
    g = [row[:] for row in GLASS]
    # sabbia sopra (con piccolo cratere al centro della superficie)
    if top_from is not None:
        for y in range(top_from, 16):
            xs = interior(y)
            for x in xs:
                if y == top_from and stream and len(xs) > 4 and abs(x - 15.5) <= 1.5:
                    continue
                g[y][x] = sand_col(x)
    # sabbia sotto (con monticello)
    if bot_from is not None:
        for y in range(bot_from, 24):
            for x in interior(y):
                g[y][x] = sand_col(x)
        if stream and bot_from > 16:
            for x in (14, 15, 16, 17):
                if x in interior(bot_from - 1):
                    g[bot_from - 1][x] = sand_col(x)
    # filo di sabbia nel collo
    if stream:
        end = (bot_from - 1) if bot_from else 24
        for y in range(14, end):
            g[y][15] = 'G' if y % 2 else 'Y'
            g[y][16] = 'Y' if y % 2 else 'G'
    for (x, y) in HI:
        g[y][x] = 'W'
    return g

FRAMES = {
    'load_f0': hourglass(8, None, False),
    'load_f1': hourglass(10, 22, True),
    'load_f2': hourglass(12, 20, True),
}
FRAMES['load_f3'] = rot180(FRAMES['load_f0'])

# ---------- RotSprite (scale2x x3, rotazione nearest, campionamento)
def scale2x(p):
    h, w = len(p), len(p[0])
    o = [[None] * (w * 2) for _ in range(h * 2)]
    for y in range(h):
        for x in range(w):
            P = p[y][x]
            A = p[y-1][x] if y > 0 else P
            B = p[y][x+1] if x < w-1 else P
            C = p[y][x-1] if x > 0 else P
            D = p[y+1][x] if y < h-1 else P
            o[2*y][2*x] = A if (C == A and C != D and A != B) else P
            o[2*y][2*x+1] = B if (A == B and A != C and B != D) else P
            o[2*y+1][2*x] = C if (D == C and D != B and C != A) else P
            o[2*y+1][2*x+1] = D if (B == D and B != A and D != C) else P
    return o

def rotsprite(px, deg):
    big = scale2x(scale2x(scale2x(px)))
    S = len(big)
    a = math.radians(deg)
    ca, sa = math.cos(a), math.sin(a)
    c = S / 2
    out = [[(0, 0, 0, 0)] * N for _ in range(N)]
    for Y in range(N):
        for X in range(N):
            dx, dy = (X + 0.5) * 8 - c, (Y + 0.5) * 8 - c
            sx = ca * dx + sa * dy + c   # rotazione oraria inversa
            sy = -sa * dx + ca * dy + c
            ix, iy = int(math.floor(sx)), int(math.floor(sy))
            if 0 <= ix < S and 0 <= iy < S:
                out[Y][X] = big[iy][ix]
    # chiude i buchi del contorno: pixel trasparente accanto a un pixel interno -> contorno
    K = PAL['K']
    fixed = [row[:] for row in out]
    for Y in range(N):
        for X in range(N):
            if out[Y][X][3] == 0:
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    nx, ny = X + dx, Y + dy
                    if 0 <= nx < N and 0 <= ny < N:
                        q = out[ny][nx]
                        if q[3] > 0 and q != K:
                            fixed[Y][X] = K
                            break
    return fixed

def build():
    import os
    os.makedirs(OUT, exist_ok=True)
    g = blank(); stamp(g, ARROW, 0, 0)
    save(add_shadow(to_rgba(g)), 'arrow')
    g = blank(); stamp(g, IBEAM, 10, 6)
    save(add_shadow(to_rgba(g)), 'ibeam')
    g = blank(); stamp(g, ARROW, 0, 0); stamp(g, MINI, 15, 13)
    save(add_shadow(to_rgba(g)), 'busy')
    for k, fr in FRAMES.items():
        save(add_shadow(to_rgba(fr)), k)
    base = to_rgba(FRAMES['load_f3'])
    for deg in (45, 90, 135):
        save(add_shadow(rotsprite(base, deg)), f'load_r{deg}')
    # striscia con i 7 fotogrammi dell'animazione (224x32)
    seq = ['load_f0', 'load_f1', 'load_f2', 'load_f3', 'load_r45', 'load_r90', 'load_r135']
    strip = Image.new('RGBA', (N * len(seq), N))
    for i, k in enumerate(seq):
        strip.paste(Image.open(f"{OUT}/{k}.png"), (i * N, 0))
    strip.save(f"{OUT}/load_strip.png")

if __name__ == '__main__':
    build()
