#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
# =============================================================================
# tools/gimp-exos/costruisci.sh [64] - GIMP 3.2.8 for EX-OS
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The user, 8 December 2026: "Gimp verra' destinato al gruppo Grafica" - a
# package of its own, its menu line in Grafica.
#
# 64 bit only for now: GIMP wants librsvg, which is Rust (domande D37), and
# Rust for EX-OS is 64-bit only (voce 159).
#
# The archive: gimp-3.2.8.tar.xz from https://download.gimp.org/gimp/v3.2/,
# sha256 16a2696c...c847 equal to that directory's SHA256SUMS (kept next to
# it as gimp-3.2.8.sha256sum). The clone gimp/ (tag GIMP_3_2_8) is the same
# code, for reading.
#
# ! A CROSS BUILD OF GIMP RUNS GIMP: gimp-console makes data files while it
# builds (in-build-gimp.py), and meson.build then wants the introspection
# data of libgimp too, or a native GIMP on the build machine. Both go
# through tools/exos-esegui (meson's exe_wrapper): a QEMU with EX-OS kept
# on. -Dcan-crosscompile-gir=true: GIMP's own warning says the GI tools fail
# in cross builds; ours run the dumper in EX-OS (domande D35). libgimp's
# .gir includes Babl, Gegl, GdkPixbuf, GExiv2, Pango and Gtk-3.0: those
# libraries make theirs when GI is in the sysroot (comune.sh lib_gi).
#
# Left out: Python, JavaScript and Lua plug-ins (no PyGObject, GJS or Lua
# for EX-OS), X11 (no X server), ALSA (MIDI controllers), gudev, the help
# browser over WebKit, XPM (libXpm wants X11's libraries), the API docs,
# the tests, libunwind/libbacktrace. The other formats are in (voce 186):
# WebP, HEIF (HEIC, AVIF: open only, libheif has no encoders here), JPEG XL,
# OpenEXR, FITS, MNG (write only, as upstream), WMF, QOI, JPEG 2000, and
# PostScript, EPS and PDF through Ghostscript (tools/ghostscript-exos, AGPL).
# =============================================================================
NOME=gimp
VER=3.2.8
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/gimp/gimp-$VER.tar.xz
SOMMA=$TP/gimp/gimp-$VER.sha256sum

