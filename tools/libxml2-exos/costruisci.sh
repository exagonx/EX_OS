#!/bin/bash
# =============================================================================
# tools/libxml2-exos/costruisci.sh - libxml2 for EX-OS, 32 and 64 bit
# (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libxml2-exos/costruisci.sh [32|64]     both by default
#
# The XML parser: Glade's project files, GTK's builder tools, GIMP,
# shared-mime-info. libxml2.so.16 (upstream's soname since 2.14), headers in
# include/libxml2. Until now only inside ExOffice; this is the system's one.
# iconv from the libc, zlib from the sysroot; no Python module, no ICU, no
# readline (no xmllint shell: the library only).
#
# The archive: libxml2-2.15.4.tar.xz from
# https://download.gnome.org/sources/libxml2/2.15/, sha256 equal to the
# release's libxml2-2.15.4.sha256sum.
# =============================================================================
NOME=libxml2
VER=2.15.4
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libxml2/libxml2-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_pc "$B/pc" zlib 1.3.2 "" "-lz"
    lib_meson_cross "$B/pc"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=static \
        -Dpython=disabled -Dicu=disabled -Dreadline=disabled -Dhistory=disabled \
        -Diconv=enabled -Dzlib=enabled -Dthreads=enabled -Ddocs=disabled \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST/lib/cmake" "$DEST/bin"
    mkdir -p "$DEST/bin"
    # the soname as upstream's meson.build makes it: so_version = major +
    # v_min_compat (14), 2 + 14 = 16 for the whole 2.x line since 2.14
    grep -q "^v_min_compat = 14$" "$SRC/meson.build" ||
        { echo "libxml2: v_min_compat cambiato, ricalcola il soname"; exit 1; }
    lib_condivisa xml2 16 "-lz -lm"
    lib_fine
}
lib_tutte "$1"
