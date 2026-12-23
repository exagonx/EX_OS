#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_pie.sh [32|64] - PIE programs, supplementary groups, ENOTDIR
#                              (kernel 0.404, voce 189); about a minute
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# tools/prove/pieprova.c linked from address 0 (the kernel moves it) and from
# 0x08000000 (already in place), a library started as a program, which must
# be refused, and tools/prove/gruppiprova.c on an ext2 disk, inside EX-OS
# (dist/exos.iso or exos64.iso). The link does not need the new specs.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/pie-$BIT
rm -rf "$D"; mkdir -p "$D/albero" "$D/lib" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; RAM=512M; export EXOS_QEMU=qemu-system-x86_64
    X="$EXOS_FUORI/cross_build/$M/exos-cross64"; GCC="$X/bin/x86_64-exos-gcc"
else
    CD="$PWD/dist/exos.iso"; CPU=""; RAM=256M; unset EXOS_QEMU
    X="$EXOS_FUORI/cross_build/$M/exos-cross"; GCC="$X/bin/i386-exos-gcc"
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
bash tools/costruisci-ld.sh $BIT "$D/lib" > "$D/ld.log" 2>&1 || { cat "$D/ld.log"; exit 1; }
"$GCC" -print-file-name=crt0.o > /dev/null || exit 1
pie() {     # name base
    "$GCC" -O1 -fPIE -pie -nostartfiles -Wl,-Ttext-segment=$2 -L"$D/lib" -Ilib/include \
        "$("$GCC" -print-file-name=crt0.o)" "$("$GCC" -print-file-name=crtbeginS.o)" \
        tools/prove/pieprova.c "$("$GCC" -print-file-name=crtendS.o)" -o "$D/albero/$1"
}
pie pie0 0 && pie pie8 0x08000000 || exit 1
readelf -hW "$D/albero/pie0" | grep -q "DYN" || { echo "pie0 non e' ET_DYN" >&2; exit 1; }
readelf -dW "$D/albero/pie0" | grep -q TEXTREL && { echo "pie0 ha TEXTREL" >&2; exit 1; }
"$GCC" -O1 -Ilib/include -L"$D/lib" tools/prove/gruppiprova.c -o "$D/albero/gru" || exit 1
cp "$D/lib/libresolv.so.2" "$D/albero/lib.so" && chmod 755 "$D/albero/lib.so"
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L pie -d "$D/albero" "$IMG" 8M || exit 1
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=pie$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=$RAM
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide -nic none -smp 2"
SER=/tmp/exos/serialpie$BIT.txt; rm -f "$SER"
timeout 150 python3 tools/qemu_drive.py "key:alt-f1@15" "mount hd0 /disk@3" "uname -a@1" \
    "/disk/pie0@~15" "/disk/pie8@~15" "/disk/lib.so@~8" "/disk/gru /disk@~40" \
    "id@1" "echo PIE CODICE@1" "umount /disk@3" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^PIE \|^GRU \|EX-OS 0\.\|\[FAULT\]\|PANIC\|^uid=" "$D/seriale.txt" | cut -c1-160
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
[ "$(grep -ac "^PIE FINE TUTTO" "$D/seriale.txt")" = 2 ] && si "PIE da 0 e da 0x08000000" || no "PIE"
grep -aq "^PIE main a 0x0*8[0-9a-f]\{6\}$" "$D/seriale.txt" && si "spostato a 0x08000000" || no "indirizzo di main"
grep -aq "^GRU FINE TUTTO" "$D/seriale.txt" && si "gruppi supplementari ed ENOTDIR" || no "gruppiprova"
grep -aq "PIE CODICE" "$D/seriale.txt" && ! grep -aq "\[FAULT\]\|PANIC" "$D/seriale.txt" \
    && si "una libreria lanciata e' rifiutata, nessun fault" || no "FAULT, PANIC o macchina ferma ($D/seriale.txt)"
echo "=== $ok riusciti, $no no ($BIT bit) ==="
[ $no = 0 ]
