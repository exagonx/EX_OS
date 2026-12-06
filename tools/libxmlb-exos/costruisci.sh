#!/bin/bash
# =============================================================================
# tools/libxmlb-exos/costruisci.sh - libxmlb for EX-OS, 32 and 64 bit
# (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libxmlb-exos/costruisci.sh [32|64]     both by default
#
# XML compiled into a binary blob that is queried in place (mmap), under
# appstream (its metadata cache): libxmlb.so.2 (the soname of upstream),
# include/libxmlb-2, xb-tool. Over GLib, xz and zstd. Built shared by meson
# itself: the library has its symbol map (libxmlb.map), lib_condivisa_sua
# keeps it. No introspection (D35), no stemmer (libstemmer is not on EX-OS).
#
# The archive: libxmlb-0.3.30.tar.xz from
# https://github.com/hughsie/libxmlb/releases/tag/0.3.30, sha256 equal to the
# digest of the release and to its libxmlb-0.3.30.tar.xz.sha256sum
# (2cb894b8...3a68).
# =============================================================================
NOME=libxmlb
VER=0.3.30
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libxmlb/libxmlb-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    local I=$CROSS/$T/include L=$CROSS/$T/lib
    lib_pc "$B/pc" glib-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lglib-2.0 -lintl"
    lib_pc "$B/pc" gobject-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" gio-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" gio-unix-2.0 2.90.2 "-I$I/glib-2.0 -I$I/gio-unix-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" liblzma 5.8.4 "-I$I" "-L$L -llzma"
    lib_pc "$B/pc" libzstd 1.5.7 "-I$I" "-L$L -lzstd"
    lib_meson_cross_oggi "$B/pc"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Dgtkdoc=false -Dintrospection=false -Dtests=false -Dstemmer=false -Dcli=true \
        -Dlzma=enabled -Dzstd=enabled \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"; mkdir -p "$DEST/include" "$DEST/lib"
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/pkgconfig" "$DEST/libexec" "$DEST/share/installed-tests"
    lib_condivisa_sua xmlb 2 "-lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl -llzma -lzstd"
    lib_fine
}
lib_tutte "$1"
