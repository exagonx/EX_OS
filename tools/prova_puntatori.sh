#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_puntatori.sh - the crystal pointers of wserver 0.022 (voce 139)
#
#     tools/prova_puntatori.sh [32|64]
#
# In QEMU, on the desktop of dist/exos.iso (or exos64.iso):
#   1. the arrow over the desktop;
#   2. the text beam over the Terminal (exwin.so sends its zone, the server
#      chooses the shape by itself: WIN_MSG_PUNTATORE_ZONE);
#   3. the arrow again over the Terminal's title bar;
#   4. arrow and small hourglass over the desktop while attesa waits for a
#      program (a script that sleeps: WIN_MSG_PUNTATORE id 0) - typed in the
#      Terminal: from the text console attesa sees no desktop and shows nothing;
#   5. the turning hourglass over attesa's own box, two photos 0.5 s apart
#      that must differ (the animation).
# Each photo is checked by colour around the hot spot (the crystal is light
# blue, the sand gold) and cut out 4 times larger in
# /tmp/exos-prove/puntatori-<bit>/, to be looked at.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/puntatori-$BIT
rm -rf "$D"; mkdir -p "$D/albero" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
# ! A PROGRAM THAT WAITS WITHOUT A WINDOW: cat reading the Terminal, where
# nothing more is typed - it lasts as long as the test, whatever the steps
# before the photos take (the pointer moves take about 20 s)
printf 'echo DORMO\ncat\n' > "$D/albero/dormi.sh"
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L puntatori -d "$D/albero" "$IMG" 8M || exit 1

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=puntatori$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
F=/tmp/exos/punt$BIT
timeout 600 python3 tools/qemu_drive.py "mount hd0 /disk@5" "exwin@14" "key:alt-f1@3" \
    "/exwin/bin/term &@4" "key:alt-f5@3" "echo ZONATESTO@2" \
    "vai:700,500@1" "foto:${F}-1.ppm@1" \
    "punta:ZONATESTO@1" "foto:${F}-2.ppm@1" \
    "punta:Terminale@1" "foto:${F}-3.ppm@1" \
    "/exwin/bin/attesa -n Prova -- /bin/sh /disk/dormi.sh@3" \
    "vai:700,500@1" "foto:${F}-4.ppm@1" \
    "punta:Attendere, prego@1" "foto:${F}-5a.ppm@0" "foto:${F}-5b.ppm@1" \
    > "$D/qemu.log" 2>&1
grep -a "VAI:\|PUNTA:" "$D/qemu.log" | sed 's/^/    /'

python3 - "$D" "$F" "$D/qemu.log" <<'EOF'
import re, sys
D, F, log = sys.argv[1:4]
def ppm(p):
    b = open(p, "rb").read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", b)
    w, h = int(m.group(1)), int(m.group(2))
    return w, h, b[m.end():]
# where the pointer went, in the order of the commands (VAI and PUNTA lines)
dove = []
for r in open(log, errors="replace"):
    m = re.search(r"puntatore in \((\d+),(\d+)\)", r) if "PUNTA:" in r else re.search(r"VAI: \((\d+),(\d+)\)", r)
    if m: dove.append((int(m.group(1)), int(m.group(2))))
def px(img, x, y):
    w, h, b = img
    o = (y * w + x) * 3
    return b[o], b[o + 1], b[o + 2]
def conta(img, x0, y0, x1, y1, f):
    w, h, _ = img
    return sum(1 for y in range(max(0, y0), min(h, y1)) for x in range(max(0, x0), min(w, x1)) if f(*px(img, x, y)))
# the sand, gold, blended at the edges of the small hourglass: warm pixels
oro = lambda r, g, b: r > 150 and r > b + 50 and g > b
cristallo = lambda r, g, b: b > 200 and g > 170 and r < 235 and b - r > 12
ok = no = 0
def esito(nome, vero, det=""):
    global ok, no
    print("  [%s]  %s %s" % ("OK" if vero else "NO", nome, det))
    if vero: ok += 1
    else: no += 1
def ritaglio(img, x, y, nome):
    try:
        from PIL import Image
    except ImportError:
        return
    w, h, b = img
    im = Image.frombytes("RGB", (w, h), bytes(b[:w * h * 3]))
    im.crop((x - 24, y - 24, x + 40, y + 40)).resize((256, 256), Image.NEAREST).save("%s/%s.png" % (D, nome))
try:
    p = dove + [(0, 0)] * 6
    i1, i2, i3, i4, i5a, i5b = (ppm("%s-%s.ppm" % (F, n)) for n in ("1", "2", "3", "4", "5a", "5b"))
    (x1, y1), (x2, y2), (x3, y3), (x4, y4), (x5, y5) = p[0], p[1], p[2], p[3], p[4]
    for img, (x, y), n in ((i1, p[0], "1-freccia"), (i2, p[1], "2-testo"), (i3, p[2], "3-barra"),
                           (i4, p[3], "4-occupato"), (i5a, p[4], "5-attesa")):
        ritaglio(img, x, y, n)
    # the arrow: crystal below and right of the tip, nothing gold
    c = conta(i1, x1, y1, x1 + 14, y1 + 22, cristallo)
    esito("la freccia sulla scrivania", c > 30 and conta(i1, x1 - 4, y1 - 4, x1 + 32, y1 + 32, oro) == 0, "(%d pixel di cristallo)" % c)
    # the beam: a narrow upright stem through the hot spot, no arrow body to its right
    s = conta(i2, x2 - 2, y2 - 8, x2 + 3, y2 + 8, cristallo)
    d = conta(i2, x2 + 4, y2 - 2, x2 + 12, y2 + 8, cristallo)
    esito("la I del testo sul Terminale", s > 15 and d < 6, "(gambo %d, a destra %d)" % (s, d))
    c = conta(i3, x3, y3, x3 + 14, y3 + 22, cristallo)
    esito("la freccia sulla barra del titolo", c > 30, "(%d)" % c)
    g = conta(i4, x4 + 12, y4 + 10, x4 + 32, y4 + 32, oro)
    esito("freccia e clessidra mentre attesa aspetta", g > 5 and conta(i4, x4, y4, x4 + 14, y4 + 22, cristallo) > 30, "(%d pixel d'oro)" % g)
    g = conta(i5a, x5 - 16, y5 - 16, x5 + 16, y5 + 16, oro)
    w, h, _ = i5a
    diversi = sum(1 for yy in range(max(0, y5 - 16), min(h, y5 + 16)) for xx in range(max(0, x5 - 16), min(w, x5 + 16))
                  if px(i5a, xx, yy) != px(i5b, xx, yy))
    esito("la clessidra sulla finestrella di attesa", g > 10, "(%d pixel d'oro)" % g)
    esito("la clessidra si muove", diversi > 10, "(%d pixel cambiati in mezzo secondo)" % diversi)
except Exception as e:
    esito("le foto", False, "(%s)" % e)
print("  %d su 6 a posto, %d no; i ritagli in %s" % (ok, no, D))
sys.exit(0 if no == 0 and ok == 6 else 1)
EOF
