#!/bin/bash
# =============================================================================
# tools/gexiv2-exos/costruisci.sh - gexiv2 for EX-OS, 32 and 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/gexiv2-exos/costruisci.sh [32|64]     both by default
#
# Exiv2 with GObject, for GIMP and GEGL: libgexiv2.so.2, include/gexiv2,
# gexiv2-tool.
#
# ! 0.14, NOT THE NEWEST: GIMP 3.2.8 asks ">= 0.14.0, < 0.15.0" (gexiv2_maxver
# in its meson.build; 0.15 changed the API). 0.14.7 is the last of 0.14.
# No introspection (it runs target programs, D35), no Vala, no Python.
#
# The archive: gexiv2-0.14.7.tar.xz from
# https://download.gnome.org/sources/gexiv2/0.14/, sha256 equal to the
# release's gexiv2-0.14.7.sha256sum (373b67b2...c93d).
# =============================================================================
NOME=gexiv2
VER=0.14.7
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/gexiv2/gexiv2-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    local I=$CROSS/$T/include L=$CROSS/$T/lib
    lib_pc "$B/pc" glib-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lglib-2.0 -lintl"
    lib_pc "$B/pc" gobject-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" gio-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" exiv2 0.28.9 "-I$I" "-L$L -lexiv2"
    lib_meson_cross_oggi "$B/pc"
    # GExiv2-0.10.gir for GIMP, when GI is there
    lib_gi "$B/pc"
    local gir=false; [ "$GI" = enabled ] && gir=true
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Dtests=false -Dgtk_doc=false -Dintrospection=$gir -Dvapi=false -Dtools=true -Dpython3=false \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"; mkdir -p "$DEST/include" "$DEST/lib"
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    lib_gi_installa GExiv2-0.10
    rm -rf "$DEST/lib/pkgconfig"
    if ls "$DEST"/lib/libgexiv2.a > /dev/null 2>&1; then
        lib_condivisa gexiv2 2 "-lexiv2 -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl -lstdc++ -lgcc_s -lm"
    else
        # a shared_library in gexiv2/meson.build: its own
        lib_condivisa_sua gexiv2 2 "-lexiv2 -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl -lstdc++ -lgcc_s -lm"
    fi
    lib_fine
}
lib_tutte "$1"
