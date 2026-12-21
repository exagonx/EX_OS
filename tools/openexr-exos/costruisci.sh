#!/bin/bash
# =============================================================================
# tools/openexr-exos/costruisci.sh - OpenEXR for EX-OS, 32 and 64 bit
# (voce 186)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/openexr-exos/costruisci.sh [32|64]     both by default
#
# High dynamic range pictures (.exr) for GIMP's file-exr plug-in:
# libOpenEXR, libOpenEXRCore, libOpenEXRUtil, libIex, libIlmThread and the
# OpenEXR/*.h headers. On the system's Imath (tools/imath-exos, found by its
# CMake config), libdeflate (tools/libdeflate-exos) and zstd; OpenJPH, the
# HTJ2K codec, is the copy in the archive's external/ (built in). No tools,
# examples or Python.
#
# The archive: openexr-3.5.5.tar.gz from
# https://github.com/AcademySoftwareFoundation/openexr/releases, sha256
# 66699e84...db8288eb equal to GitHub's digest, kept next to it.
# =============================================================================
NOME=openexr
VER=3.5.5
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/openexr/openexr-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    local P="$B/pc" I="$CROSS/$T/include" L="$CROSS/$T/lib"
    mkdir -p "$P"
    lib_pc "$P" libdeflate 1.27 "-I$I" "-L$L -ldeflate"
    lib_pc "$P" libzstd 1.5.7 "-I$I" "-L$L -lzstd"
    lib_cmake_toolchain "$P"
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON -DBUILD_TESTING=OFF \
        -DCMAKE_EXE_LINKER_FLAGS=" " \
        -DImath_DIR="$TC/imath-exos$BIT/exos/lib/cmake/Imath" \
        -DOPENEXR_BUILD_TOOLS=OFF -DOPENEXR_INSTALL_TOOLS=OFF -DOPENEXR_BUILD_EXAMPLES=OFF \
        -DOPENEXR_BUILD_PYTHON=OFF -DOPENEXR_FORCE_INTERNAL_IMATH=OFF \
        -DOPENEXR_FORCE_INTERNAL_DEFLATE=OFF -DOPENEXR_FORCE_INTERNAL_ZSTD=OFF \
        -DOPENEXR_TEST_LIBRARIES=OFF -DOPENEXR_TEST_TOOLS=OFF -DOPENEXR_TEST_PYTHON=OFF \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    grep -qi 'git clone\|FetchContent_Populate\|Downloading' "$B/configura.log" &&
        { echo "openexr: il configure vuole scaricare qualcosa (vedi $B/configura.log)"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/lib/pkgconfig" "$DEST/share" "$DEST/bin" "$DEST"/lib/*.a
    mkdir -p "$DEST/bin"
    local X="-lstdc++ -lgcc_s -lm"
    lib_condivisa_sua Iex-3_5 34 "$X"
    lib_condivisa_sua IlmThread-3_5 34 "-lIex-3_5 $X"
    lib_condivisa_sua OpenEXRCore-3_5 34 "-lImath-3_2 -ldeflate -lzstd $X"
    lib_condivisa_sua OpenEXR-3_5 34 "-lIlmThread-3_5 -lOpenEXRCore-3_5 -lIex-3_5 -lImath-3_2 $X"
    lib_condivisa_sua OpenEXRUtil-3_5 34 "-lOpenEXR-3_5 -lOpenEXRCore-3_5 -lImath-3_2 -lIlmThread-3_5 -lIex-3_5 $X"
    lib_fine "$ARCHIVIO.sha256"
}
lib_tutte "$1"
