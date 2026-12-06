#!/bin/bash
# =============================================================================
# tools/libmypaint-exos/costruisci.sh - libmypaint for EX-OS, 32 and 64 bit
# (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libmypaint-exos/costruisci.sh [32|64]     both by default
#
# The MyPaint brush engine, for GIMP's MyPaint brush tool:
# libmypaint.so.0 (the soname of 1.6), include/libmypaint, the names of the
# brush settings translated. Over json-c (tools/json-c-exos) and GLib (its
# headers want glib.h even "--without-glib"; Debian builds it with). No GEGL part
# (GIMP uses the plain one), no introspection, no OpenMP.
#
# ! THE TRANSLATIONS WANT INTLTOOL (Perl scripts over XML::Parser, there on
# Debian; intltool itself is not): intltool-0.51.0.tar.gz from
# https://launchpad.net/intltool, sha256 equal to Debian's .dsc
# (67c74d94...59cd), built for the host in cross_build/strumenti.
#
# The archive: libmypaint-1.6.1.tar.xz from
# https://github.com/mypaint/libmypaint/releases/tag/v1.6.1, sha256 equal to
# the release's signed libmypaint-1.6.1.sha256.asc (741754f2...315f).
# =============================================================================
NOME=libmypaint
VER=1.6.1
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libmypaint/libmypaint-$VER.tar.xz

INTL_VER=0.51.0
INTL_SHA=67c74d94196b153b774ab9f89b2fa6c6ba79352407037c8c14d5aeb334e959cd
intltool_adatto() {
    command -v intltool-merge > /dev/null && return
    local d=$TC/strumenti/intltool-$INTL_VER a=$TP/intltool/intltool-$INTL_VER.tar.gz
    export PATH="$d/inst/bin:$PATH"
    [ -x "$d/inst/bin/intltool-merge" ] && return
    perl -MXML::Parser -e 1 2> /dev/null || manca "XML::Parser di Perl (intltool)" "apt install libxml-parser-perl"
    mkdir -p "$TP/intltool" "$TC/strumenti"
    [ -f "$a" ] || curl -sSfL -o "$a" "https://launchpad.net/intltool/trunk/$INTL_VER/+download/intltool-$INTL_VER.tar.gz" \
        || { echo "non scarico intltool $INTL_VER"; exit 1; }
    echo "$INTL_SHA  $a" | sha256sum -c --quiet || { echo "$a: sha256 diverso da quello di Debian"; exit 1; }
    rm -rf "$d"; mkdir -p "$d"; tar xzf "$a" -C "$d" || exit 1
    ( cd "$d/intltool-$INTL_VER" && ./configure --prefix="$d/inst" && make && make install ) > "$d/costruisci.log" 2>&1 \
        || { tail -20 "$d/costruisci.log"; echo "intltool non si costruisce"; exit 1; }
}

costruisci() {
    [ -x "$TC/gettext-host/inst/bin/msgfmt" ] ||
        manca "msgfmt" "il gettext-1.0 di terze-parti costruito per l'host in $TC/gettext-host/inst (tools/libreoffice-exos)"
    export PATH="$TC/gettext-host/inst/bin:$PATH"
    intltool_adatto
    lib_per "$1"
    lib_sorgente
    lib_config_sub
    lib_libtool_exos
    local I=$CROSS/$T/include L=$CROSS/$T/lib
    lib_pc "$B/pc" json-c 0.19 "-I$I/json-c" "-L$L -ljson-c"
    lib_pc "$B/pc" glib-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lglib-2.0 -lintl"
    lib_pc "$B/pc" gobject-2.0 2.90.2 "-I$I/glib-2.0" "-L$L -lgobject-2.0 -lglib-2.0 -lintl"
    mkdir -p "$B/obj"
    ( cd "$B/obj" && PKG_CONFIG_LIBDIR="$B/pc" PKG_CONFIG_PATH= "$SRC/configure" --host=$T --build=x86_64-pc-linux-gnu \
        --prefix=/exos CC=$CC AR=$AR RANLIB=$RANLIB CFLAGS="$CFLAGS -fPIC -D__unix__ -DEXOS_SOLO_POSIX" \
        CPPFLAGS="-I$I" LDFLAGS="-L$L" LIBS="-lintl" \
        --disable-shared --enable-static --disable-openmp --disable-docs --disable-gegl \
        --disable-introspection --with-glib --enable-i18n ) > "$B/configura.log" 2>&1 \
        || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/lib/pkgconfig" "$DEST"/lib/*.la
    lib_condivisa mypaint 0 "-ljson-c -lgobject-2.0 -lglib-2.0 -lintl -lm"
    lib_fine "$TP/libmypaint/libmypaint-$VER.sha256.asc"
}
lib_tutte "$1"
