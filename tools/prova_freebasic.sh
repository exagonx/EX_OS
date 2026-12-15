#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_freebasic.sh [32|64] - FreeBASIC's console on EX-OS (voce 173)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# tools/prove/consoleprova.bas, translated by the host's fbc for -target exos
# (fb64/albero/bin/fbc: gas at 32 bit as EX-OS's own fbc, C at 64), linked
# with tools/freebasic-exos/prepara-fb110.sh's libfb.a as fbc links it
# (-lncurses -lm -ldl -lpthread), run as root on the console of
# dist/exos.iso or exos64.iso: CLS, COLOR, LOCATE, CSRLIN, POS, WIDTH, TIMER,
# SLEEP, the date, INKEY with no key, GETKEY with an x sent by QEMU, MULTIKEY
# with an a held 1.5 s (QEMU's sendkey), DIR. Each check "FB BENE"/"FB MALE";
# all good is "FB FINE TUTTO" and exit code 0.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/freebasic-$BIT
A="$EXOS_FUORI/cross_build/fb64/albero"
rm -rf "$D"; mkdir -p "$D/albero" "$D/c" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
    T=x86_64-exos; P="$EXOS_FUORI/cross_build/exos-cross64"; FB="$EXOS_FUORI/cross_build/fb64/fb-build-exos64"
    FBOPZ="-arch x86_64 -gen gcc"
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
    T=i386-exos; P="$EXOS_FUORI/cross_build/exos-cross"; FB="$EXOS_FUORI/cross_build/fb-build-110"
    FBOPZ="-arch 486 -gen gas"
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
[ -f "$FB/libfb.a" ] || { echo "manca $FB/libfb.a (tools/freebasic-exos/prepara-fb110.sh $BIT)" >&2; exit 1; }
cp tools/prove/consoleprova.bas "$D/c/"
(cd "$D/c" && "$A/bin/fbc" -i "$A/inc" -target exos $FBOPZ -r -m consoleprova consoleprova.bas) || exit 1
if [ $BIT = 64 ]; then
    "$P/bin/$T-gcc" -O2 -w -fno-strict-aliasing -frounding-math -fno-math-errno -fwrapv -fno-exceptions \
        -c "$D/c/consoleprova.c" -o "$D/c/consoleprova.o" || exit 1
else
    "$P/bin/$T-as" --noexecstack --strip-local-absolute "$D/c/consoleprova.asm" -o "$D/c/consoleprova.o" || exit 1
fi
"$P/bin/$T-gcc" -static -o "$D/albero/consoleprova" "$FB/fbrt0.o" "$D/c/consoleprova.o" "$FB/libfb.a" \
    -lncurses -lm -ldl -lpthread || exit 1
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L fb -d "$D/albero" "$IMG" 16M || exit 1
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
RAM=256M; [ $BIT = 64 ] && RAM=1024M
export EXOS_ISTANZA=fb$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=$RAM
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide -nic none"
SER=/tmp/exos/serialfb$BIT.txt; rm -f "$SER"
timeout 300 python3 tools/qemu_drive.py "key:alt-f1@15" "mount hd0 /disk@4" "uname -a@2" \
    "/disk/consoleprova@0" "aspetta:FB PREMI X@30" "key:x" "aspetta:FB TIENI A@10" \
    "mon:sendkey a 1500" "aspetta:FB FINE@40" "echo FB CODICE \$?@2" "umount /disk@4" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;?]*[a-zA-Z]//g; s/\x1b[()][0-9A-B]//g; s/\x1b[=>]//g' > "$D/seriale.txt"
grep -a "^FB \|EX-OS 0\.\|PANIC" "$D/seriale.txt" | cut -c1-160
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
grep -aq "FB FINE TUTTO" "$D/seriale.txt" && grep -aq "^FB CODICE 0" "$D/seriale.txt" \
    && si "dentro EX-OS: $(grep -ac 'FB BENE' "$D/seriale.txt") controlli" \
    || no "dentro EX-OS: $(grep -a 'FB MALE\|FB INIZIO' "$D/seriale.txt" | head -4 | tr '\n' ' ')"
grep -aq "FB BENE getkey 120" "$D/seriale.txt" && si "GETKEY da QEMU" || no "GETKEY"
grep -aq "FB BENE multikey(A) premuto" "$D/seriale.txt" && grep -aq "FB BENE multikey(A) lasciato" "$D/seriale.txt" \
    && si "MULTIKEY premuto e lasciato" || no "MULTIKEY"
grep -aq "PANIC" "$D/seriale.txt" && no "PANIC in $D/seriale.txt"
echo "=== $ok riusciti, $no no ($BIT bit) ==="
[ $no = 0 ]
