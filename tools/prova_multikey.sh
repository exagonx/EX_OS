#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_multikey.sh [32|64] - FreeBASIC's MULTIKEY in the ExWin
# Terminale, through wserver and libexwin.so (D54)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# tools/prove/multiterm.bas, built as tools/prova_freebasic.sh builds its
# program (the host's fbc for -target exos, libfb.a of
# tools/freebasic-exos/prepara-fb110.sh), runs in the Terminale on the
# desktop: QEMU holds a, then the up arrow. Then tools/prove/tastigiu.c on
# the text console, not under the focused window: the server must give it
# no keys.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
M=$(hostname | tr 'A-Z' 'a-z')
D=/tmp/exos-prove/multikey-$BIT
A="$EXOS_FUORI/cross_build/fb64/albero"
rm -rf "$D"; mkdir -p "$D/albero" "$D/c" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
    T=x86_64-exos; P="$EXOS_FUORI/cross_build/$M/exos-cross64"; FB="$EXOS_FUORI/cross_build/fb64/fb-build-exos64"
    FBOPZ="-arch x86_64 -gen gcc"
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
    T=i386-exos; P="$EXOS_FUORI/cross_build/$M/exos-cross"; FB="$EXOS_FUORI/cross_build/fb-build-110"
    FBOPZ="-arch 486 -gen gas"
fi
[ -d "$P" ] || P="$EXOS_FUORI/cross_build/$(basename "$P")"
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
[ -f "$FB/libfb.a" ] || { echo "manca $FB/libfb.a (tools/freebasic-exos/prepara-fb110.sh $BIT libfb)" >&2; exit 1; }
cp tools/prove/multiterm.bas "$D/c/"
(cd "$D/c" && "$A/bin/fbc" -i "$A/inc" -target exos $FBOPZ -r -m multiterm multiterm.bas) || exit 1
if [ $BIT = 64 ]; then
    "$P/bin/$T-gcc" -O2 -w -fno-strict-aliasing -frounding-math -fno-math-errno -fwrapv -fno-exceptions \
        -c "$D/c/multiterm.c" -o "$D/c/multiterm.o" || exit 1
else
    "$P/bin/$T-as" --noexecstack --strip-local-absolute "$D/c/multiterm.asm" -o "$D/c/multiterm.o" || exit 1
fi
"$P/bin/$T-gcc" -static -o "$D/albero/multiterm" "$FB/fbrt0.o" "$D/c/multiterm.o" "$FB/libfb.a" \
    -lncurses -lm -ldl -lpthread || exit 1
"$P/bin/$T-gcc" -O2 -static -o "$D/albero/tastigiu" tools/prove/tastigiu.c -ldl || exit 1
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L mk -d "$D/albero" "$IMG" 16M || exit 1
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
RAM=512M; [ $BIT = 64 ] && RAM=1024M
export EXOS_ISTANZA=mk$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=$RAM
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide -nic none"
SER=/tmp/exos/serialmk$BIT.txt; rm -f "$SER"
timeout 600 python3 tools/qemu_drive.py "mount hd0 /disk@5" "exwin@14" "key:alt-f1@3" \
    "/exwin/bin/term &@4" "key:alt-f5@4" "/disk/multiterm /disk/mk.txt@4" \
    "mon:sendkey a 1500@4" "mon:sendkey up 1500@5" "foto:/tmp/exos/multikey$BIT.ppm@1" \
    "key:alt-f1@3" "/disk/tastigiu@3" "cat /disk/mk.txt@2" "echo MK CODICE \$?@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;?]*[a-zA-Z]//g' > "$D/seriale.txt"
grep -a "^MK \|^TG \|EX-OS 0\.\|FAULT\|PANIC" "$D/seriale.txt" | cut -c1-160
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
grep -aq "^MK FINE TUTTO" "$D/seriale.txt" && si "MULTIKEY nel Terminale: a e freccia su" \
    || no "MULTIKEY nel Terminale: $(grep -a '^MK MALE\|^MK FINE' "$D/seriale.txt" | head -3 | tr '\n' ' ')"
grep -aq "^TG 0 0" "$D/seriale.txt" && si "fuori dal Terminale: nessun tasto (TG 0 0)" \
    || no "fuori dal Terminale: $(grep -a '^TG ' "$D/seriale.txt" | head -1)"
grep -aq "FAULT\|PANIC" "$D/seriale.txt" && no "FAULT o PANIC in $D/seriale.txt"
echo "=== $ok riusciti, $no no ($BIT bit) ==="
