#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/gimp-exos/prova.sh [64] - GIMP 3.2.8 inside EX-OS, under QEMU
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Run after tools/gimp-exos/costruisci.sh 64. GIMP's whole tree, babl's
# extensions, GEGL's operations and every library their ELF files need go on
# an ext2 disk with the DejaVu fonts; the CD's libc. What is [OK]:
#   - gimp-console in batch: Script-Fu makes a 64x48 red image and exports
#     it as PNG; the file is read back from the disk on the host (debugfs)
#     and is a PNG of that size whose pixels are red;
#   - voce 186: a picture made on the host as .jpg .tif .gif .bmp .webp .ico
#     .tga .pcx .ppm .jp2 .png, each loaded by gimp-console and written
#     back as PNG, 40x30 and green;
#   - no "GEGL operation missing", no plug-in that fails to start;
#   - GIMP's window in ExWin: the screen differs from the empty desktop;
#   - GIMP still runs after a while (ps), then Ctrl+Q ends it with code 0;
#   - no [FAULT], PANIC or CRITICAL of GLib.
# GPROVA_CPU=4: as many processors as the .253. PAUSA_AVVIO=s: the wait for
# the window (the first start queries all 117 plug-ins).
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
BIT=${1:-64}
[ "$BIT" = 64 ] || { echo "GIMP solo a 64 bit per ora (domande D37, voce 159)"; exit 0; }
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
TC="${EXOS_FUORI}/cross_build"
T=x86_64-exos; CROSS=$TC/$MACCHINA/exos-cross64; CD="$PWD/dist/exos64.iso"
export EXOS_QEMU=qemu-system-x86_64
L="$CROSS/$T/lib"
G="$TC/gimp-exos$BIT/exos"
BM="$TC/babl-exos$BIT/exos/lib/babl-0.1"
GM="$TC/gegl-exos$BIT/exos/lib/gegl-0.4"
[ -x "$G/bin/gimp-3.2" ] || { echo "manca $G/bin/gimp-3.2: prima tools/gimp-exos/costruisci.sh 64" >&2; exit 1; }
[ -d "$BM" ] && [ -d "$GM" ] || { echo "mancano le estensioni di babl o le operazioni di GEGL" >&2; exit 1; }
FONTI="$TC/qt5-exos$BIT/exos/qt5/lib/fonts"
[ -d "$FONTI" ] || { echo "mancano i caratteri DejaVu in $FONTI (tools/qt5-exos)" >&2; exit 1; }
D="$TC/$MACCHINA/prova-gimp-$BIT"
S="$D/disco"
rm -rf "${D:?}"; mkdir -p "$S/casa" "$S/tmp/fc" "$S/lib" "$S/fonts" "$D/foto"

