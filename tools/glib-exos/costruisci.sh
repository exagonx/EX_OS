#!/bin/bash
# =============================================================================
# tools/glib-exos/costruisci.sh - GLib for EX-OS, 32 and 64 bit (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/glib-exos/costruisci.sh [32|64]     both by default
#     GLIB_CONFIGURA=1 ...                      stops after meson setup
#
# The base of GTK3, GTK4, Glade and GIMP: libglib-2.0, libgobject-2.0,
# libgmodule-2.0, libgio-2.0, libgthread-2.0, shared, over libffi, pcre2,
# zlib and libintl of the sysroot. Built with Meson against the libc of
# today (lib_libc_di_oggi): eventfd (kernel 0.386), mkostemp, prctl came
# with this port.
#
# exos-2.90.2.patch: GLib's own platform lists learn EX-OS where it does
# what Linux does (g_unix_fd_query_path: /proc/self/fd/N).
#
# The archive: glib-2.90.2.tar.xz from
# https://download.gnome.org/sources/glib/2.90/, sha256 equal to the
# release's glib-2.90.2.sha256sum (edf473b4...32fd).
# =============================================================================
NOME=glib
VER=2.90.2
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/glib/glib-$VER.tar.xz
PATCH=$R/tools/glib-exos/exos-$VER.patch

costruisci() {
    for p in meson ninja; do
        command -v $p > /dev/null || manca "$p" "apt install $p (sulla macchina di costruzione)"
    done
    # xgettext and msgfmt of the host (the .mo files): the gettext-1.0 built
    # for ExOffice (tools/libreoffice-exos), the host has none
    [ -x "$TC/gettext-host/inst/bin/xgettext" ] ||
        manca "xgettext" "il gettext-1.0 di terze-parti costruito per l'host in $TC/gettext-host/inst (tools/libreoffice-exos)"
    export PATH="$TC/gettext-host/inst/bin:$PATH"
    lib_per "$1"
    lib_sorgente
    patch -d "$SRC" -p1 --quiet < "$PATCH" || { echo "la patch $PATCH non si applica"; exit 1; }
    lib_pc "$B/pc" zlib 1.3.2 "" "-lz"
    lib_pc "$B/pc" libffi 3.8.2 "" "-lffi"
    lib_pc "$B/pc" libpcre2-8 10.49 "" "-lpcre2-8"
    lib_meson_cross_oggi "$B/pc"

    # ! INTROSPECTION (GIMP, GTK): GLib-2.0.gir, GObject, Gio, GModule are
    # GLib's own since 2.80. When GI is in the sysroot (built after GLib:
    # tools/gobject-introspection-exos), the dumpers run in EX-OS through
    # exos-esegui (meson's exe_wrapper); g_ir_scanner of GI's .pc is
    # g-ir-scanner-exos. On the first build GI is not there: no introspection.
    local intro=disabled gipc="$CROSS/$T/lib/pkgconfig/gobject-introspection-1.0.pc"
    if [ -f "$gipc" ]; then
        intro=enabled
        cp "$gipc" "$B/pc/"
        # its Requires: glib-2.0 and gobject-2.0, the ones of the sysroot
        lib_pc "$B/pc" glib-2.0 "$VER" "" "-lglib-2.0"
        lib_pc "$B/pc" gobject-2.0 "$VER" "" "-lgobject-2.0 -lglib-2.0"
        # find_program('g-ir-scanner') reads [binaries], not the .pc
        sed -i -e "/^\[binaries\]/a exe_wrapper = ['$(readlink -f "$R/tools/exos-esegui")/esegui']" \
               -e "/^\[binaries\]/a g-ir-scanner = '$(readlink -f "$R/tools/exos-esegui")/g-ir-scanner-exos'" "$B/exos.meson"
        export EXOS_ESEGUI_BIT=$BIT EXOS_ESEGUI_LIBC="$B/libc"
    fi

    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true -Db_lundef=false --wrap-mode=nodownload \
        -Ddefault_library=shared -Dselinux=disabled -Dxattr=false -Dlibmount=disabled \
        -Dman-pages=disabled -Ddtrace=disabled -Dsystemtap=disabled -Dsysprof=disabled \
        -Ddocumentation=false -Dtests=false -Dinstalled_tests=false -Dintrospection=$intro \
        -Dnls=enabled -Dglib_debug=disabled -Dlibelf=disabled \
        > "$B/configura.log" 2>&1 || { tail -40 "$B/configura.log"; exit 1; }
    [ "${GLIB_CONFIGURA:-}" = 1 ] && { echo "configurato: $B/configura.log"; return 0; }
    ninja -C "$B/obj" -j"$(nproc)" > "$B/costruisci.log" 2>&1 ||
        { grep -m10 -B2 -A8 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$DEST"    # lib_condivisa_sua left real files where meson puts links
    DESTDIR="$OUT" ninja -C "$B/obj" install > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/pkgconfig"
    # glibconfig.h (the per-architecture one) next to glib.h: lib_fine copies
    # include/ to the sysroots, and one -I.../glib-2.0 then finds both
    mv "$DEST/lib/glib-2.0/include/glibconfig.h" "$DEST/include/glib-2.0/"
    rm -rf "$DEST/lib/glib-2.0"
    # GLib's own build makes the shared objects (they call each other's
    # private symbols): the real file under its soname, no symbolic links
    lib_condivisa_sua glib-2.0 0 "-lpcre2-8 -lintl -lm"
    lib_condivisa_sua gmodule-2.0 0 "-lglib-2.0"
    lib_condivisa_sua gobject-2.0 0 "-lglib-2.0 -lffi"
    lib_condivisa_sua gthread-2.0 0 "-lglib-2.0"
    lib_condivisa_sua gio-2.0 0 "-lgobject-2.0 -lgmodule-2.0 -lglib-2.0 -lz -lintl"
    # libgirepository-2.0 is GLib's own since 2.80, built even without the
    # introspection data (that needs g-ir-scanner run on EX-OS binaries)
    if ls "$DEST"/lib/libgirepository-2.0.so* > /dev/null 2>&1; then
        lib_condivisa_sua girepository-2.0 0 "-lgio-2.0 -lgobject-2.0 -lgmodule-2.0 -lglib-2.0 -lffi"
    fi
    if [ $intro = enabled ]; then
        local S
        ls "$DEST"/share/gir-1.0/GLib-2.0.gir "$DEST"/lib/girepository-1.0/Gio-2.0.typelib > /dev/null || { echo "introspezione: mancano i .gir"; exit 1; }
        echo "    gir: $(cd "$DEST/share/gir-1.0" && ls | tr '\n' ' ')"
        for S in "$CROSS/$T" "$ALTRO/$T"; do
            [ -d "$S/lib" ] || continue
            mkdir -p "$S/share/gir-1.0" "$S/lib/girepository-1.0"
            cp -p "$DEST"/share/gir-1.0/*.gir "$S/share/gir-1.0/"
            cp -p "$DEST"/lib/girepository-1.0/*.typelib "$S/lib/girepository-1.0/"
        done
    fi
    lib_fine "$PATCH" "$TP/glib/glib-$VER.sha256sum"
}
lib_tutte "$1"
