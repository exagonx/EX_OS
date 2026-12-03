#!/bin/bash
# =============================================================================
# tools/gdbm-exos/costruisci.sh - GNU dbm for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/gdbm-exos/costruisci.sh [32|64]     both by default
#
# Key/value files on disk: Python's dbm.gnu (_gdbm) and dbm.ndbm (_dbm,
# through gdbm's ndbm compatibility) - the user's list of 2/12/2026, voce
# 144. libgdbm.so.6 and libgdbm_compat.so.4 (-lgdbm, -lgdbm_compat),
# headers gdbm.h and ndbm.h. No gdbmtool (it would want readline at build
# time for an interactive tool nobody asked for), no NLS.
#
# The archive: gdbm-1.26.tar.gz from ftp.gnu.org (mirrors.kernel.org/gnu),
# signed by Sergey Poznyakoff with 4BE4E62655488EB92ABB468F79FFD94BFCE230B1:
# not yet in gnu-keyring.gpg (which has his older key 325F650C...), taken
# from keys.openpgp.org, where the uid gray@gnu.org is published only after
# the owner confirmed it; KEYS next to the archive. Checked 2 December 2026.
# =============================================================================
NOME=gdbm
VER=1.26
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/gdbm/gdbm-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    chmod +x "$SRC"/build-aux/config.* 2>/dev/null
    lib_config_sub
    mkdir -p "$B/obj"
    ( cd "$B/obj" && "$SRC/configure" --host=$T --build="$("$SRC/build-aux/config.guess")" \
        --prefix=/exos --disable-shared --enable-static --enable-libgdbm-compat \
        --without-readline --disable-nls --disable-gdbmtool-debug \
        CC=$CC AR=$AR RANLIB=$RANLIB CFLAGS="$CFLAGS" ) \
        > "$B/configura.log" 2>&1 || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj/src" -j4 libgdbm.la > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj/compat" -j4 > "$B/costruisci-compat.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci-compat.log"; exit 1; }
    mkdir -p "$DEST/lib" "$DEST/include"
    cp "$B/obj/src/.libs/libgdbm.a" "$B/obj/compat/.libs/libgdbm_compat.a" "$DEST/lib/"
    cp "$B/obj/src/gdbm.h" "$SRC/compat/ndbm.h" "$SRC/compat/dbm.h" "$DEST/include/" 2>/dev/null ||
        cp "$B/obj/src/gdbm.h" "$SRC/compat/ndbm.h" "$DEST/include/"
    lib_condivisa gdbm 6 ""
    lib_condivisa gdbm_compat 4 "-lgdbm"
    lib_fine
}
lib_tutte "$1"
