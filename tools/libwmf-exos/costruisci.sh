#!/bin/bash
# =============================================================================
# tools/libwmf-exos/costruisci.sh - libwmf (Windows Metafiles) for EX-OS, 32
# and 64 bit (voce 186)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libwmf-exos/costruisci.sh [32|64]     both by default
#
# WMF drawings for GIMP's file-wmf plug-in: libwmf.so.0 and libwmflite.so.0,
# headers libwmf/*.h, the 35 standard Type 1 fonts and their fontmap in
# share/libwmf (a WMF names its fonts, libwmf draws them with FreeType from
# there). On FreeType, expat (the fontmap), zlib, libpng and libjpeg; its
# own copy of GD inside libwmf. No X11, no gdk-pixbuf loader, no programs.
#
# The archive: libwmf-0.2.17.tar.gz from
# https://github.com/caolanm/libwmf/releases (the maintained line), sha256
# 87691502...74ed0519 equal to GitHub's digest, kept next to it.
# =============================================================================
NOME=libwmf
VER=0.2.17
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libwmf/libwmf-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_config_sub
    lib_libtool_exos "$SRC/configure"
    local I="$CROSS/$T/include" L="$CROSS/$T/lib"
    mkdir -p "$B/obj"
    ( cd "$B/obj" && "$SRC/configure" --host=$T --build="$("$SRC/config.guess")" \
        --prefix=/exos CC=$CC AR=$AR RANLIB=$RANLIB CFLAGS="$CFLAGS" \
        CPPFLAGS="-I$I -I$I/freetype2" LDFLAGS="-L$L" \
        FREETYPE_CFLAGS="-I$I/freetype2" FREETYPE_LIBS="-L$L -lfreetype" \
        --enable-shared --disable-static --without-x --disable-pixbuf \
        --with-expat="$CROSS/$T" --without-libxml2 --with-freetype="$CROSS/$T" \
        --with-zlib="$CROSS/$T" --with-png="$CROSS/$T" --with-jpeg="$CROSS/$T" \
        --with-fontdir=/exos/share/libwmf/fonts --with-sysfontmap=/exos/share/libwmf/fonts/fontmap ) \
        > "$B/configura.log" 2>&1 || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j3 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    # share/libwmf (the fonts) STAYS: libwmf opens them while it draws
    rm -rf "$DEST/share/doc" "$DEST/lib/pkgconfig" "$DEST"/lib/*.la "$DEST"/lib/*.a "$DEST/bin"
    mkdir -p "$DEST/bin"
    lib_condivisa_sua wmflite-0.2 7 "-lm"
    lib_condivisa_sua wmf-0.2 7 "-lwmflite-0.2 -lfreetype -lexpat -ljpeg -lpng16 -lz -lm"
    # -lwmf, -lwmflite: libtool pointed them at the long names just renamed
    ln -sf libwmf-0.2.so "$DEST/lib/libwmf.so"
    ln -sf libwmflite-0.2.so "$DEST/lib/libwmflite.so"
    lib_fine "$ARCHIVIO.sha256"
}
lib_tutte "$1"
