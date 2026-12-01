#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_lati.sh - resizing by the sides (voce 142: wserver 0.023,
# exwin.so 0.036)
#
#     tools/prova_lati.sh [32|64]
#
# finestreprova -b: window A (resizable, client painted magenta) is taken by
# its left side, its top, its bottom-right and top-right corners, in the band
# 4 px outside the frame; in window B an MDI child is taken by its right side
# and its bottom-left corner, and a grid column by its header edge. Before
# every press a photo: the pointer there must be the crystal arrow of that
# side (compared with the drawings of tools/cursori/cursori-cristallo.py).
# Then the sizes the program got (EXM_SIZE) and, on the last photo, where the
# magenta client and the child's title bar really are. The pointer moves in
# 10 px steps (tools/prova_ridimensiona.sh: big relative moves get lost).
# Photos in /tmp/exos-prove/lati-<bit>/.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/lati-$BIT
rm -rf "$D"; mkdir -p "$D/cur" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
python3 tools/cursori/cursori-cristallo.py "$D/cur" > /dev/null || exit 1
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=lati$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM $CPU"
SER=/tmp/exos/seriallati$BIT.txt; rm -f "$SER"

# moves of at most 10 px, joined by ";"
passi() {
    local dx=$1 dy=$2 out="" sx sy
    while [ "$dx" != 0 ] || [ "$dy" != 0 ]; do
        sx=$dx; [ $sx -gt 10 ] && sx=10; [ $sx -lt -10 ] && sx=-10
        sy=$dy; [ $sy -gt 10 ] && sy=10; [ $sy -lt -10 ] && sy=-10
        out="$out; mouse_move $sx $sy"; dx=$((dx - sx)); dy=$((dy - sy))
    done
    echo "${out#; }"
}
# a step: from a point inside to the band, a photo, then the drag
P=()
passo() {   # name inside_x inside_y to_band_dx to_band_dy drag_dx drag_dy
    P+=("vai:$2,$3@1" "mon:$(passi $4 $5)@1" "foto:$D/$1.ppm@1"
        "mon:mouse_button 1; $(passi $6 $7); mouse_button 0@2")
}
passo 1-sinistra   70 170  -14   0  -40   0
passo 2-sopra     190 100    0 -44    0 -30
passo 3-giu-destra 340 240  24  24   30  20
passo 4-su-destra 370  70   24 -44  -50  10
passo 5-figlia-destra 640 200 21  0   40   0
passo 6-figlia-giu-sinistra 480 230 -22 22 -15 20
passo 7-colonna   567 400    0 -40   30   0
timeout 900 python3 tools/qemu_drive.py "exwin@15" "key:alt-f1@2" \
    "/exwin/bin/finestreprova -b 400 &@1" "key:alt-f5@4" "foto:$D/0-prima.ppm@1" \
    "${P[@]}" "vai:700,560@1" "foto:$D/8-dopo.ppm@1" "key:f9@3" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "VAI:" "$D/qemu.log" | sed 's/^/    /'
echo "=== lati ($BIT bit) ==="
python3 -I - "$D" <<'PY'
import sys, re, os
from PIL import Image
d = sys.argv[1]
righe = []
for r in open(os.path.join(d, "seriale.txt"), errors="replace"):
    r = re.sub(r"^.*?\[PID \d+\] ", "", r.rstrip("\n"))
    if r.startswith("BORDI") and r not in righe[-1:]:
        righe.append(r)
for r in righe: print("    " + r)
esito = 0
def giudica(vero, testo):
    global esito
    print("  [%s]  %s" % ("OK" if vero else "NO", testo))
    if not vero: esito = 1

forme = {}
for n in ("arrow", "size_we", "size_ns", "size_nwse", "size_nesw"):
    im = Image.open(os.path.join(d, "cur", n + ".png")).convert("RGBA")
    forme[n] = [(x, y, im.getpixel((x, y))[:3]) for y in range(im.height)
                for x in range(im.width) if im.getpixel((x, y))[3] >= 250]
