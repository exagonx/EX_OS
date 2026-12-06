#!/bin/bash
# =============================================================================
# tools/curl-exos/costruisci.sh - curl for EX-OS, 32 and 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/curl-exos/costruisci.sh [32|64]     both by default
#
# libcurl.so.4 (the soname of upstream), include/curl, the curl program.
# Under appstream (GIMP 3's extension metadata) and every program that
# downloads. Its own shared build (lib_condivisa_sua): curl marks its exports
# (CURL_EXTERN), the lesson of Exiv2.
#
# Over OpenSSL (the CA bundle /exos/ssl/certi.pem, the file
# tools/iso/prova-tls.c reads), nghttp2 (HTTP/2), zlib, Brotli and zstd. Left
# out until their library is on EX-OS: libpsl (the public suffix list for
# cookies), libidn2 (international names), libssh2 (scp and sftp).
#
# The archive: curl-8.23.0.tar.xz from
# https://github.com/curl/curl/releases/tag/curl-8_23_0, sha256 equal to the
# digest of the release (8dadd7d2...e6c5).
# =============================================================================
NOME=curl
VER=8.23.0
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/curl/curl-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    local I=$CROSS/$T/include L=$CROSS/$T/lib
    lib_pc "$B/pc" libbrotlicommon 1.2.1 "-I$I" "-L$L -lbrotlicommon"
    lib_pc "$B/pc" libbrotlidec 1.2.1 "-I$I" "-L$L -lbrotlidec -lbrotlicommon"
    lib_pc "$B/pc" libzstd 1.5.7 "-I$I" "-L$L -lzstd"
    lib_pc "$B/pc" libnghttp2 1.71.0 "-I$I" "-L$L -lnghttp2"
    lib_cmake_toolchain "$B/pc"
    cmake -S "$SRC" -B "$B/obj" -DCMAKE_TOOLCHAIN_FILE="$B/exos.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/exos -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=ON -DBUILD_STATIC_LIBS=OFF \
        -DCMAKE_EXE_LINKER_FLAGS=" " -DBUILD_CURL_EXE=ON -DBUILD_TESTING=OFF -DBUILD_LIBCURL_DOCS=OFF \
        -DBUILD_MISC_DOCS=OFF -DENABLE_CURL_MANUAL=OFF -DBUILD_EXAMPLES=OFF \
        -DCURL_USE_OPENSSL=ON -DUSE_NGHTTP2=ON -DCURL_BROTLI=ON -DCURL_ZSTD=ON -DCURL_ZLIB=ON \
        -DCURL_USE_LIBPSL=OFF -DUSE_LIBIDN2=OFF -DCURL_USE_LIBSSH2=OFF -DCURL_USE_LIBSSH=OFF \
        -DCURL_USE_GSSAPI=OFF -DENABLE_ARES=OFF -DUSE_NGTCP2=OFF -DCURL_DISABLE_LDAP=ON \
        -DCURL_CA_BUNDLE=/exos/ssl/certi.pem -DCURL_CA_PATH=none -DCURL_CA_FALLBACK=OFF \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/cmake" "$DEST/lib/pkgconfig" "$DEST/share" "$DEST/bin/curl-config" "$DEST/bin/wcurl"
    local f
    for f in libnghttp2 libbrotlidec libzstd libssl libz.so; do
        "$CROSS/bin/$T-readelf" -d "$DEST/lib/libcurl.so.4" | grep -q "$f" || { echo "curl: libcurl senza $f"; exit 1; }
    done
    lib_condivisa_sua curl 4 "-lnghttp2 -lssl -lcrypto -lbrotlidec -lzstd -lz"
    lib_fine
}
lib_tutte "$1"
