#!/bin/bash
# =============================================================================
# tools/cups-exos/costruisci.sh - libcups for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/cups-exos/costruisci.sh [32|64]      both by default
#
# See tools/librerie-exos/comune.sh for where everything ends up.
#
# D58 (OpenJDK built as for Linux): java.desktop's printing includes
# cups/cups.h and cups/ppd.h and opens libcups.so.2 at run time, so EX-OS
# gets the CUPS client library: libcups.so.2 talks IPP over TCP (and TLS
# through the system's OpenSSL) to a CUPS server on the network. The
# library only - no scheduler, no filters, no backends: EX-OS prints
# through a server, it does not run one.
#
# The archive: cups-2.4.21-source.tar.gz from
# https://github.com/OpenPrinting/cups/releases/tag/v2.4.21 (8 December
# 2026; sha256 7ec48cf2...a70f, the digest GitHub gives for the asset)
# =============================================================================
NOME=cups
VER=2.4.21
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/cups/cups-2.4.21-source.tar.gz
SHA=7ec48cf2a818266a31f8c38cb4c986c689f7776605de83b352a55e7281bea70f

costruisci() {
    lib_per "$1"
    [ "$(sha256sum "$ARCHIVIO" | cut -d' ' -f1)" = $SHA ] || manca "l'archivio giusto" "sha256 diverso: riscaricalo"
    lib_sorgente
    lib_config_sub
    lib_libc_di_oggi
    # OpenSSL from the sysroot (tools/openssl-exos), told by a .pc of ours
    lib_pc "$B/pc" openssl 4.1.0 "-I$CROSS/$T/include" "-L$CROSS/$T/lib -lssl -lcrypto"
    lib_pc "$B/pc" zlib 1.3 "-I$CROSS/$T/include" "-L$CROSS/$T/lib -lz"
    # CUPS builds in its own tree (Makedefs, no libtool, no VPATH)
    ( cd "$SRC" && PKG_CONFIG_LIBDIR="$B/pc" PKG_CONFIG_PATH= ./configure --host=$T \
        --build=x86_64-pc-linux-gnu --prefix=/exos --sysconfdir=/boot --localstatedir=/tmp \
        CC=$CC CXX=$CXX AR=$AR RANLIB=$RANLIB CFLAGS="$CFLAGS -D__unix__" \
        CPPFLAGS="-I$B/libc/include" LDFLAGS="-L$B/libc" \
        --enable-shared --disable-static --with-tls=openssl \
        --disable-gssapi --disable-dbus --disable-libusb --disable-acl --disable-pam \
        --with-dnssd=no --without-systemd --without-ondemand --disable-relro \
        --disable-unit-tests --without-rcdir --with-languages=none \
        ) > "$B/configura.log" 2>&1 \
        || { tail -25 "$B/configura.log"; exit 1; }
    make -C "$SRC/cups" -j4 libs > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    mkdir -p "$DEST/lib" "$DEST/include/cups" "$DEST/lib/pkgconfig"
    cp -p "$SRC/cups/libcups.so.2" "$DEST/lib/"
    ln -sf libcups.so.2 "$DEST/lib/libcups.so"
    # the public headers, by CUPS's own rule
    make -C "$SRC/cups" install-headers BUILDROOT="$OUT" >> "$B/costruisci.log" 2>&1 \
        || { tail -5 "$B/costruisci.log"; exit 1; }
    [ -f "$DEST/include/cups/cups.h" ] && [ -f "$DEST/include/cups/ppd.h" ] \
        || { echo "! cups.h o ppd.h non installati"; exit 1; }
    lib_pc "$DEST/lib/pkgconfig" cups $VER "-I/exos/include" "-L/exos/lib -lcups"
    lib_fine
}
lib_tutte "$1"
