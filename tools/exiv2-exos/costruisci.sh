#!/bin/bash
# =============================================================================
# tools/exiv2-exos/costruisci.sh - Exiv2 for EX-OS, 32 and 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/exiv2-exos/costruisci.sh [32|64]     both by default
#
# The metadata of images (Exif, IPTC, XMP), in C++: libexiv2.so.28 (the
# soname of upstream), include/exiv2, the exiv2 program. Under gexiv2, for
# GIMP and GEGL. With XMP (expat), PNG (zlib), BMFF and video, the Nikon lens
# names, the translations (libintl). Left out until their library is on
# EX-OS: Brotli (the compressed boxes of JPEG XL), inih (~/.exiv2, the user's
# own lens names). No web reading (curl): GIMP opens files.
#
# The archive: exiv2-0.28.9.tar.gz, the archive of the tag v0.28.9 from
# https://github.com/Exiv2/exiv2 (the release has no source asset of its
# own): sha256 700b76b9...4aef, tag object 110cbaef...db70.
# ! ITS OWN SHARED BUILD (BUILD_SHARED_LIBS=ON, lib_condivisa_sua): built
# static, exiv2 compiles with hidden visibility and no export marks
# (exiv2lib_STATIC), and a .so made from that archive exported 146 symbols
# of thousands - gexiv2 found none of Exiv2's classes.
# The exiv2 program links the shared libraries (CMAKE_EXE_LINKER_FLAGS " ":
# the toolchain's -static would want a libintl.a).
# =============================================================================
NOME=exiv2
VER=0.28.9
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/exiv2/exiv2-$VER.tar.gz

costruisci() {
    [ -x "$TC/gettext-host/inst/bin/msgfmt" ] ||
        manca "msgfmt" "il gettext-1.0 di terze-parti costruito per l'host in $TC/gettext-host/inst (tools/libreoffice-exos)"
    export PATH="$TC/gettext-host/inst/bin:$PATH"
    lib_per "$1"
    lib_sorgente
    lib_cmake_toolchain
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON \
        -DEXIV2_ENABLE_XMP=ON -DEXIV2_ENABLE_PNG=ON -DEXIV2_ENABLE_NLS=ON -DEXIV2_ENABLE_LENSDATA=ON \
        -DEXIV2_ENABLE_BMFF=ON -DEXIV2_ENABLE_VIDEO=ON -DEXIV2_ENABLE_BROTLI=OFF -DEXIV2_ENABLE_INIH=OFF \
        -DEXIV2_ENABLE_WEBREADY=OFF -DEXIV2_ENABLE_CURL=OFF -DEXIV2_BUILD_SAMPLES=OFF \
        -DEXIV2_BUILD_EXIV2_COMMAND=ON -DEXIV2_BUILD_UNIT_TESTS=OFF -DEXIV2_BUILD_DOC=OFF \
        -DIntl_INCLUDE_DIR="$CROSS/$T/include" -DIntl_LIBRARY="$CROSS/$T/lib/libintl.so" \
        -DCMAKE_EXE_LINKER_FLAGS=" " \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/lib/pkgconfig" "$DEST/share/man"
    lib_condivisa_sua exiv2 28 "-lexpat -lz -lintl -lstdc++ -lgcc_s -lm"
    lib_fine
}
lib_tutte "$1"
