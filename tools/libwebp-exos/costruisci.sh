#!/bin/bash
# =============================================================================
# tools/libwebp-exos/costruisci.sh - libwebp for EX-OS, 32 and 64 bit
# (voce 186)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libwebp-exos/costruisci.sh [32|64]     both by default
#
# WebP for GIMP's file-webp plug-in (the user, 17 December 2026: "Gimp non
# supporta formati come jpg e altri"), and for gdk-pixbuf and libtiff when
# they want it: libwebp.so.7, libwebpdemux.so.2, libwebpmux.so.3,
# libwebpdecoder.so.3, libsharpyuv.so.0, headers webp/*.h. No tools (cwebp, dwebp...), no
# examples: they want libpng, libgif and GL of their own.
#
# The archive: libwebp-1.6.0.tar.gz from
# https://storage.googleapis.com/downloads.webmproject.org/releases/webp/,
# GPG signature libwebp-1.6.0.tar.gz.asc good from "WebP release signing
# key" (6B0E6B70976DE303EDF2F601F9C3D6BDB8232B5D, from keyserver.ubuntu.com,
# in libwebp-keys.asc next to the archive), sha256 e4ab7009...4c4564.
# =============================================================================
NOME=libwebp
VER=1.6.0
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libwebp/libwebp-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_cmake_toolchain
    # the package's own .so files, as libtiff (D36): CMake links them with
    # upstream's exports
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON \
        -DWEBP_BUILD_ANIM_UTILS=OFF -DWEBP_BUILD_CWEBP=OFF -DWEBP_BUILD_DWEBP=OFF \
        -DWEBP_BUILD_GIF2WEBP=OFF -DWEBP_BUILD_IMG2WEBP=OFF -DWEBP_BUILD_VWEBP=OFF \
        -DWEBP_BUILD_WEBPINFO=OFF -DWEBP_BUILD_WEBPMUX=OFF -DWEBP_BUILD_EXTRAS=OFF \
        -DWEBP_BUILD_LIBWEBPMUX=ON -DWEBP_USE_THREAD=ON \
        > "$B/configura.log" 2>&1 || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j3 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/lib/pkgconfig" "$DEST/share" "$DEST/bin"
    mkdir -p "$DEST/bin"
    lib_condivisa_sua sharpyuv 0 "-lm"
    lib_condivisa_sua webp 7 "-lsharpyuv -lm"
    lib_condivisa_sua webpdecoder 3 "-lsharpyuv -lm"
    lib_condivisa_sua webpdemux 2 "-lwebp"
    lib_condivisa_sua webpmux 3 "-lwebp -lm"
    lib_fine "$TP/libwebp/libwebp-keys.asc"
}
lib_tutte "$1"
