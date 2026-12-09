#!/bin/bash
# =============================================================================
# tools/hicolor-icon-theme-exos/costruisci.sh [32|64] - the fallback icon
# theme of freedesktop.org for EX-OS (voce 171)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/hicolor-icon-theme-exos/costruisci.sh [32|64]     both by default
#
# Every icon theme falls back on hicolor, and GTK looks for it by name: without
# its index.theme glade-previewer on the .253 said "Could not find the icon
# 'system-help-symbolic'. The 'hicolor' theme was not found either" (8
# December 2026). On Linux it is a package the distribution "recommends" with
# GTK; here the distribution is us. Data only: share/icons/hicolor/index.theme
# and its empty size/context folders (the applications put their icons there:
# gtk3-demo, Glade...).
#
# The archive: hicolor-icon-theme-0.18.tar.xz from
# https://icon-theme.freedesktop.org/releases/, sha256 db0e50a8...81d7, the
# same as Debian's hicolor-icon-theme_0.18.orig.tar.xz (.dsc of 0.18-2).
# =============================================================================
NOME=hicolor-icon-theme
VER=0.18
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/hicolor-icon-theme/hicolor-icon-theme-$VER.tar.xz
SHA=db0e50a80aa3bf64bb45cbca5cf9f75efd9348cf2ac690b907435238c3cf81d7

costruisci() {
    lib_per "$1"
    echo "$SHA  $ARCHIVIO" | sha256sum -c --quiet || { echo "hicolor: l'archivio non e' quello della 0.18"; exit 1; }
    lib_sorgente
    # nothing to compile: the host's meson only lays out the folders
    ( unset CC CXX AR RANLIB STRIP CFLAGS
      meson setup "$B/obj" "$SRC" --prefix=/exos && meson install -C "$B/obj" --destdir "$OUT" ) \
        > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share/pkgconfig"
    [ -f "$DEST/share/icons/hicolor/index.theme" ] || { echo "hicolor: manca index.theme"; exit 1; }
    # the network repository carries files only: the 350 empty folders never
    # reach a machine, and need not - GTK skips a folder that is missing, and
    # a program's own install makes the one it writes into
    lib_fine
}
lib_tutte "$1"
