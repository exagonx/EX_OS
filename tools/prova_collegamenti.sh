#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_collegamenti.sh - symbolic and hard links in QEMU (kernel 0.382)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/prova_collegamenti.sh [32|64]
#
# An ext2 disk made on this machine with links Linux wrote (fast, slow,
# to a folder, dangling, a loop, relative with .., to another volume);
# tools/prove/collegamentiprova.c reads them, makes its own, and hard links;
# then `rm -r` over a link to a folder, tar of a link, and the program again.
# Last, e2fsck on this machine: the links EX-OS wrote must be what Linux
# writes. The program is linked against a libc.a made HERE from today's
# lib/libc.c; the kernel, ext4.mod, rm and tar are the CD's.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/collegamenti-$BIT
rm -rf "$D"; mkdir -p "$D/albero/linux/sotto" "$D/lib" /tmp/exos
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
"$GCC" -O2 -static -Ilib/include -L"$D/lib" tools/prove/collegamentiprova.c -o "$D/albero/collegamentiprova" || exit 1

# the links Linux makes (mke2fs -d copies them as they are)
L=$D/albero/linux
printf 'ciao dal disco\n' > "$L/file.txt"
printf 'dentro\n' > "$L/sotto/dentro.txt"
ln -s file.txt "$L/veloce"
ln -s un/bersaglio/molto/lungo/che/non/entra/nei/sessanta/byte/dell/inode/file.txt "$L/lento"
ln -s sotto "$L/cartella"
ln -s non-c-e "$L/rotto"
ln -s giro2 "$L/giro1"; ln -s giro1 "$L/giro2"
ln -s ../linux/file.txt "$L/su"
ln -s /bin "$L/cd"
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L coll -d "$D/albero" "$IMG" 8M || exit 1

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=coll$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=256M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialcoll$BIT.txt; rm -f "$SER"
timeout 400 python3 tools/qemu_drive.py "mount hd0 /disk@4" "/disk/collegamentiprova prima /disk@~30" \
    "echo CL CODICE1 \$?@2" "rm -r /disk/rm/x@5" "cd /disk@1" "tar cf /disk/t.tar mio@5" \
    "mkdir /disk/estratto@2" "tar xf /disk/t.tar -C /disk/estratto@5" "ls -l /disk/estratto/mio@3" \
    "/disk/collegamentiprova dopo /disk@~30" "echo CL CODICE2 \$?@2" "cd /@1" "umount /disk@4" \
    "echo CL SMONTATO@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^CL \|^   realpath\| -> " "$D/seriale.txt" | cut -c1-120
ESITO=0
grep -aq "^CL FINE TUTTO" "$D/seriale.txt" && grep -aq "^CL CODICE1 0" "$D/seriale.txt" &&
    grep -aq "^CL CODICE2 0" "$D/seriale.txt" || ESITO=1
# what Linux says of the links EX-OS wrote
if /usr/sbin/e2fsck -fn "$IMG" > "$D/e2fsck.txt" 2>&1; then
    echo "CL OK e2fsck: il disco e' pulito"
else
    echo "CL NO e2fsck:"; sed -n 1,20p "$D/e2fsck.txt"; ESITO=1
fi
[ $ESITO = 0 ] && { echo "=== TUTTO A POSTO ($BIT bit) ==="; exit 0; }
echo "=== QUALCOSA NON VA ($BIT bit): $D/seriale.txt ==="; exit 1
