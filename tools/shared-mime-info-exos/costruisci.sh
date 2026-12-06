#!/bin/bash
# =============================================================================
# tools/shared-mime-info-exos/costruisci.sh - the file types database of
# freedesktop.org for EX-OS, 32 and 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/shared-mime-info-exos/costruisci.sh [32|64]     both by default
#
# ! GIO TELLS A FILE'S TYPE WITH IT, AND GDK-PIXBUF PICKS ITS LOADER BY THAT
# TYPE: without share/mime/mime.cache every file is application/octet-stream,
# no image loads ("Couldn't recognize the image file format" for a PNG), and
# GTK 3 aborts on its first icon (Glade, 6 December 2026). Linux has it in
# every desktop.
#
# Out: share/mime (mime.cache, globs2, magic... and the XML of every type,
# with the translated descriptions), bin/update-mime-database for EX-OS (a
# package that brings its own types runs it). The database is made on the
# build machine with ITS update-mime-database: the one built here is an EX-OS
# program. Debian's shared-mime-info package has it (the format of
# mime.cache is the same, 1.2, since 2008).
#
# The archive: shared-mime-info-2.5.1.tar.gz, the archive of the tag 2.5.1
# from https://gitlab.freedesktop.org/xdg/shared-mime-info (no signed
# tarball for this release): sha256 ea248ea1...9128, tag on commit
# fd8ab89c20093f1bfba8fa9e302ba584fffd0fd7.
# =============================================================================
NOME=shared-mime-info
VER=2.5.1
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/shared-mime-info/shared-mime-info-$VER.tar.gz
SHA=ea248ea157b7fa0165f4fe282c84919fa84c3f175553642f229c8f1ab7539128

costruisci() {
    command -v update-mime-database > /dev/null ||
        manca "update-mime-database sulla macchina di costruzione" "apt install shared-mime-info"
    # the translations: msgfmt and itstool of the host, as Glade
    [ -x "$TC/gettext-host/inst/bin/msgfmt" ] ||
        manca "msgfmt" "il gettext-1.0 di terze-parti costruito per l'host in $TC/gettext-host/inst (tools/libreoffice-exos)"
    export PATH="$TC/gettext-host/inst/bin:$TC/strumenti/itstool-2.0.7/bin:$PATH"
    command -v itstool > /dev/null || manca "itstool" "tools/glade-exos/costruisci.sh (lo scarica in $TC/strumenti)"
    lib_per "$1"
    [ -f "$ARCHIVIO" ] || { mkdir -p "$(dirname "$ARCHIVIO")"; curl -sSfL -o "$ARCHIVIO" \
        "https://gitlab.freedesktop.org/xdg/shared-mime-info/-/archive/$VER/shared-mime-info-$VER.tar.gz" ||
        { echo "non scarico $ARCHIVIO"; exit 1; }; }
    echo "$SHA  $ARCHIVIO" | sha256sum -c --quiet || { echo "$ARCHIVIO: sha256 diverso"; exit 1; }
    lib_sorgente
    local I=$CROSS/$T/include L=$CROSS/$T/lib g
    lib_pc "$B/pc" glib-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lglib-2.0 -lintl"
    lib_pc "$B/pc" gobject-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" gio-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" libxml-2.0 2.15.4 "-I$I/libxml2" "-L$L -lxml2"
    lib_meson_cross_oggi "$B/pc"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload \
        -Dupdate-mimedb=false -Dbuild-tools=true -Dbuild-translations=true \
        -Dbuild-tests=false -Dbuild-spec=false \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A8 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"; mkdir -p "$DEST/include" "$DEST/lib"
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share/pkgconfig" "$DEST/share/gettext"
    # (it warns that the folder is not among the host's own: true, and fine)
    update-mime-database "$DEST/share/mime" > /dev/null || { echo "update-mime-database fallito"; exit 1; }
    [ -s "$DEST/share/mime/mime.cache" ] || { echo "manca $DEST/share/mime/mime.cache"; exit 1; }
    "$CROSS/bin/$T-readelf" -d "$DEST/bin/update-mime-database" | grep -q NEEDED ||
        { echo "update-mime-database non e' un programma di EX-OS?"; exit 1; }
    lib_fine
}
lib_tutte "$1"
