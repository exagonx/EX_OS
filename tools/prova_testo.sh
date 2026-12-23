#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_testo.sh 32|64 - characters, regex, fnmatch, dates and zones
# against glibc (0.409, listabug L7 L8 L10 L15 L17 L20)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     EXOS_ISO=other.iso    another CD
#     EXOS_LIB=other/lib    another libc
#
# tools/prove/testoprova.c with the static libc of the tree and then with the
# shared one, inside EX-OS, and the same program on this machine: the outputs
# must be equal. The zones are those of the package tzdata, for both
# (tools/tzdata-exos/costruisci.sh makes them).
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=${1:-}; case "$BIT" in 32|64) ;; *) echo "uso: $0 32|64" >&2; exit 2 ;; esac
L=${EXOS_LIB:-$PWD/lib}; C=${EXOS_TESTOPROVA:-tools/prove/testoprova.c}
M=$(hostname | tr 'A-Z' 'a-z'); X=$EXOS_FUORI/cross_build/$M
D=${TMPDIR:-/tmp}/exos-prove/testo-$BIT; rm -rf "$D"; mkdir -p "$D/a" "$D/l" /tmp/exos
if [ $BIT = 64 ]; then
    ISO=${EXOS_ISO:-$PWD/dist/exos64.iso}; GCC=$X/exos-cross64/bin/x86_64-exos-gcc; F=-m64
    export EXOS_QEMU=qemu-system-x86_64 EXOS_RAM=1024M
else
    ISO=${EXOS_ISO:-$PWD/dist/exos.iso}; GCC=$X/exos-cross/bin/i386-exos-gcc; F="-m32 -march=pentium-mmx"; export EXOS_RAM=256M
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
gcc $F -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -O2 -std=c11 -w -ffunction-sections \
    -fdata-sections -DEXOS_LIBC_PORTATI -I"$L/include" -c "$L/libc.c" -o "$D/l/libc.o" && ar rcs "$D/l/libc.a" "$D/l/libc.o" || exit 1
"$GCC" -O1 -w -static -fno-builtin -I"$L/include" -L"$D/l" "$C" -o "$D/a/testoprova" -lm || exit 1
bash tools/costruisci-ld.sh $BIT "$D/so" > "$D/so.log" 2>&1 &&
    "$GCC" -O1 -w -fno-builtin -Ilib/include -L"$D/so" "$C" -o "$D/a/testoprova-so" -lm || { cat "$D/so.log"; exit 1; }
ZI=$EXOS_FUORI/cross_build/tzdata-exos$BIT/exos/share/zoneinfo
[ -f "$ZI/Europe/Rome" ] || tools/tzdata-exos/costruisci.sh $BIT > "$D/tz.log" 2>&1 || { tail -3 "$D/tz.log"; exit 1; }
cp -r "$ZI" "$D/a/zi"
# without TZ EX-OS has the zone of /boot/fuso.cfg, Italy's from the CD
gcc -w -O1 -fno-builtin "$C" -o "$D/testoprova-qui" -lm && (cd "$D" && TZ=CET-1CEST,M3.5.0,M10.5.0/3 ./testoprova-qui a) > "$D/qui.txt" || exit 1
/usr/sbin/mke2fs -q -t ext2 -d "$D/a" "$D/hd.img" -b 1024 16M || exit 1
export EXOS_ISTANZA=testo$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO"
export EXOS_QEMU_EXTRA="-enable-kvm -nic none -smp 2 -drive file=$D/hd.img,format=raw,if=ide"
SER=/tmp/exos/serialtesto$BIT.txt; rm -f "$SER"
timeout 200 python3 tools/qemu_drive.py "key:alt-f1@0" "mount hd0 /disk@~10" \
    "/disk/testoprova /disk > /disk/esito.txt@~40" "/disk/testoprova-so /disk > /disk/esito-so.txt@~40" "umount /disk@~10" > "$D/qemu.log" 2>&1
grep -a 'FAULT\|PANIC' "$SER" | head -3
male=0
for l in "" -so; do
    /usr/sbin/debugfs -R "dump /esito$l.txt $D/exos$l.txt" "$D/hd.img" 2>/dev/null
    n="$BIT bit, libc ${l:+condivisa}"; [ -n "$l" ] || n="$BIT bit, libc statica"
    if [ -s "$D/exos$l.txt" ] && diff "$D/qui.txt" "$D/exos$l.txt" > "$D/diff$l.txt"; then
        echo "[OK] $n: $(wc -l < "$D/exos$l.txt") righe, uguali a glibc"
    else
        echo "[NO] $n: $(grep -c '^[<>]' "$D/diff$l.txt") righe diverse ($D/diff$l.txt)"; head -20 "$D/diff$l.txt"; male=1
    fi
done
exit $male
