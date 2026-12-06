#!/bin/bash
# =============================================================================
# tools/libarchive-exos/costruisci.sh - libarchive for EX-OS, 32 and 64 bit
# (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libarchive-exos/costruisci.sh [32|64]     both by default
#
# Reading and writing archives (tar, zip, 7z, cpio, ISO, xar...), asked by
# GIMP 3 for its extensions: libarchive.so.13 (the soname of upstream),
# include/archive.h. Its own shared build (lib_condivisa_sua): libarchive
# marks its exports (__LA_DECL), the lesson of Exiv2.
#
# With zlib, bzip2, xz, lz4, zstd, OpenSSL (encrypted zip, digests), libxml2
# (xar) and the libc's iconv. Left out: libb2 and LZO (not on EX-OS), ACL and
# extended attributes (EX-OS's file systems have neither). No bsdtar,
# bsdcpio, bsdcat, bsdunzip: EX-OS has its tar (lib/extar), and they would be
# static programs beside a shared library.
#
# The archive: libarchive-3.8.11.tar.xz from
# https://github.com/libarchive/libarchive/releases/tag/v3.8.11, sha256 equal
# to the digest of the release (a3dc0872...43d2).
# =============================================================================
NOME=libarchive
VER=3.8.11
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libarchive/libarchive-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    local I=$CROSS/$T/include L=$CROSS/$T/lib
    lib_pc "$B/pc" libzstd 1.5.7 "-I$I" "-L$L -lzstd"
    lib_pc "$B/pc" liblz4 1.10.0 "-I$I" "-L$L -llz4"
    lib_pc "$B/pc" liblzma 5.8.4 "-I$I" "-L$L -llzma"
    lib_pc "$B/pc" libxml-2.0 2.15.4 "-I$I/libxml2" "-L$L -lxml2"
    lib_pc "$B/pc" openssl 4.1.0 "-I$I" "-L$L -lssl -lcrypto"
    lib_cmake_toolchain "$B/pc"
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON \
        -DENABLE_OPENSSL=ON -DENABLE_MBEDTLS=OFF -DENABLE_NETTLE=OFF -DENABLE_LIBB2=OFF \
        -DENABLE_LZ4=ON -DENABLE_LZO=OFF -DENABLE_LZMA=ON -DENABLE_ZSTD=ON -DENABLE_ZLIB=ON \
        -DENABLE_BZip2=ON -DENABLE_LIBXML2=ON -DENABLE_EXPAT=OFF -DENABLE_PCREPOSIX=OFF \
        -DENABLE_PCRE2POSIX=OFF -DENABLE_XATTR=OFF -DENABLE_ACL=OFF -DENABLE_ICONV=ON \
        -DENABLE_TAR=OFF -DENABLE_CPIO=OFF -DENABLE_CAT=OFF -DENABLE_UNZIP=OFF -DENABLE_TEST=OFF \
        -DLIBXML2_INCLUDE_DIR="$CROSS/$T/include/libxml2" \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/lib/pkgconfig" "$DEST/share" "$DEST"/lib/libarchive.a
    local f
    for f in libz.so libbz2 liblzma liblz4 libzstd libxml2 libcrypto; do
        "$CROSS/bin/$T-readelf" -d "$DEST/lib/libarchive.so.13" | grep -q "$f" || { echo "libarchive: senza $f"; exit 1; }
    done
    lib_condivisa_sua archive 13 "-lssl -lcrypto -lxml2 -llz4 -lzstd -llzma -lbz2 -lz -lm"
    lib_fine
}
lib_tutte "$1"
