#!/bin/bash
# =============================================================================
# tools/gtk3-exos/costruisci.sh - GTK 3 for EX-OS, 32 and 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/gtk3-exos/costruisci.sh [32|64]     both by default
#
# The toolkit of GIMP and Glade: libgtk-3.so.0, libgdk-3.so.0,
# libgailutil-3.so.0, headers in include/gtk-3.0, gtk3-demo.
#
# GDK's backend is ExWin (exos-3.24.52.patch, gdk/exwin): GDK's windows
# are windows of wserver, made from Broadway's client side with the layer
# that talked to broadwayd rewritten on drivers/wserver/win_proto.h - the
# same protocol as Qt's plugin (tools/qt5-exos/qpa-exwin). The patch is the
# clone gtk3/ (branch exos-3.24.52) against the tag: git diff there.
#
# Over the libc of today (lib_meson_cross_oggi), GLib, cairo, pango,
# gdk-pixbuf, ATK, libepoxy, FriBidi (tools/*-exos), HarfBuzz, fontconfig,
# FreeType of the sysroot. The host's glib-compile-resources,
# glib-mkenums, glib-genmarshal and glib-compile-schemas run during the
# build (Debian's: apt install libglib2.0-dev-bin).
#
# The archive: gtk-3.24.52.tar.xz from
# https://download.gnome.org/sources/gtk/3.24/, sha256 equal to the
# release's gtk-3.24.52.sha256sum. The clone in gtk3/ (branch exos-3.24.52)
# is the same tag, for reading and for the patches.
# =============================================================================
NOME=gtk3
VER=3.24.52
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/gtk3/gtk-$VER.tar.xz
PATCH=$R/tools/gtk3-exos/exos-$VER.patch

costruisci() {
    for p in meson ninja glib-compile-resources glib-mkenums glib-genmarshal; do
        command -v $p > /dev/null || manca "$p" "apt install meson ninja-build libglib2.0-dev-bin (sulla macchina di costruzione)"
    done
    lib_per "$1"
    lib_sorgente
    patch -d "$SRC" -p1 --quiet < "$PATCH" || { echo "la patch $PATCH non si applica"; exit 1; }
    local I=$CROSS/$T/include L=$CROSS/$T/lib g
    for g in glib-2.0 gobject-2.0 gio-2.0 gmodule-2.0; do
        lib_pc "$B/pc" $g 2.90.2 "-I$I/glib-2.0" "-L$L -l$g -lglib-2.0 -lintl"   # gettext is libintl here, not in the libc
    done
    lib_pc "$B/pc" gmodule-no-export-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgmodule-2.0 -lglib-2.0 -lintl"
    # GLib's own .pc says whether modules load (dlopen: yes, ld.so of EX-OS)
    for g in gmodule-2.0 gmodule-no-export-2.0; do echo "gmodule_supported=true" >> "$B/pc/$g.pc"; done
    lib_pc "$B/pc" gio-unix-2.0 2.90.2 "-I$I/glib-2.0 -I$I/gio-unix-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" cairo 1.18.6 "-I$I/cairo -I$I/freetype2" "-L$L -lcairo"
    lib_pc "$B/pc" cairo-gobject 1.18.6 "-I$I/cairo" "-L$L -lcairo-gobject -lcairo"
    lib_pc "$B/pc" pango 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz" "-L$L -lpango-1.0"
    lib_pc "$B/pc" pangoft2 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz -I$I/freetype2" "-L$L -lpangoft2-1.0 -lpango-1.0"
    lib_pc "$B/pc" pangocairo 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz -I$I/cairo" "-L$L -lpangocairo-1.0 -lpango-1.0"
    lib_pc "$B/pc" fribidi 1.0.18 "-I$I/fribidi" "-L$L -lfribidi"
    lib_pc "$B/pc" harfbuzz 15.0.0 "-I$I/harfbuzz" "-L$L -lharfbuzz"
    lib_pc "$B/pc" freetype2 26.5.20 "-I$I/freetype2 -I$I" "-L$L -lfreetype"
    lib_pc "$B/pc" fontconfig 2.18.4 "-I$I" "-L$L -lfontconfig"
    lib_pc "$B/pc" gdk-pixbuf-2.0 2.44.8 "-I$I/gdk-pixbuf-2.0" "-L$L -lgdk_pixbuf-2.0"
    lib_pc "$B/pc" epoxy 1.5.10 "-I$I" "-L$L -lepoxy"
    lib_pc "$B/pc" atk 2.62.2 "-I$I/atk-1.0" "-L$L -latk-1.0"
    lib_meson_cross_oggi "$B/pc"
    # Gtk-3.0.gir and Gdk-3.0 for GIMP's libgimpui, when GI is there
    lib_gi "$B/pc"
    local gir=false; [ "$GI" = enabled ] && gir=true
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Dx11_backend=false -Dwayland_backend=false -Dbroadway_backend=false -Dexwin_backend=true \
        -Dwin32_backend=false -Dquartz_backend=false -Dxinerama=no -Dcloudproviders=false \
        -Dprofiler=false -Dtracker3=false -Dprint_backends=file -Dcolord=no \
        -Dintrospection=$gir -Ddemos=true -Dexamples=false -Dtests=false \
        -Dinstalled_tests=false -Dman=false -Dgtk_doc=false -Dbuiltin_immodules=all \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A8 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"    # the old modules would stay
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    lib_gi_installa Gtk-3.0 Gdk-3.0
    rm -rf "$DEST/lib/pkgconfig"
    local base="-lpangocairo-1.0 -lpangoft2-1.0 -lpango-1.0 -lharfbuzz -lcairo-gobject -lcairo -lgdk_pixbuf-2.0 -lepoxy -lfribidi -lfontconfig -lfreetype -lgio-2.0 -lgmodule-2.0 -lgobject-2.0 -lglib-2.0 -lintl -lm"
    # ! D36 (6/12/2026): the .so GTK's own build makes, with upstream's
    # -Bsymbolic; relinked from the archives they lost it. The input methods
    # stay inside libgtk-3.so (builtin_immodules=all: "yes" is no value, and
    # with the static build the 22 modules came out of 9 MB each, each with
    # a whole GTK); the print backend "file" is a module meson links against
    # libgtk-3.so.
    rm -f "$DEST"/lib/*.a
    lib_condivisa_sua gdk-3 0 "$base"
    lib_condivisa_sua gtk-3 0 "-lgdk-3 -latk-1.0 $base"
    lib_condivisa_sua gailutil-3 0 "-lgtk-3 -lgdk-3 -latk-1.0 $base"
    local m=$DEST/lib/gtk-3.0/3.0.0/printbackends/libprintbackend-file.so
    "$CROSS/bin/$T-readelf" -d "$m" 2>/dev/null | grep -q "libgtk-3.so.0" ||
        { echo "gtk3: $m manca o non usa libgtk-3.so.0"; exit 1; }
    if ls "$DEST"/lib/gtk-3.0/3.0.0/immodules/*.so > /dev/null 2>&1; then
        echo "gtk3: ci sono ancora moduli immodules separati"; exit 1
    fi
    lib_fine "$PATCH"
}
lib_tutte "$1"
