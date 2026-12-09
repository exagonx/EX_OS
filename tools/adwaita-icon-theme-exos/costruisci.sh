#!/bin/bash
# =============================================================================
# tools/adwaita-icon-theme-exos/costruisci.sh [32|64] - GNOME's icon theme,
# the one GTK 3 and GTK 4 draw their own buttons with (voce 171)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/adwaita-icon-theme-exos/costruisci.sh [32|64]     both by default
#
# GTK's default theme is Adwaita: the arrows of a GtkSpinButton, the "x" of
# a search entry, the menus' check marks, the file chooser's folders are its
# -symbolic icons. Without it they come out as the "missing image" square
# (glade-previewer on the .253, 8 December 2026). Data only, the same at 32
# and 64 bit.
#
# ! THE -symbolic ICONS ARE SVG. GTK 4.24 draws them itself (gtk/svg). GTK 3
# goes through gdk-pixbuf, which reads SVG with librsvg's loader
# (tools/librsvg-exos: lib/gdk-pixbuf-2.0) - 64 bit only until Rust runs at
# 32 (voce 159): there GTK 3 still shows the PNG ones only.
# ! NO CURSORS: Adwaita/cursors are X11 cursors (and links to them); ExWin
# draws its own pointer, and they are 900 files.
# ! LINKS BECOME COPIES (cp -L, as fontconfig's conf.d): the repository
# carries files.
# ! icon-theme.cache is made here with the host's gtk-update-icon-cache (the
# format is the same on every architecture, as gschemas.compiled in su-cd.sh):
# GTK then finds an icon without reading 800 file names. GTK ignores a cache
# older than its folder, so a theme changed by hand still works, slower.
#
# The archive: adwaita-icon-theme-51.0.tar.xz from
# https://download.gnome.org/sources/adwaita-icon-theme/51/, checked against
# GNOME's adwaita-icon-theme-51.0.sha256sum next to it.
# =============================================================================
NOME=adwaita-icon-theme
VER=51.0
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/adwaita-icon-theme/adwaita-icon-theme-$VER.tar.xz
SOMME=$TP/adwaita-icon-theme/adwaita-icon-theme-$VER.sha256sum

costruisci() {
    lib_per "$1"
    [ -f "$SOMME" ] || manca "$SOMME" "https://download.gnome.org/sources/adwaita-icon-theme/${VER%%.*}/"
    ( cd "$(dirname "$ARCHIVIO")" && grep " $(basename "$ARCHIVIO")\$" "$SOMME" | sha256sum -c --quiet ) \
        || { echo "adwaita: l'archivio non corrisponde a $SOMME"; exit 1; }
    command -v gtk-update-icon-cache > /dev/null 2>&1 || command -v gtk4-update-icon-cache > /dev/null 2>&1 \
        || manca "gtk-update-icon-cache sull'host" "sudo apt install gtk-update-icon-cache"
    lib_sorgente
    # nothing to compile: the host's meson copies (its install script, the
    # cache, is skipped with a DESTDIR: made below)
    ( unset CC CXX AR RANLIB STRIP CFLAGS
      meson setup "$B/obj" "$SRC" --prefix=/exos && meson install -C "$B/obj" --destdir "$OUT" ) \
        > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    local A=$DEST/share/icons/Adwaita
    [ -f "$A/index.theme" ] || { echo "adwaita: manca index.theme"; exit 1; }
    rm -rf "$A/cursors" "$DEST/share/pkgconfig" "$DEST/share/licenses"
    # the links (folder-open.svg...) as copies of what they point to
    find "$A" -type l | while read -r l; do
        cp --remove-destination "$(readlink -f "$l")" "$l" || exit 1
    done
    [ -z "$(find "$A" -type l)" ] || { echo "adwaita: restano collegamenti"; exit 1; }
    local C
    C=$(command -v gtk-update-icon-cache || command -v gtk4-update-icon-cache)
    "$C" -q -t -f "$A" || exit 1
    [ -s "$A/icon-theme.cache" ] || { echo "adwaita: icon-theme.cache vuota"; exit 1; }
    # the licences next to the sources (CC-BY-SA 3.0 and LGPL 3)
    mkdir -p "$DEST/src/$NOME"
    cp -p "$SRC"/COPYING* "$DEST/src/$NOME/"
    lib_fine "$SOMME"
}
lib_tutte "$1"
