#!/bin/sh
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/gcc-exos/cross32.sh — the i386-exos cross toolchain, from the sources
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/gcc-exos/cross32.sh [step...]
#     TC32=$EXOS_FUORI/cross_build/exos-cross tools/gcc-exos/cross32.sh gcc cxx specs
#
# Steps, in order (no argument = all of them):
#     binutils   binutils 2.44 for i386-exos       (cross_build/binutils-build-32)
#     sysroot    crt0.o, libc.a, ld-exos.so and the headers of EX-OS at 32 bit
#                (tools/gcc-exos/prepara-cross.sh: it leaves real binutils be)
#     gcc        GCC for C: the compiler and libgcc (cross_build/gcc-build-32)
#     libm       openlibm as libm.a (tools/openlibm-exos/prepara-libm.sh)
#     cxx        GCC again with C++, and libstdc++    (same build directory)
#     specs      `gcc -shared` (tools/gcc-exos/specs-condivise.sh)
#
# ! WHY IT EXISTS (D40, 10 December 2026). The installed 32-bit compiler,
# cross_build/exos-cross, has cc1 and cc1plus of 3 August that come from no
# build folder that exists today (gcc-build-cxx of 16 November has a
# different cc1 and was never installed; gcc-build has C only). The 64-bit
# one has cross64.sh. The user: "scelta 2 e poi 3" - 64 first, then a script
# for 32, so one always knows where a compiler comes from (unix, __unix__
# came in with this, tools/gcc-exos/exos.h).
#
# ! IT INSTALLS INTO A NEW FOLDER BY DEFAULT, cross_build/exos-cross32-nuovo:
# the system's 32-bit programs, every port and the CD are built with
# exos-cross, and swapping their compiler from August to today in one go is
# the user's call (D40, answer 2: "il 32 dopo, con te sveglio"). With
# TC32=.../exos-cross and the steps gcc cxx specs it replaces only the
# compiler there; the third-party libraries in its sysroot stay.
#
# The options are those of exos-cross (`i386-exos-gcc -v`), plus
# --enable-checking=release (the tree is a development snapshot: its
# internal verifiers stopped harfbuzz with "verify_cgraph_node failed" in
# the threaded build) and libstdc++ in the cxx step, as cross64.sh.
#
# Not in /tmp: GCC's build takes ~2 GB (tools/gcc-exos/leggimi.md).
# =============================================================================
set -e
cd "$(dirname "$0")/../.." || exit 1
ROOT=$(pwd)
sh tools/fuori.sh > /dev/null

TC32="${TC32:-${EXOS_FUORI}/cross_build/exos-cross32-nuovo}"
TARGET=i386-exos
BINUTILS_SRC="${BINUTILS_SRC:-${EXOS_FUORI}/cross_build/exos-native/binutils-2.44}"
GCC_SRC="${GCC_SRC:-$ROOT/gcc}"
JOBS="${JOBS:-3}"            # 4 cores here: one is left to the machine
# RIPRENDI=1 (voce 195): the steps already finished are skipped (.passi)
STEPS="${*:-binutils sysroot gcc libm cxx specs}"
SRC="${EXOS_FUORI}/cross_build/exos-native"      # third-party sources
B="${EXOS_FUORI}/cross_build/gcc-build-32"
S="$TC32/$TARGET"
PATH="$TC32/bin:$PATH"
export PATH

say() { echo; echo "=== $(date +%H:%M:%S) $* ==="; }
fail() { echo "FAILED: $*"; exit 1; }

# the same for gcc and cxx; cxx adds C++ and libstdc++
GCC_OPZ="--target=$TARGET --prefix=$TC32 --without-headers --with-newlib \
    --disable-nls --disable-shared --disable-threads --disable-multilib \
    --disable-libssp --disable-libgomp --disable-libquadmath --disable-libatomic \
    --disable-libvtv --disable-bootstrap --disable-lto --disable-plugin \
    --enable-checking=release"

