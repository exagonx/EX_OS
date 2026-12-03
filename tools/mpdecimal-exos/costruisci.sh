#!/bin/bash
# =============================================================================
# tools/mpdecimal-exos/costruisci.sh - libmpdec for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/mpdecimal-exos/costruisci.sh [32|64]     both by default
#
# Arbitrary precision decimal floating point (IEEE 754-2008). Python's
# _decimal is built on it (tools/python-exos, voce 144, the user's list of
# 2/12/2026): without it `decimal` falls back to the pure-Python _pydecimal,
# a hundred times slower. libmpdec.so.4 (-lmpdec), header mpdecimal.h.
# CPython 3.15 still carries a libmpdec 2.5.1 of its own, deprecated: the
# system one is used (--with-system-libmpdec), the latest release.
#
# The archive: mpdecimal-4.0.1.tar.gz from bytereef.org. The project has no
# public git and no signature: its SHA-256 is published on the download
# page (https, https://www.bytereef.org/mpdecimal/download.html) and checked
# here; seen equal on 2 December 2026.
# =============================================================================
NOME=mpdecimal
VER=4.0.1
SHA256=96d33abb4bb0070c7be0fed4246cd38416188325f820468214471938545b1ac8
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/mpdecimal/mpdecimal-$VER.tar.gz

costruisci() {
    lib_per "$1"
    [ "$(sha256sum "$ARCHIVIO" | cut -c1-64)" = "$SHA256" ] ||
        { echo "mpdecimal: $ARCHIVIO non e' quello pubblicato (SHA-256)"; exit 1; }
    lib_sorgente
    lib_config_sub
    # the C library only: the C++ one (libmpdec++) nobody here asks for
    ( cd "$SRC" && ./configure --host=$T --build="$(build-aux/config.guess 2>/dev/null || ./config.guess)" \
        --prefix=/exos --disable-cxx --disable-shared --enable-static \
        CC=$CC AR=$AR RANLIB=$RANLIB CFLAGS="$CFLAGS" ) \
        > "$B/configura.log" 2>&1 || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$SRC" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$SRC" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig"
    lib_condivisa mpdec 4 "-lm"
    mkdir -p "$DEST/lib/pkgconfig"
    printf 'prefix=%s\nlibdir=${prefix}/lib\nincludedir=${prefix}/include\nName: libmpdec\nDescription: Library for arbitrary precision decimal floating point arithmetic (EX-OS)\nVersion: %s\nLibs: -L${libdir} -lmpdec\nLibs.private: -lm\nCflags: -I${includedir}\n' \
        "$CROSS/$T" "$VER" > "$DEST/lib/pkgconfig/libmpdec.pc"
    lib_fine
    for S in "$CROSS/$T" "$ALTRO/$T"; do
        [ -d "$S/lib" ] || continue
        mkdir -p "$S/lib/pkgconfig"
        sed "s|^prefix=.*|prefix=$S|" "$DEST/lib/pkgconfig/libmpdec.pc" > "$S/lib/pkgconfig/libmpdec.pc"
    done
}
lib_tutte "$1"
