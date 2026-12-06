#!/bin/bash
# =============================================================================
# tools/cairo-exos/costruisci.sh - cairo for EX-OS, 32 and 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/cairo-exos/costruisci.sh [32|64]     both by default
#
# The 2D drawing library under GTK3, GTK4, Pango and GIMP: libcairo.so.2
# (image surfaces over pixman, FreeType and fontconfig fonts, PNG) and
# libcairo-gobject.so.2 (cairo's types for GObject: GTK3 needs it), headers
# in include/cairo. No X11, no XCB, no Quartz: on EX-OS GTK draws into image
# surfaces and the GDK backend hands them to wserver (voce 160, B).
#
# Needs GLib (tools/glib-exos) for cairo-gobject, pixman (tools/pixman-exos),
# freetype, fontconfig, libpng and zlib of the sysroot.
#
# The archive: cairo-1.18.6.tar.xz from https://cairographics.org/releases/,
# sha256 equal to the release's cairo-1.18.6.tar.xz.sha256sum (1c767308...57d4).
# =============================================================================
NOME=cairo
VER=1.18.6
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/cairo/cairo-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    local I=$CROSS/$T/include L=$CROSS/$T/lib
    lib_pc "$B/pc" pixman-1 0.46.4 "-I$I/pixman-1" "-L$L -lpixman-1"
    lib_pc "$B/pc" freetype2 26.5.20 "-I$I/freetype2 -I$I" "-L$L -lfreetype"
    lib_pc "$B/pc" fontconfig 2.18.4 "-I$I" "-L$L -lfontconfig"
    lib_pc "$B/pc" libpng 1.6.59 "-I$I/libpng16" "-L$L -lpng16"
    lib_pc "$B/pc" zlib 1.3.2 "" "-lz"
    lib_pc "$B/pc" glib-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lglib-2.0"
    lib_pc "$B/pc" gobject-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgobject-2.0 -lglib-2.0"
    lib_meson_cross_oggi "$B/pc"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Dfreetype=enabled -Dfontconfig=enabled -Dpng=enabled -Dzlib=enabled -Dglib=enabled \
        -Dxlib=disabled -Dxcb=disabled -Dxlib-xcb=disabled -Dquartz=disabled -Ddwrite=disabled \
        -Dtee=enabled -Dspectre=disabled -Dlzo=disabled -Dgtk2-utils=disabled \
        -Dsymbol-lookup=disabled -Dtests=disabled -Dgtk_doc=false \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST/bin"
    mkdir -p "$DEST/bin"
    # ! D36 (6/12/2026): the .so its own build makes, with upstream's
    # link options (-Bsymbolic...); relinked from the archive they were lost
    rm -f "$DEST"/lib/*.a
    lib_condivisa_sua cairo 2 "-lpixman-1 -lfontconfig -lfreetype -lpng16 -lz -lm"
    lib_condivisa_sua cairo-gobject 2 "-lcairo -lgobject-2.0 -lglib-2.0"
    # the script interpreter (GTK 4 replays its render nodes with it): until
    # 6/12/2026 only the archive, and a static one drags zlib, FreeType and fontconfig
    # into every library that links it
    lib_condivisa_sua cairo-script-interpreter 2 "-lcairo -lfontconfig -lfreetype -lz -lm"
    lib_fine
}
lib_tutte "$1"
