#!/bin/bash
# =============================================================================
# tools/glib-networking-exos/costruisci.sh - glib-networking for EX-OS, 32 and
# 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/glib-networking-exos/costruisci.sh [32|64]     both by default
#
# TLS for GIO (GTlsConnection: https in every GLib program), as a GIO module:
# lib/gio/modules/libgioopenssl.so over the system's OpenSSL, and the proxy
# from the environment (http_proxy, https_proxy, no_proxy) in
# libgioenvironmentproxy.so. GIMP 3 refuses to build without it.
# Left out: GnuTLS (EX-OS has OpenSSL), libproxy and GNOME's proxy settings
# (neither on EX-OS).
# ! default_library=shared: with static the modules come out as archives,
# for a GIO linked statically; ours loads them with dlopen.
#
# The archive: glib-networking-2.90.1.tar.xz from
# https://download.gnome.org/sources/glib-networking/2.90/, sha256 equal to
# the release's glib-networking-2.90.1.sha256sum (ea956365...c18a).
# =============================================================================
NOME=glib-networking
VER=2.90.1
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/glib-networking/glib-networking-$VER.tar.xz

costruisci() {
    [ -x "$TC/gettext-host/inst/bin/msgfmt" ] ||
        manca "msgfmt" "il gettext-1.0 di terze-parti costruito per l'host in $TC/gettext-host/inst (tools/libreoffice-exos)"
    export PATH="$TC/gettext-host/inst/bin:$PATH"
    lib_per "$1"
    lib_sorgente
    local I=$CROSS/$T/include L=$CROSS/$T/lib
    lib_pc "$B/pc" glib-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lglib-2.0 -lintl"
    lib_pc "$B/pc" gobject-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" gmodule-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgmodule-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" gio-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    # where GIO looks for its modules (GLib's prefix is /exos)
    sed -i '1i giomoduledir=/exos/lib/gio/modules' "$B/pc/gio-2.0.pc"
    lib_pc "$B/pc" openssl 4.1.0 "-I$I" "-L$L -lssl -lcrypto"
    lib_pc "$B/pc" libssl 4.1.0 "-I$I" "-L$L -lssl -lcrypto"
    lib_pc "$B/pc" libcrypto 4.1.0 "-I$I" "-L$L -lcrypto"
    lib_meson_cross_oggi "$B/pc"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Dgnutls=disabled -Dopenssl=enabled -Denvironment_proxy=enabled -Dlibproxy=disabled \
        -Dgnome_proxy=disabled -Dtests=false -Dinstalled_tests=false \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"; mkdir -p "$DEST/include" "$DEST/lib"
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    local m
    for m in libgioopenssl.so libgioenvironmentproxy.so; do
        [ -f "$DEST/lib/gio/modules/$m" ] || { echo "glib-networking: manca lib/gio/modules/$m"; exit 1; }
        "$CROSS/bin/$T-readelf" -d "$DEST/lib/gio/modules/$m" | grep -q "libgio-2.0.so.0" ||
            { echo "glib-networking: $m non usa libgio-2.0.so.0 (un GIO statico dentro?)"; exit 1; }
    done
    lib_fine
}
lib_tutte "$1"
