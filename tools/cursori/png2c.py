#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Converte i PNG dei cursori in src/ex_cursor_data.c (ARGB8888 non premoltiplicato).

Uso:  python3 tools/png2c.py png src/ex_cursor_data.c [png48]

(3/12/2026, voce 139 D14) with png48 - the same shapes drawn at 48 by
cursori-cristallo.py <dir> 48 - the file has ex_cursor_defs48 too, with the
hot spots of the table below scaled by 48/32.

Se ritocchi i PNG (GIMP ecc.) tienili RGBA; la dimensione massima e'
EX_CURSOR_MAX x EX_CURSOR_MAX (64) e tutti i fotogrammi di un cursore
devono avere la stessa dimensione. Hotspot e durate si cambiano qui sotto.
"""
import sys
from PIL import Image

# forma (enum), fotogrammi (file senza .png), durate in ms, hotspot (x, y)
CURSORS = [
    ("ARROW", ["arrow"], [0], (1, 1)),    # the tip of the smooth arrow (voce 139)
    ("TEXT",  ["ibeam"], [0], (15, 15)),
    ("BUSY",  ["busy"],  [0], (1, 1)),
    ("WAIT",  ["load_f0", "load_f1", "load_f2", "load_f3",
               "load_r45", "load_r90", "load_r135"],
              [400, 400, 400, 400, 90, 90, 90], (16, 16)),
    # voce 139: the shapes the first example did not have
    ("HAND",      ["hand"],      [0], (11, 1)),
    ("SIZE_WE",   ["size_we"],   [0], (16, 16)),
    ("SIZE_NS",   ["size_ns"],   [0], (16, 16)),
    ("SIZE_NWSE", ["size_nwse"], [0], (16, 16)),
    ("SIZE_NESW", ["size_nesw"], [0], (16, 16)),
]
MAX = 64


def load(path):
    im = Image.open(path).convert("RGBA")
    w, h = im.size
    if w > MAX or h > MAX:
        sys.exit(f"{path}: {w}x{h} supera {MAX}x{MAX}")
    raw = im.tobytes()                     # R,G,B,A per pixel
    px = [(raw[i + 3] << 24) | (raw[i] << 16) | (raw[i + 1] << 8) | raw[i + 2]
          for i in range(0, len(raw), 4)]
    return w, h, px


def tabella(out, src_dir, misura, suffisso):
    defs = []
    done = set()
    for shape, frames, ms, (hx, hy) in CURSORS:
        hx, hy = hx * misura // 32, hy * misura // 32
        if len(ms) != len(frames):
            sys.exit(f"{shape}: {len(frames)} fotogrammi ma {len(ms)} durate")
        size = None
        for name in frames:
            w, h, px = load(f"{src_dir}/{name}.png")
            if size and size != (w, h):
                sys.exit(f"{shape}: {name} ha dimensione diversa dagli altri fotogrammi")
            size = (w, h)
            if name in done:
                continue
            done.add(name)
            out.append(f"static const uint32_t px_{name}{suffisso}[{w} * {h}] = {{")
            for i in range(0, len(px), 8):
                out.append("    " + ", ".join(f"0x{v:08X}" for v in px[i:i + 8]) + ",")
            out.append("};")
            out.append("")
        w, h = size
        if not (0 <= hx < w and 0 <= hy < h):
            sys.exit(f"{shape}: hotspot fuori dal cursore")
        low = shape.lower() + suffisso
        out.append(f"static const uint32_t *const fr_{low}[] = {{ "
                   + ", ".join(f"px_{n}{suffisso}" for n in frames) + " };")
        out.append(f"static const uint16_t ms_{low}[] = {{ "
                   + ", ".join(str(m) for m in ms) + " };")
        out.append("")
        defs.append(f"    [EX_CUR_{shape}] = {{ {w}, {h}, {hx}, {hy}, {len(frames)}, fr_{low}, ms_{low} }},")
    out.append(f"const ex_cursor_def_t ex_cursor_defs{suffisso}[EX_CUR_COUNT] = {{")
    out.extend(defs)
    out.append("};")


def main(src_dir, out_path, dir48=None):
    out = []
    out.append("/* SPDX-License-Identifier: GPL-2.0-or-later */")
    out.append("/* Generato da tools/cursori/png2c.py dai PNG di tools/cursori/cursori-cristallo.py: non modificare a mano. */")
    out.append("/* Pixel: 0xAARRGGBB non premoltiplicato, righe dall'alto verso il basso. */")
    out.append('#include "ex_cursor.h"')
    out.append("")
    tabella(out, src_dir, 32, "")
    if dir48:
        out.append("")
        tabella(out, dir48, 48, "48")
    with open(out_path, "w") as f:
        f.write("\n".join(out) + "\n")
    print(f"scritto {out_path}")


if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) == 4 else None)
