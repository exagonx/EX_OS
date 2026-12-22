#!/bin/bash
# =============================================================================
# tools/wxwidgets-exos/costruisci.sh - wxWidgets (wxGTK 3) for EX-OS,
# 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/wxwidgets-exos/costruisci.sh [32|64]      both by default
#
# The libwx_*-3.2.so.0 on EX-OS's GTK 3 (ExWin backend), for FileZilla
# (voce 178, it wants 3.2.x, not 3.3). See tools/librerie-exos/comune.sh.
#
# The archive: wxWidgets-3.2.12.tar.bz2 from the project's GitHub release,
# sha256 a62719bb5e1dcc41c1a6fc1eecd499c7ee8521f70402c7b1bb3342a1e16344e0,
# equal to the digest GitHub lists for the asset.
#
# ! NO X11: wxGTK's configure appends -lX11 to GTK's libraries on every
# system but Windows; EX-OS's GTK has no X11 backend (targets=exwin), its
# X11-only code sits under GDK_WINDOWING_X11 as for Wayland.
# ! ITS OWN SHARED BUILD: wx links its .so itself (no libtool); configure
# learns exos where it knows linux for the linker flags and the soname.
# Each real file goes under its soname name, the symbolic links go.
# =============================================================================
NOME=wxwidgets
VER=3.2.12
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/wxwidgets/wxWidgets-$VER.tar.bz2

wx_pc() {
    local I=$CROSS/$T/include L=$CROSS/$T/lib P=$1 g
    mkdir -p "$P"
    for g in glib-2.0 gobject-2.0 gmodule-2.0 gthread-2.0 gio-2.0 gio-unix-2.0; do
        lib_pc "$P" $g 2.90.2 "-I$I/glib-2.0$([ $g = gio-unix-2.0 ] && echo " -I$I/gio-unix-2.0")" "-L$L $(case $g in
            glib-2.0) echo "-lglib-2.0 -lintl -lm" ;;
            gobject-2.0) echo "-lgobject-2.0 -lglib-2.0 -lintl" ;;
            gmodule-2.0) echo "-lgmodule-2.0 -lglib-2.0 -lintl" ;;
            gthread-2.0) echo "-lgthread-2.0 -lglib-2.0" ;;
            gio*) echo "-lgio-2.0 -lgobject-2.0 -lgmodule-2.0 -lglib-2.0 -lintl" ;;
        esac)"
    done
    lib_pc "$P" pango 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz -I$I/glib-2.0" "-L$L -lpango-1.0 -lgobject-2.0 -lglib-2.0"
    lib_pc "$P" pangoft2 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz -I$I/freetype2 -I$I/glib-2.0" "-L$L -lpangoft2-1.0 -lpango-1.0 -lfontconfig -lfreetype"
    lib_pc "$P" pangocairo 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz -I$I/cairo -I$I/glib-2.0" "-L$L -lpangocairo-1.0 -lpango-1.0 -lcairo"
    lib_pc "$P" cairo 1.18.6 "-I$I/cairo -I$I/freetype2" "-L$L -lcairo"
    lib_pc "$P" fontconfig 2.18.4 "-I$I" "-L$L -lfontconfig"
    lib_pc "$P" freetype2 26.5.20 "-I$I/freetype2" "-L$L -lfreetype"
    lib_pc "$P" gdk-pixbuf-2.0 2.44.8 "-I$I/gdk-pixbuf-2.0" "-L$L -lgdk_pixbuf-2.0"
    local gi="-I$I/gtk-3.0 -I$I/pango-1.0 -I$I/harfbuzz -I$I/cairo -I$I/freetype2 -I$I/fribidi -I$I/gdk-pixbuf-2.0 -I$I/atk-1.0 -I$I/glib-2.0"
    local gl="-L$L -lgtk-3 -lgdk-3 -lpangocairo-1.0 -lpango-1.0 -lharfbuzz -latk-1.0 -lcairo-gobject -lcairo -lgdk_pixbuf-2.0 -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    for g in gtk+-3.0 gdk-3.0; do lib_pc "$P" $g 3.24.52 "$gi" "$gl"; echo "targets=exwin" >> "$P/$g.pc"; done
    lib_pc "$P" gtk+-unix-print-3.0 3.24.52 "$gi -I$I/gtk-3.0/unix-print" "$gl"
    lib_pc "$P" libpng 1.6.59 "-I$I/libpng16" "-L$L -lpng16"
    lib_pc "$P" libtiff-4 4.7.2 "-I$I" "-L$L -ltiff"
    lib_pc "$P" libjpeg 3.2.1 "-I$I" "-L$L -ljpeg"
    lib_pc "$P" zlib 1.3.1 "-I$I" "-L$L -lz"
    lib_pc "$P" expat 2.7.3 "-I$I" "-L$L -lexpat"
    lib_pc "$P" libwebp 1.6.0 "-I$I" "-L$L -lwebp"
    lib_pc "$P" libwebpdemux 1.6.0 "-I$I" "-L$L -lwebpdemux -lwebp"
}

