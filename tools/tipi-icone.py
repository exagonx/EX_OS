#!/usr/bin/env python3
# =============================================================================
# tools/tipi-icone.py - the crystal icons of the file types (voce 145, D3;
# 3 December 2026)
#
#     python3 tools/tipi-icone.py [NOME...]
#
# A sheet of light-blue crystal (white edge, folded corner, a shine) with the
# sign of the type on it; the folder is amber crystal. Drawn at 256 pixels,
# written as exwin/icon/tipi/<nome>.ico at 48 (the big icons of the file
# manager) and <nome>16.ico at 16 (the small icons and the rows), 32-bit BMP
# inside as tools/exeditor-icone.py. The names are the ones of
# exwin/lib/tipi-icone.txt; with names on the command line, only those.
# =============================================================================
import math
import os
import struct
import sys
from PIL import Image, ImageDraw, ImageFont

RADICE = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
USCITA = os.path.join(RADICE, "exwin", "icon", "tipi")
L = 256
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"


def scrivi_ico(img, percorso):
    w, h = img.size
    px = img.convert("RGBA").load()
    righe = []
    for y in range(h - 1, -1, -1):
        righe.append(b"".join(struct.pack("BBBB", px[x, y][2], px[x, y][1], px[x, y][0], px[x, y][3])
                              for x in range(w)))
    colore = b"".join(righe)
    passo = ((w + 31) // 32) * 4
    maschera = bytearray()
    for y in range(h - 1, -1, -1):
        riga = bytearray(passo)
        for x in range(w):
            if px[x, y][3] == 0:
                riga[x // 8] |= 0x80 >> (x % 8)
        maschera += riga
    dib = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, len(colore) + len(maschera), 0, 0, 0, 0)
    dati = dib + colore + bytes(maschera)
    with open(percorso, "wb") as f:
        f.write(struct.pack("<HHH", 0, 1, 1) +
                struct.pack("<BBBBHHII", w % 256, h % 256, 0, 0, 1, 32, len(dati), 22) + dati)


def strato():
    s = Image.new("RGBA", (L, L), (0, 0, 0, 0))
    return s, ImageDraw.Draw(s)


def foglio(img):
    """the crystal sheet: light blue going clearer downwards, folded corner"""
    x0, y0, x1, y1, p = 44, 16, 212, 240, 52
    sagoma = [(x0, y0), (x1 - p, y0), (x1, y0 + p), (x1, y1), (x0, y1)]
    s, d = strato()
    m = Image.new("L", (L, L), 0)
    ImageDraw.Draw(m).polygon(sagoma, fill=255)
    for y in range(y0, y1 + 1):
        t = (y - y0) / (y1 - y0)
        d.line((x0, y, x1, y), fill=(int(205 + 40 * t), int(228 + 22 * t), 255, 230))
    vuoto = Image.new("RGBA", (L, L), (0, 0, 0, 0))
    s = Image.composite(s, vuoto, m)
    img.alpha_composite(s)
    s, d = strato()
    d.polygon([(x1 - p, y0), (x1 - p, y0 + p), (x1, y0 + p)], fill=(150, 185, 235, 255))
    d.line(sagoma + [sagoma[0]], fill=(70, 110, 180, 255), width=6, joint="curve")
    d.line([(x1 - p, y0), (x1 - p, y0 + p), (x1, y0 + p)], fill=(70, 110, 180, 255), width=5)
    d.line([(x0 + 10, y0 + 12), (x0 + 10, y1 - 14)], fill=(255, 255, 255, 170), width=6)
    img.alpha_composite(s)


def scritta(img, testo, colore, y=150, grande=64):
    s, d = strato()
    f = ImageFont.truetype(FONT, grande)
    b = d.textbbox((0, 0), testo, font=f)
    x = 128 - (b[2] - b[0]) // 2 - b[0]
    d.rounded_rectangle((60, y - 8, 196, y + (b[3] - b[1]) + 18), 14, fill=colore + (255,))
    d.text((x, y - b[1] + 4), testo, font=f, fill=(255, 255, 255, 255))
    img.alpha_composite(s)


def righe_testo(d, y0, n, colore, corte=()):
    for i in range(n):
        w = 100 if i in corte else 132
        d.rounded_rectangle((62, y0 + i * 26, 62 + w, y0 + i * 26 + 10), 5, fill=colore)


def cartella():
    img = Image.new("RGBA", (L, L), (0, 0, 0, 0))
    s, d = strato()
    bordo = (150, 95, 20, 255)
    d.rounded_rectangle((20, 48, 110, 96), 14, fill=(235, 175, 60, 240), outline=bordo, width=6)
    d.rounded_rectangle((20, 72, 236, 228), 16, fill=(245, 190, 70, 235), outline=bordo, width=6)
    img.alpha_composite(s)
    s, d = strato()
    for y in range(100, 222):
        t = (y - 100) / 122
        d.line((28, y, 228, y), fill=(255, int(215 + 30 * t), int(120 + 90 * t), 150))
    d.line((34, 90, 222, 90), fill=(255, 255, 255, 200), width=6)
    img.alpha_composite(s)
    return img


def tipo(nome):
    if nome == "cartella":
        return cartella()
    img = Image.new("RGBA", (L, L), (0, 0, 0, 0))
    foglio(img)
    s, d = strato()
    if nome == "testo":
        righe_testo(d, 86, 6, (60, 80, 120, 255), corte=(2, 5))
    elif nome == "sorgente":
        f = ImageFont.truetype(FONT, 86)
        d.text((60, 100), "{ }", font=f, fill=(40, 120, 60, 255))
    elif nome == "immagine":
        d.rectangle((62, 92, 194, 200), fill=(140, 200, 250, 255), outline=(60, 90, 150, 255), width=4)
        d.ellipse((150, 104, 180, 134), fill=(250, 200, 40, 255))
        d.polygon([(66, 196), (110, 132), (146, 180), (164, 156), (190, 196)], fill=(40, 140, 70, 255))
    elif nome == "audio":
        c = (120, 50, 170, 255)
        d.ellipse((70, 168, 118, 206), fill=c)
        d.ellipse((140, 152, 188, 190), fill=c)
        d.line((114, 186, 114, 96), fill=c, width=12)
        d.line((184, 170, 184, 80), fill=c, width=12)
        d.polygon([(108, 92), (190, 74), (190, 100), (108, 118)], fill=c)
    elif nome == "video":
        d.rounded_rectangle((60, 96, 196, 196), 12, fill=(40, 40, 60, 255))
        for i in range(5):
            d.rectangle((68 + i * 26, 102, 80 + i * 26, 112), fill=(220, 220, 230, 255))
            d.rectangle((68 + i * 26, 180, 80 + i * 26, 190), fill=(220, 220, 230, 255))
        d.polygon([(108, 122), (108, 170), (152, 146)], fill=(240, 80, 60, 255))
    elif nome == "documento":
        d.rounded_rectangle((60, 70, 196, 100), 8, fill=(40, 90, 190, 255))
        righe_testo(d, 118, 4, (60, 80, 120, 255), corte=(3,))
    elif nome == "foglio":
        c = (30, 130, 60, 255)
        d.rectangle((60, 80, 196, 210), fill=(235, 250, 235, 255), outline=c, width=5)
        for x in (104, 150):
            d.line((x, 80, x, 210), fill=c, width=4)
        for y in (106, 132, 158, 184):
            d.line((60, y, 196, y), fill=c, width=4)
        d.rectangle((62, 82, 194, 104), fill=(120, 200, 130, 255))
    elif nome == "presentazione":
        c = (220, 110, 30, 255)
        d.rounded_rectangle((56, 84, 200, 176), 8, fill=(255, 240, 220, 255), outline=c, width=6)
        d.rectangle((78, 140, 98, 164), fill=c)
        d.rectangle((110, 118, 130, 164), fill=c)
        d.rectangle((142, 100, 162, 164), fill=(240, 160, 60, 255))
        d.line((128, 176, 128, 210), fill=c, width=8)
        d.line((96, 214, 160, 214), fill=c, width=8)
    elif nome == "pdf":
        img.alpha_composite(s)
        scritta(img, "PDF", (200, 40, 40), y=120, grande=50)
        return img
    elif nome == "archivio":
        c = (140, 100, 50, 255)
        d.rounded_rectangle((70, 100, 186, 206), 10, fill=(215, 175, 110, 255), outline=c, width=6)
        d.rectangle((118, 20, 138, 120), fill=(90, 90, 100, 255))
        for y in range(26, 116, 16):
            d.rectangle((112, y, 124, y + 7), fill=(200, 200, 210, 255))
            d.rectangle((132, y + 8, 144, y + 15), fill=(200, 200, 210, 255))
        d.rounded_rectangle((114, 120, 142, 150), 6, fill=(90, 90, 100, 255))
    elif nome == "eseguibile":
        d.rounded_rectangle((56, 84, 200, 196), 10, fill=(30, 40, 70, 255), outline=(70, 110, 180, 255), width=5)
        d.rectangle((56, 84, 200, 104), fill=(70, 110, 180, 255))
        d.line([(78, 128), (106, 148), (78, 168)], fill=(120, 240, 140, 255), width=10, joint="curve")
        d.line((116, 172, 160, 172), fill=(120, 240, 140, 255), width=10)
    elif nome == "libreria":
        cc = [(200, 60, 60, 255), (60, 120, 200, 255), (60, 160, 90, 255)]
        for i, c in enumerate(cc):
            d.rounded_rectangle((64 + i * 44, 84, 100 + i * 44, 206), 6, fill=c)
            d.rectangle((70 + i * 44, 104, 94 + i * 44, 112), fill=(255, 255, 255, 220))
    elif nome == "web":
        c = (30, 110, 190, 255)
        d.ellipse((66, 86, 190, 210), fill=(170, 215, 250, 255), outline=c, width=6)
        d.ellipse((104, 86, 152, 210), outline=c, width=5)
        d.line((128, 86, 128, 210), fill=c, width=5)
        d.line((66, 148, 190, 148), fill=c, width=5)
        d.arc((70, 100, 186, 140), 200, 340, fill=c, width=4)
        d.arc((70, 156, 186, 196), 20, 160, fill=c, width=4)
    img.alpha_composite(s)
    return img


NOMI = ["cartella", "file", "testo", "sorgente", "immagine", "audio", "video", "documento",
        "foglio", "presentazione", "pdf", "archivio", "eseguibile", "libreria", "web"]


def main():
    nomi = sys.argv[1:] or NOMI
    os.makedirs(USCITA, exist_ok=True)
    for n in nomi:
        if n not in NOMI:
            sys.exit("tipo sconosciuto: %s (conosco: %s)" % (n, " ".join(NOMI)))
        img = tipo(n)
        scrivi_ico(img.resize((48, 48), Image.LANCZOS), os.path.join(USCITA, n + ".ico"))
        scrivi_ico(img.resize((16, 16), Image.LANCZOS), os.path.join(USCITA, n + "16.ico"))
        print("  %s.ico, %s16.ico" % (n, n))


if __name__ == "__main__":
    main()