costruisci() {
    [ "$1" = 64 ] || { echo "GIMP solo a 64 bit per ora: librsvg e' in Rust, Rust per EX-OS e' a 64 bit (domande D37, voce 159)"; return 0; }
    for p in meson ninja glib-compile-resources glib-mkenums glib-genmarshal python3 perl xsltproc; do
        command -v $p > /dev/null || manca "$p" "apt install meson ninja-build libglib2.0-dev-bin python3 perl xsltproc (sulla macchina di costruzione)"
    done
    # ! THE BUILD MACHINE'S PYTHON WITH PyGObject, pycairo AND GExiv2:
    # meson.build stops without them (the Python plug-ins are checked with
    # the build machine's interpreter)
    python3 -c 'import gi, cairo; gi.require_version("GExiv2", "0.10"); from gi.repository import GExiv2' 2> /dev/null ||
        manca "PyGObject con GExiv2 sulla macchina di costruzione" "sudo apt install python3-gi python3-gi-cairo gir1.2-gexiv2-0.10"
    # ! gimp-data builds a tool FOR THE BUILD MACHINE (colorsvg2png, the
    # icons drawn from SVG while building): librsvg-2.0 native: true, so the
    # PC's own development files, not EX-OS's librsvg
    env -u PKG_CONFIG_PATH -u PKG_CONFIG_LIBDIR -u PKG_CONFIG_SYSROOT_DIR pkg-config --exists librsvg-2.0 ||
        manca "librsvg per la macchina di costruzione" "sudo apt install librsvg2-dev"
    ( cd "$(dirname "$ARCHIVIO")" && sha256sum -c --quiet "$SOMMA" ) || { echo "gimp-$VER.tar.xz: la somma non e' quella di download.gimp.org"; exit 1; }
    [ -x "$TC/gettext-host/inst/bin/msgfmt" ] ||
        manca "msgfmt" "il gettext-1.0 di terze-parti costruito per l'host in $TC/gettext-host/inst (tools/libreoffice-exos)"
    export PATH="$TC/gettext-host/inst/bin:$PATH"
    lib_itstool
    lib_per "$1"
    lib_sorgente
    # ! THE SPLASH IS DRAWN BY THE BUILD MACHINE'S GIMP (domande D56, answer
    # 2): gimp-splash.png comes from running GIMP with python-fu-eval, and
    # EX-OS has no PyGObject yet. meson.build has the branch for a cross
    # build with a native GIMP, but takes it only without an exe_wrapper -
    # ours exists for the introspection dumpers, so the test is turned off
    # here and the native file names the PC's gimp-console-3.0 for 3.2
    command -v gimp-console-3.0 > /dev/null || manca "gimp-console-3.0" "sudo apt install gimp (sulla macchina di costruzione)"
    grep -q '^if meson.can_run_host_binaries() and have_gobject_introspection$' "$SRC/meson.build" ||
        { echo "meson.build di GIMP: la riga del GIMP che gira nella costruzione e' cambiata"; exit 1; }
    sed -i 's/^if meson.can_run_host_binaries() and have_gobject_introspection$/if false # EX-OS: the native GIMP draws the splash (D56)/' "$SRC/meson.build"
    printf "[binaries]\ngimp-console-3.2 = '%s'\n" "$(command -v gimp-console-3.0)" > "$B/nativo.meson"
    # ! SCRIPT-FU IS LEFT OUT OF EVERY CROSS BUILD by its meson.build (the
    # plug-in, its server and its interpreter: "if not meson.is_cross_build()")
    # - and without it gimp-console has no batch interpreter and half the
    # filters of the menus are not there (15 December 2026, tools/gimp-exos/
    # prova.sh: "No batch interpreters are available"). Built here as on Linux
    local sf
    for sf in plug-ins/script-fu/meson.build plug-ins/script-fu/server/meson.build plug-ins/script-fu/interpreter/meson.build; do
        grep -q '^if not meson.is_cross_build()$' "$SRC/$sf" || { echo "$sf: la riga del cross build e' cambiata"; exit 1; }
        sed -i 's/^if not meson.is_cross_build()$/if true # EX-OS: Script-Fu in a cross build too/' "$SRC/$sf"
    done
    # ! GIMP 3.0 TAKES NO None FOR "THE BUILT-IN PROFILE" (3.2 does):
    # export-splash.py died with "Argument 1 does not allow None". The
    # built-in profile is sRGB, linear for a linear image: given by name
    python3 - "$SRC/gimp-data/images/export-splash.py" <<'FINE' || exit 1
import sys
p = sys.argv[1]; s = open(p).read()
old = "if not image.convert_color_profile(None, "
new = ("_nick = image.get_precision().value_nick\n"
       "_builtin = None if Gimp.MINOR_VERSION >= 2 else (Gimp.ColorProfile.new_rgb_srgb_linear() "
       "if _nick.endswith('-linear') and not _nick.endswith('non-linear') else Gimp.ColorProfile.new_rgb_srgb())\n"
       "if not image.convert_color_profile(_builtin, ")
if s.count(old) != 1:
    sys.exit("export-splash.py: la riga del profilo e' cambiata")
open(p, "w").write(s.replace(old, new))
FINE
    local I=$CROSS/$T/include L=$CROSS/$T/lib P="$B/pc" g
    mkdir -p "$P"
    # GLib, with the variables GIMP and GI read
    for g in glib-2.0 gobject-2.0 gmodule-2.0 gmodule-no-export-2.0 gthread-2.0 gio-2.0 gio-unix-2.0; do
        cat > "$P/$g.pc" <<FINE
prefix=$CROSS/$T
libdir=\${prefix}/lib
includedir=\${prefix}/include
datadir=\${prefix}/share
glib_genmarshal=glib-genmarshal
glib_mkenums=glib-mkenums
glib_compile_resources=glib-compile-resources
gmodule_supported=true

Name: $g
Description: $g (EX-OS sysroot)
Version: 2.90.2
Libs: -L\${libdir} $(case $g in
    glib-2.0) echo "-lglib-2.0 -lintl -lm" ;;
    gobject-2.0) echo "-lgobject-2.0 -lglib-2.0 -lintl" ;;
    gmodule*) echo "-lgmodule-2.0 -lglib-2.0 -lintl" ;;
    gthread-2.0) echo "-lgthread-2.0 -lglib-2.0" ;;
    gio*) echo "-lgio-2.0 -lgobject-2.0 -lgmodule-2.0 -lglib-2.0 -lintl" ;;
