#!/bin/bash
# =============================================================================
# tools/libuuid-exos/costruisci.sh - libuuid (util-linux) for EX-OS, 32 and 64
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libuuid-exos/costruisci.sh [32|64]     both by default
#
# Universally unique identifiers: Python's _uuid (uuid1 with the library's
# clock sequence, uuid.generate_time_safe; the user's list of 2/12/2026,
# voce 144). Only the library of util-linux, none of its programs:
# libuuid.so.1 (-luuid), header uuid/uuid.h. The random numbers come from
# getrandom/ /dev/urandom of the libc; the time-based ones keep their clock
# state in a file (LIBUUID_CLOCK_FILE, /var/lib/libuuid/clock.txt), and
# without uuidd (no daemon on EX-OS) the library does it itself, as Linux
# without the daemon.
#
# The archive: util-linux-2.42.4.tar.xz from kernel.org, .tar.sign over the
# uncompressed tar, signed by Karel Zak (B0C64D14301CC6EFAEDF60E4E4B71D5EEC39C284,
# KEYS from kernel.org's pgpkeys.git), checked on 2 December 2026.
# =============================================================================
NOME=libuuid
VER=2.42.4
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/util-linux/util-linux-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    chmod +x "$SRC"/config/config.* 2>/dev/null
    lib_config_sub
    mkdir -p "$B/obj"
    ( cd "$B/obj" && "$SRC/configure" --host=$T --build="$("$SRC/config/config.guess")" \
        --prefix=/exos --disable-shared --enable-static \
        --disable-all-programs --enable-libuuid --disable-nls --disable-bash-completion \
        --without-systemd --without-python --without-udev --without-ncursesw --without-ncurses \
        --without-tinfo --without-readline --without-econf --disable-asciidoc --disable-poman \
        CC=$CC AR=$AR RANLIB=$RANLIB CFLAGS="$CFLAGS" ) \
        > "$B/configura.log" 2>&1 || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 libuuid.la > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    mkdir -p "$DEST/lib" "$DEST/include/uuid"
    cp "$B/obj/.libs/libuuid.a" "$DEST/lib/"
    cp "$SRC/libuuid/src/uuid.h" "$DEST/include/uuid/"
    lib_condivisa uuid 1 ""
    mkdir -p "$DEST/lib/pkgconfig"
    printf 'prefix=%s\nlibdir=${prefix}/lib\nincludedir=${prefix}/include\nName: uuid\nDescription: Universally unique id library (EX-OS)\nVersion: %s\nLibs: -L${libdir} -luuid\nCflags: -I${includedir}/uuid\n' \
        "$CROSS/$T" "$VER" > "$DEST/lib/pkgconfig/uuid.pc"
    lib_fine
    for S in "$CROSS/$T" "$ALTRO/$T"; do
        [ -d "$S/lib" ] || continue
        mkdir -p "$S/lib/pkgconfig"
        sed "s|^prefix=.*|prefix=$S|" "$DEST/lib/pkgconfig/uuid.pc" > "$S/lib/pkgconfig/uuid.pc"
    done
}
lib_tutte "$1"
