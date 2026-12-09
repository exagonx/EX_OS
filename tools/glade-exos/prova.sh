#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/glade-exos/prova.sh - Glade in ExWin, inside QEMU (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/glade-exos/prova.sh [32|64]      64 by default
#
# Run after tools/glade-exos/costruisci.sh. bin/glade, its libraries, the
# GTK catalog module, catalogs and pictures go on an ext2 disk with every
# .so they need and the DejaVu fonts. In QEMU, from the CD: ExWin, then
# Glade. What is [OK]:
#   - Glade's window: the screen differs from the empty desktop;
#   - the catalogs loaded: Glade says nothing about a catalog or module it
#     could not load;
#   - Glade still runs after a while (ps);
#   - Ctrl+N, a new project, then Ctrl+Q: Glade ends with code 0;
#   - no [FAULT], PANIC or CRITICAL of GLib.
# GPROVA_UI=1: Glade opens /disk/finestra.ui, a project holding a GtkWindow
# (the .253, 8 December 2026: Glade's window stopped answering when a
# GtkWindow was made - Glade puts a toplevel inside its design view).
#
# ! THE LIBC OF TODAY: Glade's programs have /lib/ld-exos.so as interpreter,
# the CD's libc, still without what GLib needs (eventfd, the functions of
# lib/libc_glib.c) until it enters the system. The copy on the disk gets
# "/disk/ldexos.so" in PT_INTERP - the same length, 15 letters, so the ELF is
# only rewritten in place - and today's libc there. GPROVA_LIBC=dir takes
# another one. GPROVA_PRIMA="dir..." looks for libraries there first.
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
BIT=${1:-64}
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
TC="${EXOS_FUORI}/cross_build"
case $BIT in
    64) T=x86_64-exos; CROSS=$TC/$MACCHINA/exos-cross64; CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"
        export EXOS_QEMU=qemu-system-x86_64 ;;
    32) T=i386-exos;   CROSS=$TC/$MACCHINA/exos-cross;   CD="$PWD/dist/exos.iso";   CPU="-cpu pentium3" ;;
    *)  echo "uso: $0 [32|64]" >&2; exit 2 ;;
esac
L="$CROSS/$T/lib"
G="$TC/glade-exos$BIT/exos"
LC="${GPROVA_LIBC:-$TC/costruzione-glade/exos$BIT/libc}"
[ -x "$G/bin/glade" ] || { echo "manca $G/bin/glade: prima tools/glade-exos/costruisci.sh $BIT" >&2; exit 1; }
[ -f "$LC/ld-exos.so" ] || { echo "manca $LC/ld-exos.so (la libc di oggi della costruzione di Glade)" >&2; exit 1; }
FONTI="$TC/qt5-exos$BIT/exos/qt5/lib/fonts"
[ -d "$FONTI" ] || { echo "mancano i caratteri DejaVu in $FONTI (tools/qt5-exos)" >&2; exit 1; }
D="$TC/$MACCHINA/prova-glade-$BIT"
S="$D/disco"
rm -rf "${D:?}"; mkdir -p "$S/casa" "$S/tmp/fc" "$S/lib" "$S/fonts" "$S/glade/moduli" "$D/foto"

# --- Glade and what it needs -----------------------------------------------------
cp "$G/bin/glade" "$S/glade/glade"
cp "$G/lib/libgladeui-2.so.13" "$S/lib/"
cp "$G/lib/glade/modules/libgladegtk.so" "$S/glade/moduli/"
cp -r "$G/share/glade/catalogs" "$G/share/glade/pixmaps" "$S/glade/"
python3 - "$S/glade/glade" <<'PY' || exit 1
# PT_INTERP /lib/ld-exos.so -> /disk/ldexos.so, in place
import struct, sys
p = sys.argv[1]; b = bytearray(open(p, "rb").read())
vecchio, nuovo = b"/lib/ld-exos.so\0", b"/disk/ldexos.so\0"
cl = b[4]                                   # 1 = 32 bit, 2 = 64 bit
if cl == 2:
    phoff, = struct.unpack_from("<Q", b, 32); phentsize, phnum = struct.unpack_from("<HH", b, 54)
else:
    phoff, = struct.unpack_from("<I", b, 28); phentsize, phnum = struct.unpack_from("<HH", b, 42)
for i in range(phnum):
    o = phoff + i * phentsize
    tipo, = struct.unpack_from("<I", b, o)
    if tipo != 3:                           # PT_INTERP
        continue
    off = struct.unpack_from("<Q" if cl == 2 else "<I", b, o + (8 if cl == 2 else 4))[0]
    if b[off:off + len(vecchio)] != vecchio:
        sys.exit("  [NO] l'interprete di glade non e' /lib/ld-exos.so")
    b[off:off + len(nuovo)] = nuovo
    open(p, "wb").write(b); sys.exit(0)
