#!/bin/bash
# =============================================================================
# tools/libjpeg-turbo-exos/costruisci.sh - libjpeg-turbo for EX-OS, 32 and
# 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libjpeg-turbo-exos/costruisci.sh [32|64]     both by default
#
# JPEG for gdk-pixbuf (GTK3, GTK4) and GIMP: libjpeg.so.8 (the libjpeg 8
# ABI, as the distributions build it), headers jpeglib.h, jconfig.h,
# jmorecfg.h, jerror.h. No TurboJPEG API, no Java.
#
# ! THE SIMD PATHS ARE CHOSEN AT RUN TIME (MMX, SSE2, AVX2 with cpuid), so
# the 32-bit library still starts on the base CPU. Assembled with the
# host's nasm; position independent (CMAKE_POSITION_INDEPENDENT_CODE), as
# every object of a shared library.
#
# The archive: libjpeg-turbo-3.2.1.tar.gz from
# https://github.com/libjpeg-turbo/libjpeg-turbo/releases/tag/3.2.1, sha256
# equal to the digest of the release (c27ad72a...ce7f).
# =============================================================================
NOME=libjpeg-turbo
VER=3.2.1
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libjpeg-turbo/libjpeg-turbo-$VER.tar.gz

costruisci() {
    command -v nasm > /dev/null || manca "nasm" "apt install nasm (sulla macchina di costruzione)"
    lib_per "$1"
    lib_sorgente
    lib_cmake_toolchain
    # ! THE .so IS THE PACKAGE'S OWN (D36, December 2026): CMake links it
    # with upstream's options and exports; rebuilt from the .a with
    # lib_condivisa it exported every internal symbol.
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DCMAKE_ASM_NASM_COMPILER=nasm \
        -DENABLE_SHARED=ON -DENABLE_STATIC=ON -DWITH_JPEG8=ON -DWITH_SIMD=ON \
        -DWITH_TURBOJPEG=OFF -DWITH_JAVA=OFF -DWITH_TESTS=OFF -DWITH_TOOLS=OFF \
        > "$B/configura.log" 2>&1 || { tail -20 "$B/configura.log"; exit 1; }
    grep -q "SIMD extensions: .*(WITH_SIMD = 1)" "$B/configura.log" ||
        { grep -i simd "$B/configura.log"; echo "libjpeg-turbo: senza SIMD"; exit 1; }
    make -C "$B/obj" -j3 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/lib/pkgconfig" "$DEST/share" "$DEST/bin"
    mkdir -p "$DEST/bin"
    lib_condivisa_sua jpeg 8 ""
    lib_fine
}
lib_tutte "$1"
