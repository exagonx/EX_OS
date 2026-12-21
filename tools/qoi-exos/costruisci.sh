#!/bin/bash
# =============================================================================
# tools/qoi-exos/costruisci.sh - QOI (the Quite OK Image format) for EX-OS,
# 32 and 64 bit (voce 186)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/qoi-exos/costruisci.sh [32|64]     both by default
#
# A single header, qoi.h (MIT): GIMP's file-qoi is built when the compiler
# finds it, and carries the code inside itself - nothing to install at run
# time. Into include/ of the trees and of the sysroots.
#
# The archive: GitHub's archive of commit ffb2d2cb (27 September 2026) of
# https://github.com/phoboslab/qoi - the project has no releases or tags -,
# sha256 3f1b2df4...3e3a7724 kept next to it.
# =============================================================================
NOME=qoi
VER=ffb2d2cb74a1de60819b21b939f7209aa53e91c1
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/qoi/qoi-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    mkdir -p "$DEST/include" "$DEST/bin"
    cp -p "$SRC/qoi.h" "$DEST/include/"
    mkdir -p "$DEST/src/$NOME"; cp -p "$SRC/LICENSE" "$DEST/src/$NOME/"
    lib_fine "$ARCHIVIO.sha256"
}
lib_tutte "$1"