CALDO = {"arrow": (0, 0)}           # hot spots (tools/cursori/png2c.py)
def forma_in(foto, tx, ty):
    """The shape whose opaque pixels best match the photo around (tx, ty)."""
    im = Image.open(foto).convert("RGB")
    W, H = im.size
    px = im.load()
    meglio, voto = None, 0.0
    for n, pt in forme.items():
        hx, hy = CALDO.get(n, (16, 16))
        for oy in range(-4, 5):
            for ox in range(-4, 5):
                ok = 0
                for x, y, c in pt:
                    X, Y = tx - hx + ox + x, ty - hy + oy + y
                    if 0 <= X < W and 0 <= Y < H:
                        p = px[X, Y]
                        if abs(p[0] - c[0]) + abs(p[1] - c[1]) + abs(p[2] - c[2]) < 40: ok += 1
                v = ok / len(pt)
                if v > voto: meglio, voto = n, v
    return meglio, voto

attese = [("1-sinistra", 56, 170, "size_we", "lato sinistro di A"),
          ("2-sopra", 190, 56, "size_ns", "lato sopra di A"),
          ("3-giu-destra", 364, 264, "size_nwse", "angolo in basso a destra di A"),
          ("4-su-destra", 394, 26, "size_nesw", "angolo in alto a destra di A"),
          ("5-figlia-destra", 661, 200, "size_we", "lato destro della figlia MDI"),
          ("6-figlia-giu-sinistra", 458, 252, "size_nesw", "angolo in basso a sinistra della figlia MDI"),
          ("7-colonna", 567, 360, "size_we", "bordo di una colonna della griglia")]
for nome, x, y, forma, testo in attese:
    f = os.path.join(d, nome + ".ppm")
    if not os.path.exists(f):
        giudica(False, "puntatore sul %s: niente foto" % testo); continue
    n, v = forma_in(f, x, y)
    giudica(n == forma and v >= 0.8, "puntatore sul %s: %s (%s %.0f%%)" % (testo, forma, n, v * 100))

def ha(t): return t in righe
giudica(ha("BORDI pronto"), "le finestre di prova ci sono")
giudica([r for r in righe if r.startswith("BORDI finestra")] ==
        ["BORDI finestra 340x180", "BORDI finestra 340x210", "BORDI finestra 370x230", "BORDI finestra 320x220"],
        "A riceve le misure: sinistra -40, sopra -30, angolo +30/+20, angolo -50/+10")
giudica([r for r in righe if r.startswith("BORDI figlia")] == ["BORDI figlia 236x116", "BORDI figlia 251x136"],
        "la figlia MDI riceve EXM_SIZE: destra +40, angolo -15/+20")
giudica(ha("BORDI colonna 130"), "la colonna allargata dal bordo dell'intestazione: 130")

f = os.path.join(d, "8-dopo.ppm")
if os.path.exists(f):
    im = Image.open(f).convert("RGB"); W, H = im.size; px = im.load()
    def scatola(cond, x0=0, y0=0, x1=None, y1=None):
        xs, ys = [], []
        for y in range(y0, y1 or H):
            for x in range(x0, x1 or W):
                if cond(px[x, y]): xs.append(x); ys.append(y)
        return (min(xs), min(ys), max(xs) - min(xs) + 1, max(ys) - min(ys) + 1) if xs else None
    a = scatola(lambda p: p == (255, 0, 255))
    giudica(a == (20, 60, 320, 220), "A sullo schermo: client (20,60) 320x220 - trovato %s" % (a,))
    # the title bar has the theme's accent colour (the classic theme: 49,77,139)
    b = scatola(lambda p: p == (49, 77, 139), 440, 80, 780, 340)
    giudica(b is not None and 446 <= b[0] <= 448 and 249 <= b[2] <= 253,
            "la figlia sullo schermo: titolo da x 447 largo 251 - trovato %s" % (b,))
else:
    giudica(False, "foto finale mancante")
for n in os.listdir(d):
    if n.endswith(".ppm"):
        Image.open(os.path.join(d, n)).save(os.path.join(d, n[:-4] + ".png"))
print("=== %s (foto in %s) ===" % ("TUTTO A POSTO" if esito == 0 else "QUALCOSA NON VA", d))
sys.exit(esito)
PY
