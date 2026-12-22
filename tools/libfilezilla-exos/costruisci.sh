#!/bin/bash
# =============================================================================
# tools/libfilezilla-exos/costruisci.sh - libfilezilla for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libfilezilla-exos/costruisci.sh [32|64]      both by default
#
# libfilezilla.so.61, FileZilla's own C++ base (events, sockets, TLS on
# GnuTLS, hashes on Nettle), voce 178. See tools/librerie-exos/comune.sh.
#
# The archive: libfilezilla_0.59.0.orig.tar.xz from Debian's pool (the
# project's download page is behind an anti-bot script), its sha256 equal
# to the one in libfilezilla_0.59.0-1.dsc, which is signed by Anibal
# Monsalve Salazar (C6045C813887B77C2DFF97A57C56ACFE947897D8).
#
# ! ITS OWN SHARED BUILD (lib_libtool_exos, lib_condivisa_sua): it compiles
# with -fvisibility=hidden and marks its API with FZ_PUBLIC_SYMBOL only
# when it builds the shared library; a .so made from its static archive
# would export nothing.
# =============================================================================
NOME=libfilezilla
VER=0.59.0
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libfilezilla/libfilezilla_$VER.orig.tar.xz

costruisci() {
    local P I L
    [ -x "$TC/gettext-host/inst/bin/xgettext" ] ||
        manca "xgettext" "il gettext-1.0 di terze-parti costruito per l'host in $TC/gettext-host/inst (tools/libreoffice-exos)"
    export PATH="$TC/gettext-host/inst/bin:$PATH"
    lib_per "$1"
    [ -f "$CROSS/$T/lib/libgnutls.so.30" ] || manca "GnuTLS a $BIT bit" "tools/gnutls-exos/costruisci.sh $BIT"
    lib_sorgente
    lib_config_sub
    lib_libtool_exos "$SRC/configure"
    I=$CROSS/$T/include L=$CROSS/$T/lib P=$B/pc
    lib_pc "$P" gmp 6.3.0 "-I$I" "-L$L -lgmp"
    lib_pc "$P" nettle 4.0 "-I$I" "-L$L -lnettle"
    lib_pc "$P" hogweed 4.0 "-I$I" "-L$L -lhogweed"
    lib_pc "$P" gnutls 3.8.14 "-I$I" "-L$L -lgnutls"
    mkdir -p "$B/obj"
    ( cd "$B/obj" && PKG_CONFIG_LIBDIR=$P PKG_CONFIG_PATH= "$SRC/configure" --host=$T --build=x86_64-pc-linux-gnu \
        --prefix=/exos CC=$CC CXX=$CXX AR=$AR RANLIB=$RANLIB \
        CFLAGS="$CFLAGS" CXXFLAGS="$CFLAGS" CPPFLAGS="-I$I" LDFLAGS="-L$L" \
        --enable-shared --disable-static --disable-doxygen-doc ) > "$B/configura.log" 2>&1 \
        || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST"/lib/*.la
    lib_condivisa_sua filezilla 61 "-lgnutls -lnettle -lhogweed -lgmp -lstdc++ -lgcc_s -lm"
    lib_fine
}
lib_tutte "$1"
