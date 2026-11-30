#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_resolv.sh - res_query, dn_expand and /lib/libresolv.so.2 in
# QEMU with the real network (slirp, its DNS 10.0.2.3) - 30 November 2026
#
#     tools/prova_resolv.sh [32|64]
#
# tools/prove/resolvprova.c, static with the libc of this tree: dlopen of
# libresolv.so.2 and dlsym as Thunderbird's DNS worker does, the MX records
# of gmail.com, a name that does not exist, TXT, SRV, dn_comp/dn_expand,
# res_init. The ISO must carry /lib/libresolv.so.2 (make iso-exos, iso64).
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
M=$(hostname | tr 'A-Z' 'a-z')
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/resolv-$BIT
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
"$GCC" -O2 -static -Ilib/include -L"$D/lib" tools/prove/resolvprova.c -o "$D/albero/resolvprova" || exit 1
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L resolv -d "$D/albero" "$IMG" 8M || exit 1

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=resolv$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide -netdev user,id=n1 -device e1000,netdev=n1"
SER=/tmp/exos/serialresolv$BIT.txt; rm -f "$SER"
timeout 400 python3 tools/qemu_drive.py "netdetect -c@12" "dhcp@8" "mount hd0 /disk@4" \
    "ls -l /lib/libresolv.so.2@2" "/disk/resolvprova@40" "echo FINE-RESOLV@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "^RES \|^    MX\|^    SRV\|^    TXT\|libresolv" "$D/seriale.txt" | cut -c1-120
grep -aq "^RES FINE TUTTO" "$D/seriale.txt" && { echo "=== TUTTO A POSTO ($BIT bit) ==="; exit 0; }
echo "=== QUALCOSA NON VA ($BIT bit): $D/seriale.txt ==="; exit 1
