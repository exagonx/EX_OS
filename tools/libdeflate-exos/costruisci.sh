#!/bin/bash
# =============================================================================
# tools/libdeflate-exos/costruisci.sh - libdeflate for EX-OS, 32 and 64 bit (voce 186)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libdeflate-exos/costruisci.sh [32|64]     both by default
#
# DEFLATE, zlib and gzip compression for OpenEXR (tools/openexr-exos):
# libdeflate.so.0, libdeflate.h. No gzip program.
#
# The archive: libdeflate-1.27.tar.gz from
# https://github.com/ebiggers/libdeflate/releases, sha256 fd87458f...bae9c72
# equal to GitHub's digest, kept next to it.
# =============================================================================
NOME=libdeflate
VER=1.27
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libdeflate/libdeflate-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_cmake_toolchain
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON -DBUILD_TESTING=OFF \
        -DCMAKE_EXE_LINKER_FLAGS=" " \
        -DLIBDEFLATE_BUILD_STATIC_LIB=OFF -DLIBDEFLATE_BUILD_GZIP=OFF -DLIBDEFLATE_BUILD_TESTS=OFF \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/lib/pkgconfig" "$DEST/share" "$DEST/bin" "$DEST"/lib/*.a
    mkdir -p "$DEST/bin"
    lib_condivisa_sua deflate 0 "-lm"
    lib_fine "$ARCHIVIO.sha256"
}
lib_tutte "$1"
