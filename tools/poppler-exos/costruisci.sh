#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
# =============================================================================
# tools/poppler-exos/costruisci.sh [32|64] - Poppler 26.12.0 and
# poppler-data 0.4.12 for EX-OS (PDF: GIMP imports it, "required" in its
# meson.build with no option to leave it out)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The sources, in terze-parti/poppler: poppler.freedesktop.org/
# poppler-26.12.0.tar.xz (sha256 1c15f3b4...e024, its .sig a good signature
# of Albert Astals Cid, key CA262C6C 83DE4D2F B28A332A 3A6A4DB8 39EAA6D7) and
# poppler-data-0.4.12.tar.gz (sha256 c835b640...ab74: the CMaps and the
# encodings for Chinese, Japanese and Korean PDFs, data only).
#
# Out: libpoppler, libpoppler-glib (GIMP), libpoppler-cpp; pdfinfo,
# pdftoppm, pdftocairo, pdftotext and the other utils; Poppler-0.18.gir and
# its typelib (the scanner's dumper runs in EX-OS through exos-esegui:
# tools/gobject-introspection-exos); poppler-data in exos/share/poppler.
# With: cairo, GLib, freetype, fontconfig, lcms2, libjpeg, libpng, libtiff,
# curl, NSS (signatures), brotli, harfbuzz, OpenJPEG (tools/openjpeg-exos,
# before this). Without (not on EX-OS yet): GPGME, Boost (Splash a bit
# slower), Qt5/Qt6 (no one uses them here).
# =============================================================================
NOME=poppler
VER=26.12.0
DATI=0.4.12
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/poppler/poppler-$VER.tar.xz