# --- GIMP, babl, GEGL and the libraries ----------------------------------------
mkdir -p "$S/gimp"
cp -a "$G/bin" "$G/lib" "$G/etc" "$G/share" "$S/gimp/"
[ -d "$G/libexec" ] && cp -a "$G/libexec" "$S/gimp/"
rm -rf "$S/gimp/share/gir-1.0"
# the interpreter file names /exos/bin: here GIMP is in /disk/gimp
sed -i 's|/exos/bin/|/disk/gimp/bin/|g' "$S/gimp/lib/gimp/3.0/interpreters/gimp-script-fu-interpreter.interp" 2>/dev/null
# ! SCRIPT-FU READS libgimp THROUGH INTROSPECTION ("Typelib file for namespace
# 'Gimp' not found" and every script unbound): GIMP's typelibs and those
# they include (GLib, Gio, Babl, Gegl, GdkPixbuf, Gtk...) into /disk/typelib
mkdir -p "$S/typelib"
for x in "$TC"/*-exos$BIT/exos/lib/girepository-1.0; do cp "$x"/*.typelib "$S/typelib/" 2>/dev/null; done
# ! AND GIMP'S ICONS ARE SVG: without librsvg's loader GTK aborts on the first
# ("Icon 'image-missing' not present in theme Default")
PL=$TC/librsvg-exos$BIT/exos/lib/gdk-pixbuf-2.0/2.10.0
[ -f "$PL/loaders/libpixbufloader_svg.so" ] || { echo "manca il caricatore SVG: tools/librsvg-exos/costruisci.sh $BIT" >&2; exit 1; }
mkdir -p "$S/pixbuf"; cp "$PL/loaders/libpixbufloader_svg.so" "$S/pixbuf/"
sed 's|/exos/lib/gdk-pixbuf-2.0/2.10.0/loaders/|/disk/pixbuf/|' "$PL/loaders.cache" > "$S/pixbuf/loaders.cache"
cp -a "$BM" "$S/babl"; cp -a "$GM" "$S/gegl"
python3 - "$CROSS/bin/$T-readelf" "$S/lib" "$S" -- "$S/gimp/lib" "$TC/gegl-exos$BIT/exos/lib" \
    "$TC/babl-exos$BIT/exos/lib" "$TC/librsvg-exos$BIT/exos/lib" ${GPROVA_PRIMA:-} "$L" <<'PY'
# every DT_NEEDED of every ELF on the disk, from the folders given to /disk/lib
import os, re, shutil, subprocess, sys
a = sys.argv[1:]; sep = a.index("--")
readelf, dest, radice = a[0], a[1], a[2]
cartelle = a[sep + 1:]
def elf(p):
    try:
        with open(p, "rb") as f: return f.read(4) == b"\x7fELF"
    except OSError: return False
da_fare = [os.path.join(r, n) for r, _, ns in os.walk(radice) for n in ns
           if not os.path.islink(os.path.join(r, n)) and elf(os.path.join(r, n))]
sue = set(os.listdir(os.path.join(radice, "gimp", "lib")))
visti, mancano, copiate = set(), set(), 0
while da_fare:
    f = da_fare.pop()
    d = subprocess.run([readelf, "-d", f], capture_output=True, text=True).stdout
    for n in re.findall(r"\(NEEDED\).*\[(.*)\]", d):
        if n in visti or n in ("libc.so", "ld-exos.so") or n in sue:
            continue
        visti.add(n)
        p = next((os.path.join(c, n) for c in cartelle if os.path.exists(os.path.join(c, n))), "")
        if p:
            shutil.copy(os.path.realpath(p), os.path.join(dest, n)); da_fare.append(p); copiate += 1
        else:
            mancano.add(n)
print("  librerie copiate: %d" % copiate)
if mancano:
    print("  [NO] non trovate: %s" % " ".join(sorted(mancano))); sys.exit(1)
PY
[ $? = 0 ] || exit 1
cp "$FONTI"/*.ttf "$S/fonts/" 2>/dev/null
# GSettings: GTK's schemas, compiled (g_settings_new aborts without them)
mkdir -p "$S/share/glib-2.0/schemas"
for x in "$TC/gtk3-exos$BIT/exos/share/glib-2.0/schemas" "$G/share/glib-2.0/schemas"; do
    [ -d "$x" ] && cp "$x"/*.xml "$S/share/glib-2.0/schemas/" 2>/dev/null
done
glib-compile-schemas "$S/share/glib-2.0/schemas" || { echo "  [NO] glib-compile-schemas"; exit 1; }
# the file types (GIO, gdk-pixbuf) and the icon themes GTK falls back on
M="$TC/shared-mime-info-exos$BIT/exos/share/mime"
[ -f "$M/mime.cache" ] || { echo "manca $M/mime.cache: tools/shared-mime-info-exos/costruisci.sh $BIT" >&2; exit 1; }
mkdir -p "$S/share/mime"; cp "$M"/* "$S/share/mime/" 2>/dev/null
mkdir -p "$S/share/icons"
for t in hicolor-icon-theme adwaita-icon-theme; do
    [ -d "$TC/$t-exos$BIT/exos/share/icons" ] && cp -a "$TC/$t-exos$BIT/exos/share/icons/." "$S/share/icons/"
done
cat > "$S/fonts.conf" <<'FINE'
<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig>
  <dir>/disk/fonts</dir>
  <cachedir>/disk/tmp/fc</cachedir>
  <alias><family>sans-serif</family><prefer><family>DejaVu Sans</family></prefer></alias>
  <alias><family>monospace</family><prefer><family>DejaVu Sans Mono</family></prefer></alias>
</fontconfig>
FINE
# the batch: a red 64x48 image to /disk/tmp/prova.png
cat > "$S/rosso.scm" <<'FINE'
(let* ((img (car (gimp-image-new 64 48 RGB)))
       (lay (car (gimp-layer-new img "fondo" 64 48 RGB-IMAGE 100 LAYER-MODE-NORMAL))))
  (gimp-image-insert-layer img lay 0 0)
  (gimp-context-set-foreground '(200 30 30))
  (gimp-drawable-fill lay FILL-FOREGROUND)
  (file-png-export #:image img #:file "/disk/tmp/prova.png")
  (gimp-quit 0))
FINE
# voce 186 (the user, 17 December 2026: GIMP opens no JPEG and other
# formats): the same 40x30 picture in many formats, made on the host by PIL;
# gimp-console loads each with gimp-file-load and writes it back as PNG,
# /disk/tmp/da-EXT.png, one failure never stopping the others
FORMATI="jpg tif gif bmp webp ico tga pcx ppm jp2 png"
mkdir -p "$S/formati"
python3 - "$S/formati" $FORMATI <<'PY'
import sys
from PIL import Image
d = sys.argv[1]
im = Image.new("RGB", (40, 30), (30, 160, 60))
for e in sys.argv[2:]:
    if e == "ico":     # one size only: PIL writes several, smaller ones first
        im.save("%s/campione.ico" % d, sizes=[(40, 30)])
    else:
        im.save("%s/campione.%s" % (d, e))
PY
{
    for e in $FORMATI; do
        printf '(catch (gimp-message "FORMATO-NO %s")\n' "$e"
        printf '  (let* ((img (car (gimp-file-load RUN-NONINTERACTIVE "/disk/formati/campione.%s"))))\n' "$e"
        printf '    (file-png-export #:image img #:file "/disk/tmp/da-%s.png")\n' "$e"
        printf '    (gimp-message "FORMATO-SI %s")))\n' "$e"
    done
    echo "(gimp-quit 0)"
} > "$S/formati.scm"

MB=$(( $(du -sm "$S" | cut -f1) * 13 / 10 + 64 ))
IMG="$D/hd.img"; PART="$D/part.img"
/sbin/mke2fs -q -t ext2 -b 4096 -L gimp -d "$S" "$PART" "${MB}M" || exit 1
qemu-img create -f raw "$IMG" "$((MB + 2))M" > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, type=83, bootable\n' | /sbin/sfdisk "$IMG" > /dev/null 2>&1
dd if="$PART" of="$IMG" bs=1M seek=1 conv=notrunc status=none; rm -f "$PART"
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=gimp-$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM="${EXOS_RAM:-2048M}"
export EXOS_QEMU_EXTRA="$KVM -cpu qemu64 -smp ${GPROVA_CPU:-2} -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serial$EXOS_ISTANZA.txt; rm -f "$SER"
F=/tmp/exos/foto-gimp-$BIT; rm -rf "$F"; mkdir -p "$F"
{
    echo "mount hd0p1 /disk@5"
    echo "echo attendo la fine dei lavori di avvio@25"
    echo "export HOME=/disk/casa@1"
    echo "export TMPDIR=/disk/tmp@1"
    echo "export XDG_CACHE_HOME=/disk/tmp@1"
    echo "export LD_LIBRARY_PATH=/disk/lib:/disk/gimp/lib@1"
    echo "export FONTCONFIG_FILE=/disk/fonts.conf@1"
    echo "export LANG=C.UTF-8@1"
    echo "export XDG_DATA_DIRS=/disk/share:/disk/gimp/share@1"
    echo "export BABL_PATH=/disk/babl@1"
    echo "export GEGL_PATH=/disk/gegl@1"
    echo "export GI_TYPELIB_PATH=/disk/typelib@1"
    echo "export GDK_PIXBUF_MODULE_FILE=/disk/pixbuf/loaders.cache@1"
    echo "export GIMP3_DATADIR=/disk/gimp/share/gimp/3.0@1"
    echo "export GIMP3_SYSCONFDIR=/disk/gimp/etc/gimp/3.0@1"
    echo "export GIMP3_PLUGINDIR=/disk/gimp/lib/gimp/3.0@1"
    echo "export GIMP3_LOCALEDIR=/disk/gimp/share/locale@1"
    echo "/disk/gimp/bin/gimp-console-3.2 -i --quit -b - < /disk/rosso.scm@~${PAUSA_BATCH:-900}"
    echo "/disk/gimp/bin/gimp-console-3.2 -i --quit -b - < /disk/formati.scm@~${PAUSA_BATCH:-900}"
    echo "echo BATCH-FINITO@1"
    echo "exwin@14"
    echo "key:alt-f5@4"
    echo "foto:$F/fondo.ppm@2"
    echo "key:alt-f1@2"
    echo "/disk/gimp/bin/gimp-3.2 &@1"
    echo "key:alt-f5@${PAUSA_AVVIO:-180}"
    echo "foto:$F/finestra.ppm@2"
    echo "key:alt-f1@2"
    echo "ps@3"
    echo "key:alt-f5@3"
    echo "key:esc@5"   # the Welcome dialog takes the keyboard first
    echo "key:ctrl-q@20"
    echo "foto:$F/dopo.ppm@2"
    echo "key:alt-f1@2"
    echo "ps@3"
    echo "echo FINE-GIMP@2"
} > "$D/passi.txt"
mapfile -t A < "$D/passi.txt"
timeout "${ATTESA:-2400}" python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
diversi() {     # part of the screen that differs, per cent
    python3 - "$1" "$2" <<'PY'
import sys
def pixel(n):
    return open(n, 'rb').read().split(maxsplit=4)[4]
try:
    a, b = pixel(sys.argv[1]), pixel(sys.argv[2])
except (OSError, IndexError):
    print(0); sys.exit()
n = min(len(a), len(b)) // 3
print(sum(1 for i in range(0, n, 5) if a[3 * i:3 * i + 3] != b[3 * i:3 * i + 3]) * 5 * 100 // max(n, 1))
PY
}
# the PNG, from the disk image on the host
dd if="$IMG" of="$D/p1.img" bs=1M skip=1 status=none
/sbin/debugfs -R "dump /tmp/prova.png $D/prova.png" "$D/p1.img" > /dev/null 2>&1
rm -rf "$D/formati"; mkdir -p "$D/formati"
for e in $FORMATI; do
    /sbin/debugfs -R "dump /tmp/da-$e.png $D/formati/da-$e.png" "$D/p1.img" > /dev/null 2>&1
done
rm -f "$D/p1.img"
r=$(python3 - "$D/prova.png" <<'PY'
import struct, sys, zlib
try:
    b = open(sys.argv[1], "rb").read()
except OSError:
    print("nessun file"); sys.exit()
if b[:8] != b"\x89PNG\r\n\x1a\n":
    print("non e' un PNG"); sys.exit()
w, h, bd, ct = struct.unpack(">IIBB", b[16:26])
dati, i = b"", 8
while i < len(b):
    n, = struct.unpack(">I", b[i:i + 4]); t = b[i + 4:i + 8]
    if t == b"IDAT": dati += b[i + 8:i + 8 + n]
    i += 12 + n
raw = zlib.decompress(dati)
bpp = {2: 3, 6: 4}.get(ct, 0)
px = raw[1:1 + bpp] if bpp else b""     # first row uses filter byte + pixels; filter 0 or 1 keeps pixel 0
print("%dx%d tipo %d primo pixel %s" % (w, h, ct, tuple(px[:3])))
PY
)
case "$r" in
    "64x48 "*"(200, 30, 30)") si "gimp-console in batch: /disk/tmp/prova.png $r" ;;
    *) no "il PNG del batch: ${r:-?} (vedi $D/seriale.txt)" ;;
esac
for e in $FORMATI; do      # each format: the PNG it became, 40x30 and green
    r=$(python3 - "$D/formati/da-$e.png" <<'PY'
import sys
from PIL import Image
try:
    im = Image.open(sys.argv[1]).convert("RGB")
except Exception:
    print("nessun PNG"); sys.exit()
p = im.getpixel((20, 15))
ok = im.size == (40, 30) and abs(p[0] - 30) < 12 and abs(p[1] - 160) < 12 and abs(p[2] - 60) < 12
print(("BUONO " if ok else "") + "%dx%d %s" % (im.size + (p,)))
PY
)
    case "$r" in
        BUONO*) si "GIMP apre .$e (${r#BUONO })" ;;
        *) no "GIMP non apre .$e: $r; $(grep -a -m1 "FORMATO-NO $e\|campione.$e" "$D/seriale.txt" | cut -c1-150)" ;;
    esac
done
m=$(grep -a -m1 "GEGL operation missing\|plug-in.*crashed\|failed to run\|Unable to run plug-in\|unexpected EOF\|No batch interpreters" "$D/seriale.txt")
[ -z "$m" ] && si "nessuna operazione GEGL mancante, nessun plug-in caduto" || no "$m"
for f in "$F"/*.ppm; do python3 tools/ppm2png.py "$f" "$D/foto/$(basename "${f%.ppm}").png" > /dev/null 2>&1; done
c=$(diversi "$F/fondo.ppm" "$F/finestra.ppm")
[ "${c:-0}" -ge 20 ] && si "la finestra di GIMP: $c% dello schermo cambiato ($D/foto/finestra.png)" \
    || no "la finestra di GIMP non si vede: ${c:-0}% cambiato ($D/foto/finestra.png)"
grep -aEq "^[0-9]+ +[0-9]+ .*(pronto|attesa|dorme|corre|blocc\.).* /disk/gimp/bin/gimp-3.2" "$D/seriale.txt" \
    && si "GIMP gira ancora dopo ${PAUSA_AVVIO:-180} s (ps)" || no "GIMP non c'e' in ps"
grep -aq "terminato: /disk/gimp/bin/gimp-3.2 (codice 0)" "$D/seriale.txt" && si "Ctrl+Q: GIMP esce con codice 0" \
    || no "GIMP non esce con codice 0 ($(grep -a "terminato: /disk/gimp" "$D/seriale.txt" | tail -1))"
grep -aq "\[FAULT\]\|PANIC" "$SER" && no "[FAULT] o PANIC sulla seriale" || si "nessun FAULT"
c=$(grep -a "CRITICAL" "$SER" "$D/qemu.log" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' | head -1)
[ -z "$c" ] && si "nessun CRITICAL di GLib" || no "CRITICAL di GLib: ${c#*:}"
grep -a -i "gimp\|gegl\|babl\|gtk\|glib\|warning" "$D/seriale.txt" | grep -av "^/disk\|export" | head -30
echo "=== $ok riusciti, $no no ==="
[ $no = 0 ]
