#!/bin/bash
# =============================================================================
# tools/libidn2-exos/costruisci.sh - libidn2 (international domain names) for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libidn2-exos/costruisci.sh [32|64]      both by default
#
# libidn2.so.0, for GnuTLS and so for FileZilla (voce 178). See
# tools/librerie-exos/comune.sh.
#
# The archive: libidn2-2.3.8.tar.gz and .sig from https://ftp.gnu.org/gnu/, signed by Simon Josefsson.
# =============================================================================
NOME=libidn2
VER=2.3.8
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libidn2/libidn2-2.3.8.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_config_sub
    mkdir -p "$B/obj"
    ( cd "$B/obj" && "$SRC/configure" --host=$T --build=x86_64-pc-linux-gnu \
        --prefix=/exos CC="$CC -std=gnu17" AR=$AR RANLIB=$RANLIB \
        CFLAGS="$CFLAGS" CPPFLAGS="-I$CROSS/$T/include" LDFLAGS="-L$CROSS/$T/lib" \
        --disable-shared --enable-static --with-pic --disable-doc --disable-valgrind-tests --with-libunistring-prefix=$CROSS/$T --without-libiconv-prefix ) > "$B/configura.log" 2>&1 \
        || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST"/lib/*.la "$DEST/bin"
    lib_condivisa idn2 0 "-lunistring -lintl"
    lib_fine
}
lib_tutte "$1"
