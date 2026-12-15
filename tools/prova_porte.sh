#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_porte.sh [32|64] - /dev/tty, O_NONBLOCK, ioperm, the clock (voce 173)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# tools/prove/porteprova.c inside EX-OS (dist/exos.iso or exos64.iso) from
# an ext2 test disk, built against today's libc, as root on the console:
# /dev/tty opened, fstat and stat say character device (stdin too), written;
# a read with O_NONBLOCK and no key is EAGAIN (FreeBASIC's INKEY); ioperm and
# iopl (EINVAL, a port never opened faults, the CMOS read with in/out, fork's
# child and exec keep the ports, closing one port of two, iopl(0), EPERM
# after setuid); settimeofday an hour ahead and clock_settime back. The
# program passes on Linux too (as a user: the terminal and the EPERMs).
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/porte-$BIT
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
"$GCC" -O2 -static -Ilib/include -L"$D/lib" tools/prove/porteprova.c -o "$D/albero/porteprova" || exit 1
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L pt -d "$D/albero" "$IMG" 8M || exit 1
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
RAM=256M; [ $BIT = 64 ] && RAM=1024M
export EXOS_ISTANZA=pt$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=$RAM
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide -nic none"
SER=/tmp/exos/serialpt$BIT.txt; rm -f "$SER"
timeout 300 python3 tools/qemu_drive.py "key:alt-f1@15" "mount hd0 /disk@4" "uname -a@2" \
    "/disk/porteprova@~20" "echo PT CODICE \$?@2" "umount /disk@4" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^PT \|EX-OS 0\.\|PANIC" "$D/seriale.txt" | cut -c1-160
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
grep -aq "^PT FINE TUTTO" "$D/seriale.txt" && grep -aq "^PT CODICE 0" "$D/seriale.txt" \
    && si "dentro EX-OS: $(grep -ac '^PT BENE' "$D/seriale.txt") controlli" || no "dentro EX-OS: $(grep -a '^PT MALE' "$D/seriale.txt" | head -3 | tr '\n' ' ')"
grep -aq "^PT BENE ioperm(0x70, 2, 1) da root" "$D/seriale.txt" && grep -aq "^PT BENE settimeofday un.ora avanti" "$D/seriale.txt" \
    && si "le prove di root sono partite" || no "le prove di root non sono partite (non root?)"
grep -aq "PANIC" "$D/seriale.txt" && no "PANIC in $D/seriale.txt"
echo "=== $ok riusciti, $no no ($BIT bit) ==="
[ $no = 0 ]
