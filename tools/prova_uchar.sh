#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_uchar.sh - <uchar.h>, <err.h>, ftime and fchmodat in QEMU
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/prova_uchar.sh [32|64]
#
# What LibreOffice asked of the libc on 1 December 2026 (voce 144): ICU's
# char16_t conversions with a character above U+FFFF whole and a byte at a
# time, err.h's messages and exit code, ftime, fchmodat. tools/prove/
# ucharprova.c linked against a libc.a made HERE from today's lib/libc.c.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/uchar-$BIT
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
"$GCC" -O2 -static -Ilib/include -L"$D/lib" tools/prove/ucharprova.c -o "$D/albero/ucharprova" || exit 1
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L uchar -d "$D/albero" "$IMG" 8M || exit 1

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=uchar$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=256M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialuchar$BIT.txt; rm -f "$SER"
timeout 300 python3 tools/qemu_drive.py "mount hd0 /disk@4" "/disk/ucharprova@~20" \
    "/disk/ucharprova errx@~20" "echo UC CODICE \$?@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^UC \|^ucharprova:" "$D/seriale.txt" | cut -c1-120
ok=1
grep -aq "^UC FINE TUTTO" "$D/seriale.txt" || ok=0
grep -aq "^ucharprova: prova 11: ." "$D/seriale.txt" && echo "UC OK 11. warn: nome, messaggio, errore" || { echo "UC NO 11. warn"; ok=0; }
grep -aq "^ucharprova: solo testo$" "$D/seriale.txt" && echo "UC OK 12. warnx" || { echo "UC NO 12. warnx"; ok=0; }
grep -aq "^ucharprova: fine con errx$" "$D/seriale.txt" && grep -aq "^UC CODICE 3" "$D/seriale.txt" &&
    echo "UC OK 13. errx: messaggio e codice 3" || { echo "UC NO 13. errx"; ok=0; }
[ $ok = 1 ] && { echo "=== TUTTO A POSTO ($BIT bit) ==="; exit 0; }
echo "=== QUALCOSA NON VA ($BIT bit): $D/seriale.txt ==="; exit 1