for step in $STEPS; do
if [ "${RIPRENDI:-}" = 1 ] && [ -f "$TC32/.passi/$step" ]; then echo "= $step: already done"; continue; fi
# the third-party sources the step needs, fetched if they are not here
case "$step" in binutils) need=binutils ;; gcc|cxx) need=gcc ;; libm) need=openlibm ;; *) need="" ;; esac
[ -z "$need" ] || bash tools/gcc-exos/sorgenti.sh $need > /dev/null || fail "sources of $need (tools/gcc-exos/sorgenti.sh)"
case "$step" in
binutils)
    say "binutils for $TARGET"
    [ -d "$BINUTILS_SRC" ] || fail "no binutils sources in $BINUTILS_SRC"
    python3 tools/binutils-exos/applica.py "$BINUTILS_SRC" | tail -1
    b="${EXOS_FUORI}/cross_build/binutils-build-32"
    rm -rf "$b"; mkdir -p "$b"
    (cd "$b" &&
     "$BINUTILS_SRC/configure" --target=$TARGET --prefix="$TC32" \
         --disable-nls --disable-werror --disable-gdb --disable-gprofng \
         --disable-sim --disable-libdecnumber --disable-readline > configure.log 2>&1 &&
     make -j"$JOBS" > make.log 2>&1 &&
     make install > install.log 2>&1) || fail "binutils (logs in $b)"
    for t in as ld ar ranlib nm objcopy objdump strip; do
        [ -x "$TC32/bin/$TARGET-$t" ] || fail "binutils: $TARGET-$t was not installed"
    done
    echo "[OK] $("$TC32/bin/$TARGET-ld" --version | head -1)"
    ;;

sysroot)
    say "sysroot: crt0.o, libc.a, ld-exos.so, headers"
    [ -x "$TC32/bin/$TARGET-as" ] || fail "binutils first (step binutils)"
    sh tools/gcc-exos/prepara-cross.sh "$TC32" | tail -3 || fail "sysroot"
    [ -f "$S/lib/libc.a" ] || fail "libc.a was not installed"
    ;;

gcc)
    say "GCC (C) for $TARGET"
    [ -f "$GCC_SRC/gcc/config.gcc" ] || fail "no GCC sources in $GCC_SRC"
    python3 tools/gcc-exos/applica.py "$GCC_SRC" > /dev/null
    grep -q 'i\[34567\]86-\*-exos\*' "$GCC_SRC/gcc/config.gcc" || fail "the GCC tree does not carry i386-exos"
    [ -x "$TC32/bin/$TARGET-as" ] || fail "binutils first (step binutils)"
    [ -f "$S/lib/libc.a" ] || fail "sysroot first (step sysroot)"
    rm -rf "$B"; mkdir -p "$B"
    (cd "$B" &&
     "$GCC_SRC/configure" $GCC_OPZ --enable-languages=c --disable-libstdcxx > configure.log 2>&1 &&
     make -j"$JOBS" all-gcc > make-gcc.log 2>&1 &&
     make -j"$JOBS" all-target-libgcc > make-libgcc.log 2>&1 &&
     make install-gcc install-target-libgcc > install.log 2>&1) ||
        fail "gcc (logs in $B)"
    echo 'int x = __unix__ + unix + __exos__;' | "$TC32/bin/$TARGET-gcc" -x c -c -o /dev/null - ||
        fail "the new gcc does not define unix (tools/gcc-exos/exos.h)"
    echo "[OK] $("$TC32/bin/$TARGET-gcc" --version | head -1), unix defined"
    ;;

libm)
    say "libm (openlibm) for $TARGET"
    [ -x "$TC32/bin/$TARGET-gcc" ] || fail "gcc first"
    sh tools/openlibm-exos/prepara-libm.sh "$TC32" "$(ls -d "$SRC"/openlibm-*/ | head -1)" | tail -2 ||
        fail "openlibm"
    [ -f "$S/lib/libm.a" ] || fail "libm.a was not installed"
    ;;

cxx)
    say "GCC (C, C++) and libstdc++ for $TARGET"
    [ -f "$S/lib/libm.a" ] || fail "libm first"
    [ -d "$B" ] || fail "gcc first (its build folder $B)"
    (cd "$B" &&
     "$GCC_SRC/configure" $GCC_OPZ --enable-languages=c,c++ \
         --enable-clocale=generic --disable-libstdcxx-pch > configure-cxx.log 2>&1 &&
     make -j"$JOBS" all-gcc > make-cxx.log 2>&1 &&
     make -j"$JOBS" all-target-libgcc all-target-libstdc++-v3 > make-libstdcxx.log 2>&1 &&
     make install-gcc install-target-libgcc install-target-libstdc++-v3 > install-cxx.log 2>&1) ||
        fail "c++ (logs in $B)"
    [ -x "$TC32/bin/$TARGET-g++" ] || fail "$TARGET-g++ was not installed"
    [ -f "$S/lib/libstdc++.a" ] || fail "libstdc++.a was not installed"
    echo "[OK] $("$TC32/bin/$TARGET-g++" --version | head -1), libstdc++.a"
    ;;

specs)
    tools/gcc-exos/specs-condivise.sh "$TC32/bin/$TARGET-gcc" || fail "specs"
    ;;

*) fail "unknown step '$step' (binutils sysroot gcc libm cxx specs)" ;;
esac
mkdir -p "$TC32/.passi"; : > "$TC32/.passi/$step"
done

echo
echo "FINISHED: $STEPS in $TC32"
