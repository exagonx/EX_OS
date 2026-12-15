#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_xterm.sh [32|64] - the ExWin terminal speaks xterm (voce 173)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# exwin.so 0.046: tools/prove/xtermprova.c runs inside /exwin/bin/term on the
# desktop of dist/exos.iso or exos64.iso and writes its checks to /disk/xt.txt
# (TERM, the answers to CSI 6n, c, 5n, a click on BERSAGLIO reported in SGR
# with QEMU's mouse); a screen photo must show the red block of CSI 41m
# (xterm's red, 0xCD0000, ten cells = 80x16 pixels at least).
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
M="$(hostname | tr 'A-Z' 'a-z')"
D=/tmp/exos-prove/xterm-$BIT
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
"$GCC" -O2 -static -Ilib/include -L"$D/lib" tools/prove/xtermprova.c -o "$D/albero/xtermprova" || exit 1
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L xt -d "$D/albero" "$IMG" 16M || exit 1
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=xt$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialxt$BIT.txt; rm -f "$SER"
FOTO=/tmp/exos/xterm$BIT.ppm; rm -f "$FOTO"
timeout 400 python3 tools/qemu_drive.py "mount hd0 /disk@5" "exwin@14" "key:alt-f1@3" \
    "/exwin/bin/term &@5" "key:alt-f5@3" "/disk/xtermprova /disk/xt.txt@6" \
    "foto:$FOTO@1" "punta:BERSAGLIO@1" "mon:mouse_button 1; mouse_button 0@4" \
    "key:alt-f1@2" "cat /disk/xt.txt@3" "echo FINE-XTERM@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
echo "=== xterm ($BIT bit) ==="
grep -a "^XT " "$D/seriale.txt" | sed 's/^/        /'
grep -a "PUNTA:" "$D/qemu.log" | sed 's/^/        /'
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
grep -aq "^XT FINE TUTTO" "$D/seriale.txt" && si "dentro il Terminale: $(grep -ac '^XT BENE' "$D/seriale.txt") controlli" \
    || no "dentro il Terminale: $(grep -a '^XT MALE' "$D/seriale.txt" | head -3 | tr '\n' ' ')"
ROSSI=$(python3 - "$FOTO" <<'E'
import sys
try: d=open(sys.argv[1],'rb').read()
except OSError: print(0); sys.exit()
p=d.split(b'\n',3); w,h=map(int,p[1].split()); px=p[3]
print(sum(1 for i in range(0,w*h*3,3) if px[i:i+3]==b'\xcd\x00\x00'))
E
)
[ "${ROSSI:-0}" -ge 1280 ] && si "il blocco rosso di CSI 41m sullo schermo ($ROSSI pixel)" || no "blocco rosso: $ROSSI pixel (ne servono 1280)"
grep -aq "PANIC\|\[FAULT\]" "$D/seriale.txt" && no "PANIC o FAULT in $D/seriale.txt"
echo "=== $ok riusciti, $no no ($BIT bit) ==="
[ $no = 0 ]
