#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_langinfo.sh - nl_langinfo and backtrace in QEMU (voce 144,
# 1 December 2026: what LibreOffice's sal asks of the libc)
#
#     tools/prova_langinfo.sh [32|64]
#     DIN=1 tools/prova_langinfo.sh [32|64]   linked to /lib/ld-exos.so
#
# tools/prove/langbtprova.c, static with the libc of this tree as the
# sysroot has it (-DEXOS_LIBC_PORTATI), with unwind tables as C++ code has;
# at 32 bit with frame pointers (the libgcc there is SJLJ: lib/libc_gnu.c).
# Static, any ISO of the system will do: the program brings its own libc.
# DIN=1: as the ports are linked (voce 105), on the shared libc of the ISO
# (make iso-exos / iso64 after a change to the libc); at 64 bit the unwinder
# is then looked up at run time, here there is none: the frame pointers.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/langinfo-$BIT${DIN:+-din}
rm -rf "$D"; mkdir -p "$D/albero" "$D/lib" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
    GCC="$EXOS_FUORI/cross_build/$M/exos-cross64/bin/x86_64-exos-gcc"; PF=""
    CF="-m64 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -O2 -std=c11 -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI"
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
    GCC="$EXOS_FUORI/cross_build/$M/exos-cross/bin/i386-exos-gcc"
    # i386: libgcc is SJLJ, backtrace follows the frame pointers
    PF="-fno-omit-frame-pointer"
    CF="-m32 -march=pentium-mmx -mtune=pentium-mmx -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-asynchronous-unwind-tables -O2 -std=c11 -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI"
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
gcc $CF -w -Ilib/include -c lib/libc.c -o "$D/lib/libc.o" && ar rcs "$D/lib/libc.a" "$D/lib/libc.o" || exit 1
if [ "${DIN:-}" = 1 ]; then
    # the sysroot's ld-exos.so to link, the ISO's to run; frame pointers for
    # the walk when no unwinder is found
    "$GCC" -O2 -fno-omit-frame-pointer -fasynchronous-unwind-tables tools/prove/langbtprova.c -o "$D/albero/langbtprova" || exit 1
else
    "$GCC" -O2 $PF -static -fasynchronous-unwind-tables -Ilib/include -L"$D/lib" tools/prove/langbtprova.c -o "$D/albero/langbtprova" || exit 1
fi
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L langinfo -d "$D/albero" "$IMG" 8M || exit 1

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=langinfo$BIT${DIN:+d} EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=256M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/seriallanginfo$BIT${DIN:+d}.txt; rm -f "$SER"
timeout 300 python3 tools/qemu_drive.py "mount hd0 /disk@4" "/disk/langbtprova@10" "echo FINE-LANGINFO@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^LB \|^    \|^LB-FD" "$D/seriale.txt" | cut -c1-120
n=$(sed -n '/^LB-FD-INIZIO/,/^LB-FD-FINE/p' "$D/seriale.txt" | grep -ac 'langbtprova(')
f=$(grep -a '^LB-FD-FINE' "$D/seriale.txt" | awk '{print $2}' | head -1)
[ -n "$f" ] && [ "$n" -ge "$f" ] && echo "LB OK 6. backtrace_symbols_fd: $n righe" || { echo "LB NO 6. backtrace_symbols_fd: $n righe su ${f:-?}"; exit 1; }
grep -aq "^LB FINE TUTTO" "$D/seriale.txt" && { echo "=== TUTTO A POSTO ($BIT bit) ==="; exit 0; }
echo "=== QUALCOSA NON VA ($BIT bit): $D/seriale.txt ==="; exit 1
