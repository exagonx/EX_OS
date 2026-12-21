#!/bin/bash
# =============================================================================
# tools/libmng-exos/costruisci.sh - libmng (MNG animations) for EX-OS, 32 and
# 64 bit (voce 186)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libmng-exos/costruisci.sh [32|64]     both by default
#
# Multiple-image Network Graphics, PNG's animated cousin, for GIMP's
# file-mng plug-in (it writes MNG): libmng.so.2, libmng.h. On zlib, libjpeg
# (JNG) and Little CMS 2. libtool links the .so (lib_libtool_exos).
#
# The archive: libmng-2.0.3.tar.xz from
# https://sourceforge.net/projects/libmng/files/libmng-devel/2.0.3/, sha256
# 4a462fdd...dbb57dd3 equal to the one SourceForge lists, kept next to it.
# The last release (2015): the format has not moved since.
# =============================================================================
NOME=libmng
VER=2.0.3
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libmng/libmng-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    # ! the 2.0.3 archive was packed after a configure in place: its
    # config.status, Makefile, config.h and libtool stop an out-of-tree one
    rm -f "$SRC"/config.status "$SRC"/config.log "$SRC"/config.h "$SRC"/stamp-h1 \
          "$SRC"/Makefile "$SRC"/libtool "$SRC"/libmng.pc
    lib_config_sub
    lib_libtool_exos "$SRC/configure"
    local I="$CROSS/$T/include" L="$CROSS/$T/lib"
    mkdir -p "$B/obj"
    ( cd "$B/obj" && "$SRC/configure" --host=$T --build="$("$SRC/config.guess")" \
        --prefix=/exos CC=$CC AR=$AR RANLIB=$RANLIB CFLAGS="$CFLAGS" \
        CPPFLAGS="-I$I" LDFLAGS="-L$L" \
        --enable-shared --disable-static --with-zlib --with-jpeg --with-lcms2 --without-lcms ) \
        > "$B/configura.log" 2>&1 || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j3 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST/lib/cmake" "$DEST"/lib/*.la "$DEST"/lib/*.a
    lib_condivisa_sua mng 2 "-lz -ljpeg -llcms2 -lm"
    lib_fine "$ARCHIVIO.sha256"
}
lib_tutte "$1"
