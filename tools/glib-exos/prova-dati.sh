#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/glib-exos/prova-dati.sh [32|64] - GLib looks in /exos/share (D34)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# prova-dati.c inside EX-OS on the sysroot's GLib, with the libc of the GLib
# build (its ld-exos.so as interpreter, from /disk): without XDG_DATA_DIRS
# the only directory is /exos/share/; with XDG_DATA_DIRS=/uno that one only
# (one directory: esegui-in-exos.sh turns the ':' of DOPO into spaces).
# Before it, shared-mime-info's mime.cache is copied into /exos/share/mime
# (a ramdisk mounted there: the CD's root is read-only):
# without XDG_DATA_DIRS the first bytes of a PNG must say image/png (GIO's
# guess goes through xdgmime, which has a default of its own).
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
BIT=${1:-64}
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
TC="${EXOS_FUORI}/cross_build"
case $BIT in
    64) T=x86_64-exos; CROSS=$TC/$MACCHINA/exos-cross64; export EXOS_ARCH=x86_64 ;;
    32) T=i386-exos;   CROSS=$TC/$MACCHINA/exos-cross;   unset EXOS_ARCH ;;
    *)  echo "uso: $0 [32|64]" >&2; exit 2 ;;
esac
L="$CROSS/$T/lib"; I="$CROSS/$T/include"
LC="${DPROVA_LIBC:-$TC/costruzione-glib/exos$BIT/libc}"
[ -f "$LC/ld-exos.so" ] || { echo "manca $LC/ld-exos.so (tools/glib-exos/costruisci.sh $BIT)" >&2; exit 1; }
D="$TC/$MACCHINA/prova-dati-$BIT"; rm -rf "$D"; mkdir -p "$D"
"$CROSS/bin/$T-gcc" -O2 -o "$D/prova-dati" tools/glib-exos/prova-dati.c -I"$I/glib-2.0" -I"$I" \
    -L"$LC" -L"$L" -Wl,-rpath-link,"$L" -Wl,--dynamic-linker=/disk/ld-exos.so -lgio-2.0 -lgobject-2.0 -lglib-2.0 || exit 1
cp "$LC/ld-exos.so" "$D/"
ALTRI="$D/ld-exos.so"
MC="$TC/shared-mime-info-exos$BIT/exos/share/mime/mime.cache"
[ -f "$MC" ] || { echo "manca $MC (tools/shared-mime-info-exos/costruisci.sh $BIT)" >&2; exit 1; }
cp "$MC" "$D/mime.cache"; ALTRI="$ALTRI $D/mime.cache"
python3 - "$CROSS/bin/$T-readelf" "$L" "$D" "$D/prova-dati" > "$D/librerie.txt" <<'PY' || exit 1
import os, re, shutil, subprocess, sys
readelf, sysroot, dest = sys.argv[1:4]
da_fare, visti = [sys.argv[4]], set()
while da_fare:
    f = da_fare.pop()
    for n in re.findall(r"\(NEEDED\).*\[(.*)\]", subprocess.run([readelf, "-d", f], capture_output=True, text=True).stdout):
        if n in visti or n in ("libc.so", "ld-exos.so"):
            continue
        visti.add(n); p = os.path.join(sysroot, n)
        if not os.path.exists(p):
            sys.exit("manca %s" % n)
        shutil.copy(os.path.realpath(p), os.path.join(dest, n)); da_fare.append(p)
print(" ".join(os.path.join(dest, n) for n in sorted(visti)))
PY
ALTRI="$ALTRI $(cat "$D/librerie.txt")"
uscita=$(ALTRI="$ALTRI" AMBIENTE="LD_LIBRARY_PATH=/disk" \
         PRIMA="/dev/ramdisk.drv:2048:&@3 mkfs:-f:-t:ext2:ram0@4 mount:ram0:/exos/share@2 mkdir:/exos/share/mime@1 cp:/disk/mime.cache:/exos/share/mime/mime.cache@2 ls:-l:/exos/share/mime@1" \
         DOPO="export:XDG_DATA_DIRS=/uno@1 /disk/prova-dati@4" \
         tools/exilla/esegui-in-exos.sh "$D/prova-dati")
echo "$uscita" | grep "^DATI"
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
echo "=== GLib: dove cerca i dati ($BIT bit) ==="
p=$(echo "$uscita" | grep "^DATI" | tr -d '\r' | awk '/DATI-FINE/{n++; next} {print n": "$0}')
echo "$p" | grep -q "^: DATI-XDG (nessuna)" && [ "$(echo "$p" | grep -c "^: DATI-DIR")" = 1 ] \
    && echo "$p" | grep -q "^: DATI-DIR /exos/share/$" \
    && si "senza XDG_DATA_DIRS: solo /exos/share/" || no "senza XDG_DATA_DIRS: $(echo "$p" | grep "^:" | tr '\n' ' ')"
echo "$p" | grep -q "^1: DATI-DIR /uno$" && [ "$(echo "$p" | grep -c "^1: DATI-DIR")" = 1 ] \
    && si "con XDG_DATA_DIRS=/uno: quella sola" || no "con XDG_DATA_DIRS: $(echo "$p" | grep "^1:" | tr '\n' ' ')"
echo "$p" | grep -q "^: DATI-TIPO image/png$" \
    && si "senza XDG_DATA_DIRS un PNG e' image/png (xdgmime cerca in /exos/share)" \
    || no "senza XDG_DATA_DIRS il PNG e': $(echo "$p" | grep "^: DATI-TIPO" | cut -d' ' -f3-)"
echo "=== $ok riusciti, $no no ==="
[ $no = 0 ]
