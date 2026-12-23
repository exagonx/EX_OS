#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_filegrandi.sh 32|64 - files past 2 and 4 GB (kernel 0.408, listabug K10)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# tools/prove/grandeprova.c inside EX-OS on four sparse disks:
#   hd0 ext4, a file of 5 GB made here      hd1 ext2 without large_file, 1 KB blocks
#   hd3p1 ext2 of revision 0                hd3p2 FAT32: its files end at 4 GB
# (hd2 is the CD: EX-OS sees four drives in all)
# then, from here: e2fsck, large_file turned on, the bytes at 5 GB. A minute.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=${1:-}; case "$BIT" in 32|64) ;; *) echo "uso: $0 32|64" >&2; exit 2 ;; esac
D=/tmp/exos-prove/filegrandi-$BIT; S=/usr/sbin; X=$EXOS_FUORI/cross_build/$(hostname | tr 'A-Z' 'a-z')
rm -rf "$D"; mkdir -p "$D/a" "$D/lib" /tmp/exos
if [ $BIT = 64 ]; then
    ISO=${EXOS_ISO:-$PWD/dist/exos64.iso}; GCC=$X/exos-cross64/bin/x86_64-exos-gcc; M="-m64"
    export EXOS_QEMU=qemu-system-x86_64 EXOS_RAM=1024M
else
    ISO=${EXOS_ISO:-$PWD/dist/exos.iso}; GCC=$X/exos-cross/bin/i386-exos-gcc; M="-m32 -march=pentium-mmx"; export EXOS_RAM=256M
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
# this tree's libc, not the toolchain's
gcc $M -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-asynchronous-unwind-tables -O2 -std=c11 \
    -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI -w -Ilib/include -c lib/libc.c -o "$D/lib/libc.o" &&
ar rcs "$D/lib/libc.a" "$D/lib/libc.o" &&
$GCC -O1 -static -Ilib/include -L"$D/lib" tools/prove/grandeprova.c -o "$D/a/grandeprova" || exit 1
$S/mke2fs -q -t ext2 -b 1024 -O ^large_file,^resize_inode -d "$D/a" "$D/hd1.img" 32M || exit 1
$S/mke2fs -q -t ext2 -E revision=0 -b 4096 "$D/hd2.img" 32M 2> "$D/mke2fs-r0.txt" || exit 1
truncate -s 5G "$D/a/host"; printf 'FUORI\n' >> "$D/a/host"
$S/mke2fs -q -t ext4 -b 4096 -d "$D/a" "$D/hd0.img" 64M || exit 1
rm -f "$D/a/host"
$S/mkfs.vfat -F 32 -C "$D/hd3.img" 65536 > /dev/null || exit 1
truncate -s 98M "$D/due.img"
printf '2048,65536,83\n67584,131072,c\n' | /usr/sbin/sfdisk -q "$D/due.img" || exit 1
dd if="$D/hd2.img" of="$D/due.img" bs=1M seek=1  conv=notrunc,sparse status=none
dd if="$D/hd3.img" of="$D/due.img" bs=1M seek=33 conv=notrunc,sparse status=none
n=0; export EXOS_ISTANZA=fg$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO"
export EXOS_QEMU_EXTRA="-enable-kvm -nic none -smp 2"
export EXOS_QEMU_EXTRA="$EXOS_QEMU_EXTRA -device ich9-ahci,id=sa"
for k in hd0 hd1 due; do EXOS_QEMU_EXTRA="$EXOS_QEMU_EXTRA -drive file=$D/$k.img,format=raw,if=none,id=$k -device ide-hd,drive=$k,bus=sa.$((n++))"; done
SER=/tmp/exos/serialfg$BIT.txt; rm -f "$SER"
timeout 150 python3 tools/qemu_drive.py "key:alt-f1@~15" "lsblk@~5" "mount hd0 /disk@~6" "mount hd1 /a@~6" "mount hd3p1 /b@~6" "mount hd3p2 /c@~6" \
    "/a/grandeprova /disk 3000@~40" "echo CODICE ext4 \$?@~2" "/a/grandeprova /a 17@~40" "echo CODICE ext2 \$?@~2" \
    "/a/grandeprova /b 3000@~40" "echo CODICE rev0 \$?@~2" "/a/grandeprova /c 4 fat@~30" "echo CODICE fat \$?@~2" \
    "ls -l /disk@~3" "umount /disk@~5" "umount /a@~5" "umount /b@~5" "umount /c@~5" > "$D/qemu.log" 2>&1
dd if="$D/due.img" of="$D/hd2.img" bs=1M skip=1 count=32 conv=sparse status=none
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*[A-Za-z]//g' > "$D/seriale.txt"
esito=0
si() { if [ "$2" = 0 ]; then echo "  [OK] $1"; else echo "  [NO] $1"; esito=1; fi; }
echo "=== $BIT bit, $(grep -ao 'EX-OS 0\.[0-9]*' "$D/seriale.txt" | head -1), $(grep -ac '^GR OK' "$D/seriale.txt") controlli dentro ==="
grep -a '^GR NO' "$D/seriale.txt"
for t in ext4 ext2 rev0 fat; do grep -aq "^CODICE $t 0" "$D/seriale.txt"; si "$t: tutti i controlli dentro EX-OS" $?; done
grep -aq '5368709126 .*resta' "$D/seriale.txt"; si "ls -l dice 5368709126" $?
! grep -aqE 'PANIC|FAULT' "$D/seriale.txt"; si "nessun panic" $?
for k in 0 1 2; do
    I=$D/hd$k.img
    $S/e2fsck -fn "$I" > "$D/fsck$k.txt" 2>&1; si "hd$k: e2fsck senza errori" $?
    $S/dumpe2fs -h "$I" 2>/dev/null | grep -q large_file; si "hd$k: large_file acceso" $?
    B=$($S/dumpe2fs -h "$I" 2>/dev/null | sed -n 's/^Block size: *//p')
    N=$($S/debugfs -R "bmap /resta $((5 * 1024 * 1024 * 1024 / B))" "$I" 2>/dev/null)
    [ "${N:-0}" -gt 0 ] && [ "$(dd if="$I" bs="$B" skip="$N" count=1 2>/dev/null | head -c 6)" = DENTRO ]; si "hd$k: DENTRO a 5 GB, letto da fuori" $?
done
[ $esito = 0 ] || echo "  (vedi $D/seriale.txt)"
exit $esito
