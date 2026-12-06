#!/bin/bash
# =============================================================================
# tools/libfyaml-exos/costruisci.sh - libfyaml for EX-OS, 32 and 64 bit
# (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libfyaml-exos/costruisci.sh [32|64]     both by default
#
# YAML 1.2 in C, under appstream (its DEP-11 catalogs): libfyaml.so.0 (the
# soname of upstream), include/libfyaml.h. Its own shared build
# (lib_condivisa_sua). No tools (fy-tool), no tests, no libclang reflection;
# ENABLE_PORTABLE_TARGET, so no instructions of the build machine.
#
# ! 0.9.6, NOT 1.0: 1.0.0 is still at its release candidates (rc2, November
# 2026). appstream asks ">= 0.8".
# exos-0.9.6.patch: libfyaml-endian.h takes <endian.h> by the platform's
# name (Linux, Cygwin, OpenBSD...), EX-OS added - the libc's is complete.
# And libfyaml-vlsize.h's 32-bit branch, which builds on no 32-bit machine
# (an undeclared sz, three arguments to a function of two, a size_t * where
# the decoder writes a uint64_t): fixed as the 64-bit branch does it.
#
# The archive: libfyaml-0.9.6.tar.gz from
# https://github.com/pantoniou/libfyaml/releases/tag/v0.9.6, sha256 equal to
# the digest of the release (a59cc333...c483).
# =============================================================================
NOME=libfyaml
VER=0.9.6
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libfyaml/libfyaml-$VER.tar.gz
PATCH=$R/tools/libfyaml-exos/exos-$VER.patch

costruisci() {
    lib_per "$1"
    lib_sorgente
    patch -d "$SRC" -p1 --quiet < "$PATCH" || { echo "la patch $PATCH non si applica"; exit 1; }
    mkdir -p "$B/pc"
    lib_cmake_toolchain "$B/pc"
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON -DCMAKE_EXE_LINKER_FLAGS=" " \
        -DENABLE_PORTABLE_TARGET=ON -DENABLE_STATIC_TOOLS=OFF -DENABLE_NETWORK=OFF \
        -DBUILD_TESTING=OFF -DENABLE_LIBCLANG=OFF \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 fyaml > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"; mkdir -p "$DEST/include" "$DEST/lib"
    cp "$SRC"/include/libfyaml.h "$DEST/include/"
    [ -d "$SRC/include/libfyaml" ] && cp -r "$SRC/include/libfyaml" "$DEST/include/"
    cp -P "$B"/obj/libfyaml.so* "$DEST/lib/" || exit 1
    lib_condivisa_sua fyaml 0 "-lm"
    lib_fine "$PATCH"
}
lib_tutte "$1"
