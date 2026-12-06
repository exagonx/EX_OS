#!/bin/bash
# =============================================================================
# tools/graphene-exos/costruisci.sh - Graphene for EX-OS, 32 and 64 bit
# (voce 160: GTK 4's vectors and matrices)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/graphene-exos/costruisci.sh [32|64]     both by default
#
# libgraphene-1.0.so.0 with graphene-gobject (GTK 4 uses its GTypes), over
# GLib (tools/glib-exos). The SIMD path is chosen at build time: SSE2 at
# 64 bit, the scalar one at 32 (pentium-mmx has no SSE).
#
# The archive: graphene-1.10.8.tar.xz from
# https://download.gnome.org/sources/graphene/1.10/, sha256 equal to the
# release's graphene-1.10.8.sha256sum (a37bb0e7...279a).
# =============================================================================
NOME=graphene
VER=1.10.8
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/graphene/graphene-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    local I=$CROSS/$T/include L=$CROSS/$T/lib g sse=false
    for g in glib-2.0 gobject-2.0; do
        lib_pc "$B/pc" $g 2.90.2 "-I$I/glib-2.0" "-L$L -l$g -lglib-2.0"
    done
    [ "$1" = 64 ] && sse=true
    lib_meson_cross_oggi "$B/pc"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Dgobject_types=true -Dintrospection=disabled -Dtests=false -Dinstalled_tests=false \
        -Dgtk_doc=false -Dsse2=$sse -Darm_neon=false -Dgcc_vector=true \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    # graphene-config.h (the per-architecture one) next to graphene.h
    mv "$DEST/lib/graphene-1.0/include/graphene-config.h" "$DEST/include/graphene-1.0/" 2>/dev/null
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST/lib/graphene-1.0" "$DEST/libexec"
    # ! D36 (6/12/2026): the .so its own build makes, with upstream's
    # link options (-Bsymbolic...); relinked from the archive they were lost
    rm -f "$DEST"/lib/*.a
    lib_condivisa_sua graphene-1.0 0 "-lgobject-2.0 -lglib-2.0 -lm"
    lib_fine "$TP/graphene/graphene-$VER.sha256sum"
}
lib_tutte "$1"
