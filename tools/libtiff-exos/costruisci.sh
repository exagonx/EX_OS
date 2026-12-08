#!/bin/bash
# =============================================================================
# tools/libtiff-exos/costruisci.sh - libtiff for EX-OS, 32 and 64 bit
# (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libtiff-exos/costruisci.sh [32|64]     both by default
#
# TIFF for gdk-pixbuf (GTK3, GTK4) and GIMP: libtiff.so.6, headers tiff.h,
# tiffio.h, tiffconf.h, tiffvers.h. Compression through zlib, libjpeg
# (tools/libjpeg-turbo-exos), xz and zstd of the sysroot. No tools, tests,
# documentation or the C++ stream wrapper (libtiffxx: nobody here asks).
#
# The archive: tiff-4.7.2.tar.xz from https://download.osgeo.org/libtiff/,
# GPG signature tiff-4.7.2.tar.xz.sig good from Even Rouault (key
# B1FA7D81EEB8E66399178B9733EBBFC47B3DD87D, from keys.openpgp.org, in
# libtiff-keys.asc next to the archive), sha256 4996f0c4...db88.
# =============================================================================
NOME=libtiff
VER=4.7.2
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libtiff/tiff-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_cmake_toolchain
    # ! THE .so IS THE PACKAGE'S OWN (D36, December 2026): CMake links it
    # with upstream's options and exports; rebuilt from the .a with
    # lib_condivisa it exported every internal symbol. Shared only: CMake
    # builds one kind, and nothing links libtiff.a (-ltiff through .pc files).
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON \
        -Dzlib=ON -Djpeg=ON -Dlzma=ON -Dzstd=ON -Dwebp=OFF -Dlerc=OFF -Djbig=OFF -Dlibdeflate=OFF \
        -Dtiff-cxx=OFF -Dtiff-tools=OFF -Dtiff-tests=OFF -Dtiff-docs=OFF -Dtiff-contrib=OFF \
        > "$B/configura.log" 2>&1 || { tail -20 "$B/configura.log"; exit 1; }
    for c in "ZLIB support" "JPEG support" "LZMA2 support" "ZSTD support"; do
        grep -q "$c: *Requested:ON Availability:TRUE Support:ON\|$c *: *ON\|$c.*TRUE" "$B/configura.log" ||
            { grep -i "support" "$B/configura.log" | head -20; echo "libtiff: senza $c"; exit 1; }
    done
    make -C "$B/obj" -j3 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/lib/pkgconfig" "$DEST/share" "$DEST/bin"
    mkdir -p "$DEST/bin"
    lib_condivisa_sua tiff 6 "-ljpeg -lz -llzma -lzstd -lm"
    lib_fine "$TP/libtiff/tiff-$VER.tar.xz.sig" "$TP/libtiff/libtiff-keys.asc"
}
lib_tutte "$1"
