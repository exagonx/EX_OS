#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_latenza.sh - how long a woken process waits for the processor
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/prova_latenza.sh [32|64] [processors] [load programs] [scenario]
#
# The user, 7 December 2026: the mouse and the whole desktop move in jerks
# while a program loads or computes (QEMU, VirtualBox, the .253).
# tools/prove/latenzaprova.c plays the mouse's chain (kbd.drv high priority
# -> ipc_send -> wserver normal priority) alone, with N programs that compute
# and with N that make system calls; "LAT" lines in microseconds. The kernel
# is the CD's (make kernel iso-exos, or make kernel64, first). Default 64
# bit, 4 processors, 4 load programs. ! On a quiet host (no other QEMU).
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=64; [ "${1:-}" = 32 ] && BIT=32
CPU_N=${2:-4}; CARICO=${3:-4}; SCENARIO=${4:-}
D=/tmp/exos-prove/latenza-$BIT
rm -rf "$D"; mkdir -p "$D/albero" "$D/lib" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
    GCC="$EXOS_FUORI/cross_build/$M/exos-cross64/bin/x86_64-exos-gcc"
    CF="-m64 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -O2 -std=c11 -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI"
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
    GCC="$EXOS_FUORI/cross_build/$M/exos-cross/bin/i386-exos-gcc"
    CF="-m32 -march=pentium-mmx -mtune=pentium-mmx -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-asynchronous-unwind-tables -O2 -std=c11 -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI"
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
gcc $CF -w -Ilib/include -c lib/libc.c -o "$D/lib/libc.o" && ar rcs "$D/lib/libc.a" "$D/lib/libc.o" || exit 1
"$GCC" -O2 -static -Ilib/include -L"$D/lib" tools/prove/latenzaprova.c -o "$D/albero/latenzaprova" || exit 1
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L laten -d "$D/albero" "$IMG" 4M || exit 1

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=lat$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM $CPU -smp $CPU_N -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/seriallat$BIT.txt; rm -f "$SER"
timeout 400 python3 tools/qemu_drive.py "mount hd0 /disk@4" "uname -a@2" "/disk/latenzaprova $CARICO 5 $SCENARIO@~120" \
    "echo LAT CODICE \$?@2" "ps@3" "umount /disk@4" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^LAT \|EX-OS 0\.\|0\.38\|latenzaprova" "$D/seriale.txt" | cut -c1-130
grep -aq "^LAT FINE puliti" "$D/seriale.txt" && grep -aq "^LAT CODICE 0" "$D/seriale.txt" \
    && { echo "=== FINITA ($BIT bit, $CPU_N processori, $CARICO di carico) ==="; exit 0; }
echo "=== QUALCOSA NON VA ($BIT bit): $D/seriale.txt ==="; exit 1
