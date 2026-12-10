#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_xattr.sh [32|64] [ext2|ext4] - extended attributes (D29)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# tools/prove/xattrprova.c inside EX-OS (dist/exos.iso or exos64.iso:
# kernel 0.388) on an ext2 disk with 256-byte inodes and 1 KB blocks; a
# file gets an attribute from debugfs first (Linux puts it inside the
# inode). After: e2fsck -fn clean, debugfs reads what EX-OS wrote, the
# file whose attributes all went has no attribute block. The program
# passes on Linux too (the reference). ext4: Linux's mke2fs defaults
# (metadata_csum, the journal, extents), so the block's checksum and the
# journaled write are checked too.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
FS=ext2; [ "${2:-}" = ext4 ] && FS=ext4
D=/tmp/exos-prove/xattr-$FS-$BIT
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
"$GCC" -O2 -static -Ilib/include -L"$D/lib" tools/prove/xattrprova.c -o "$D/albero/xattrprova" || exit 1
IMG=$D/hd.img
printf 'dati\n' > "$D/albero/linux.txt"
/usr/sbin/mke2fs -q -t $FS -b 1024 -I 256 -L xa -d "$D/albero" "$IMG" 8M || exit 1
el() { /sbin/debugfs -R "ea_get -V $1 $2" "$IMG" 2>/dev/null; }
printf 'ciao da linux' > "$D/valore"
/sbin/debugfs -w -R "ea_set -f $D/valore /linux.txt user.dalinux" "$IMG" >/dev/null 2>&1
/sbin/debugfs -R "stat /linux.txt" "$IMG" 2>/dev/null | grep -q "File ACL: 0" && el /linux.txt user.dalinux | grep -q . || { echo "debugfs ha messo l'attributo in un blocco, non nell'inode" >&2; exit 1; }
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
RAM=256M; [ $BIT = 64 ] && RAM=1024M
export EXOS_ISTANZA=xa$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=$RAM
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide -nic none"
SER=/tmp/exos/serialxa$BIT.txt; rm -f "$SER"
timeout 300 python3 tools/qemu_drive.py "key:alt-f1@15" "mount hd0 /disk@4" "uname -a@2" \
    "/disk/xattrprova /disk@~20" "echo XA CODICE \$?@2" "sync@2" "umount /disk@4" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^XA \|EX-OS 0\.\|FAULT\|PANIC" "$D/seriale.txt" | cut -c1-160
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
grep -aq "^XA FINE TUTTO" "$D/seriale.txt" && grep -aq "^XA CODICE 0" "$D/seriale.txt" \
    && si "dentro EX-OS: tutti i controlli" || no "dentro EX-OS: $(grep -a '^XA MALE' "$D/seriale.txt" | head -3 | tr '\n' ' ')"
e=$(/sbin/e2fsck -fn "$IMG" 2>&1); [ $? = 0 ] && si "e2fsck -fn: pulito" || no "e2fsck: $(echo "$e" | tail -3 | tr '\n' ' ')"
grep -aq "FAULT\|PANIC" "$D/seriale.txt" && no "FAULT o PANIC in $D/seriale.txt"
# from outside, with e2fsprogs: what EX-OS wrote, Linux's attribute kept
[ "$(el /tenuto user.tenuto)" = "dal mondo di ex-os" ] && si "debugfs legge user.tenuto" || no "debugfs: user.tenuto = '$(el /tenuto user.tenuto)'"
[ "$(el /linux.txt user.dalinux)" = "ciao da linux" ] && [ "$(el /linux.txt user.daexos)" = "ciao da ex-os" ] \
    && si "linux.txt: quello di Linux e quello di EX-OS" || no "linux.txt: $(/sbin/debugfs -R 'ea_list /linux.txt' "$IMG" 2>&1 | tail -3 | tr '\n' ' ')"
/sbin/debugfs -R "stat /svuotato" "$IMG" 2>/dev/null | grep -q "File ACL: 0" && si "svuotato: nessun blocco di attributi" || no "svuotato ha ancora il blocco di attributi"
echo "=== $ok riusciti, $no no ($BIT bit, $FS) ==="
