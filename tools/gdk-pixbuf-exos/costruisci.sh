#!/bin/bash
# =============================================================================
# tools/gdk-pixbuf-exos/costruisci.sh - gdk-pixbuf for EX-OS, 32 and 64 bit
# (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/gdk-pixbuf-exos/costruisci.sh [32|64]     both by default
#
# Image loading for GTK3, GTK4 and GIMP: libgdk_pixbuf-2.0.so.0, headers in
# include/gdk-pixbuf-2.0.
#
# ! THE LOADERS ARE INSIDE THE LIBRARY (builtin_loaders=all): PNG, JPEG, GIF,
# TIFF. As modules they would need loaders.cache, written by running
# gdk-pixbuf-query-loaders - a program of EX-OS, which cannot run during a
# cross build. Built in, nothing to write and nothing to find at run time.
# No glycin (Rust loaders in a bubblewrap sandbox: EX-OS has neither the
# sandbox nor, at 32 bit, rustc); upstream's default for the "others"
# loaders (off).
#
# Needs GLib, libjpeg-turbo, libtiff (tools/*-exos), libpng and zlib.
#
# The archive: gdk-pixbuf-2.44.8.tar.xz from
# https://download.gnome.org/sources/gdk-pixbuf/2.44/, sha256 equal to the
# release's gdk-pixbuf-2.44.8.sha256sum.
# =============================================================================
NOME=gdk-pixbuf
VER=2.44.8
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/gdk-pixbuf/gdk-pixbuf-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    local I=$CROSS/$T/include L=$CROSS/$T/lib g
    for g in glib-2.0 gobject-2.0 gio-2.0 gmodule-2.0; do
        lib_pc "$B/pc" $g 2.90.2 "-I$I/glib-2.0" "-L$L -l$g -lglib-2.0"
    done
    lib_pc "$B/pc" gmodule-no-export-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgmodule-2.0 -lglib-2.0"
    # GLib's own .pc says whether modules load (dlopen: yes, ld.so of EX-OS)
    for g in gmodule-2.0 gmodule-no-export-2.0; do echo "gmodule_supported=true" >> "$B/pc/$g.pc"; done
    lib_pc "$B/pc" libpng 1.6.59 "-I$I/libpng16" "-L$L -lpng16"
    lib_pc "$B/pc" libjpeg 3.2.1 "-I$I" "-L$L -ljpeg"
    lib_pc "$B/pc" libtiff-4 4.7.2 "-I$I" "-L$L -ltiff"
    lib_pc "$B/pc" zlib 1.3.2 "" "-lz"
    # shared-mime-info is data (the MIME database GIO sniffs with): only its
    # .pc is looked at here; the database itself goes into the package with
    # GTK (/exos/share/mime, update-mime-database)
    lib_pc "$B/pc" shared-mime-info 2.5.1 "" ""
    lib_meson_cross_oggi "$B/pc"
    # GdkPixbuf-2.0.gir for GTK's and GIMP's, when GI is there
    lib_gi "$B/pc"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Dpng=enabled -Djpeg=enabled -Dtiff=enabled -Dgif=enabled -Dglycin=disabled \
        -Dandroid=disabled -Dbuiltin_loaders=all -Dintrospection=$GI -Dman=false \
        -Ddocumentation=false -Dtests=false -Dinstalled_tests=false -Dthumbnailer=disabled \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    lib_gi_installa GdkPixbuf-2.0
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST/lib/gdk-pixbuf-2.0"
    # ! D36 (6/12/2026): the .so its own build makes, with upstream's
    # link options (-Bsymbolic...); relinked from the archive they were lost
    rm -f "$DEST"/lib/*.a
    lib_condivisa_sua gdk_pixbuf-2.0 0 "-ltiff -ljpeg -lpng16 -lz -lgio-2.0 -lgmodule-2.0 -lgobject-2.0 -lglib-2.0 -lintl -lm"
    lib_fine
}
lib_tutte "$1"
