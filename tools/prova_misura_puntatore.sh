#!/bin/bash
# =============================================================================
# tools/prova_misura_puntatore.sh - the pointer's size (wserver 0.024,
# exwin.so 0.039, pm 0.035; voce 139, D14)
#
#     tools/prova_misura_puntatore.sh [32|64]
#
# From the CD, ExWin at 800x600:
#   1  the pointer as it starts: automatic, 32 px on a screen this narrow;
#   2  Avvio > Impostazioni > Scrivania, "Puntatore del mouse:" set to
#      Grande (48 pixel), as a user does: the pointer grows at once;
#   3  back to Normale (32 pixel): as at the start;
#   4  pm.cfg in the profile (HOME on a disk) says puntatore = 32; no [FAULT].
# The pointer is measured by difference: one photo with it on a spot of the
# desktop and one with it 120 pixels lower, the box of the pixels that
# change is the pointer with its shadow. Cut-outs in /tmp/exos-prove.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/misura-puntatore-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; export EXOS_QEMU=qemu-system-x86_64
else
    CD="$PWD/dist/exos.iso"; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=misurapunt$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M
# a disk with a home: on the live CD pm has no profile to save into
mkdir -p "$D/albero/casa/.exwin/config"
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L misura -d "$D/albero" "$IMG" 8M || exit 1
export EXOS_QEMU_EXTRA="$KVM -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialmisurapunt$BIT.txt; rm -f "$SER"
# the photographs go through /tmp/exos: a path with «@» would be a wait
F=/tmp/exos/misurapunt$BIT
clic() { echo "mon:mouse_button 1; mouse_button 0@${1:-2}"; }
coppia() { echo "vai:700,80@1" "foto:$F-$1a.ppm@1" "vai:700,200@1" "foto:$F-$1b.ppm@1"; }
A=("mount hd0 /disk@5" "export HOME=/disk/casa@1" "exwin@20" $(coppia 1)
   "punta:Avvio@1" "$(clic 3)" "punta:Impostazioni...@1" "$(clic 4)"
   "punta:Scrivania@1" "$(clic 3)"
   "punta:Automatica@1" "$(clic 2)" "punta:Grande (48 pixel)@1" "$(clic 3)"
   $(coppia 2)
   "punta:Grande (48 pixel)@1" "$(clic 2)" "punta:Normale (32 pixel)@1" "$(clic 3)"
   $(coppia 3)
   "key:alt-f1@3" "cat /disk/casa/.exwin/config/pm.cfg@2" "echo FINE-MISURA@2")
timeout 900 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
python3 - "$D" "$F" <<'EOF'
import re, sys
D, F = sys.argv[1:3]
def ppm(p):
    b = open(p, "rb").read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", b)
    return int(m.group(1)), int(m.group(2)), b[m.end():]
ok = no = 0
def esito(nome, vero, det=""):
    global ok, no
    print("  [%s]  %s %s" % ("OK" if vero else "NO", nome, det))
    if vero: ok += 1
    else: no += 1
def misura(n):
    """the box of the pixels around (700,80) that differ when the pointer leaves"""
    try:
        a, b = ppm("%s-%da.ppm" % (F, n)), ppm("%s-%db.ppm" % (F, n))
    except Exception as e:
        return None
    w, h, pa = a; _, _, pb = b
    x0, y0, x1, y1 = 10**6, 10**6, -1, -1
    for y in range(60, 150):
        for x in range(680, 770):
            o = (y * w + x) * 3
            if pa[o:o + 3] != pb[o:o + 3]:
                x0, y0, x1, y1 = min(x0, x), min(y0, y), max(x1, x), max(y1, y)
    try:
        from PIL import Image
        im = Image.frombytes("RGB", (w, h), bytes(pa[:w * h * 3]))
        im.crop((680, 60, 760, 140)).resize((320, 320), Image.NEAREST).save("%s/%d.png" % (D, n))
    except ImportError:
        pass
    return (x1 - x0 + 1, y1 - y0 + 1) if x1 >= 0 else None
m1, m2, m3 = misura(1), misura(2), misura(3)
print("  misure (largo x alto): all'inizio %s, Grande %s, Normale %s" % (m1, m2, m3))
esito("all'inizio il puntatore e' quello da 32 (alto meno di 40)", bool(m1) and m1[1] < 40, str(m1))
esito("Grande: il puntatore cresce di almeno un terzo", bool(m1 and m2) and m2[1] * 3 >= m1[1] * 4, "%s -> %s" % (m1, m2))
esito("Normale: torna come all'inizio", bool(m1 and m3) and abs(m3[1] - m1[1]) <= 2, "%s -> %s" % (m1, m3))
q = open(D + "/qemu.log", errors="replace").read()
esito("pm.cfg dice puntatore = 32", "puntatore = 32" in q)
s = open(D + "/seriale.txt", errors="replace").read()
esito("nessun [FAULT]", "[FAULT]" not in s and "[FAULT]" not in q)
print("  fotografie: " + D)
print("=== %s (%s bit) ===" % ("TUTTO A POSTO" if no == 0 else "QUALCOSA NON VA", sys.argv[1][-2:]))
EOF
