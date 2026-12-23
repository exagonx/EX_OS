#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_chiamate.sh 32|64 - calls that answered differently from Linux:
#   flock, pipes of 64 KB, names, SIGBUS, ulimit -f, int3, writev, MSG_PEEK
#   (tools/prove/chiamateprova.c, listabug.txt; kernel 0.409)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     EXOS_ISO=other.iso   another CD
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=${1:-}; case "$BIT" in 32|64) ;; *) echo "uso: $0 32|64" >&2; exit 2 ;; esac
D=/tmp/exos-prove/chiamate-$BIT; X=$EXOS_FUORI/cross_build/nasi5deb
rm -rf "$D"; mkdir -p "$D/a" "$D/lib" /tmp/exos
CF="-ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -O2 -std=c11 -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI -w -Ilib/include"
if [ $BIT = 64 ]; then
    ISO=${EXOS_ISO:-$PWD/dist/exos64.iso}; GCC=$X/exos-cross64/bin/x86_64-exos-gcc; CF="-m64 $CF"
    export EXOS_QEMU=qemu-system-x86_64 EXOS_RAM=1024M
else
    ISO=${EXOS_ISO:-$PWD/dist/exos.iso}; GCC=$X/exos-cross/bin/i386-exos-gcc; CF="-m32 -march=pentium-mmx $CF"
    export EXOS_RAM=256M
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
gcc $CF -c lib/libc.c -o "$D/lib/libc.o" && ar rcs "$D/lib/libc.a" "$D/lib/libc.o" || exit 1
"$GCC" -O2 -w -static -Ilib/include -L"$D/lib" tools/prove/chiamateprova.c -o "$D/a/chiamateprova" || exit 1
/usr/sbin/mke2fs -q -t ext4 -b 1024 -O ^metadata_csum -d "$D/a" "$D/hd.img" 32M || exit 1
export EXOS_ISTANZA=ch$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO"
export EXOS_QEMU_EXTRA="-enable-kvm -smp 2 -nic user,model=e1000 -drive file=$D/hd.img,format=raw,if=ide,index=0"
SER=/tmp/exos/serialch$BIT.txt; rm -f "$SER"
timeout 200 python3 tools/qemu_drive.py "key:alt-f1@~15" "mount hd0 /disk@~8" \
    "/disk/chiamateprova /disk udp@~90" "echo CH CODICE \$?@~3" "umount /disk@~8" "dmesg@~8" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*[A-Za-z]//g' > "$D/seriale.txt"
echo "=== $BIT bit, $(grep -ao 'EX-OS 0\.[0-9a-z-]*' "$D/seriale.txt" | head -1), $(grep -ac '^CH ok' "$D/seriale.txt") a posto ==="
grep -a '^CH MALE\|^CH FINE\|FAULT\|PANIC' "$D/seriale.txt" | cut -c1-170 | sort -u
esito=0
grep -aq '^CH FINE TUTTO' "$D/seriale.txt" && grep -aq '^CH CODICE 0' "$D/seriale.txt" || esito=1
grep -aqE 'PANIC|FAULT.*kernel' "$D/seriale.txt" && esito=1
e=$(/sbin/e2fsck -fn "$D/hd.img" 2>&1) || { echo "  [NO] e2fsck: $(echo "$e" | tail -2)"; esito=1; }
[ $esito = 0 ] && echo "  [OK] tutto" || echo "  [NO] vedi $D/seriale.txt"
exit $esito
