#!/bin/bash
# =============================================================================
# tools/cfitsio-exos/costruisci.sh - CFITSIO (FITS pictures) for EX-OS, 32
# and 64 bit (voce 186)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/cfitsio-exos/costruisci.sh [32|64]     both by default
#
# The astronomers' format, for GIMP's file-fits plug-in: libcfitsio.so.10,
# fitsio.h and its headers. Thread-safe (pthreads), zlib for compressed
# files. -Dg77Fortran for cfortran.h (the Fortran wrappers): what configure
# passes when there is no Fortran compiler; on Linux cfortran.h guesses it
# from __linux__, the CMake build says nothing. No curl (remote files), no bzip2, tests or utilities (fpack...).
#
# The archive: cfitsio-4.8.0.tar.gz, GitHub's archive of the tag
# cfitsio-4.8.0 (https://github.com/HEASARC/cfitsio: the release carries
# only manuals), sha256 956128d7...28cfc225 kept next to it.
# =============================================================================
NOME=cfitsio
VER=4.8.0
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/cfitsio/cfitsio-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_cmake_toolchain
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON -DCMAKE_EXE_LINKER_FLAGS=" " \
        -DCMAKE_C_FLAGS="-Dg77Fortran" \
        -DUSE_CURL=OFF -DUSE_PTHREADS=ON -DTESTS=OFF -DUTILS=OFF -DITERPROGS=OFF -DUSE_BZIP2=OFF \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/lib/pkgconfig" "$DEST/share" "$DEST/bin" "$DEST"/lib/*.a
    mkdir -p "$DEST/bin"
    lib_condivisa_sua cfitsio 10 "-lz -lm"
    lib_fine "$ARCHIVIO.sha256"
}
lib_tutte "$1"
