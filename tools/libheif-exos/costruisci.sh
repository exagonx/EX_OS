#!/bin/bash
# =============================================================================
# tools/libheif-exos/costruisci.sh - libheif (HEIF, HEIC, AVIF pictures) for
# EX-OS, 32 and 64 bit (voce 186)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libheif-exos/costruisci.sh [32|64]     both by default
#
# For GIMP's file-heif plug-in: the photos of phones (HEIC, HEVC inside) and
# AVIF (AV1 inside). libheif.so.1, headers libheif/*.h. The decoders are
# built into the library, not as plug-ins loaded at run time: libde265
# (tools/libde265-exos) for HEVC, dav1d (tools/dav1d-exos) for AV1, and
# libjpeg and OpenJPEG for the JPEG and JPEG 2000 codecs HEIF can carry.
# No encoders yet (x265, aom): HEIF and AVIF open, they are not written.
# No tools, examples, gdk-pixbuf loader or tests.
#
# The archive: libheif-1.23.7.tar.gz from
# https://github.com/strukturag/libheif/releases (the release asset; its
# sha256 equal to the digest GitHub gives for it, kept next to the archive
# as libheif-1.23.7.tar.gz.sha256).
# =============================================================================
NOME=libheif
VER=1.23.7
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libheif/libheif-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    local P="$B/pc" I="$CROSS/$T/include" L="$CROSS/$T/lib"
    mkdir -p "$P"
    lib_pc "$P" libde265 1.1.3 "-I$I" "-L$L -lde265"
    lib_pc "$P" dav1d 1.5.4 "-I$I" "-L$L -ldav1d"
    lib_pc "$P" libjpeg 3.2.1 "-I$I" "-L$L -ljpeg"
    lib_pc "$P" libopenjp2 2.5.4 "-I$I/openjpeg-2.5" "-L$L -lopenjp2"
    lib_cmake_toolchain "$P"
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON \
        -DENABLE_PLUGIN_LOADING=OFF \
        -DWITH_LIBDE265=ON -DWITH_LIBDE265_PLUGIN=OFF \
        -DWITH_DAV1D=ON -DWITH_DAV1D_PLUGIN=OFF \
        -DWITH_JPEG_DECODER=ON -DWITH_JPEG_DECODER_PLUGIN=OFF \
        -DWITH_OpenJPEG_DECODER=ON -DWITH_OpenJPEG_DECODER_PLUGIN=OFF \
        -DWITH_X265=OFF -DWITH_X264=OFF -DWITH_OpenH264_DECODER=OFF \
        -DWITH_AOM_DECODER=OFF -DWITH_AOM_ENCODER=OFF -DWITH_SvtEnc=OFF -DWITH_RAV1E=OFF \
        -DWITH_JPEG_ENCODER=OFF -DWITH_OpenJPEG_ENCODER=OFF -DWITH_FFMPEG_DECODER=OFF \
        -DWITH_LIBSHARPYUV=OFF -DWITH_EXAMPLES=OFF -DWITH_GDK_PIXBUF=OFF \
        -DBUILD_TESTING=OFF -DBUILD_DOCUMENTATION=OFF \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    for c in "libde265 HEVC decoder" "Dav1d AV1 decoder"; do
        grep -q "$c.*+ built-in\|$c *: *built-in\|$c.*built-in" "$B/configura.log" ||
            { sed -n '/====/,/====/p' "$B/configura.log" | head -40; echo "libheif: senza $c"; exit 1; }
    done
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/lib/pkgconfig" "$DEST/share" "$DEST/bin" "$DEST/lib/libheif"
    mkdir -p "$DEST/bin"
    lib_condivisa_sua heif 1 "-lde265 -ldav1d -ljpeg -lopenjp2 -lstdc++ -lgcc_s -lm"
    lib_fine "$ARCHIVIO.sha256"
}
lib_tutte "$1"
