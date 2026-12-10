#!/bin/bash
# =============================================================================
# tools/babl-exos/costruisci.sh - babl for EX-OS, 32 and 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/babl-exos/costruisci.sh [32|64]     both by default
#
# Pixel formats and their conversions, under GEGL and GIMP.
# libbabl-0.1.so.0, include/babl-0.1, the extensions in lib/babl-0.1 (the
# conversions it loads at start, the SSE2/SSE4.1/AVX2 ones only where the CPU
# has them), with lcms2 for ICC profiles.
#
# ! BUILT SHARED, NOT STATIC THEN SHARED: the extensions are modules linked
# with babl (link_with in extensions/meson.build); from a static babl every
# module would get its own copy, and its own tables of formats, beside the
# program's - the fault GTK 3's input methods had.
#
# The archive: babl-0.1.128.tar.xz from https://download.gimp.org/pub/babl/0.1/,
# sha256 equal to the line of that folder's SHA256SUMS (e676507b...be73e).
# =============================================================================
NOME=babl
VER=0.1.128
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/babl/babl-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    local I=$CROSS/$T/include L=$CROSS/$T/lib
    lib_pc "$B/pc" lcms2 2.20 "-I$I" "-L$L -llcms2"
    lib_meson_cross_oggi "$B/pc"
    # Babl-0.1.gir for GIMP (libgimp includes it), when GI is there
    lib_gi "$B/pc"
    local gir=false; [ "$GI" = enabled ] && gir=true
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Dwith-docs=false -Denable-gir=$gir -Denable-vapi=false -Dgi-docgen=disabled \
        -Dwith-lcms=enabled \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"; mkdir -p "$DEST/include" "$DEST/lib"
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    lib_gi_installa Babl-0.1
    rm -rf "$DEST/lib/pkgconfig" "$DEST/share"
    lib_condivisa_sua babl-0.1 0 "-llcms2 -lm"
    ls "$DEST"/lib/babl-0.1/*.so > /dev/null 2>&1 || { echo "babl: nessuna estensione in lib/babl-0.1"; exit 1; }
    lib_fine
}
lib_tutte "$1"
