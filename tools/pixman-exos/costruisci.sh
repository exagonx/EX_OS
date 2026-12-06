#!/bin/bash
# =============================================================================
# tools/pixman-exos/costruisci.sh - pixman for EX-OS, 32 and 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/pixman-exos/costruisci.sh [32|64]     both by default
#
# The pixel engine under cairo (GTK3, GTK4, GIMP): compositing, scaling,
# trapezoids. libpixman-1.so.0, headers in include/pixman-1. Until now only
# inside ExOffice; this is the system's one.
#
# ! MMX, SSE2 AND SSSE3 ARE CHOSEN AT RUN TIME: pixman builds those paths in
# objects of their own and picks them with cpuid, so the 32-bit library
# still starts on the base CPU (pentium-mmx, no SSE2) and goes faster where
# the CPU has more.
#
# The archive: pixman-0.46.4.tar.gz from https://cairographics.org/releases/,
# sha512 equal to the release's pixman-0.46.4.tar.gz.sha512 (10ddb88b...).
# =============================================================================
NOME=pixman
VER=0.46.4
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/pixman/pixman-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_meson_cross
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=static \
        -Dmmx=enabled -Dsse2=enabled -Dssse3=enabled -Dgnu-inline-asm=enabled \
        -Dopenmp=disabled -Dgtk=disabled -Dlibpng=disabled -Dtests=disabled -Ddemos=disabled \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig"
    lib_condivisa pixman-1 0 "-lm"
    lib_fine
}
lib_tutte "$1"
