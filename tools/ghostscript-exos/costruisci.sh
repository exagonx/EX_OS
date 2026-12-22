#!/bin/bash
# =============================================================================
# tools/ghostscript-exos/costruisci.sh - Ghostscript for EX-OS, 32 and 64 bit
# (voce 186)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/ghostscript-exos/costruisci.sh [32|64]     both by default
#
# PostScript, EPS and PDF: libgs.so.10 for GIMP's file-ps plug-in, and gs.
# Ghostscript is AGPL-3.0 (the user, 21 December 2026: "si porta
# ghostscript"): its own package, which only GIMP wants.
#
# Fonts and PostScript resources in ROM (compile-inits, the default): gs
# needs no Resource/ folder on the disk. On the system's zlib, libpng,
# libjpeg, libtiff, FreeType, OpenJPEG and Brotli - their copies in the
# archive are removed before configure. Little CMS stays the archive's
# lcms2mt (the thread-safe fork Ghostscript requires) and jbig2dec its own.
# No X11, GTK, CUPS, D-Bus, fontconfig, libpaper, IJS, OCR (tesseract).
# The cross build: configure runs itself again for the build machine's
# helper programs (genconf, mkromfs...) with CCAUX, and derives arch.h
# from the target's types. FreeType 2.15.0 is "26.4.20" for pkg-config
# (libtool's version, as its own freetype2.pc says). PKGCONFIG given: when
# cross compiling configure throws the build machine's pkg-config away, and
# its fallback test fails on any FreeType x.y.0 (FREETYPE_PATCH < 2); here
# it reads only the .pc of $B/pc.
#
# The archive: ghostscript-10.08.1.tar.xz from
# https://github.com/ArtifexSoftware/ghostpdl-downloads/releases, checked
# against the release's SHA512SUMS; sha256 d0fd005b...44eca8 kept next to it.
# =============================================================================
NOME=ghostscript
VER=10.08.1
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/ghostscript/ghostscript-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_config_sub
    rm -rf "$SRC"/{zlib,libpng,jpeg,tiff,freetype,openjpeg,brotli,tesseract,leptonica,cups/libs}
    # ! configure gives the flags of a shared libgs (-fPIC, -shared, the
    # soname), the compiler's and the install-shared target by system name:
    # exos fell in none, and libgs.so.10 was linked as a program (main
    # undefined). EX-OS goes with Linux, as config.sub's list above
    sed -i 's/^\([[:space:]]*\)\*-linux\*|\*-gnu)$/\1*-linux*|*-gnu|*-exos*)/' "$SRC/configure"
    [ "$(grep -c -- '-gnu|\*-exos\*)$' "$SRC/configure")" -ge 3 ] || { echo "ghostscript: configure non riconosce exos"; exit 1; }
    local I="$CROSS/$T/include" L="$CROSS/$T/lib"
    local P="$B/pc"
    mkdir -p "$P"
    lib_pc "$P" freetype2 26.4.20 "-I$I/freetype2" "-L$L -lfreetype"
    lib_pc "$P" libpng 1.6.59 "-I$I" "-L$L -lpng16"
    lib_pc "$P" libtiff-4 4.7.2 "-I$I" "-L$L -ltiff"
    lib_pc "$P" libopenjp2 2.5.4 "-I$I/openjpeg-2.5" "-L$L -lopenjp2"
    lib_pc "$P" libbrotlienc 1.2.1 "-I$I" "-L$L -lbrotlienc -lbrotlicommon"
    lib_pc "$P" libbrotlidec 1.2.1 "-I$I" "-L$L -lbrotlidec -lbrotlicommon"
    lib_pc "$P" zlib 1.3.2 "-I$I" "-L$L -lz"
    lib_pc "$P" libjpeg 3.2.1 "-I$I" "-L$L -ljpeg"
    ( cd "$SRC" && PKG_CONFIG_LIBDIR="$P" PKG_CONFIG_PATH= ./configure --host=$T --build="$(./config.guess)" \
        --prefix=/exos CC=$CC AR=$AR RANLIB=$RANLIB CFLAGS="$CFLAGS" \
        CPPFLAGS="-I$I -I$I/freetype2 -I$I/openjpeg-2.5" LDFLAGS="-L$L" \
        CCAUX=gcc CFLAGSAUX="-O2" PKGCONFIG=pkg-config \
        --disable-cups --disable-gtk --without-x --disable-dbus --disable-fontconfig \
        --without-libpaper --without-ijs --without-tesseract --without-pcl --without-xps \
        --without-gpdl --without-urf --disable-contrib --with-system-libtiff \
        --disable-sse2 --disable-neon ) \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    make -C "$SRC" -j4 so > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$SRC" soinstall DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    # gs is gsc (the program on libgs.so); the conversion scripts call gs.
    # Out: gsx (GTK display), the printer and lpr scripts, docs, man pages.
    # share/ghostscript stays: the PostScript utilities ps2epsi and co. run
    mv "$DEST/bin/gsc" "$DEST/bin/gs"
    ( cd "$DEST/bin" && rm -f gsx gsbj gsdj gsdj500 gslj gslp gsnd lprsetup.sh unix-lpr.sh pphs dvipdf )
    rm -rf "$DEST/share/doc" "$DEST/share/man"
    lib_condivisa_sua gs 10 "-ltiff -lpng16 -lbrotlidec -lbrotlienc -lbrotlicommon -ljpeg -lz -lfreetype -lopenjp2 -lm"
    lib_fine "$ARCHIVIO.sha256"
}
lib_tutte "$1"
