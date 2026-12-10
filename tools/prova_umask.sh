#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_umask.sh [32|64] - umask, the mode of new files, fchmod and
# fchown on files (kernel 0.388)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# tools/prove/umaskprova.c inside EX-OS (dist/exos.iso or exos64.iso:
# kernel 0.388) on an ext2 test disk; then e2fsck -fn clean, and debugfs
# reads the modes the program left (privato 0600, cartella 0750). The
# program passes on Linux too (the reference).
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/umask-$BIT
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
"$GCC" -O2 -static -Ilib/include -L"$D/lib" tools/prove/umaskprova.c -o "$D/albero/umaskprova" || exit 1
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L um -d "$D/albero" "$IMG" 8M || exit 1
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
RAM=256M; [ $BIT = 64 ] && RAM=1024M
export EXOS_ISTANZA=um$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=$RAM
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide -nic none"
SER=/tmp/exos/serialum$BIT.txt; rm -f "$SER"
timeout 300 python3 tools/qemu_drive.py "key:alt-f1@15" "mount hd0 /disk@4" "uname -a@2" \
    "/disk/umaskprova /disk@~20" "echo UM CODICE \$?@2" "sync@2" "umount /disk@4" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^UM \|EX-OS 0\.\|FAULT\|PANIC" "$D/seriale.txt" | cut -c1-160
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
grep -aq "^UM FINE TUTTO" "$D/seriale.txt" && grep -aq "^UM CODICE 0" "$D/seriale.txt" \
    && si "dentro EX-OS: tutti i controlli" || no "dentro EX-OS: $(grep -a '^UM MALE' "$D/seriale.txt" | head -3 | tr '\n' ' ')"
e=$(/sbin/e2fsck -fn "$IMG" 2>&1); [ $? = 0 ] && si "e2fsck -fn: pulito" || no "e2fsck: $(echo "$e" | tail -3 | tr '\n' ' ')"
grep -aq "FAULT\|PANIC" "$D/seriale.txt" && no "FAULT o PANIC in $D/seriale.txt"
# from outside: the modes on the disk
md() { /sbin/debugfs -R "stat $1" "$IMG" 2>/dev/null | sed -n 's/.*Mode: *\([0-7]*\).*/\1/p' | head -1; }
[ "$(md /privato)" = 0600 ] && si "debugfs: privato 0600" || no "debugfs: privato $(md /privato)"
[ "$(md /cartella)" = 0750 ] && si "debugfs: cartella 0750" || no "debugfs: cartella $(md /cartella)"
echo "=== $ok riusciti, $no no ($BIT bit) ==="