costruisci() {
    command -v cmake > /dev/null || manca cmake "apt install cmake (sulla macchina di costruzione)"
    lib_per "$1"
    lib_sorgente
    lib_libc_di_oggi
    local I=$CROSS/$T/include L=$CROSS/$T/lib g
    for g in glib-2.0 gobject-2.0 gmodule-2.0; do
        lib_pc "$B/pc" $g 2.90.2 "-I$I/glib-2.0" "-L$L -l$g -lglib-2.0 -lintl"
    done
    # gio needs gobject (GLib's own .pc says it with Requires)
    lib_pc "$B/pc" gio-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" gio-unix-2.0 2.90.2 "-I$I/glib-2.0 -I$I/gio-unix-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" cairo 1.18.6 "-I$I/cairo -I$I/freetype2" "-L$L -lcairo"
    lib_pc "$B/pc" cairo-gobject 1.18.6 "-I$I/cairo" "-L$L -lcairo-gobject -lcairo"
    lib_pc "$B/pc" cairo-pdf 1.18.6 "-I$I/cairo" "-L$L -lcairo"
    lib_pc "$B/pc" cairo-ps 1.18.6 "-I$I/cairo" "-L$L -lcairo"
    lib_pc "$B/pc" cairo-svg 1.18.6 "-I$I/cairo" "-L$L -lcairo"
    lib_pc "$B/pc" cairo-ft 1.18.6 "-I$I/cairo -I$I/freetype2" "-L$L -lcairo"
    lib_pc "$B/pc" fontconfig 2.18.4 "-I$I" "-L$L -lfontconfig"
    lib_pc "$B/pc" freetype2 26.5.20 "-I$I/freetype2 -I$I" "-L$L -lfreetype"
    lib_pc "$B/pc" harfbuzz 15.0.0 "-I$I/harfbuzz" "-L$L -lharfbuzz"
    lib_pc "$B/pc" harfbuzz-subset 15.0.0 "-I$I/harfbuzz" "-L$L -lharfbuzz-subset -lharfbuzz"
    lib_pc "$B/pc" lcms2 2.20 "-I$I" "-L$L -llcms2"
    lib_pc "$B/pc" libbrotlicommon 1.2.1 "-I$I" "-L$L -lbrotlicommon"
    lib_pc "$B/pc" libbrotlidec 1.2.1 "-I$I" "-L$L -lbrotlidec -lbrotlicommon"
    lib_pc "$B/pc" libcurl 8.23.0 "-I$I" "-L$L -lcurl"
    cp "$L/pkgconfig/nss.pc" "$L/pkgconfig/nspr.pc" "$B/pc/" || { echo "manca nss.pc (tools/nss-exos)"; exit 1; }
    lib_pc "$B/pc" libpng 1.6.59 "-I$I/libpng16 -I$I" "-L$L -lpng16 -lz"
    lib_pc "$B/pc" libtiff-4 4.7.2 "-I$I" "-L$L -ltiff"
    lib_pc "$B/pc" libjpeg 3.2.1 "-I$I" "-L$L -ljpeg"
    lib_pc "$B/pc" zlib 1.3.2 "-I$I" "-L$L -lz"
    # introspection: GI's .pc as tools/gobject-introspection-exos left it in
    # the sysroot (g_ir_scanner = g-ir-scanner-exos), with its Requires
    local gipc="$L/pkgconfig/gobject-introspection-1.0.pc" intro=OFF
    if [ -f "$gipc" ]; then
        cp "$gipc" "$B/pc/"
        intro=ON
        export EXOS_ESEGUI_BIT=$BIT EXOS_ESEGUI_LIBC="$B/libc"
    fi
    # ! the scanner runs at build time, not only at configure: its
    # pkg-config must read these .pc during make too
    export PKG_CONFIG_LIBDIR="$B/pc" PKG_CONFIG_PATH=""
    lib_cmake_toolchain "$B/pc"
    # today's libc first, its headers as system headers (lib_meson_cross_oggi)
    cat >> "$B/exos.cmake" <<FINE
set(CMAKE_C_FLAGS_INIT "\${CMAKE_C_FLAGS_INIT} -isystem $B/libc/include")
set(CMAKE_CXX_FLAGS_INIT "\${CMAKE_CXX_FLAGS_INIT} -isystem $B/libc/include")
FINE
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON \
        -DENABLE_GLIB=ON -DENABLE_CPP=ON -DENABLE_UTILS=ON -DENABLE_GOBJECT_INTROSPECTION=$intro \
        -DENABLE_QT5=OFF -DENABLE_QT6=OFF -DENABLE_BOOST=OFF -DENABLE_GPGME=OFF \
        -DENABLE_LIBOPENJPEG=ON -DENABLE_NSS3=ON -DENABLE_LCMS=ON -DENABLE_LIBCURL=ON \
        -DENABLE_LIBTIFF=ON -DENABLE_BROTLI=ON -DENABLE_HARFBUZZ=ON -DENABLE_GTK_DOC=OFF \
        -DBUILD_GTK_TESTS=OFF -DBUILD_CPP_TESTS=OFF -DBUILD_MANUAL_TESTS=OFF -DRUN_GPERF_IF_PRESENT=OFF \
        -DTESTDATADIR="$B/nessuno" \
        -DCMAKE_EXE_LINKER_FLAGS="-L$B/libc" -DCMAKE_SHARED_LINKER_FLAGS="-L$B/libc" \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    # the scanner compiles and links its dumper with CC and LDFLAGS, which
    # CMake's macros do not pass (meson does): EX-OS's gcc, today's libc
    # first (gobject-introspection-exos/costruisci.sh)
    export CC="$B/pic/$CC $MARCH -isystem $B/libc/include -L$B/libc" \
        LDFLAGS="-L$B/libc -L$CROSS/$T/lib -Wl,-rpath-link,$CROSS/$T/lib $NONSHARED"
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A8 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/share/man"
    local f maj
    for f in poppler poppler-glib poppler-cpp; do
        maj=$("$CROSS/bin/$T-readelf" -d "$DEST"/lib/lib$f.so | sed -n "s/.*soname: \[lib$f\.so\.\([0-9]*\)\].*/\1/p")
        [ -n "$maj" ] || { echo "lib$f.so: soname?"; exit 1; }
        case $f in
            poppler) lib_condivisa_sua poppler "$maj" "-lfreetype -lfontconfig -llcms2 -ljpeg -lpng16 -ltiff -lcurl -lnss3 -lnssutil3 -lsmime3 -lplc4 -lnspr4 -lopenjp2 -lbrotlidec -lharfbuzz-subset -lharfbuzz -lz -lstdc++ -lgcc_s -lm" ;;
            poppler-glib) lib_condivisa_sua poppler-glib "$maj" "-lpoppler -lcairo -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lfreetype -lstdc++ -lgcc_s" ;;
            poppler-cpp) lib_condivisa_sua poppler-cpp "$maj" "-lpoppler -lstdc++ -lgcc_s" ;;
        esac
    done
    # poppler-data: a Makefile with install only
    tar -xf "$TP/poppler/poppler-data-$DATI.tar.gz" -C "$B"
    make -C "$B/poppler-data-$DATI" install prefix=/exos DESTDIR="$OUT" > "$B/dati.log" 2>&1 || { tail "$B/dati.log"; exit 1; }
    [ -d "$DEST/share/poppler/cMap" ] || { echo "poppler-data: manca share/poppler/cMap"; exit 1; }
    # the .pc, the .gir and the typelib into the sysroot (lib_fine copies
    # only .so, .a and headers); GIMP's meson finds poppler-glib and
    # poppler-data through them
    local S
    for S in "$CROSS/$T" "$ALTRO/$T"; do
        [ -d "$S/lib" ] || continue
        mkdir -p "$S/lib/pkgconfig" "$S/share/pkgconfig"
        for f in "$DEST"/lib/pkgconfig/*.pc; do
            sed "s|^prefix=.*|prefix=$S|" "$f" > "$S/lib/pkgconfig/${f##*/}"
        done
        sed "s|^prefix=.*|prefix=$S|" "$DEST/share/pkgconfig/poppler-data.pc" > "$S/share/pkgconfig/poppler-data.pc"
        if [ $intro = ON ]; then
            mkdir -p "$S/share/gir-1.0" "$S/lib/girepository-1.0"
            cp -p "$DEST"/share/gir-1.0/Poppler-*.gir "$S/share/gir-1.0/"
            cp -p "$DEST"/lib/girepository-1.0/Poppler-*.typelib "$S/lib/girepository-1.0/"
        fi
    done
    [ $intro = ON ] && echo "    gir: $(cd "$DEST/share/gir-1.0" && ls | tr '\n' ' ')"
    lib_fine "$TP/poppler/poppler-$VER.tar.xz.sig" "$TP/poppler/poppler-data-$DATI.tar.gz"
}
lib_tutte "$1"
