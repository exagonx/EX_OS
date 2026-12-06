#!/bin/bash
# =============================================================================
# tools/gtk4-exos/costruisci.sh - GTK 4 for EX-OS, 32 and 64 bit (voce 161)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/gtk4-exos/costruisci.sh [32|64]     both by default
#
# libgtk-4.so.1 (GDK and GSK are inside it, as on Linux), headers in
# include/gtk-4.0, gtk4-demo.
#
# GDK's backend is ExWin (exos-4.24.2.patch, gdk/exwin), made as GTK 3's
# (tools/gtk3-exos): Broadway's client side with gdkexwin-server.c speaking
# to wserver (drivers/wserver/win_proto.h). GSK draws with its cairo
# renderer into one image surface per window that stays from frame to
# frame; only the damage is copied into the server's zone. No GL, no
# Vulkan. CLIPBOARD is wserver's clipboard (gdkclipboard-exwin.c).
#
# Over the libc of today (lib_meson_cross_oggi), GLib, cairo, pango,
# gdk-pixbuf, graphene, libepoxy, FriBidi, libpng, libjpeg-turbo, libtiff
# (tools/*-exos), HarfBuzz, fontconfig, FreeType of the sysroot. The host's
# glib-compile-resources, glib-mkenums, glib-genmarshal run during the build.
#
# The archive: gtk-4.24.2.tar.xz from
# https://download.gnome.org/sources/gtk/4.24/, sha256 equal to the
# release's gtk-4.24.2.sha256sum. The clone in gtk4/ (branch exos-4.24.2)
# is the same tag; the patch is git diff there.
# =============================================================================
NOME=gtk4
VER=4.24.2
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/gtk4/gtk-$VER.tar.xz
PATCH=$R/tools/gtk4-exos/exos-$VER.patch

# ! GTK 4.24 WANTS MESON 1.8 OR LATER (Debian 13 has 1.7.0). Meson is pure
# Python: the release tarball runs as it is, no venv, no pip. Fetched once
# into cross_build/strumenti, checked against the release's sha256.
MESON_VER=1.12.1
MESON_SHA=ab0a6ca09f8ef70c564c8241fb5a23957886a0b53fb58412b5e07eaf07dba743
meson_adatto() {
    local v
    v=$(meson --version 2>/dev/null) || v=0
    if printf '1.8.0\n%s\n' "$v" | sort -V -C; then MESON=meson; return; fi
    MESON="python3 $TC/strumenti/meson-$MESON_VER/meson.py"
    [ -f "$TC/strumenti/meson-$MESON_VER/meson.py" ] && return
    mkdir -p "$TP/meson" "$TC/strumenti"
    [ -f "$TP/meson/meson-$MESON_VER.tar.gz" ] || curl -sSfL -o "$TP/meson/meson-$MESON_VER.tar.gz" \
        "https://github.com/mesonbuild/meson/releases/download/$MESON_VER/meson-$MESON_VER.tar.gz" \
        || { echo "non scarico meson $MESON_VER"; exit 1; }
    echo "$MESON_SHA  $TP/meson/meson-$MESON_VER.tar.gz" | sha256sum -c --quiet \
        || { echo "meson-$MESON_VER.tar.gz: sha256 diverso dalla release"; exit 1; }
    tar xzf "$TP/meson/meson-$MESON_VER.tar.gz" -C "$TC/strumenti" || exit 1
}

