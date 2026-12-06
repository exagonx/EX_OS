#!/bin/bash
# =============================================================================
# tools/json-glib-exos/costruisci.sh - JSON-GLib for EX-OS, 32 and 64 bit
# (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/json-glib-exos/costruisci.sh [32|64]     both by default
#
# JSON with GObject, asked by GIMP and GEGL. libjson-glib-1.0.so.0,
# include/json-glib-1.0, json-glib-validate and json-glib-format. No
# introspection (it runs target programs), the translations with the host's
# msgfmt (gettext-host, as GLib).
#
# The archive: json-glib-1.10.8.tar.xz from
# https://download.gnome.org/sources/json-glib/1.10/, sha256 equal to the
# release's json-glib-1.10.8.sha256sum (55c5c141...12dd).
# =============================================================================
NOME=json-glib
VER=1.10.8
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/json-glib/json-glib-$VER.tar.xz

costruisci() {
    [ -x "$TC/gettext-host/inst/bin/msgfmt" ] ||
        manca "msgfmt" "il gettext-1.0 di terze-parti costruito per l'host in $TC/gettext-host/inst (tools/libreoffice-exos)"
    export PATH="$TC/gettext-host/inst/bin:$PATH"
    lib_per "$1"
    lib_sorgente
    local I=$CROSS/$T/include L=$CROSS/$T/lib
    lib_pc "$B/pc" glib-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lglib-2.0 -lintl"
    lib_pc "$B/pc" gobject-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgobject-2.0 -lglib-2.0 -lintl"
    lib_pc "$B/pc" gio-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    lib_meson_cross_oggi "$B/pc"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Dintrospection=disabled -Ddocumentation=disabled -Dgtk_doc=disabled -Dman=false \
        -Dtests=false -Dconformance=false -Dinstalled_tests=false -Dnls=enabled \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/pkgconfig" "$DEST/libexec" "$DEST/share/installed-tests"
    # ! ITS OWN SHARED BUILD, WITH UPSTREAM'S -Wl,-Bsymbolic (6/12/2026):
    # relinked from the archive by lib_condivisa it lost it, and its calls
    # to its own json_object_get_type() (the GType of JsonObject) went to
    # json-c's function of the same name, loaded first beside libmypaint -
    # GEGL fell at 32 bit, and at 64 got a wrong type in silence
    rm -f "$DEST/lib/libjson-glib-1.0.a"
    lib_condivisa_sua json-glib-1.0 0 "-lgio-2.0 -lgobject-2.0 -lglib-2.0 -lintl"
    lib_fine
}
lib_tutte "$1"
