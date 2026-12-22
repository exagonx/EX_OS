#!/bin/bash
# =============================================================================
# tools/argon2-exos/costruisci.sh - libargon2 (password hashing) for EX-OS,
# 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/argon2-exos/costruisci.sh [32|64]      both by default
#
# libargon2.so.1, the reference Argon2 of the Password Hashing Competition,
# for fzssh and so FileZilla's SFTP (voce 178). See
# tools/librerie-exos/comune.sh.
#
# The archive: release 20190702 (the latest, the project has had no other
# since), GitHub's tag archive saved as phc-winner-argon2-20190702.tar.gz,
# sha256 daf972a8...e830442c, equal to Arch Linux's PKGBUILD; its sha512
# equal to Alpine's APKBUILD. No signature upstream.
#
# ! ITS MAKEFILE BUILDS WITH -march=native: the six files are compiled here.
# The SSE2 version (opt.c) at 64 bit, where SSE2 is always there; the
# portable one (ref.c) at 32, EX-OS's base CPU has no SSE2.
# =============================================================================
NOME=argon2
VER=20190702
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/argon2/phc-winner-argon2-$VER.tar.gz

costruisci() {
    local f o oggetti=""
    lib_per "$1"
    lib_sorgente
    mkdir -p "$B/obj" "$DEST/lib" "$DEST/include"
    for f in argon2 core blake2/blake2b thread encoding $([ $BIT = 64 ] && echo opt || echo ref); do
        o=$B/obj/$(basename $f).o
        $CC $CFLAGS -std=c89 -O3 -fPIC -pthread -I"$SRC/include" -I"$SRC/src" -c "$SRC/src/$f.c" -o "$o" \
            >> "$B/costruisci.log" 2>&1 || { cat "$B/costruisci.log"; exit 1; }
        oggetti="$oggetti $o"
    done
    $AR rcs "$DEST/lib/libargon2.a" $oggetti
    cp -p "$SRC/include/argon2.h" "$DEST/include/"
    lib_condivisa argon2 1 ""
    lib_fine
}
lib_tutte "$1"
