#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/librsvg-exos/prova.sh - librsvg 2.63.4 (Rust) inside EX-OS, 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     bash tools/librsvg-exos/prova.sh          (dist/exos64.iso)
#
# After tools/librsvg-exos/costruisci.sh 64. From the CD with an ext2 disk
# holding the programs, every library they need (NEEDED, followed from the
# sysroot) and the libc of the build (its ld-exos.so as interpreter):
#   1. rsvg-convert --version;
#   2. rsvg-convert renders prova.svg (squares, a circle, a gradient, text in
#      Liberation Sans through fontconfig) to PNG;
#   3. prova-rsvg (prova.c) renders it through librsvg-2.so.2, the C API of
#      GIMP and gdk-pixbuf, and makes a GdkPixbuf;
# then on the host: the red square, the blue circle, the gradient that grows
# left to right, dark text in its box, in both PNGs, and the two alike.
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
TC="${EXOS_FUORI}/cross_build"
T=x86_64-exos; CROSS=$TC/$MACCHINA/exos-cross64; CD="$PWD/dist/exos64.iso"
export EXOS_QEMU=qemu-system-x86_64
L="$CROSS/$T/lib"; I="$CROSS/$T/include"
LC="${RPROVA_LIBC:-$TC/costruzione-librsvg/exos64/libc}"
[ -f "$LC/ld-exos.so" ] || { echo "manca $LC/ld-exos.so (tools/librsvg-exos/costruisci.sh 64)" >&2; exit 1; }
O="$TC/librsvg-exos64/exos"
[ -f "$O/lib/librsvg-2.so.2" ] || { echo "manca $O/lib/librsvg-2.so.2: prima tools/librsvg-exos/costruisci.sh 64" >&2; exit 1; }
D="$TC/$MACCHINA/prova-librsvg-64"
S="$D/disco"
rm -rf "${D:?}"; mkdir -p "$S/bin" "$S/lib" "$S/tmp/fc" "$S/dati" "$S/casa"

cp "$O/bin/rsvg-convert" "$S/bin/"
cp "$O/lib/librsvg-2.so.2" "$S/lib/"
cat > "$S/dati/prova.svg" <<'SVG'
<svg xmlns="http://www.w3.org/2000/svg" width="200" height="100" viewBox="0 0 200 100">
  <defs>
    <linearGradient id="g" x1="0" y1="0" x2="1" y2="0">
      <stop offset="0" stop-color="#000000"/>
      <stop offset="1" stop-color="#00ff00"/>
    </linearGradient>
  </defs>
  <rect x="0" y="0" width="200" height="100" fill="#ffffff"/>
  <rect x="10" y="10" width="40" height="40" fill="#ff0000"/>
  <circle cx="80" cy="30" r="20" fill="#0000ff"/>
  <rect x="110" y="10" width="80" height="40" fill="url(#g)"/>
  <text x="10" y="88" font-family="Liberation Sans" font-size="26" fill="#000000">EX-OS</text>
</svg>
SVG
cat > "$S/dati/fonts.conf" <<'FC'
<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig>
  <dir>/exwin/font</dir>
  <cachedir>/disk/tmp/fc</cachedir>
</fontconfig>
FC
"$CROSS/bin/$T-gcc" -O2 -Wno-deprecated-declarations -o "$S/bin/prova-rsvg" tools/librsvg-exos/prova.c \
    -I"$O/include/librsvg-2.0" -I"$I" -I"$I/glib-2.0" -I"$I/gdk-pixbuf-2.0" -I"$I/cairo" \
    -L"$LC" -L"$O/lib" -L"$L" -Wl,-rpath-link,"$L" -Wl,--dynamic-linker=/disk/lib/ld-exos.so \
    -lrsvg-2 -lgdk_pixbuf-2.0 -lcairo -lgio-2.0 -lgobject-2.0 -lglib-2.0 \
    > "$D/compila.log" 2>&1 || { cat "$D/compila.log"; echo "  [NO] prova.c non si compila"; exit 1; }
# rsvg-convert was linked with the toolchain's interpreter: the libc of the
# build is on the disk, the CD has an older one
python3 - "$S/bin/rsvg-convert" <<'PY' || exit 1
import struct, sys
p = sys.argv[1]; b = bytearray(open(p, "rb").read())
vecchio, nuovo = b"/lib/ld-exos.so\0", b"/disk/ldexos.so\0"
phoff, = struct.unpack_from("<Q", b, 32); phentsize, phnum = struct.unpack_from("<HH", b, 54)
for i in range(phnum):
    o = phoff + i * phentsize
    if struct.unpack_from("<I", b, o)[0] != 3:
        continue
    off = struct.unpack_from("<Q", b, o + 8)[0]
    if b[off:off + len(vecchio)] != vecchio:
        sys.exit("  [NO] l'interprete di rsvg-convert non e' /lib/ld-exos.so")
    b[off:off + len(nuovo)] = nuovo
    open(p, "wb").write(b); sys.exit(0)
