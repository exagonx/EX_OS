#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova-dl/prova-dl.sh — the ELF loader (lib/libc_dl.c) inside EX-OS
#
#     tools/prova-dl/prova-dl.sh               64 bit (dist/exos64.iso)
#     EXOS_ARCH=i386 tools/prova-dl/prova-dl.sh 32 bit (the private CD, i386-exos)
#     LIBC_ALBERO=1 ...                         with this tree's libc (and dist/'s CD)
#
# Builds libdue.so, libuno.so (with DT_NEEDED libdue.so) and prova-dl with the
# x86_64-exos cross compiler, puts them on a test disk and runs prova-dl in
# EX-OS (tools/exilla/esegui-in-exos.sh) with LD_LIBRARY_PATH=/disk.
# The libraries are linked with `gcc -shared`, which the EX-OS compilers
# accept once tools/gcc-exos/specs-condivise.sh has written their specs file.
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
RADICE="$PWD"
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
if [ "$EXOS_ARCH" = i386 ]; then
    T=i386-exos; ARCH=""
    export PATH="${EXOS_FUORI}/cross_build/$MACCHINA/exos-cross/bin:${EXOS_FUORI}/cross_build/exos-cross/bin:$PATH"
else
    T=x86_64-exos; ARCH=x86_64
    export PATH="${EXOS_FUORI}/cross_build/exos-cross64/bin:$PATH"
fi
D="${EXOS_FUORI}/cross_build/$MACCHINA/costruzione-prova-dl-$T"
mkdir -p "$D"
# LIBC_ALBERO=1: prova-dl linked with the libc of this tree instead of the
# sysroot's (a libc change tried before the toolchains get it), on the CD of
# this tree's dist/
LIBC_L=""
if [ "${LIBC_ALBERO:-0}" = 1 ]; then
    if [ "$EXOS_ARCH" = i386 ]; then
        CF="-m32 -march=pentium-mmx -mtune=pentium-mmx -ffreestanding -fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -O2 -std=c11 -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI"
        export CD_FORZATO="$RADICE/dist/exos.iso"
    else
        CF="-m64 -ffreestanding -fno-builtin -fno-stack-protector -O2 -std=c11 -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI"
    fi
    mkdir -p "$D/libc"
    gcc $CF -fno-pic -fno-pie -w -Ilib/include -c lib/libc.c -o "$D/libc/libc.o" &&
        ar rcs "$D/libc/libc.a" "$D/libc/libc.o" || exit 1
    LIBC_L="-L$D/libc"
fi
set -e
$T-gcc -O2 -fPIC -shared -Wl,-soname,libdue.so -o "$D/libdue.so" tools/prova-dl/libdue.c
$T-gcc -O2 -fPIC -shared -Wl,-soname,libuno.so -o "$D/libuno.so" tools/prova-dl/libuno.c -L"$D" -ldue \
    -Wl,-rpath,'$ORIGIN/sub'           # dlinfo RTLD_DI_SERINFO expands it
$T-gcc -O2 $LIBC_L -o "$D/prova-dl" tools/prova-dl/prova-dl.c -lpthread
set +e
uscita=$(EXOS_ARCH=$ARCH SECONDI=15 ALTRI="$D/libuno.so $D/libdue.so" AMBIENTE="LD_LIBRARY_PATH=/disk" \
         tools/exilla/esegui-in-exos.sh "$D/prova-dl")
echo "$uscita"
echo "$uscita" | grep -q "prova-dl: 0 NO" && { echo "=== [OK] ==="; exit 0; }
echo "=== [NO] ==="; exit 1
