#!/bin/bash
# =============================================================================
# tools/atk-exos/costruisci.sh - ATK for EX-OS, 32 and 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/atk-exos/costruisci.sh [32|64]     both by default
#
# The accessibility interfaces GTK3 implements on its widgets:
# libatk-1.0.so.0, headers in include/atk-1.0. ATK lives in at-spi2-core
# since 2.46; atk_only builds the library alone.
#
# ! WHAT IS LEFT OUT IS WHAT EX-OS DOES NOT HAVE: libatspi and the
# at-spi2-atk bridge carry ATK's information to screen readers over D-Bus,
# and EX-OS has no D-Bus (the same gap as Exilla's accessibility, D20b in
# domande-per-domani.txt). When it has one, the same archive builds them.
#
# Needs GLib (tools/glib-exos).
#
# The archive: at-spi2-core-2.62.2.tar.xz from
# https://download.gnome.org/sources/at-spi2-core/2.62/, sha256 equal to the
# release's at-spi2-core-2.62.2.sha256sum.
# =============================================================================
NOME=atk
VER=2.62.2
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/at-spi2-core/at-spi2-core-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    local I=$CROSS/$T/include L=$CROSS/$T/lib g
    for g in glib-2.0 gobject-2.0 gio-2.0 gmodule-2.0; do
        lib_pc "$B/pc" $g 2.90.2 "-I$I/glib-2.0" "-L$L -l$g -lglib-2.0"
    done
    # looked for even with atk_only (the bus daemon's, not linked by ATK)
    lib_pc "$B/pc" libxml-2.0 2.15.4 "-I$I/libxml2" "-L$L -lxml2"
    lib_meson_cross_oggi "$B/pc"
    # Atk-1.0.gir for GIMP, when GI is there
    lib_gi "$B/pc"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Datk_only=true -Dintrospection=$GI -Ddocs=false -Dx11=disabled \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    lib_gi_installa Atk-1.0
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig"
    # ! D36: the .so its own build makes (9 December 2026: the introspection
    # dumper, linked to the archive, exported none of ATK's types)
    rm -f "$DEST"/lib/*.a
    lib_condivisa_sua atk-1.0 0 "-lgobject-2.0 -lglib-2.0 -lintl"
    lib_fine
}
lib_tutte "$1"
