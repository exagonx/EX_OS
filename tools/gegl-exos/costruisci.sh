#!/bin/bash
# =============================================================================
# tools/gegl-exos/costruisci.sh - GEGL for EX-OS, 32 and 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/gegl-exos/costruisci.sh [32|64]     both by default
#
# The image processing graph under GIMP 3: libgegl-0.4.so.0 (and
# libgegl-npd-0.4.so, libgegl-sc-0.4.so), include/gegl-0.4, the operations
# as modules in lib/gegl-0.4, the gegl and gegl-imgcmp programs.
#
# ! BUILT SHARED, AS BABL: the operations are modules linked with GEGL
# (link_with gegl_lib in operations/*/meson.build).
#
# With babl, json-glib, lcms2, cairo, pango, gdk-pixbuf, libtiff, libpng,
# libjpeg of tools/*-exos; poly2tri-c and libnsgif come inside the archive
# (subprojects/). Left out for now, to come back when their library is
# ported: gexiv2, librsvg, libraw, OpenEXR, WebP, poppler, SDL, lensfun,
# libspiro, maxflow, umfpack, LuaJIT, mrg, FFmpeg (libav), OpenMP (no
# libgomp for EX-OS yet), introspection (it runs target programs, D35).
#
# The archive: gegl-0.4.72.tar.xz from https://download.gimp.org/pub/gegl/0.4/,
# sha256 equal to the line of that folder's SHA256SUMS (ccbb8cdd...956d).
# =============================================================================
NOME=gegl
VER=0.4.72
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/gegl/gegl-$VER.tar.xz

costruisci() {
    [ -x "$TC/gettext-host/inst/bin/msgfmt" ] ||
        manca "msgfmt" "il gettext-1.0 di terze-parti costruito per l'host in $TC/gettext-host/inst (tools/libreoffice-exos)"
    export PATH="$TC/gettext-host/inst/bin:$PATH"
    lib_per "$1"
    lib_sorgente
    local I=$CROSS/$T/include L=$CROSS/$T/lib g
    lib_pc "$B/pc" glib-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lglib-2.0 -lintl"
    for g in gobject-2.0 gmodule-2.0 gthread-2.0; do
        lib_pc "$B/pc" $g 2.90.2 "-I$I/glib-2.0" "-L$L -l$g -lglib-2.0 -lintl"
    done
    lib_pc "$B/pc" gio-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" gio-unix-2.0 2.90.2 "-I$I/glib-2.0 -I$I/gio-unix-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" json-glib-1.0 1.10.8 "-I$I/json-glib-1.0 -I$I/glib-2.0" "-L$L -ljson-glib-1.0 -lgio-2.0 -lgobject-2.0 -lglib-2.0"
    lib_pc "$B/pc" babl-0.1 0.1.128 "-I$I/babl-0.1" "-L$L -lbabl-0.1"
    lib_pc "$B/pc" lcms2 2.20 "-I$I" "-L$L -llcms2"
    lib_pc "$B/pc" libjpeg 3.2.1 "-I$I" "-L$L -ljpeg"
    lib_pc "$B/pc" libpng 1.6.59 "-I$I/libpng16 -I$I" "-L$L -lpng16 -lz"
    lib_pc "$B/pc" libtiff-4 4.7.2 "-I$I" "-L$L -ltiff"
    lib_pc "$B/pc" cairo 1.18.6 "-I$I/cairo -I$I/freetype2" "-L$L -lcairo"
    lib_pc "$B/pc" pango 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz -I$I/glib-2.0" "-L$L -lpango-1.0 -lgobject-2.0 -lglib-2.0"
    lib_pc "$B/pc" pangocairo 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz -I$I/cairo -I$I/glib-2.0" "-L$L -lpangocairo-1.0 -lpango-1.0 -lcairo -lgobject-2.0 -lglib-2.0"
    lib_pc "$B/pc" gdk-pixbuf-2.0 2.44.8 "-I$I/gdk-pixbuf-2.0 -I$I/glib-2.0" "-L$L -lgdk_pixbuf-2.0 -lgobject-2.0 -lglib-2.0"
    lib_meson_cross_oggi "$B/pc"
    # Gegl-0.4.gir for GIMP, when GI is there
    lib_gi "$B/pc"
    local gir=false; [ "$GI" = enabled ] && gir=true
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Ddocs=false -Dgtk-doc=false -Dgi-docgen=disabled -Dworkshop=false -Dintrospection=$gir \
        -Dvapigen=disabled -Dparallel-tests=false -Doperation-test=false \
        -Dgdk-pixbuf=enabled -Dlcms=enabled -Dlibtiff=enabled -Dcairo=enabled -Dpango=enabled \
        -Dpangocairo=enabled -Dgexiv2=disabled -Dgraphviz=disabled -Djasper=disabled \
        -Dlensfun=disabled -Dlibav=disabled -Dlibraw=disabled -Dlibrsvg=disabled -Dlibspiro=disabled \
        -Dlibv4l=disabled -Dlibv4l2=disabled -Dlua=disabled -Dmrg=disabled -Dmaxflow=disabled \
        -Dopenexr=disabled -Dopenmp=disabled -Dpoppler=disabled -Dpygobject=disabled \
        -Dsdl1=disabled -Dsdl2=disabled -Dsdl3=disabled -Dumfpack=disabled -Dwebp=disabled \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"; mkdir -p "$DEST/include" "$DEST/lib"
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    lib_gi_installa Gegl-0.4
    rm -rf "$DEST/lib/pkgconfig"
    local base="-lbabl-0.1 -ljson-glib-1.0 -lgio-2.0 -lgmodule-2.0 -lgobject-2.0 -lglib-2.0 -lintl -lm"
    lib_condivisa_sua gegl-0.4 0 "$base"
    # the two side libraries (GIMP's warp tool and seamless clone): their
    # sonames carry no number, as upstream builds them (poly2tri-c, a
    # subproject of the archive, is inside libgegl-sc)
    lib_controlla gegl-npd-0.4 0 "-lgegl-0.4 $base" libgegl-npd-0.4.so
    lib_controlla gegl-sc-0.4 0 "-lgegl-0.4 $base" libgegl-sc-0.4.so
    ls "$DEST"/lib/gegl-0.4/*.so > /dev/null 2>&1 || { echo "gegl: nessuna operazione in lib/gegl-0.4"; exit 1; }
    lib_fine
}
lib_tutte "$1"
