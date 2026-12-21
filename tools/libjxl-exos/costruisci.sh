#!/bin/bash
# =============================================================================
# tools/libjxl-exos/costruisci.sh - libjxl (JPEG XL) for EX-OS, 32 and 64 bit
# (voce 186)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libjxl-exos/costruisci.sh [32|64]     both by default
#
# For GIMP's file-jpegxl plug-in: libjxl.so.0.13, libjxl_threads.so.0.13,
# libjxl_cms.so.0.13, headers jxl/*.h. On the system's Highway
# (tools/highway-exos), Brotli and Little CMS 2 - the copies libjxl's
# third_party/ would fetch are not used. No tools (cjxl, djxl...), no
# jpegli, benchmark, viewers, documentation or tests.
#
# The archive: libjxl-0.13.0.tar.gz, GitHub's archive of the tag v0.13.0
# (https://github.com/libjxl/libjxl/archive/refs/tags/v0.13.0.tar.gz: the
# release carries no source asset), sha256 24d18c9a...82af2 kept next to it.
# =============================================================================
NOME=libjxl
VER=0.13.0
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libjxl/libjxl-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    local P="$B/pc" I="$CROSS/$T/include" L="$CROSS/$T/lib"
    mkdir -p "$P"
    lib_pc "$P" libhwy 1.4.0 "-I$I" "-L$L -lhwy"
    lib_pc "$P" libbrotlicommon 1.2.1 "-I$I" "-L$L -lbrotlicommon"
    lib_pc "$P" libbrotlidec 1.2.1 "-I$I" "-L$L -lbrotlidec -lbrotlicommon"
    lib_pc "$P" libbrotlienc 1.2.1 "-I$I" "-L$L -lbrotlienc -lbrotlicommon"
    lib_pc "$P" lcms2 2.20 "-I$I" "-L$L -llcms2"
    lib_cmake_toolchain "$P"
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON -DBUILD_TESTING=OFF \
        -DJPEGXL_FORCE_SYSTEM_HWY=ON -DJPEGXL_FORCE_SYSTEM_BROTLI=ON -DJPEGXL_FORCE_SYSTEM_LCMS2=ON \
        -DJPEGXL_ENABLE_SKCMS=OFF -DJPEGXL_ENABLE_TOOLS=OFF -DJPEGXL_ENABLE_DOXYGEN=OFF \
        -DJPEGXL_ENABLE_MANPAGES=OFF -DJPEGXL_ENABLE_BENCHMARK=OFF -DJPEGXL_ENABLE_EXAMPLES=OFF \
        -DJPEGXL_ENABLE_JNI=OFF -DJPEGXL_ENABLE_SJPEG=OFF -DJPEGXL_ENABLE_OPENEXR=OFF \
        -DJPEGXL_ENABLE_JPEGLI=OFF -DJPEGXL_ENABLE_TCMALLOC=OFF -DJPEGXL_ENABLE_FUZZERS=OFF \
        -DJPEGXL_ENABLE_DEVTOOLS=OFF -DJPEGXL_ENABLE_PLUGINS=OFF -DJPEGXL_ENABLE_VIEWERS=OFF \
        -DCMAKE_EXE_LINKER_FLAGS=" " \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/lib/pkgconfig" "$DEST/share" "$DEST/bin" "$DEST"/lib/*.a
    mkdir -p "$DEST/bin"
    lib_condivisa_sua jxl_cms 0.13 "-llcms2 -lhwy -lstdc++ -lgcc_s -lm"
    lib_condivisa_sua jxl 0.13 "-ljxl_cms -lbrotlidec -lbrotlienc -lbrotlicommon -lhwy -lstdc++ -lgcc_s -lm"
    lib_condivisa_sua jxl_threads 0.13 "-lstdc++ -lgcc_s"
    lib_fine "$ARCHIVIO.sha256"
}
lib_tutte "$1"