sys.exit("  [NO] glade senza PT_INTERP")
PY
cp "$LC/ld-exos.so" "$S/ldexos.so"
cp "$LC/ld-exos.so" "$S/lib/"
python3 - "$CROSS/bin/$T-readelf" "$S/lib" "$L" "$S/glade/glade" "$S/lib/libgladeui-2.so.13" "$S/glade/moduli/libgladegtk.so" -- ${GPROVA_PRIMA:-} <<'PY'
# every DT_NEEDED from Glade down, from the sysroot to /disk/lib
import os, re, shutil, subprocess, sys
a = sys.argv[1:]; sep = a.index("--")
readelf, dest, sysroot = a[0], a[1], a[2]
da_fare = a[3:sep]; cartelle = a[sep + 1:] + [sysroot]
visti, mancano = {"libgladeui-2.so.13"}, set()
while da_fare:
    f = da_fare.pop()
    d = subprocess.run([readelf, "-d", f], capture_output=True, text=True).stdout
    for n in re.findall(r"\(NEEDED\).*\[(.*)\]", d):
        if n in visti or n in ("libc.so", "ld-exos.so"):
            continue
        visti.add(n)
        p = next((os.path.join(c, n) for c in cartelle if os.path.exists(os.path.join(c, n))), "")
        if p:
            shutil.copy(os.path.realpath(p), os.path.join(dest, n)); da_fare.append(p)
        else:
            mancano.add(n)
print("  librerie: %s" % " ".join(sorted(visti)))
if mancano:
    print("  [NO] non trovate: %s" % " ".join(sorted(mancano))); sys.exit(1)
