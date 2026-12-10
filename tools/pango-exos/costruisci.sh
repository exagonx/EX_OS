#!/bin/bash
# =============================================================================
# tools/pango-exos/costruisci.sh - Pango for EX-OS, 32 and 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/pango-exos/costruisci.sh [32|64]     both by default
#
# Text layout for GTK3, GTK4 and GIMP: libpango-1.0.so.0, libpangoft2-1.0.so.0
# (fonts through fontconfig and FreeType), libpangocairo-1.0.so.0 (drawing
# with cairo), headers in include/pango-1.0. Shaping by HarfBuzz, bidi by
# FriBidi. No Xft (no X11), no libthai, no introspection data.
#
# Needs GLib, cairo, FriBidi (tools/glib-exos, cairo-exos, fribidi-exos),
# HarfBuzz, fontconfig and FreeType of the sysroot.
#
# The archive: pango-1.58.3.tar.xz from
# https://download.gnome.org/sources/pango/1.58/, sha256 equal to the
# release's pango-1.58.3.sha256sum.
# =============================================================================
NOME=pango
VER=1.58.3
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/pango/pango-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    local I=$CROSS/$T/include L=$CROSS/$T/lib g
    for g in glib-2.0 gobject-2.0 gio-2.0 gmodule-2.0; do
        lib_pc "$B/pc" $g 2.90.2 "-I$I/glib-2.0" "-L$L -l$g -lglib-2.0"
    done
    lib_pc "$B/pc" harfbuzz 15.0.0 "-I$I/harfbuzz" "-L$L -lharfbuzz"
    lib_pc "$B/pc" fribidi 1.0.18 "-I$I/fribidi" "-L$L -lfribidi"
    lib_pc "$B/pc" fontconfig 2.18.4 "-I$I" "-L$L -lfontconfig"
    lib_pc "$B/pc" freetype2 26.5.20 "-I$I/freetype2 -I$I" "-L$L -lfreetype"
    lib_pc "$B/pc" cairo 1.18.6 "-I$I/cairo" "-L$L -lcairo"
    lib_pc "$B/pc" cairo-ft 1.18.6 "-I$I/cairo -I$I/freetype2" "-L$L -lcairo"
    lib_pc "$B/pc" cairo-gobject 1.18.6 "-I$I/cairo" "-L$L -lcairo-gobject -lcairo"
    lib_pc "$B/pc" pixman-1 0.46.4 "-I$I/pixman-1" "-L$L -lpixman-1"
    lib_meson_cross_oggi "$B/pc"
    # Pango-1.0.gir and PangoCairo, PangoFT2 for GTK's and GIMP's, when GI is
    # there; its .gir includes HarfBuzz-0.0, libharfbuzz-gobject's
    lib_gi "$B/pc"
    [ "$GI" = enabled ] && lib_pc "$B/pc" harfbuzz-gobject 15.0.0 "-I$I/harfbuzz" "-L$L -lharfbuzz-gobject -lharfbuzz"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Dfontconfig=enabled -Dfreetype=enabled -Dcairo=enabled -Dxft=disabled \
        -Dlibthai=disabled -Dsysprof=disabled -Dintrospection=$GI \
        -Ddocumentation=false -Dman-pages=false -Dbuild-testsuite=false -Dbuild-examples=false \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    lib_gi_installa Pango-1.0 PangoCairo-1.0 PangoFT2-1.0
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST/bin"
    mkdir -p "$DEST/bin"
    # ! D36 (6/12/2026): the .so its own build makes, with upstream's
    # link options (-Bsymbolic...); relinked from the archive they were lost
    rm -f "$DEST"/lib/*.a
    lib_condivisa_sua pango-1.0 0 "-lharfbuzz -lfribidi -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lm"
    lib_condivisa_sua pangoft2-1.0 0 "-lpango-1.0 -lharfbuzz -lfontconfig -lfreetype -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lm"
    lib_condivisa_sua pangocairo-1.0 0 "-lpangoft2-1.0 -lpango-1.0 -lcairo -lharfbuzz -lfontconfig -lfreetype -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lm"
    lib_fine
}
lib_tutte "$1"
