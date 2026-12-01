#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_nss.sh - the system NSS and NSPR on EX-OS, in QEMU (voce 144)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/prova_nss.sh [32|64]
#
# The libraries of tools/nspr-exos and tools/nss-exos with certutil on an ext2
# disk, then: a new database (sql:, SQLite), an EC P-256 key and an RSA 2048
# key with self-signed certificates (freebl, softoken, the random numbers
# from arc4random), the list, the verification of both, one exported in PEM.
# The ISO is the system's (dist/exos.iso, dist/exos64.iso).
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/nss-$BIT
rm -rf "$D"; mkdir -p "$D/albero/lib" "$D/albero/bin" "$D/albero/db" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
    T=x86_64-exos; CROSS=$EXOS_FUORI/cross_build/$M/exos-cross64
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
    T=i386-exos; CROSS=$EXOS_FUORI/cross_build/$M/exos-cross
fi
N=$EXOS_FUORI/cross_build/nss-exos$BIT/exos
P=$EXOS_FUORI/cross_build/nspr-exos$BIT/exos
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
[ -f "$N/lib/libnss3.so" ] || { echo "manca $N: tools/nss-exos/costruisci.sh $BIT" >&2; exit 1; }
cp "$N"/lib/*.so "$P"/lib/*.so "$D/albero/lib/"
cp "$N/bin/certutil" "$D/albero/bin/"
for l in libsqlite3.so.0 libz.so.1; do cp "$CROSS/$T/lib/$l" "$D/albero/lib/"; done
head -c 2048 /dev/urandom > "$D/albero/rumore"
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L nss -d "$D/albero" "$IMG" 32M || exit 1

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=nss$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialnss$BIT.txt; rm -f "$SER"
C=/disk/bin/certutil
timeout 900 python3 tools/qemu_drive.py "mount hd0 /disk@4" \
    "export LD_LIBRARY_PATH=/disk/lib@1" "export TMPDIR=/disk@1" \
    "$C -N -d sql:/disk/db --empty-password@~60" "echo NSS CODICE-N \$?@1" \
    "$C -S -n provaec -s CN=prova-ec.exos -x -t CT,, -k ec -q nistp256 -v 12 -z /disk/rumore -d sql:/disk/db@~120" "echo NSS CODICE-EC \$?@1" \
    "$C -S -n provarsa -s CN=prova-rsa.exos -x -t CT,, -k rsa -g 2048 -v 12 -z /disk/rumore -d sql:/disk/db@~300" "echo NSS CODICE-RSA \$?@1" \
    "$C -L -d sql:/disk/db@~60" \
    "$C -V -n provaec -u V -d sql:/disk/db@~60" "$C -V -n provarsa -u V -d sql:/disk/db@~60" \
    "$C -L -n provaec -a -d sql:/disk/db@~60" "echo FINE-NSS@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
sed -n '/certutil -N/,$p' "$D/seriale.txt" | grep -av '^\[' | cut -c1-140
ok=0
grep -aq "^NSS CODICE-N 0" "$D/seriale.txt" && ok=$((ok+1))
grep -aq "^NSS CODICE-EC 0" "$D/seriale.txt" && ok=$((ok+1))
grep -aq "^NSS CODICE-RSA 0" "$D/seriale.txt" && ok=$((ok+1))
[ "$(grep -ac 'certificate is valid' "$D/seriale.txt")" = 2 ] && ok=$((ok+1))
grep -aq "BEGIN CERTIFICATE" "$D/seriale.txt" && ok=$((ok+1))
[ $ok = 5 ] && { echo "=== TUTTO A POSTO, 5 su 5 ($BIT bit) ==="; exit 0; }
echo "=== QUALCOSA NON VA, $ok su 5 ($BIT bit): $D/seriale.txt ==="; exit 1
