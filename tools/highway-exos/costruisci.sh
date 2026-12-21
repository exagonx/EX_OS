#!/bin/bash
# =============================================================================
# tools/highway-exos/costruisci.sh - Highway (portable SIMD) for EX-OS, 32
# and 64 bit (voce 186)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/highway-exos/costruisci.sh [32|64]     both by default
#
# libjxl's SIMD (tools/libjxl-exos): libhwy.so.1 and the hwy/*.h headers
# libjxl compiles against. The processor's features are read with cpuid at
# run time, as on Linux. No tests, examples or contrib; hwy_list_targets,
# a tool upstream always builds, is linked shared as exiv2's command
# (CMAKE_EXE_LINKER_FLAGS: the toolchain links programs -static) and not kept.
#
# The archive: highway-1.4.0.tar.gz from
# https://github.com/google/highway/releases, GPG signature good from Jan
# Wassenberg (1EE19F760E8995DEB6E7EAA8D37698ED2BD17D7F, from
# keyserver.ubuntu.com, in highway-keys.asc next to the archive), sha256
# 36f672ab...ababdc, equal to GitHub's digest.
# =============================================================================
NOME=highway
VER=1.4.0
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/highway/highway-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_cmake_toolchain
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON \
        -DHWY_ENABLE_TESTS=OFF -DHWY_ENABLE_EXAMPLES=OFF -DHWY_ENABLE_CONTRIB=OFF \
        -DHWY_ENABLE_INSTALL=ON -DBUILD_TESTING=OFF \
        -DCMAKE_EXE_LINKER_FLAGS=" " \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/lib/pkgconfig" "$DEST/share" "$DEST/bin"
    mkdir -p "$DEST/bin"
    lib_condivisa_sua hwy 1 "-lstdc++ -lgcc_s -lm"
    lib_fine "$TP/highway/highway-keys.asc"
}
lib_tutte "$1"
