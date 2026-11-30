#!/bin/bash
# =============================================================================
# tools/prova_appunti.sh - the desktop's clipboard kept by wserver 0.021
# (WIN_MSG_APPUNTI_*, 30 November 2026: copying in Exilla and pasting in
# another program did nothing, Gecko had a clipboard of its own)
#
#     tools/prova_appunti.sh [32|64]
#
# tools/prove/appuntiprova.c, each step a separate process: small text (in
# the message), big text (300000 bytes, through a zone), from a second thread,
# read back by another process after the copier exited, emptied; then the
# Terminal's mouse selection (double click, drag) read back from the console.
# Wants dist/exos.iso (make iso-exos) or dist/exos64.iso (make iso64).
# =============================================================================
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
M="$(hostname | tr 'A-Z' 'a-z')"
D=/tmp/exos-prove/appunti-$BIT
SBIN=/usr/sbin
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
"$GCC" -O2 -static -Ilib/include -Idrivers/wserver -L"$D/lib" tools/prove/appuntiprova.c \
    -o "$D/albero/appuntiprova" || exit 1
IMG=$D/hd.img
$SBIN/mke2fs -q -t ext2 -b 1024 -L appunti -d "$D/albero" "$IMG" 16M || exit 1

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=appunti$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialappunti$BIT.txt; rm -f "$SER"
P=/disk/appuntiprova
timeout 600 python3 tools/qemu_drive.py "mount hd0 /disk@5" "exwin@14" "key:alt-f1@3" \
    "$P metti 100@3" "$P leggi 100@3" \
    "$P metti 300000@4" "$P leggi 300000@4" \
    "$P filo 5000@4" "$P leggi 5000@4" \
    "$P metti 0@3" "$P leggi 0@3" \
    "echo FINE-APPUNTI@2" \
    "/exwin/bin/term &@4" "key:alt-f5@3" "echo SCELTAMOUSE@2" \
    "punta:SCELTAMOUSE|0,0,1@1" "mon:mouse_button 1; mouse_button 0; mouse_button 1; mouse_button 0@2" \
    "key:alt-f1@2" "$P mostra@3" "key:alt-f5@3" \
    "punta:echo SCELTAMOUSE|-60,0@1" "mon:mouse_button 1; mouse_move 60 0; mouse_move 56 0; mouse_button 0@2" \
    "foto:/tmp/exos/appunti-term$BIT.ppm@1" "key:alt-f1@2" "$P mostra@3" \
    "echo FINE-TERMINALE@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

echo "=== appunti ($BIT bit) ==="
grep -a "^APPU " "$D/seriale.txt" | sed 's/^/        /'
ok=$(grep -ac "^APPU OK" "$D/seriale.txt"); no=$(grep -ac "^APPU NO" "$D/seriale.txt")
# the Terminal (exwin.so 0.031): a double click copies the word, a drag the
# cells it passed (photo in /tmp/exos/appunti-term$BIT.ppm)
grep -aq "^APPU TESTO SCELTAMOUSE$" "$D/seriale.txt" && ok=$((ok+1)) || { no=$((no+1)); echo "        NO: il doppio clic nel Terminale non ha copiato la parola"; }
grep -aq "^APPU TESTO echo SCELTAMOUSE$" "$D/seriale.txt" && ok=$((ok+1)) || { no=$((no+1)); echo "        NO: il trascinamento nel Terminale non ha copiato la riga"; }
grep -a "PUNTA:" "$D/qemu.log" | sed 's/^/        /'
echo "  $ok su 10 a posto, $no sbagliati"
[ "$ok" = 10 ] && [ "$no" = 0 ]