costruisci() {
    local P
    lib_per "$1"
    [ -f "$CROSS/$T/lib/libgtk-3.so.0" ] || manca "GTK 3 a $BIT bit" "tools/gtk3-exos/costruisci.sh $BIT"
    lib_sorgente
    # the bundled ones (png, tiff, expat, pcre) carry config.sub of 2018,
    # whose list ends "| -midnightbsd*)"
    find "$SRC" -name config.sub -exec sed -i 's/| -midnightbsd\*)$/| -midnightbsd* | -exos*)/' {} +
    lib_config_sub
    python3 - "$SRC/configure" <<'PY' || exit 1
import sys, re
p = sys.argv[1]; t = open(p).read()
def una(vecchio, nuovo):
    global t
    assert t.count(vecchio) == 1, vecchio
    t = t.replace(vecchio, nuovo)
# no X11 under GTK on EX-OS
una('''                    if test "$USE_WIN32" != 1 ; then
                                                GTK_LIBS="$GTK_LIBS -lX11"''',
    '''                    if test "$USE_WIN32" != 1 -a "$USE_EXOS" != 1 ; then
                                                GTK_LIBS="$GTK_LIBS -lX11"''')
# the shared objects: linker flags and soname as on Linux
una('''      *-*-linux* )
                        if test "$INTELCC" = "yes" -a "$INTELCC8" != "yes"; then''',
    '''      *-*-linux* | *-*-exos* )
                        if test "$INTELCC" = "yes" -a "$INTELCC8" != "yes"; then''')
una('''      *-*-linux* | *-*-freebsd* | *-*-openbsd* | *-*-haiku* | *-*-netbsd* | \\''',
    '''      *-*-linux* | *-*-exos* | *-*-freebsd* | *-*-openbsd* | *-*-haiku* | *-*-netbsd* | \\''')
una('''  *-*-linux* )
    USE_LINUX=1''', '''  *-*-exos* )
    USE_EXOS=1
  ;;
  *-*-linux* )
    USE_LINUX=1''')
open(p, "w").write(t)
PY
    P=$B/pc; wx_pc "$P"
    mkdir -p "$B/obj"
    ( cd "$B/obj" && PKG_CONFIG_LIBDIR=$P PKG_CONFIG_PATH= "$SRC/configure" --host=$T --build=x86_64-pc-linux-gnu \
        --prefix=/exos CC=$CC CXX=$CXX AR=$AR RANLIB=$RANLIB STRIP=$STRIP \
        CFLAGS="$CFLAGS" CXXFLAGS="$CFLAGS" CPPFLAGS="-I$CROSS/$T/include" LDFLAGS="-L$CROSS/$T/lib" \
        --with-gtk=3 --enable-shared --enable-unicode \
        --with-libpng=sys --with-libjpeg=sys --with-libtiff=sys --with-zlib=sys --with-expat=sys \
        --with-regex=builtin --with-liblzma=no --without-libmspack --without-sdl --without-opengl \
        --without-libnotify --without-gnomevfs --disable-mediactrl --disable-webview \
        --disable-secretstore --disable-webrequest --disable-glcanvasegl --disable-precomp-headers \
        --disable-tests ) > "$B/configura.log" 2>&1 \
        || { tail -30 "$B/configura.log"; exit 1; }
    grep -q "GTK+ 3 with support for GTK+ printing" "$B/configura.log" || { echo "wxwidgets: non e' GTK 3 con la stampa"; tail -30 "$B/configura.log"; exit 1; }
    grep -q "linked as a shared library? *yes" "$B/configura.log" || { echo "wxwidgets: niente librerie condivise"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -a -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share/aclocal" "$DEST/share/bakefile" "$DEST/bin"
    # each real file under its soname, the links away (EX-OS has none)
    local f so n tutte="" dip
    for f in "$DEST"/lib/libwx_*.so*; do [ -L "$f" ] && rm -f "$f"; done
    for f in "$DEST"/lib/libwx_*.so.*.*; do
        so=$("$CROSS/bin/$T-readelf" -d "$f" | sed -n 's/.*Library soname: \[\(.*\)\]/\1/p')
        [ -n "$so" ] || { echo "wxwidgets: $f senza soname"; exit 1; }
        mv "$f" "$DEST/lib/$so"
    done
    # the checks, in link order: base first, then what each wants
    dip="-lgtk-3 -lgdk-3 -lpangocairo-1.0 -lpangoft2-1.0 -lpango-1.0 -latk-1.0 -lcairo-gobject -lcairo -lgdk_pixbuf-2.0 -lgio-2.0 -lgobject-2.0 -lgthread-2.0 -lglib-2.0 -lfontconfig -lfreetype -lharfbuzz -lpng16 -ljpeg -ltiff -lz -lexpat -lintl -lstdc++ -lgcc_s -lm"
    for n in baseu baseu_net baseu_xml gtk3u_core gtk3u_adv gtk3u_html gtk3u_aui gtk3u_xrc gtk3u_propgrid gtk3u_qa gtk3u_ribbon gtk3u_richtext gtk3u_stc; do
        so=libwx_$n-3.2.so.0
        [ -f "$DEST/lib/$so" ] || { echo "wxwidgets: manca lib/$so"; exit 1; }
        lib_controlla "wx_$n-3.2" 0 "$tutte $dip"
        tutte="$tutte -lwx_$n-3.2"
        # ! the name wx-config gives in a cross build: -lwx_baseu-3.2-i386-exos
        # (FileZilla: "cannot find -lwx_gtk3u_aui-3.2-i386-exos")
        sed "s/-lwx_$n-3.2 is/-lwx_$n-3.2-$T is/" "$DEST/lib/libwx_$n-3.2.so" > "$DEST/lib/libwx_$n-3.2-$T.so"
    done
    # wx-config and setup.h for whoever builds on wx (FileZilla): lib/wx goes
    # to the sysroots with the libraries
    for f in "$CROSS/$T" "$ALTRO/$T"; do [ -d "$f/lib" ] && cp -rp "$DEST/lib/wx" "$f/lib/"; done
    lib_fine
}
lib_tutte "$1"
