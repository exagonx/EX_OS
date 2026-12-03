#!/bin/bash
# =============================================================================
# tools/readline-exos/costruisci.sh - GNU readline for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/readline-exos/costruisci.sh [32|64]     both by default
#
# Line editing and history: Python's `readline` module (the interactive
# prompt with arrows, history and Tab completion; the user's list of
# 2/12/2026, voce 144). libreadline.so.8 and libhistory.so.8 (-lreadline,
# -lhistory), headers in readline/. The terminal is ncurses (tools/ncurses-
# exos, its terminfo has `exos`): readline asks it for the keys and moves.
#
# The archive: readline-8.3.tar.gz from ftp.gnu.org (mirrors.kernel.org/gnu)
# and the official patches readline83-001..006, each with its .sig, all
# signed by Chet Ramey (BB5869F064EA74AB, in gnu-keyring.gpg of ftp.gnu.org),
# checked on 2 December 2026. Applied in order with -p0, as GNU says.
# =============================================================================
NOME=readline
VER=8.3
PATCH_N=6
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/readline/readline-$VER.tar.gz

costruisci() {
    local i f
    lib_per "$1"
    lib_sorgente
    for i in $(seq 1 $PATCH_N); do
        f=$TP/readline/patches/readline${VER/./}-$(printf %03d $i)
        [ -f "$f" ] || manca "$f" "le patch ufficiali con le .sig in $TP/readline/patches"
        patch -d "$SRC" -p0 < "$f" > "$B/patch.log" 2>&1 || { cat "$B/patch.log"; echo "readline: $f non entra"; exit 1; }
    done
    # the archive has support/config.sub and config.guess without +x
    chmod +x "$SRC"/support/config.*
    lib_config_sub
    # cross: the answers configure cannot run to find out, as on Linux
    ( cd "$SRC" && bash_cv_func_sigsetjmp=present bash_cv_func_strcoll_broken=no \
        bash_cv_must_reinstall_sighandlers=no bash_cv_termcap_lib=libncurses \
        ./configure --host=$T --build="$(support/config.guess)" \
        --prefix=/exos --disable-shared --enable-static --with-curses \
        --disable-install-examples \
        CC=$CC AR=$AR RANLIB=$RANLIB CFLAGS="$CFLAGS" ) \
        > "$B/configura.log" 2>&1 || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$SRC" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$SRC" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST/bin"
    lib_condivisa history 8 ""
    lib_condivisa readline 8 "-lncurses"
    mkdir -p "$DEST/lib/pkgconfig"
    printf 'prefix=%s\nlibdir=${prefix}/lib\nincludedir=${prefix}/include\nName: Readline\nDescription: Gnu Readline library for command line editing (EX-OS)\nVersion: %s\nRequires.private: ncurses\nLibs: -L${libdir} -lreadline\nCflags: -I${includedir}\n' \
        "$CROSS/$T" "$VER" > "$DEST/lib/pkgconfig/readline.pc"
    lib_fine "$TP"/readline/patches/readline${VER/./}-*
    for S in "$CROSS/$T" "$ALTRO/$T"; do
        [ -d "$S/lib" ] || continue
        mkdir -p "$S/lib/pkgconfig"
        sed "s|^prefix=.*|prefix=$S|" "$DEST/lib/pkgconfig/readline.pc" > "$S/lib/pkgconfig/readline.pc"
    done
}
lib_tutte "$1"
