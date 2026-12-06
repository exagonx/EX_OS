#!/bin/bash
# =============================================================================
# tools/glade-exos/costruisci.sh - Glade for EX-OS, 32 and 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/glade-exos/costruisci.sh [32|64]     both by default
#
# The interface designer of GTK 3: bin/glade, libgladeui-2.so.13 (its
# widgets catalog engine, shared_library in gladeui/meson.build), the GTK
# catalog module lib/glade/modules/libgladegtk.so, share/glade (catalogs,
# pictures).
#
# Over GTK 3 with the ExWin backend (tools/gtk3-exos), GLib, libxml2. Left
# out: introspection (needs g-ir-scanner running the target's code), the
# GJS, Python and WebKit catalogs (none of them on EX-OS), the man pages
# (xsltproc and DocBook on the build machine for a page nobody reads with
# `help`).
#
# The archive: glade-3.40.0.tar.xz from
# https://download.gnome.org/sources/glade/3.40/, sha256 equal to the
# release's glade-3.40.0.sha256sum (31c9adae...3d9c). The clone in glade/
# (branch exos-3.40.0) is the same tag, for reading and for patches.
# exos-3.40.0.patch: meson.build ran a test program for one line of its
# summary (TLS support), which no cross build can run.
# =============================================================================
NOME=glade
VER=3.40.0
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/glade/glade-$VER.tar.xz
# the clone glade/ (branch exos-3.40.0) against the tag: git diff there
PATCH=$R/tools/glade-exos/exos-$VER.patch

# ! THE MANUAL WANTS ITSTOOL (help/meson.build, gnome.yelp: the translated
# pages are made with it, and Glade has no option to leave them out):
# lib_itstool in comune.sh (Debian has none on this machine).
costruisci() {
    for p in meson ninja glib-compile-resources glib-mkenums glib-genmarshal; do
        command -v $p > /dev/null || manca "$p" "apt install meson ninja-build libglib2.0-dev-bin (sulla macchina di costruzione)"
    done
    # msgfmt of the host (the translations, glade.desktop, the appdata): the
    # gettext-1.0 built for ExOffice, as GLib does
    [ -x "$TC/gettext-host/inst/bin/msgfmt" ] ||
        manca "msgfmt" "il gettext-1.0 di terze-parti costruito per l'host in $TC/gettext-host/inst (tools/libreoffice-exos)"
    export PATH="$TC/gettext-host/inst/bin:$PATH"
    lib_itstool
    lib_per "$1"
    lib_sorgente
    patch -d "$SRC" -p1 --quiet < "$PATCH" || { echo "la patch $PATCH non si applica"; exit 1; }
    local I=$CROSS/$T/include L=$CROSS/$T/lib g
    for g in glib-2.0 gobject-2.0 gio-2.0 gmodule-2.0; do
        lib_pc "$B/pc" $g 2.90.2 "-I$I/glib-2.0" "-L$L -l$g -lglib-2.0"
    done
    # gettext is GNU libintl (libintl.h names libintl_dgettext): GLib needs it
    # anyway, so it goes with glib-2.0
    lib_pc "$B/pc" glib-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lglib-2.0 -lintl"
    lib_pc "$B/pc" gmodule-export-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgmodule-2.0 -lglib-2.0"
    lib_pc "$B/pc" gio-unix-2.0 2.90.2 "-I$I/glib-2.0 -I$I/gio-unix-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0"
    local gtkinc="-I$I/gtk-3.0 -I$I/glib-2.0 -I$I/pango-1.0 -I$I/harfbuzz -I$I/cairo -I$I/freetype2 -I$I/fribidi -I$I/gdk-pixbuf-2.0 -I$I/atk-1.0"
    local gtklib="-L$L -lgtk-3 -lgdk-3 -lpangocairo-1.0 -lpango-1.0 -lharfbuzz -latk-1.0 -lcairo-gobject -lcairo -lgdk_pixbuf-2.0 -lgio-2.0 -lgobject-2.0 -lglib-2.0"
    lib_pc "$B/pc" gtk+-3.0 3.24.52 "$gtkinc" "$gtklib"
    # gdk-3.0's targets: meson.build asks it for quartz (the Mac menu bar)
    lib_pc "$B/pc" gdk-3.0 3.24.52 "$gtkinc" "$gtklib"
    echo "targets=exwin" >> "$B/pc/gdk-3.0.pc"
    lib_pc "$B/pc" libxml-2.0 2.15.4 "-I$I/libxml2" "-L$L -lxml2"
    lib_meson_cross_oggi "$B/pc"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload \
        -Dintrospection=false -Dgjs=disabled -Dpython=disabled -Dwebkit2gtk=disabled \
        -Dman=false -Dgtk_doc=false -Dgladeui=false \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A8 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/pkgconfig"
    local base="-lgtk-3 -lgdk-3 -lpangocairo-1.0 -lpango-1.0 -latk-1.0 -lcairo-gobject -lcairo -lgdk_pixbuf-2.0 -lxml2 -lgio-2.0 -lgmodule-2.0 -lgobject-2.0 -lglib-2.0 -lintl -lm"
    lib_condivisa_sua gladeui-2 13 "$base"
    lib_fine "$PATCH"
}
lib_tutte "$1"
