#!/bin/bash
# =============================================================================
# tools/mypaint-brushes-exos/costruisci.sh - the MyPaint brushes for EX-OS
# (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/mypaint-brushes-exos/costruisci.sh [32|64]     both by default
#
# The brushes of GIMP's MyPaint tool: share/mypaint-data/2.0/brushes (data
# only, the same at 32 and 64 bit; built for both so that every other script
# finds it in the same place).
#
# The archive: mypaint-brushes-2.0.2.tar.xz from
# https://github.com/mypaint/mypaint-brushes/releases/tag/v2.0.2, sha256
# equal to the release's signed mypaint-brushes-2.0.2.sha256.asc
# (7984a74e...b566).
# =============================================================================
NOME=mypaint-brushes
VER=2.0.2
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/mypaint-brushes/mypaint-brushes-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    mkdir -p "$B/obj"
    # nothing to compile: configure for the host only writes the Makefile
    ( cd "$B/obj" && "$SRC/configure" --prefix=/exos ) > "$B/configura.log" 2>&1 || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share/pkgconfig"
    ls "$DEST"/share/mypaint-data/2.0/brushes/*/*.myb > /dev/null 2>&1 || { echo "mypaint-brushes: nessun pennello"; exit 1; }
    lib_fine "$TP/mypaint-brushes/mypaint-brushes-$VER.sha256.asc"
}
lib_tutte "$1"
