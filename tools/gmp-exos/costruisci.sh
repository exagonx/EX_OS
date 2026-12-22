#!/bin/bash
# =============================================================================
# tools/gmp-exos/costruisci.sh - GMP (big numbers) for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/gmp-exos/costruisci.sh [32|64]      both by default
#
# libgmp.so.10 for Nettle's public-key half (hogweed) and so for GnuTLS
# and FileZilla (voce 178). See tools/librerie-exos/comune.sh.
#
# The archive: gmp-6.3.0.tar.xz and .sig from https://gmplib.org/download/gmp/,
# signed by Niels Moller.
#
# ! NOT cc1's GMP: tools/gcclibs-exos builds a static one into the 32-bit
# compiler's own sysroot for GCC; this one is the system's shared library,
# and its libgmp.a is not copied over that one.
# ! CC_FOR_BUILD=gcc: GMP builds table generators that run on the build
# machine (see tools/gcclibs-exos/prepara-gcclibs.sh, point 1).
# ! THE CPU IN THE TRIPLET: GMP picks its assembly from it. i586 at 32 bit
# (EX-OS's base is the Pentium MMX, -march=pentium-mmx: no cmov), x86_64
# at 64. Its config.sub is a wrapper of configfsf.sub, which gets the exos
# line too.
# =============================================================================
NOME=gmp
VER=6.3.0
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/gmp/gmp-$VER.tar.xz

costruisci() {
    local H
    lib_per "$1"
    lib_sorgente
    sed -i -e 's/^\t| mint\* \\$/\t| mint* \\\n\t| exos* \\/' \
        -e 's/^\(\t *| .*\)| mint\* \\$/\1| mint* | exos* \\/' "$SRC/configfsf.sub"
    grep -q '| exos\*' "$SRC/configfsf.sub" || { echo "configfsf.sub: la riga di exos non entra"; exit 1; }
    case $BIT in 32) H=i586-pc-exos ;; 64) H=x86_64-pc-exos ;; esac
    mkdir -p "$B/obj"
    ( cd "$B/obj" && "$SRC/configure" --host=$H --build=x86_64-pc-linux-gnu \
        --prefix=/exos CC="$CC -std=gnu17" CC_FOR_BUILD=gcc AR=$AR RANLIB=$RANLIB \
        CFLAGS="$CFLAGS" --disable-shared --enable-static --with-pic ) > "$B/configura.log" 2>&1 \
        || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST"/lib/*.la
    lib_condivisa gmp 10 ""
    # only the .so goes to the sysroots: the static libgmp.a there is cc1's
    rm -f "$DEST/lib/libgmp.a"
    lib_fine
    # ! libgmp.la OF THE TOOLCHAIN named only that libgmp.a, and libtool
    # took it over the .so: libfilezilla came out with GMP linked inside.
    # Now it names both; the static one stays where it was.
    local S
    for S in "$CROSS/$T/lib" "$ALTRO/$T/lib"; do
        [ -f "$S/libgmp.la" ] || continue
        sed -i -e "s/^dlname=.*/dlname='libgmp.so.10'/" \
            -e "s/^library_names=.*/library_names='libgmp.so.10 libgmp.so'/" "$S/libgmp.la"
    done
}
lib_tutte "$1"
