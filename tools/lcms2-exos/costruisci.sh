#!/bin/bash
# =============================================================================
# tools/lcms2-exos/costruisci.sh - Little CMS 2 for EX-OS, 32 and 64 bit
# (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/lcms2-exos/costruisci.sh [32|64]     both by default
#
# Colour management (ICC profiles), asked by GIMP, GEGL and babl.
# liblcms2.so.2, include/lcms2.h. The fast float and threaded plugins stay
# out: GPL 3, and nobody here asks them.
#
# The archive: lcms2-2.20.tar.gz from
# https://github.com/mm2/Little-CMS/releases/tag/lcms2.20, sha256 equal to
# the digest of the release (18ff5504...6b9).
# =============================================================================
NOME=lcms2
VER=2.20
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/lcms2/lcms2-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_meson_cross_oggi
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=static \
        -Dtests=disabled -Dutils=false -Djpeg=disabled -Dtiff=disabled \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig"
    lib_condivisa lcms2 2 "-lm"
    lib_fine
}
lib_tutte "$1"
