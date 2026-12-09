#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_netlink.sh - NETLINK_ROUTE in the libc (D20c, 9 December 2026)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     bash tools/prova_netlink.sh [32|64]
#
# tools/prove/netlinkprova.c, linked against a libc.a made HERE from
# today's lib/libc.c, on an ext2 disk; kernel, ip.drv (0.031: the
# generation of the cards) and ipcfg are the CD's (make kernel iso-exos, or
# tools/costruisci-utente64.sh and make iso64, first). Three cards on three
# networks (10.0.2, 10.0.3, 10.0.4), each with QEMU's DHCP.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/netlink-$BIT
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
"$GCC" -O2 -static -Ilib/include -L"$D/lib" tools/prove/netlinkprova.c -o "$D/albero/netlinkprova" || exit 1
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L nl -d "$D/albero" "$IMG" 4M || exit 1

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
RAM=256M; [ $BIT = 64 ] && RAM=1024M
export EXOS_ISTANZA=nl$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=$RAM
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide -nic none \
 -netdev user,id=a -device ne2k_pci,netdev=a,mac=52:54:00:00:00:01 \
 -netdev user,id=b,net=10.0.3.0/24 -device e1000,netdev=b,mac=52:54:00:00:00:02 \
 -netdev user,id=c,net=10.0.4.0/24 -device ne2k_pci,netdev=c,mac=52:54:00:00:00:03"
SER=/tmp/exos/serialnl$BIT.txt; rm -f "$SER"
# the copies of dhcp for rete1 and rete2 may still be asking at the prompt
timeout 400 python3 tools/qemu_drive.py "key:alt-f1@15" "mount hd0 /disk@4" "uname -a@2" "ipcfg@3" \
    "/disk/netlinkprova@~40" "echo NL CODICE \$?@2" "umount /disk@4" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^NL \|EX-OS 0\.\|^  rete" "$D/seriale.txt" | cut -c1-160
grep -aq "^NL FINE TUTTO" "$D/seriale.txt" && grep -aq "^NL CODICE 0" "$D/seriale.txt" \
    && { echo "=== TUTTO A POSTO ($BIT bit) ==="; exit 0; }
echo "=== QUALCOSA NON VA ($BIT bit): $D/seriale.txt ==="; exit 1