esac)
Cflags: -I\${includedir}/glib-2.0$([ $g = gio-unix-2.0 ] && echo ' -I${includedir}/gio-unix-2.0')
FINE
    done
    lib_pc "$P" cairo 1.18.6 "-I$I/cairo -I$I/freetype2" "-L$L -lcairo"
    lib_pc "$P" cairo-gobject 1.18.6 "-I$I/cairo" "-L$L -lcairo-gobject -lcairo"
    lib_pc "$P" cairo-pdf 1.18.6 "-I$I/cairo" "-L$L -lcairo"
    lib_pc "$P" cairo-png 1.18.6 "-I$I/cairo" "-L$L -lcairo"
    lib_pc "$P" pixman-1 0.46.4 "-I$I/pixman-1" "-L$L -lpixman-1"
    lib_pc "$P" freetype2 26.5.20 "-I$I/freetype2" "-L$L -lfreetype"
    lib_pc "$P" fontconfig 2.18.4 "-I$I" "-L$L -lfontconfig"
    lib_pc "$P" harfbuzz 15.0.0 "-I$I/harfbuzz" "-L$L -lharfbuzz"
    lib_pc "$P" harfbuzz-gobject 15.0.0 "-I$I/harfbuzz" "-L$L -lharfbuzz-gobject -lharfbuzz"
    lib_pc "$P" fribidi 1.0.18 "-I$I/fribidi" "-L$L -lfribidi"
    lib_pc "$P" pango 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz" "-L$L -lpango-1.0"
    lib_pc "$P" pangocairo 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz -I$I/cairo" "-L$L -lpangocairo-1.0 -lpango-1.0"
    lib_pc "$P" pangoft2 1.58.3 "-I$I/pango-1.0 -I$I/harfbuzz -I$I/freetype2" "-L$L -lpangoft2-1.0 -lpango-1.0"
    lib_pc "$P" atk 2.62.2 "-I$I/atk-1.0" "-L$L -latk-1.0"
    lib_pc "$P" gdk-pixbuf-2.0 2.44.8 "-I$I/gdk-pixbuf-2.0" "-L$L -lgdk_pixbuf-2.0"
    local gtkinc="-I$I/gtk-3.0 -I$I/pango-1.0 -I$I/harfbuzz -I$I/cairo -I$I/freetype2 -I$I/fribidi -I$I/gdk-pixbuf-2.0 -I$I/atk-1.0"
    local gtklib="-L$L -lgtk-3 -lgdk-3 -lpangocairo-1.0 -lpango-1.0 -lharfbuzz -latk-1.0 -lcairo-gobject -lcairo -lgdk_pixbuf-2.0"
    lib_pc "$P" gtk+-3.0 3.24.52 "$gtkinc" "$gtklib"
    lib_pc "$P" gdk-3.0 3.24.52 "$gtkinc" "$gtklib"
    # the backends: GIMP looks for x11, quartz and win32 here
    for g in gtk+-3.0 gdk-3.0; do echo "targets=exwin" >> "$P/$g.pc"; done
    lib_pc "$P" babl-0.1 0.1.128 "-I$I/babl-0.1" "-L$L -lbabl-0.1"
    lib_pc "$P" gegl-0.4 0.4.72 "-I$I/gegl-0.4 -I$I/babl-0.1" "-L$L -lgegl-0.4 -lgegl-npd-0.4 -lbabl-0.1 -lm"   # upstream's Libs: npd for the N-point deformation tool
    lib_pc "$P" exiv2 0.28.9 "-I$I" "-L$L -lexiv2"
    lib_pc "$P" gexiv2 0.14.7 "-I$I/gexiv2" "-L$L -lgexiv2"
    lib_pc "$P" lcms2 2.20 "-I$I" "-L$L -llcms2"
    lib_pc "$P" libmypaint 1.6.1 "-I$I/libmypaint" "-L$L -lmypaint"
    lib_pc "$P" mypaint-brushes-2.0 2.0.2 "" ""
    # the brushes where tools/mypaint-brushes-exos puts them on EX-OS
    echo "brushesdir=/exos/share/mypaint-data/2.0/brushes" >> "$P/mypaint-brushes-2.0.pc"
    lib_pc "$P" json-glib-1.0 1.10.8 "-I$I/json-glib-1.0" "-L$L -ljson-glib-1.0"
    lib_pc "$P" librsvg-2.0 2.63.4 "-I$I/librsvg-2.0 -I$I/cairo" "-L$L -lrsvg-2"
    lib_pc "$P" appstream 1.2.3 "-I$I/appstream" "-L$L -lappstream"
    lib_pc "$P" libarchive 3.8.11 "-I$I" "-L$L -larchive"
    lib_pc "$P" libpng 1.6.59 "-I$I/libpng16" "-L$L -lpng16"
    lib_pc "$P" libtiff-4 4.7.2 "-I$I" "-L$L -ltiff"
    lib_pc "$P" libjpeg 3.2.1 "-I$I" "-L$L -ljpeg"
    # voce 186: WebP (tools/libwebp-exos)
    lib_pc "$P" libwebp 1.6.0 "-I$I" "-L$L -lwebp"
    lib_pc "$P" libwebpdemux 1.6.0 "-I$I" "-L$L -lwebpdemux -lwebp"
    lib_pc "$P" libwebpmux 1.6.0 "-I$I" "-L$L -lwebpmux -lwebp"
    # HEIF, HEIC, AVIF (tools/libheif-exos)
    lib_pc "$P" libheif 1.23.7 "-I$I" "-L$L -lheif"
    # JPEG XL (tools/libjxl-exos, on tools/highway-exos)
    lib_pc "$P" libjxl 0.13.0 "-I$I" "-L$L -ljxl"
    lib_pc "$P" libjxl_threads 0.13.0 "-I$I" "-L$L -ljxl_threads"
    # MNG (tools/libmng-exos)
    lib_pc "$P" libmng 2.0.3 "-I$I" "-L$L -lmng"
    # QOI: no option, file-qoi is built when qoi.h is in the sysroot
    # (tools/qoi-exos)
    [ -f "$I/qoi.h" ] || { echo "manca qoi.h: prima tools/qoi-exos/costruisci.sh"; exit 1; }
    # WMF (tools/libwmf-exos)
    lib_pc "$P" libwmf 0.2.17 "-I$I -I$I/freetype2" "-L$L -lwmf -lwmflite"
    # FITS (tools/cfitsio-exos)
    lib_pc "$P" cfitsio 4.8.0 "-I$I" "-L$L -lcfitsio"
    # OpenEXR (tools/openexr-exos, on tools/imath-exos)
    lib_pc "$P" OpenEXR 3.5.5 "-I$I/OpenEXR -I$I/Imath" "-L$L -lOpenEXR-3_5 -lOpenEXRCore-3_5 -lIlmThread-3_5 -lIex-3_5 -lImath-3_2"
    lib_pc "$P" zlib 1.3.2 "-I$I" "-L$L -lz"
    lib_pc "$P" bzip2 1.0.8 "-I$I" "-L$L -lbz2"
    lib_pc "$P" liblzma 5.8.4 "-I$I" "-L$L -llzma"
    lib_pc "$P" libopenjp2 2.5.4 "-I$I/openjpeg-2.5" "-L$L -lopenjp2"
    lib_pc "$P" shared-mime-info 2.5.1 "" ""
    # PDF import (required): poppler-glib, and poppler-data's .pc only (its
    # files are in /exos/share/poppler, tools/poppler-exos)
    lib_pc "$P" poppler-glib 26.12.0 "-I$I/poppler/glib -I$I/poppler" "-L$L -lpoppler-glib -lpoppler"
    lib_pc "$P" poppler-data 0.4.12 "" ""
    echo "poppler_datadir=/exos/share/poppler" >> "$P/poppler-data.pc"
    # ! THE Requires: OF THE UPSTREAM .pc FILES: without them gegl.h came
    # with no glib-2.0 folder and the very first file died on glib-object.h
    # (15 December 2026); meson follows them for the -I of each dependency
    local q
    while read -r g q; do
        echo "Requires: $q" >> "$P/$g.pc"
    done <<FINE
