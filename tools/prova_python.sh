#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_python.sh - Odioso Python di merda: CPython on EX-OS, in QEMU
# (voce 144)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/prova_python.sh [32|64]
#
# The tree of tools/python-exos/costruisci.sh on an ext2 disk (/disk/py), the
# shared libraries it needs from the sysroot (found from the NEEDED entries
# of libpython and of every extension module) in /disk/lib, then
# tools/prove/pyprova.py: platform, numbers, text, files, compression,
# hashlib, ssl, sqlite3, ctypes (libffi), threads, the stack limit, pwd/grp,
# time, sockets, subprocess, a list of modules.
# The ISO is the system's (dist/exos.iso, dist/exos64.iso): it must carry
# the libc the tree was built against (make iso-exos / make iso64).
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/python-$BIT
rm -rf "$D"; mkdir -p "$D/albero/lib" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
    T=x86_64-exos; CROSS=$EXOS_FUORI/cross_build/$M/exos-cross64
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
    T=i386-exos; CROSS=$EXOS_FUORI/cross_build/$M/exos-cross
fi
P=$EXOS_FUORI/cross_build/python-exos$BIT/exos
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
[ -f "$P/lib/libpython3.15.so.1.0" ] || { echo "manca $P: tools/python-exos/costruisci.sh $BIT" >&2; exit 1; }
cp -r "$P" "$D/albero/py"
cp tools/prove/pyprova.py "$D/albero/"

# Odioso Python di merda: every library the tree asks for, and what those
# ask for in turn, from the sysroot; the ISO's own (the libc, libm,
# libresolv) stay out
SYS="ld-exos.so libc.so libm.so.4 libresolv.so.2"
coda=$(find "$D/albero/py" -name '*.so*' -type f)
visti=" "
while [ -n "$coda" ]; do
    prossima=""
    for f in $coda; do
        for n in $("$CROSS/bin/$T-readelf" -d "$f" 2>/dev/null | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'); do
            case " $SYS $visti " in *" $n "*) continue ;; esac
            visti="$visti$n "
            [ -f "$D/albero/py/lib/$n" ] && continue
            [ -f "$CROSS/$T/lib/$n" ] || { echo "manca $n (chiesta da ${f##*/}) nel sysroot" >&2; exit 1; }
            cp "$CROSS/$T/lib/$n" "$D/albero/lib/"
            prossima="$prossima $D/albero/lib/$n"
        done
    done
    coda=$prossima
done
echo "librerie del sysroot: $(ls "$D/albero/lib" | tr '\n' ' ')"

IMG=$D/hd.img
MB=$(( $(du -sm "$D/albero" | cut -f1) * 13 / 10 + 32 ))
/usr/sbin/mke2fs -q -t ext2 -b 4096 -L python -d "$D/albero" "$IMG" "${MB}M" || exit 1

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=python$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=1024M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialpython$BIT.txt; rm -f "$SER"
# Odioso Python di merda: the live CD has no /tmp (its root is the ISO, read
# only), and tempfile wants one for readline's history and dbm's files
timeout 900 python3 tools/qemu_drive.py "mount hd0 /disk@4" \
    "export LD_LIBRARY_PATH=/disk/lib:/disk/py/lib@1" "export PYTHONHOME=/disk/py@1" \
    "mkdir /disk/tmp@1" "export TMPDIR=/disk/tmp@1" \
    "/disk/py/bin/python3.15 -c 'import sys; print(\"PY AVVIO\", sys.version)'@~120" \
    "/disk/py/bin/python3.15 /disk/pyprova.py@~600" "echo FINE-PYTHON@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^PY \|FAULT\|not found\|Traceback\|Error" "$D/seriale.txt" | cut -c1-160
grep -aq "^PY FINE TUTTO" "$D/seriale.txt" && { echo "=== TUTTO A POSTO ($BIT bit) ==="; exit 0; }
echo "=== QUALCOSA NON VA ($BIT bit): $D/seriale.txt ==="; exit 1
