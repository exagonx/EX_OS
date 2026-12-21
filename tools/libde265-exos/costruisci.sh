#!/bin/bash
# =============================================================================
# tools/libde265-exos/costruisci.sh - libde265 (H.265/HEVC decoder) for
# EX-OS, 32 and 64 bit (voce 186)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libde265-exos/costruisci.sh [32|64]     both by default
#
# The HEVC decoder libheif uses for HEIC pictures (the photos of phones):
# libde265.so.0, headers libde265/*.h. No dec265/enc265 tools, no SDL.
#
# The archive: libde265-1.1.3.tar.gz from
# https://github.com/strukturag/libde265/releases (the release asset; its
# sha256 equal to the digest GitHub gives for it, kept next to the archive
# as libde265-1.1.3.tar.gz.sha256).
# =============================================================================
NOME=libde265
VER=1.1.3
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libde265/libde265-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_cmake_toolchain
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON \
        -DENABLE_DECODER=OFF -DENABLE_ENCODER=OFF -DENABLE_SDL=OFF \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/lib/pkgconfig" "$DEST/share" "$DEST/bin"
    mkdir -p "$DEST/bin"
    lib_condivisa_sua de265 0 "-lstdc++ -lgcc_s -lm"
    lib_fine "$ARCHIVIO.sha256"
}
lib_tutte "$1"
