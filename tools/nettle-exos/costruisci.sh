#!/bin/bash
# =============================================================================
# tools/nettle-exos/costruisci.sh - Nettle (crypto primitives) for EX-OS,
# 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/nettle-exos/costruisci.sh [32|64]      both by default
#
# libnettle.so.9 (hashes, ciphers) and libhogweed.so.7 (public key, on
# tools/gmp-exos) for GnuTLS and libfilezilla (voce 178). See
# tools/librerie-exos/comune.sh.
#
# The archive: nettle-4.0.tar.gz and .sig from https://ftp.gnu.org/gnu/nettle/,
# signed by Niels Moller. 4.0 changed the API (the digest functions lost
# their length argument): GnuTLS 3.8.14 and libfilezilla 0.59 both build
# with it.
# ! fat (the default on x86): the assembly for AES-NI, SHA-NI, PCLMUL is
# chosen at start-up from cpuid, so one library serves the Pentium MMX and
# a modern machine.
# =============================================================================
NOME=nettle
VER=4.0
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/nettle/nettle-$VER.tar.gz

costruisci() {
    local G
    lib_per "$1"
    G=$TC/gmp-exos$BIT/exos
    [ -f "$G/lib/libgmp.so.10" ] || manca "GMP a $BIT bit" "tools/gmp-exos/costruisci.sh $BIT"
    lib_sorgente
    lib_config_sub
    mkdir -p "$B/obj"
    ( cd "$B/obj" && "$SRC/configure" --host=$T --build=x86_64-pc-linux-gnu \
        --prefix=/exos CC="$CC -std=gnu17" CC_FOR_BUILD=gcc AR=$AR RANLIB=$RANLIB \
        CFLAGS="$CFLAGS" CPPFLAGS="-I$G/include" LDFLAGS="-L$G/lib" \
        --disable-shared --enable-static --disable-documentation --disable-openssl ) > "$B/configura.log" 2>&1 \
        || { tail -20 "$B/configura.log"; exit 1; }
    grep -q "Public key crypto: *yes" "$B/configura.log" || { echo "nettle: senza hogweed (GMP non trovato)"; grep -i "public key\|gmp" "$B/configura.log" | tail -5; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST"/lib/*.la "$DEST/bin"
    cp -p "$G/lib/libgmp.so.10" "$DEST/lib/"
    lib_condivisa nettle 9 ""
    lib_condivisa hogweed 7 "-lnettle -lgmp"
    rm -f "$DEST/lib/libgmp.so.10"
    lib_fine
}
lib_tutte "$1"
