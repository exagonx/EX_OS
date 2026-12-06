#!/bin/bash
# =============================================================================
# tools/json-c-exos/costruisci.sh - json-c for EX-OS, 32 and 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/json-c-exos/costruisci.sh [32|64]     both by default
#
# JSON in C, under libmypaint (GIMP's MyPaint brushes): libjson-c.so.5,
# include/json-c. Its own shared build (lib_condivisa_sua): json-c marks its
# exports (JSON_EXPORT), the lesson of Exiv2.
#
# The archive: json-c-0.19.tar.gz from
# https://s3.amazonaws.com/json-c_releases/releases/ (the place the project's
# wiki points to), sha256 equal to the wiki's (37ad0249...26de).
# =============================================================================
NOME=json-c
VER=0.19
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/json-c/json-c-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_cmake_toolchain
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON -DBUILD_STATIC_LIBS=OFF \
        -DBUILD_TESTING=OFF -DBUILD_APPS=OFF -DDISABLE_WERROR=ON \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/lib/pkgconfig"
    lib_condivisa_sua json-c 5 "-lm"
    lib_fine
}
lib_tutte "$1"
