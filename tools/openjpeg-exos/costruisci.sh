#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
# =============================================================================
# tools/openjpeg-exos/costruisci.sh [32|64] - OpenJPEG 2.5.4 for EX-OS
# (JPEG 2000: the JPX images inside PDFs for Poppler, GIMP's file-jp2-load)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The source: github.com/uclouvain/openjpeg/archive/refs/tags/v2.5.4.tar.gz,
# sha256 a695fbe1...188a, in terze-parti/openjpeg (the tag v2.5.4 is commit
# object bbbe3a09 on GitHub). Out: libopenjp2.so.7, opj_compress,
# opj_decompress, opj_dump; the CMake config in the sysroot's
# lib/cmake/openjpeg-2.5 (Poppler looks for it with find_package, not
# pkg-config), its target pointing at libopenjp2.so.7: EX-OS has no
# libopenjp2.so.2.5.4 -> .so.7 links.
# =============================================================================
NOME=openjpeg
VER=2.5.4
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/openjpeg/openjpeg-$VER.tar.gz

costruisci() {
    command -v cmake > /dev/null || manca cmake "apt install cmake (sulla macchina di costruzione)"
    lib_per "$1"
    lib_sorgente
    lib_libc_di_oggi
    local I=$CROSS/$T/include L=$CROSS/$T/lib
    lib_pc "$B/pc" libpng 1.6.59 "-I$I/libpng16 -I$I" "-L$L -lpng16 -lz"
    lib_pc "$B/pc" libtiff-4 4.7.2 "-I$I" "-L$L -ltiff"
    lib_pc "$B/pc" lcms2 2.20 "-I$I" "-L$L -llcms2"
    lib_pc "$B/pc" zlib 1.3.2 "-I$I" "-L$L -lz"
    lib_cmake_toolchain "$B/pc"
    cat >> "$B/exos.cmake" <<FINE
set(CMAKE_C_FLAGS_INIT "\${CMAKE_C_FLAGS_INIT} -isystem $B/libc/include")
set(CMAKE_CXX_FLAGS_INIT "\${CMAKE_CXX_FLAGS_INIT} -isystem $B/libc/include")
FINE
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON -DBUILD_STATIC_LIBS=OFF \
        -DBUILD_CODEC=ON -DBUILD_TESTING=OFF -DBUILD_DOC=OFF -DBUILD_JPIP=OFF \
        -DCMAKE_EXE_LINKER_FLAGS="-L$B/libc" -DCMAKE_SHARED_LINKER_FLAGS="-L$B/libc" \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A8 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share/man" "$DEST/share/doc"
    lib_condivisa_sua openjp2 7 "-lm"
    # the CD's copy too (su-cd.sh takes lib/ whole): no .so.2.5.4 on EX-OS
    sed -i "s|libopenjp2\.so\.$VER|libopenjp2.so.7|g" "$DEST"/lib/cmake/openjpeg-*/*.cmake
    local S c f
    c=$(cd "$DEST/lib/cmake" && ls -d openjpeg-*)
    for S in "$CROSS/$T" "$ALTRO/$T"; do
        [ -d "$S/lib" ] || continue
        rm -rf "$S/lib/cmake/$c"; mkdir -p "$S/lib/cmake/$c" "$S/lib/pkgconfig"
        # the library's target only: the opj_* programs are EX-OS ones, not
        # in the sysroot, and CMake refuses a config whose files are missing
        for f in "$DEST/lib/cmake/$c"/*.cmake; do
            python3 - "$f" "$S/lib/cmake/$c/${f##*/}" "$VER" <<'PY'
import re, sys
t = open(sys.argv[1]).read().replace("libopenjp2.so." + sys.argv[3], "libopenjp2.so.7")
t = re.sub(r"(?ms)^# Import target \"opj_\w+\".*?(?=^# Import target|^# Commands beyond|\Z)", "", t)
t = re.sub(r"(?m)^# Create imported target opj_\w+\nadd_executable\(opj_\w+ IMPORTED\)\n\n?", "", t)
t = re.sub(r"IN ITEMS openjp2( opj_\w+)+\)", "IN ITEMS openjp2)", t)
open(sys.argv[2], "w").write(t)
PY
        done
        ! grep -q "opj_" "$S/lib/cmake/$c"/*.cmake || { echo "i programmi sono ancora nel config cmake"; exit 1; }
        sed "s|^prefix=.*|prefix=$S|" "$DEST/lib/pkgconfig/libopenjp2.pc" > "$S/lib/pkgconfig/libopenjp2.pc"
    done
    grep -q "libopenjp2.so.7" "$CROSS/$T/lib/cmake/$c/OpenJPEGTargets-release.cmake" || { echo "il target cmake non punta a libopenjp2.so.7"; exit 1; }
    lib_fine
}
lib_tutte "$1"
