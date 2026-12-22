#!/bin/bash
# =============================================================================
# tools/gnutls-exos/costruisci.sh - GnuTLS for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/gnutls-exos/costruisci.sh [32|64]      both by default
#
# libgnutls.so.30, the TLS library of libfilezilla and so of FileZilla
# (voce 178), on the system's Nettle, GMP, libtasn1, libidn2, libunistring,
# zlib, Brotli and Zstandard. See tools/librerie-exos/comune.sh.
#
# The archive: gnutls-3.8.14.tar.xz and .sig from
# https://www.gnupg.org/ftp/gcrypt/gnutls/v3.8/, signed by Alexander Sosedkin.
#
# ! THE CA LIST IS OPENSSL'S: /exos/ssl/certi.pem (tools/curl-exos), so a
# certificate the system trusts is trusted by both libraries.
# Left out: p11-kit (PKCS#11 tokens) and the TPM, neither is on EX-OS; the
# C++ wrapper (libgnutlsxx), nobody asks for it; the tools (gnutls-cli,
# certtool): not needed by FileZilla.
# =============================================================================
NOME=gnutls
VER=3.8.14
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/gnutls/gnutls-$VER.tar.xz

costruisci() {
    local P I L l
    lib_per "$1"
    for l in nettle hogweed gmp tasn1 idn2 unistring; do
        [ -f "$CROSS/$T/lib/lib$l.so" ] || manca "lib$l a $BIT bit" "tools/{gmp,nettle,libtasn1,libunistring,libidn2}-exos/costruisci.sh $BIT"
    done
    lib_sorgente
    lib_config_sub
    I=$CROSS/$T/include L=$CROSS/$T/lib P=$B/pc
    lib_pc "$P" nettle 4.0 "-I$I" "-L$L -lnettle"
    lib_pc "$P" hogweed 4.0 "-I$I" "-L$L -lhogweed -lnettle -lgmp"
    lib_pc "$P" libtasn1 4.21.0 "-I$I" "-L$L -ltasn1"
    lib_pc "$P" libidn2 2.3.8 "-I$I" "-L$L -lidn2 -lunistring"
    lib_pc "$P" zlib 1.3.1 "-I$I" "-L$L -lz"
    lib_pc "$P" libbrotlienc 1.1.0 "-I$I" "-L$L -lbrotlienc -lbrotlicommon"
    lib_pc "$P" libbrotlidec 1.1.0 "-I$I" "-L$L -lbrotlidec -lbrotlicommon"
    lib_pc "$P" libzstd 1.5.7 "-I$I" "-L$L -lzstd"
    mkdir -p "$B/obj"
    ( cd "$B/obj" && PKG_CONFIG_LIBDIR=$P PKG_CONFIG_PATH= "$SRC/configure" --host=$T --build=x86_64-pc-linux-gnu \
        --prefix=/exos CC="$CC -std=gnu17" AR=$AR RANLIB=$RANLIB \
        CFLAGS="$CFLAGS" CPPFLAGS="-I$I" LDFLAGS="-L$L" GMP_CFLAGS="-I$I" GMP_LIBS="-L$L -lgmp" \
        --disable-shared --enable-static --with-pic \
        --with-default-trust-store-file=/exos/ssl/certi.pem \
        --without-p11-kit --without-tpm --without-tpm2 --without-included-unistring \
        --with-libunistring-prefix=$CROSS/$T --with-zlib=link --with-brotli=link --with-zstd=link \
        --disable-cxx --disable-tools --disable-doc --disable-tests --disable-manpages ) > "$B/configura.log" 2>&1 \
        || { tail -20 "$B/configura.log"; exit 1; }
    for l in "Trust store file: */exos/ssl/certi.pem" "IDNA support: *IDNA 2008" "checking for zlib... yes" "checking for libbrotlienc >= 1.0.0... yes" "checking for libzstd... yes" "Random gen. variant: *getentropy"; do
        grep -q "$l" "$B/configura.log" || { echo "gnutls: nel configure manca '$l'"; grep -A40 "Summary of build options" "$B/configura.log" | head -60; exit 1; }
    done
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST"/lib/*.la "$DEST/bin"
    lib_condivisa gnutls 30 "-lnettle -lhogweed -lgmp -ltasn1 -lidn2 -lunistring -lz -lbrotlienc -lbrotlidec -lzstd -lintl"
    lib_fine
}
lib_tutte "$1"