cairo-gobject cairo glib-2.0 gobject-2.0
harfbuzz-gobject harfbuzz glib-2.0 gobject-2.0
pango glib-2.0 gobject-2.0 gio-2.0 harfbuzz
pangocairo pango cairo
pangoft2 pango freetype2 fontconfig
atk gobject-2.0 glib-2.0
gdk-pixbuf-2.0 gobject-2.0 gio-2.0
gdk-3.0 pango pangocairo gdk-pixbuf-2.0 cairo cairo-gobject
gtk+-3.0 gdk-3.0 atk cairo cairo-gobject gdk-pixbuf-2.0 gio-2.0
gegl-0.4 glib-2.0 gobject-2.0 gmodule-2.0 gio-2.0 json-glib-1.0 babl-0.1
gexiv2 glib-2.0 gobject-2.0
json-glib-1.0 gio-2.0 gobject-2.0 glib-2.0
librsvg-2.0 gio-2.0 glib-2.0 gdk-pixbuf-2.0 cairo
appstream gio-2.0
poppler-glib glib-2.0 gobject-2.0 cairo
FINE
    lib_meson_cross_oggi "$P"
    lib_gi "$P"
    [ "$GI" = enabled ] || { echo "GIMP vuole gobject-introspection nel sysroot (tools/gobject-introspection-exos)"; exit 1; }
    # ! THE DUMPERS RUN IN EX-OS AND libgimpwidgets ASKS babl FOR "CIE LCH(ab)
    # float" WHILE ITS TYPES START: without babl's extensions that is
    # babl_fatal (15 December 2026, GimpUi-3.0.gir). babl's and GEGL's modules
    # go to the machine with exos-esegui, their paths in BABL_PATH/GEGL_PATH
    local BM="$TC/babl-exos$BIT/exos/lib/babl-0.1" GM="$TC/gegl-exos$BIT/exos/lib/gegl-0.4"
    [ -d "$BM" ] || manca "le estensioni di babl ($BM)" "tools/babl-exos/costruisci.sh $BIT"
    [ -d "$GM" ] || manca "le operazioni di GEGL ($GM)" "tools/gegl-exos/costruisci.sh $BIT"
    export EXOS_ESEGUI_COPIA="$BM:$GM${EXOS_ESEGUI_COPIA:+:$EXOS_ESEGUI_COPIA}"
    export EXOS_ESEGUI_ENV="BABL_PATH=$BM GEGL_PATH=$GM${EXOS_ESEGUI_ENV:+ $EXOS_ESEGUI_ENV}"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --native-file "$B/nativo.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload \
        -Dcan-crosscompile-gir=true -Dbuild-id=org.exos.gimp \
        -Dcheck-update=no -Drelocatable-bundle=no -Dlibunwind=false -Dlibbacktrace=false \
        -Daa=disabled -Dalsa=disabled -Dappdata-test=disabled -Dfits=enabled \
        -Dghostscript=enabled -Dgudev=disabled -Dheif=enabled -Djpeg-xl=enabled \
        -Dmng=enabled -Dopenexr=enabled -Dopenmp=disabled -Dwebp=enabled -Dwmf=enabled \
        -Dxcursor=disabled -Dxpm=disabled -Dheadless-tests=disabled -Dgi-docgen=disabled \
        -Dlinux-input=disabled -Dvala=disabled -Djavascript=disabled -Dlua=false \
        -Dbash-completion=disabled -Dprint=true \
        > "$B/configura.log" 2>&1 || { tail -40 "$B/configura.log"; exit 1; }
    [ "${GIMP_CONFIGURA:-}" = 1 ] && { echo "configurato: $B/configura.log"; return 0; }
    ninja -C "$B/obj" -j"$(nproc)" > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A12 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    # ! THE PYTHON PLUG-INS GO (GIMP 3.2 installs them always, no option):
    # "#!/usr/bin/env python3" with PyGObject, which EX-OS has not yet (D56,
    # proposal 1). Left in, GIMP queried each at every start and wrote
    # "gimp_wire_read(): unexpected EOF" fourteen times (prova.sh)
    local py
    for py in $(find "$DEST/lib/gimp/3.0/plug-ins" -name '*.py' -printf '%h\n' | sort -u); do
        echo "  plug-in Python tolto (niente PyGObject): $(basename "$py")"
        rm -rf "$py"
    done
    # the extensions carry Python plug-ins too (goat-exercises: the C one and
    # goat-exercise-py3.py, both in its metainfo's GIMP::plug-in-path)
    for py in $(find "$DEST/lib/gimp/3.0/extensions" -name '*.py' 2>/dev/null); do
        local mi n=$(basename "$py")
        for mi in "$(dirname "$py")"/*.metainfo.xml; do
            [ -f "$mi" ] && sed -i -e "s|:$n<|<|" -e "s|>$n:|>|" -e "s|:$n:|:|" "$mi"
            grep -q "plug-in-path\">[^<]*$n" "$mi" && { echo "$mi: $n e' ancora in plug-in-path"; exit 1; }
        done
        echo "  plug-in Python tolto (niente PyGObject): $n"
        rm -f "$py"
    done
    # ! THE SCRIPT-FU PLUG-INS START WITH "#!/usr/bin/env gimp-script-fu-
    # interpreter-3.0", and EX-OS has no /usr/bin/env: GIMP spawned it, the
    # exec failed, "unexpected EOF". GIMP reads its interpreters/*.interp
    # first (gimpinterpreterdb.c): the name -> the program, as upstream's
    # Windows installer writes it (gimp-script-fu-interpreter.interp.in)
    local sfi=/exos/bin/gimp-script-fu-interpreter-3.0
    [ -x "$DEST/bin/gimp-script-fu-interpreter-3.0" ] || { echo "manca bin/gimp-script-fu-interpreter-3.0"; exit 1; }
    printf '%s\n' "gimp-script-fu-interpreter=$sfi" "gimp-script-fu-interpreter-3.0=$sfi" \
        "/usr/bin/gimp-script-fu-interpreter=$sfi" ",ScriptFu,E,,scm,,$sfi," \
        > "$DEST/lib/gimp/3.0/interpreters/gimp-script-fu-interpreter.interp"
    lib_fine "$SOMMA"
}
lib_tutte "${1:-64}"
