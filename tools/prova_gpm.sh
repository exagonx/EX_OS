#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_gpm.sh [32|64] - the console's mouse through gpm (voce 173)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# On dist/exos.iso or exos64.iso: `gpm` starts, tools/prove/gpmprova.c opens
# /lib/libgpm.so.2 with dlopen as FreeBASIC does and gets QEMU's mouse in
# cells (a motion, the left button, the wheel). Then, with gpm still reading
# the mouse, the desktop starts and `punta:` must find its pointer where it
# moved it: since voce 173 every reader has its own sum
# (drivers/kbd/mouse_lettori.h); before, gpm and wserver took the motion
# from each other.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
M="$(hostname | tr 'A-Z' 'a-z')"
D=/tmp/exos-prove/gpm-$BIT
rm -rf "$D"; mkdir -p "$D/albero" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
    T="$EXOS_FUORI/cross_build/$M/exos-cross64/bin/x86_64-exos"
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
    T="$EXOS_FUORI/cross_build/$M/exos-cross/bin/i386-exos"
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
"$T-gcc" -O2 -Ilib/include tools/prove/gpmprova.c -o "$D/albero/gpmprova" || exit 1
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L gpm -d "$D/albero" "$IMG" 16M || exit 1
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=gpm$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialgpm$BIT.txt; rm -f "$SER"
timeout 500 python3 tools/qemu_drive.py "mount hd0 /disk@5" "gpm@3" "gpm@3" \
    "echo DEV-PRIMA; ls -l /dev; echo DEV-FINE@3" "/disk/gpmprova@0" \
    "aspetta:GP PRONTO@30" "mon:mouse_move 40 0; mouse_move 40 0; mouse_move 40 0@1" \
    "mon:mouse_button 1@1" "mon:mouse_button 0@1" "mon:mouse_move 0 0 1@1" \
    "aspetta:GP FINE@70" "exwin@14" "punta:tmp|0,0@1" "key:alt-f1@3" \
    "rm /dev/gpmctl; echo RM \$?; echo DEV-DOPO; ls /dev; echo DEV-FINE@3" \
    "echo FINE-GPM@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
echo "=== gpm ($BIT bit) ==="
grep -a "^GP \|^gpm:" "$D/seriale.txt" | sed 's/^/        /'
grep -a "PUNTA:" "$D/qemu.log" | sed 's/^/        /'
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
grep -aq "^gpm: in ascolto su /dev/gpmctl" "$D/seriale.txt" && si "gpm parte" || no "gpm non parte"
# (D55) from the CD /dev is read-only: the kernel keeps the socket's name
prima=$(sed -n '/^DEV-PRIMA/,/^DEV-FINE/p' "$D/seriale.txt" | grep -a "gpmctl")
dopo=$(sed -n '/^DEV-DOPO/,/^DEV-FINE/p' "$D/seriale.txt" | grep -a "gpmctl")
echo "$prima" | grep -q "^s" && echo "$prima" | grep -q "rw-rw-rw-" \
    && si "ls -l /dev: gpmctl e' un socket rw-rw-rw- ($(echo $prima | cut -c1-10))" || no "ls -l /dev: '$prima'"
grep -aq "^RM 0" "$D/seriale.txt" && [ -z "$dopo" ] && si "rm /dev/gpmctl lo toglie" || no "rm /dev/gpmctl: $(grep -a '^RM' "$D/seriale.txt") '$dopo'"
grep -aq "^gpm: gira gia'" "$D/seriale.txt" && si "un secondo gpm vede il primo" || no "il secondo gpm non ha visto il primo"
grep -aq "^GP FINE TUTTO" "$D/seriale.txt" && si "gpmprova: $(grep -ac '^GP BENE' "$D/seriale.txt") controlli" \
    || no "gpmprova: $(grep -a '^GP MALE\|^GP FINE' "$D/seriale.txt" | head -4 | tr '\n' ' ')"
grep -a "PUNTA: 'tmp'" "$D/qemu.log" | grep -q "corretto di" && si "con gpm acceso il puntatore della scrivania si muove" \
    || no "il puntatore della scrivania con gpm acceso: $(grep -a 'PUNTA:' "$D/qemu.log" | head -1)"
grep -aq "PANIC\|\[FAULT\]" "$D/seriale.txt" && no "PANIC o FAULT in $D/seriale.txt"
echo "=== $ok riusciti, $no no ($BIT bit) ==="
[ $no = 0 ]
