#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_libffi.sh - libffi on EX-OS, in QEMU (voce 144)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/prova_libffi.sh [32|64]
#
# tools/prove/ffiprova.c linked to libffi.so.8 of tools/libffi-exos and the
# shared libc, on a disk with /disk/lib: calls, a variadic call, closures
# (writable and executable memory), qsort through a closure, 200 closures.
# The ISO is the system's (dist/exos.iso, dist/exos64.iso).
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/libffi-$BIT
rm -rf "$D"; mkdir -p "$D/albero/lib" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
    GCC="$EXOS_FUORI/cross_build/$M/exos-cross64/bin/x86_64-exos-gcc"
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
    GCC="$EXOS_FUORI/cross_build/$M/exos-cross/bin/i386-exos-gcc"
fi
F=$EXOS_FUORI/cross_build/libffi-exos$BIT/exos
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
[ -f "$F/lib/libffi.so.8" ] || { echo "manca $F: tools/libffi-exos/costruisci.sh $BIT" >&2; exit 1; }
"$GCC" -O2 -I"$F/include" tools/prove/ffiprova.c -L"$F/lib" -lffi -o "$D/albero/ffiprova" || exit 1
cp "$F/lib/libffi.so.8" "$D/albero/lib/"
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L libffi -d "$D/albero" "$IMG" 8M || exit 1

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=libffi$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=256M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/seriallibffi$BIT.txt; rm -f "$SER"
timeout 300 python3 tools/qemu_drive.py "mount hd0 /disk@4" "export LD_LIBRARY_PATH=/disk/lib@1" \
    "/disk/ffiprova@10" "echo FINE-LIBFFI@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^FF \|^    \|FAULT\|not found" "$D/seriale.txt" | cut -c1-120
grep -aq "^FF FINE TUTTO" "$D/seriale.txt" && { echo "=== TUTTO A POSTO ($BIT bit) ==="; exit 0; }
echo "=== QUALCOSA NON VA ($BIT bit): $D/seriale.txt ==="; exit 1