PY
[ $? = 0 ] || exit 1
cp "$FONTI"/*.ttf "$S/fonts/" 2>/dev/null
cat > "$S/finestra.ui" <<'UI'
<?xml version="1.0" encoding="UTF-8"?>
<interface>
  <requires lib="gtk+" version="3.24"/>
  <object class="GtkWindow" id="finestra">
    <property name="can-focus">False</property>
    <property name="title">Prova</property>
    <child>
      <object class="GtkButton" id="bottone">
        <property name="label">Premi</property>
        <property name="visible">True</property>
      </object>
    </child>
  </object>
</interface>
UI
# GSettings: GTK's schemas, compiled as su-cd.sh does for the CD (without
# them g_settings_new aborts: "No GSettings schemas are installed")
mkdir -p "$S/share/glib-2.0/schemas"
for x in "$TC/gtk3-exos$BIT/exos/share/glib-2.0/schemas" "$G/share/glib-2.0/schemas"; do
    [ -d "$x" ] && cp "$x"/*.xml "$S/share/glib-2.0/schemas/" 2>/dev/null
done
glib-compile-schemas "$S/share/glib-2.0/schemas" || { echo "  [NO] glib-compile-schemas"; exit 1; }
# the file types database (tools/shared-mime-info-exos; GPROVA_MIME=dir for
# another) in /disk/share/mime, XDG_DATA_DIRS=/disk/share: GIO tells file
# types with it, and gdk-pixbuf picks its loader by GIO's type - without it
# GTK aborts on its first icon
GPROVA_MIME=${GPROVA_MIME:-$TC/shared-mime-info-exos$BIT/exos/share/mime}
[ -f "$GPROVA_MIME/mime.cache" ] || { echo "manca $GPROVA_MIME/mime.cache: tools/shared-mime-info-exos/costruisci.sh $BIT" >&2; exit 1; }
if [ -n "${GPROVA_MIME:-}" ]; then
    mkdir -p "$S/share/mime"
    cp "$GPROVA_MIME"/mime.cache "$GPROVA_MIME"/globs* "$GPROVA_MIME"/magic "$GPROVA_MIME"/aliases \
       "$GPROVA_MIME"/subclasses "$GPROVA_MIME"/types "$GPROVA_MIME"/icons "$GPROVA_MIME"/generic-icons \
       "$GPROVA_MIME"/treemagic "$GPROVA_MIME"/XMLnamespaces "$GPROVA_MIME"/version "$S/share/mime/" 2>/dev/null
fi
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

MB=$(( $(du -sm "$S" | cut -f1) * 13 / 10 + 32 ))
IMG="$D/hd.img"; PART="$D/part.img"
/sbin/mke2fs -q -t ext2 -b 4096 -L glade -d "$S" "$PART" "${MB}M" || exit 1
qemu-img create -f raw "$IMG" "$((MB + 2))M" > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, type=83, bootable\n' | /sbin/sfdisk "$IMG" > /dev/null 2>&1
dd if="$PART" of="$IMG" bs=1M seek=1 conv=notrunc status=none; rm -f "$PART"
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=glade-$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM="${EXOS_RAM:-2048M}"
# GPROVA_CPU=4: as many processors as the .253
export EXOS_QEMU_EXTRA="$KVM $CPU -smp ${GPROVA_CPU:-1} -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serial$EXOS_ISTANZA.txt; rm -f "$SER"   # qemu_drive names it after the instance
F=/tmp/exos/foto-glade-$BIT; rm -rf "$F"; mkdir -p "$F"
{
    echo "mount hd0p1 /disk@5"
    echo "echo attendo la fine dei lavori di avvio@25"
    echo "export HOME=/disk/casa@1"
    echo "export TMPDIR=/disk/tmp@1"
    echo "export XDG_CACHE_HOME=/disk/tmp@1"
    echo "export LD_LIBRARY_PATH=/disk/lib@1"
    echo "export FONTCONFIG_FILE=/disk/fonts.conf@1"
    echo "export LANG=C.UTF-8@1"
    echo "export GLADE_CATALOG_SEARCH_PATH=/disk/glade/catalogs@1"
    echo "export GLADE_MODULE_SEARCH_PATH=/disk/glade/moduli@1"
    echo "export GLADE_PIXMAP_DIR=/disk/glade/pixmaps@1"
    echo "export GDK_EXWIN_DEBUG=${GDK_EXWIN_DEBUG:-0}@1"
    echo "export XDG_DATA_DIRS=/disk/share@1"
    for v in ${GTK_AMBIENTE:-}; do echo "export $v@1"; done
    echo "exwin@14"
    echo "key:alt-f5@4"
    echo "foto:$F/fondo.ppm@2"
    echo "key:alt-f1@2"
    if [ -n "${GPROVA_UI:-}" ]; then echo "/disk/glade/glade /disk/finestra.ui &@1"
    else echo "/disk/glade/glade &@1"; fi
    echo "key:alt-f5@${PAUSA_AVVIO:-60}"
    echo "foto:$F/finestra.ppm@2"
    echo "key:alt-f1@2"
    echo "ps@3"
    echo "key:alt-f5@3"
    echo "key:ctrl-n@6"
    echo "foto:$F/nuovo.ppm@2"
    # GPROVA_PASSI="step|step...": more qemu_drive steps here (clicks)
    if [ -n "${GPROVA_PASSI:-}" ]; then
        IFS='|' read -ra P <<< "$GPROVA_PASSI"
        for x in "${P[@]}"; do echo "${x//@F@/$F}"; done
    fi
    echo "key:ctrl-q@6"
    echo "foto:$F/dopo.ppm@2"
    echo "key:alt-f1@2"
    echo "echo FINE-GLADE@2"
} > "$D/passi.txt"
mapfile -t A < "$D/passi.txt"
timeout "${ATTESA:-900}" python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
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
for f in "$F"/*.ppm; do python3 tools/ppm2png.py "$f" "$D/foto/$(basename "${f%.ppm}").png" > /dev/null 2>&1; done
c=$(diversi "$F/fondo.ppm" "$F/finestra.ppm")
[ "${c:-0}" -ge 20 ] && si "la finestra di Glade: $c% dello schermo cambiato ($D/foto/finestra.png)" \
    || no "la finestra di Glade non si vede: ${c:-0}% cambiato ($D/foto/finestra.png)"
lamenti=$(grep -av "export\|ex-os:" "$D/seriale.txt" | grep -ai -m1 "catalog\|module.*load\|unable to load\|could not load")
[ -n "$lamenti" ] && no "cataloghi o moduli: $lamenti" \
    || si "cataloghi e modulo GTK caricati (nessun lamento)"
grep -aEq "^[0-9]+ +[0-9]+ .*(pronto|attesa|dorme|corre|blocc\.).* /disk/glade/glade" "$D/seriale.txt" \
    && si "Glade gira ancora dopo ${PAUSA_AVVIO:-60} s (ps)" || no "Glade non c'e' in ps"
grep -aEq "terminato: /disk/glade/glade( /disk/finestra.ui)? \(codice 0\)" "$D/seriale.txt" && si "Ctrl+N poi Ctrl+Q: Glade esce con codice 0" \
    || no "Glade non esce con codice 0 ($(grep -a "terminato: /disk/glade" "$D/seriale.txt" | tail -1))"
grep -aq "\[FAULT\]\|PANIC" "$SER" && no "[FAULT] o PANIC sulla seriale" || si "nessun FAULT"
c=$(grep -a "CRITICAL" "$SER" "$D/qemu.log" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' | head -1)
[ -z "$c" ] && si "nessun CRITICAL di GLib" || no "CRITICAL di GLib: ${c#*:}"
grep -a -i "glade\|gtk\|gdk\|glib\|warning" "$D/seriale.txt" | grep -av "^/disk\|export" | head -25
echo "=== $ok riusciti, $no no ==="
[ $no = 0 ]
