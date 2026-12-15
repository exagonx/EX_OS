#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/freebasic-exos/prova-fb64-nativo.sh — native fbc inside 64-bit EX-OS
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/freebasic-exos/prova-fb64-nativo.sh
#
# Needs: make tools64 (the tree build-64/iso/exos: gcc, as, ld, libc...) and
# tools/freebasic-exos/prepara-fb110.sh 64 (fbc, libfb). An ext2 disk is made on
# the host (mke2fs -d) holding that tree plus FreeBASIC laid out as the tools
# CD will hold it:
#     bin/fbc   include/freebasic/   lib/freebasic/exos-x86_64/
# In QEMU the 64-bit CD boots and the disk is mounted on /disk - not on
# /exos: EX-OS mounts only on a name that does not exist yet, and the CD has
# /exos. So the prefix is /disk, and the test also shows that gcc and fbc
# find their files from where they run. Then
#     gcc /disk/prova-gcc.c   fbc /disk/prova64.bas -x /disk/p64   /disk/p64
# The output is the serial log, printed between the two markers.
# =============================================================================
set -e
cd "$(dirname "$0")/../.."
RADICE="$PWD"
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
D="${EXOS_FUORI}/cross_build/$MACCHINA/costruzione-prova-fb64"
FB="${EXOS_FUORI}/cross_build/fb64/fb-build-exos64"
ALBERO="${EXOS_FUORI}/cross_build/fb64/albero"
T="$D/albero"

[ -d ${EXOS_FUORI}/build-64/iso/exos/bin ] || { echo "manca ${EXOS_FUORI}/build-64/iso/exos: make tools64" >&2; exit 1; }
[ -x "$FB/fbc" ] || { echo "manca $FB/fbc: tools/freebasic-exos/prepara-fb110.sh 64" >&2; exit 1; }

rm -rf "$T"; mkdir -p "$T"
cp -a ${EXOS_FUORI}/build-64/iso/exos/. "$T/"
mkdir -p "$T/include/freebasic" "$T/lib/freebasic/exos-x86_64"
cp "$FB/fbc" "$T/bin/fbc"
cp -a "$ALBERO/inc/." "$T/include/freebasic/"
cp "$FB/libfb.a" "$FB/fbrt0.o" "$T/lib/freebasic/exos-x86_64/"
cp "$FB/fbextra.x" "$T/lib/freebasic/exos-x86_64/" 2>/dev/null || true
cp tools/freebasic-exos/prova64.bas "$T/prova64.bas"
cp ${EXOS_FUORI}/build-64/iso/prova-gcc.c "$T/prova-gcc.c"

IMG="$D/fb64-hd.img"
rm -f "$IMG"
# ! THE DISK FOLLOWS THE TREE: 400 MB fixed held the tools CD until Qt, VLC
# and MariaDB came on it (20/11: "Could not allocate block ... libstdc++.a").
# The tree, a quarter more for ext2 and the programs' output.
MB=$(( $(du -sm "$T" | cut -f1) * 5 / 4 + 64 ))
qemu-img create -f raw "$IMG" $((MB + 2))M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, type=83, bootable\n' \
    | "$(command -v sfdisk || echo /sbin/sfdisk)" "$IMG" > /dev/null 2>&1
"$(command -v mke2fs || echo /sbin/mke2fs)" -q -t ext2 -b 1024 -L prova -d "$T" \
    -E offset=1048576 "$IMG" ${MB}M

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
# ! 1 GB: with the 32 MB of qemu_drive's default fbc's gcc run ended in
# "RAM finita" (15 December 2026)
export EXOS_QEMU=qemu-system-x86_64 EXOS_ISTANZA=fb64 EXOS_NO_FLOPPY=1 EXOS_RAM=${EXOS_RAM:-1024M}
export EXOS_CDROM="$RADICE/dist/exos64.iso"
export EXOS_QEMU_EXTRA="$KVM -cpu qemu64 -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialfb64.txt
rm -f "$SER"
# cc1 is dynamic since D40 (libz, libzstd): /exos/lib is the loader's own, /disk/lib is not
timeout 600 python3 tools/qemu_drive.py "mount hd0p1 /disk@5" "export PATH=/disk/bin:/bin@1" "export LD_LIBRARY_PATH=/disk/lib@1" \
    "echo INIZIO-FB64@1" "cd /disk@1" "gcc /disk/prova-gcc.c -o /disk/pg@60" "/disk/pg@5" "fbc -version@8" \
    "fbc /disk/prova64.bas -x /disk/p64@150" "/disk/p64@10" \
    "echo FINE-FB64@2" > "$D/qemu.log" 2>&1 || true
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' | \
    sed -n '/INIZIO-FB64$/,/FINE-FB64$/p' | grep -v "^ex-os:" | grep -v "^\[INFO\]"