sys.exit("  [NO] rsvg-convert senza PT_INTERP")
PY
cp "$LC/ld-exos.so" "$S/ldexos.so"
cp "$LC/ld-exos.so" "$S/lib/"
python3 - "$CROSS/bin/$T-readelf" "$S/lib" "$L" "$S"/bin/* "$S/lib/librsvg-2.so.2" <<'PY'
import os, re, shutil, subprocess, sys
readelf, dest, sysroot = sys.argv[1:4]
da_fare = sys.argv[4:]
visti, mancano = set(), set()
while da_fare:
    f = da_fare.pop()
    d = subprocess.run([readelf, "-d", f], capture_output=True, text=True).stdout
    for n in re.findall(r"\(NEEDED\).*\[(.*)\]", d):
        if n in visti or n in ("libc.so", "ld-exos.so", "librsvg-2.so.2"):
            continue
        visti.add(n)
        p = os.path.join(sysroot, n)
        if os.path.exists(p):
            shutil.copy(os.path.realpath(p), os.path.join(dest, n)); da_fare.append(p)
        else:
            mancano.add(n)
print("  librerie: %d" % len(visti))
if mancano:
    print("  [NO] non trovate: %s" % " ".join(sorted(mancano))); sys.exit(1)
PY
[ $? = 0 ] || exit 1

MB=$(( $(du -sm "$S" | cut -f1) * 13 / 10 + 32 ))
IMG="$D/hd.img"; PART="$D/part.img"
/sbin/mke2fs -q -t ext2 -b 4096 -L rsvg -d "$S" "$PART" "${MB}M" || exit 1
qemu-img create -f raw "$IMG" "$((MB + 2))M" > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, type=83, bootable\n' | /sbin/sfdisk "$IMG" > /dev/null 2>&1
dd if="$PART" of="$IMG" bs=1M seek=1 conv=notrunc status=none; rm -f "$PART"
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=rsvg-64 EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
export EXOS_QEMU_EXTRA="$KVM -cpu qemu64 -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serial$EXOS_ISTANZA.txt; rm -f "$SER"
E=/disk/esito
A=("mount hd0p1 /disk@5" "echo attendo la fine dei lavori di avvio@25"
   "export HOME=/disk/casa@1" "export TMPDIR=/disk/tmp@1" "export LD_LIBRARY_PATH=/disk/lib@1"
   "export FONTCONFIG_FILE=/disk/dati/fonts.conf@1" "export LANG=C.UTF-8@1" "mkdir $E@1"
   "/disk/bin/rsvg-convert --version > $E/versione.txt@4"
   "/disk/bin/rsvg-convert -o $E/convert.png /disk/dati/prova.svg > $E/convert.txt@15"
   "echo codice \$? >> $E/convert.txt@1"
   "/disk/bin/prova-rsvg /disk/dati/prova.svg $E/api.png > $E/api.txt@15"
   "echo FINE-PROVA > $E/fine.txt@2" "sync@3")
timeout "${ATTESA:-300}" python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

dd if="$IMG" of="$PART" bs=1M skip=1 status=none
leggi() { /sbin/debugfs -R "cat /esito/$1" "$PART" 2>/dev/null; }
for f in convert.png api.png; do /sbin/debugfs -R "dump /esito/$f $D/$f" "$PART" > /dev/null 2>&1; done
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
echo "=== librsvg in EX-OS (64 bit) ==="
[ "$(leggi fine.txt)" = FINE-PROVA ] && si "la prova e' arrivata in fondo" || no "la prova non e' arrivata in fondo"
v=$(leggi versione.txt | head -1)
echo "$v" | grep -q "2\.63\.4" && si "rsvg-convert --version: $v" || no "rsvg-convert --version: «$v» $(leggi convert.txt | head -2)"
a=$(leggi api.txt)
echo "$a" | grep -q "RSVG-VERSIONE 2.63.4 2.63.4" && echo "$a" | grep -q "RSVG-MISURA 200x100" \
    && echo "$a" | grep -q "RSVG-PIXBUF 200x100" && echo "$a" | grep -q "RSVG-OK" \
    && si "librsvg-2.so.2 dal C: versione, misura 200x100, render_document, GdkPixbuf" \
    || no "API C: «$(echo "$a" | tr '\n' ' ')»"
for f in convert api; do
    r=$(python3 - "$D/$f.png" <<'PY'
import sys
from PIL import Image
try:
    im = Image.open(sys.argv[1]).convert("RGB")
except Exception as e:
    print("NO nessuna immagine (%s)" % e); sys.exit()
if im.size != (200, 100): print("NO misura %r" % (im.size,)); sys.exit()
p = im.load(); m = []
r, g, b = p[30, 30]
if not (r > 230 and g < 30 and b < 30): m.append("quadrato %r" % (p[30, 30],))
r, g, b = p[80, 30]
if not (b > 230 and r < 30 and g < 30): m.append("cerchio %r" % (p[80, 30],))
g1, g2 = p[115, 30][1], p[185, 30][1]
if not (g1 < 60 and g2 > 190 and p[150, 30][1] > g1 + 50): m.append("sfumatura %d..%d" % (g1, g2))
scuri = sum(1 for x in range(8, 110) for y in range(62, 96) if sum(p[x, y]) < 200)
if scuri < 80: m.append("testo: %d pixel scuri" % scuri)
print(("NO " + ", ".join(m)) if m else "OK testo %d pixel scuri" % scuri)
PY
)
    case $r in OK*) si "$f.png: quadrato rosso, cerchio blu, sfumatura, ${r#OK }" ;; *) no "$f.png: ${r#NO }" ;; esac
done
d=$(python3 - "$D/convert.png" "$D/api.png" <<'PY'
import sys
from PIL import Image, ImageChops
try:
    a, b = (Image.open(f).convert("RGB") for f in sys.argv[1:3])
    print(sum(1 for v in ImageChops.difference(a, b).getdata() if max(v) > 16))
except Exception:
    print(-1)
PY
)
[ "$d" -ge 0 ] 2>/dev/null && [ "$d" -lt 40 ] && si "rsvg-convert e la libreria C disegnano uguale ($d pixel diversi)" \
    || no "rsvg-convert e la libreria C: $d pixel diversi"
grep -q "\[FAULT\]" "$D/seriale.txt" && no "un [FAULT] sulla seriale" || si "nessun FAULT"
echo "  immagini: $D/convert.png $D/api.png"
echo "=== $ok riusciti, $no no ==="
[ $no = 0 ]