costruisci() {
    for p in meson ninja glib-compile-resources glib-mkenums glib-genmarshal; do
        command -v $p > /dev/null || manca "$p" "apt install meson ninja-build libglib2.0-dev-bin (sulla macchina di costruzione)"
    done
    lib_per "$1"
    meson_adatto
    lib_sorgente
    patch -d "$SRC" -p1 --quiet < "$PATCH" || { echo "la patch $PATCH non si applica"; exit 1; }
    local I=$CROSS/$T/include L=$CROSS/$T/lib g
    for g in glib-2.0 gobject-2.0 gio-2.0 gmodule-2.0; do
        lib_pc "$B/pc" $g 2.90.2 "-I$I/glib-2.0" "-L$L -l$g -lglib-2.0 -lintl"   # gettext is libintl here, not in the libc
    done
    lib_pc "$B/pc" gmodule-no-export-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgmodule-2.0 -lglib-2.0 -lintl"
    for g in gmodule-2.0 gmodule-no-export-2.0; do echo "gmodule_supported=true" >> "$B/pc/$g.pc"; done
    lib_pc "$B/pc" gio-unix-2.0 2.90.2 "-I$I/glib-2.0 -I$I/gio-unix-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" cairo 1.18.6 "-I$I/cairo -I$I/freetype2" "-L$L -lcairo"
    # the interpreter of cairo's scripts (GTK's node replay), shared: it
    # brings zlib and FreeType along itself
    lib_pc "$B/pc" cairo-script-interpreter 1.18.6 "-I$I/cairo" "-L$L -lcairo-script-interpreter -lcairo"
    lib_pc "$B/pc" cairo-gobject 1.18.6 "-I$I/cairo" "-L$L -lcairo-gobject -lcairo"
    lib_pc "$B/pc" pango 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz" "-L$L -lpango-1.0"
    lib_pc "$B/pc" pangoft2 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz -I$I/freetype2" "-L$L -lpangoft2-1.0 -lpango-1.0 -lfontconfig -lfreetype"  # Requires: fontconfig freetype2, as upstream
    lib_pc "$B/pc" pangocairo 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz -I$I/cairo" "-L$L -lpangocairo-1.0 -lpango-1.0"
    lib_pc "$B/pc" fribidi 1.0.18 "-I$I/fribidi" "-L$L -lfribidi"
    lib_pc "$B/pc" harfbuzz 15.0.0 "-I$I/harfbuzz" "-L$L -lharfbuzz"
    lib_pc "$B/pc" harfbuzz-subset 15.0.0 "-I$I/harfbuzz" "-L$L -lharfbuzz-subset -lharfbuzz"
    lib_pc "$B/pc" freetype2 26.5.20 "-I$I/freetype2 -I$I" "-L$L -lfreetype"
    lib_pc "$B/pc" fontconfig 2.18.4 "-I$I" "-L$L -lfontconfig"
    lib_pc "$B/pc" gdk-pixbuf-2.0 2.44.8 "-I$I/gdk-pixbuf-2.0" "-L$L -lgdk_pixbuf-2.0"
    lib_pc "$B/pc" epoxy 1.5.10 "-I$I" "-L$L -lepoxy"
    lib_pc "$B/pc" graphene-gobject-1.0 1.10.8 "-I$I/graphene-1.0" "-L$L -lgraphene-1.0"
    # GTK reads graphene's SIMD from its .pc (graphene_has_sse2, _gcc): the
    # values of the graphene-config.h built for this architecture
    local cfg=$I/graphene-1.0/graphene-config.h
    echo "graphene_has_sse2=$(grep -q '^#define GRAPHENE_HAS_SSE 1' "$cfg" && echo 1 || echo 0)" >> "$B/pc/graphene-gobject-1.0.pc"
    echo "graphene_has_gcc=$(grep -q '^#define GRAPHENE_HAS_GCC 1' "$cfg" && echo 1 || echo 0)" >> "$B/pc/graphene-gobject-1.0.pc"
    lib_pc "$B/pc" libpng 1.6.59 "-I$I/libpng16" "-L$L -lpng16"
    lib_pc "$B/pc" libtiff-4 4.7.2 "-I$I" "-L$L -ltiff"
    lib_pc "$B/pc" libjpeg 3.2.1 "-I$I" "-L$L -ljpeg"
    lib_meson_cross_oggi "$B/pc"
    $MESON setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=static \
        -Dx11-backend=false -Dwayland-backend=false -Dbroadway-backend=false -Dexwin-backend=true \
        -Dwin32-backend=false -Dmacos-backend=false -Dandroid-backend=false \
        -Dmedia-gstreamer=disabled -Dprint-cups=disabled -Dprint-cpdb=disabled \
        -Dvulkan=disabled -Dcloudproviders=disabled -Dsysprof=disabled -Dtracker=disabled \
        -Dcolord=disabled -Df16c=disabled -Daccesskit=disabled -Dandroid-runtime=disabled \
        -Dintrospection=disabled -Ddocumentation=false -Dscreenshots=false -Dman-pages=false \
        -Dbuild-demos=true -Dbuild-testsuite=false -Dbuild-examples=false -Dbuild-tests=false \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A8 'rror' "$B/costruisci.log"; exit 1; }
    DESTDIR="$OUT" $MESON install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/pkgconfig"
    # GTK 4 makes libgtk-4.so itself (shared_library in gtk/meson.build,
    # whatever default_library says): its own, with the hidden symbols it
    # chooses
    lib_condivisa_sua gtk-4 1 "-lgraphene-1.0 -lcairo-script-interpreter -lpangocairo-1.0 -lpangoft2-1.0 -lpango-1.0 -lharfbuzz-subset -lharfbuzz -lcairo-gobject -lcairo -lgdk_pixbuf-2.0 -lepoxy -lfribidi -lfontconfig -lfreetype -lpng16 -ltiff -ljpeg -lgio-2.0 -lgmodule-2.0 -lgobject-2.0 -lglib-2.0 -lintl -lm"
    lib_fine "$PATCH"
}
lib_tutte "$1"
