#!/bin/bash
# =============================================================================
# tools/libidn-exos/costruisci.sh - GNU libidn (IDNA 2003) for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libidn-exos/costruisci.sh [32|64]      both by default
#
# libidn.so.12, the old libidn (idna.h), not libidn2: FileZilla's configure
# wants idna.h and idna_to_ascii_8z (voce 178). See
# tools/librerie-exos/comune.sh.
#
# The archive: libidn-1.44.tar.gz and .sig from https://ftp.gnu.org/gnu/libidn/,
# signature good from Simon Josefsson (B1D2BD1375BECB784CF4F8C4D73CF638C53C06BE).
# =============================================================================
NOME=libidn
VER=1.44
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libidn/libidn-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_config_sub
    mkdir -p "$B/obj"
    ( cd "$B/obj" && "$SRC/configure" --host=$T --build=x86_64-pc-linux-gnu \
        --prefix=/exos CC="$CC -std=gnu17" AR=$AR RANLIB=$RANLIB \
        CFLAGS="$CFLAGS" CPPFLAGS="-I$CROSS/$T/include" LDFLAGS="-L$CROSS/$T/lib" \
        --disable-shared --enable-static --with-pic --disable-doc --disable-valgrind-tests \
        --disable-java --disable-csharp --without-libiconv-prefix --without-libintl-prefix ) > "$B/configura.log" 2>&1 \
        || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST"/lib/*.la "$DEST/bin"
    lib_condivisa idn 12 "-lintl"
    lib_fine "$ARCHIVIO.sig"
}
lib_tutte "$1"
