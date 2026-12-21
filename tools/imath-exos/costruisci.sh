#!/bin/bash
# =============================================================================
# tools/imath-exos/costruisci.sh - Imath for EX-OS, 32 and 64 bit (voce 186)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/imath-exos/costruisci.sh [32|64]     both by default
#
# The vector, matrix and half types of OpenEXR (tools/openexr-exos):
# libImath-3_2.so.30, headers Imath/*.h. No Python bindings.
#
# The archive: Imath-3.2.3.tar.gz from
# https://github.com/AcademySoftwareFoundation/Imath/releases, sha256
# 72f498e7...bfb4ef31 equal to GitHub's digest, kept next to it.
# =============================================================================
NOME=imath
VER=3.2.3
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/imath/Imath-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_cmake_toolchain
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON -DBUILD_TESTING=OFF \
        -DCMAKE_EXE_LINKER_FLAGS=" " \
        -DPYTHON=OFF -DIMATH_INSTALL_PKG_CONFIG=ON \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    # ! lib/cmake STAYS here (not in the package): OpenEXR finds Imath only by
    # its CMake config, and without it fetches its own copy from the network
    rm -rf "$DEST/lib/pkgconfig" "$DEST/share" "$DEST/bin" "$DEST"/lib/*.a
    mkdir -p "$DEST/bin"
    lib_condivisa_sua Imath-3_2 30 "-lstdc++ -lgcc_s -lm"
    # the file it names is now the .so.30 itself (lib_condivisa_sua)
    sed -i 's|libImath-3_2\.so\.30\.[0-9.]*"|libImath-3_2.so.30"|' "$DEST"/lib/cmake/Imath/ImathTargets-release.cmake
    lib_fine "$ARCHIVIO.sha256"
}
lib_tutte "$1"
