#!/bin/bash
# =============================================================================
# tools/boost-exos/costruisci.sh - the Boost headers for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/boost-exos/costruisci.sh [32|64]     both by default
#
# Boost 1.93.0, its headers whole (boost/), into include/ of the trees and of
# the sysroots (voce 178). FileZilla wants Boost.Regex: libstdc++'s std::regex
# recurses once per character (GCC bug 86164) and a long line blows the
# stack, so its configure refuses it. FileZilla uses it as
# BOOST_REGEX_STANDALONE, header-only: nothing to install at run time.
# The compiled Boost libraries (filesystem, thread...) are not built: nothing
# ported needs them yet.
#
# The archive: boost_1_93_0.tar.bz2 from archives.boost.io, sha256
# f398a927...b0febb equal to the one of boost_1_93_0.tar.bz2.json next to it
# (same server, commit 7b29ce99), kept next to the archive.
# =============================================================================
NOME=boost
VER=1.93.0
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/boost/boost_1_93_0.tar.bz2

costruisci() {
    local A
    lib_per "$1"
    [ -f "$ARCHIVIO" ] || manca "l'archivio di Boost" "https://archives.boost.io/release/$VER/source/boost_1_93_0.tar.bz2 in $TP/boost"
    A=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["sha256"])' "$ARCHIVIO.json")
    echo "$A  $ARCHIVIO" | sha256sum -c --quiet || { echo "boost: il sha256 non coincide con $ARCHIVIO.json"; exit 1; }
    lib_sorgente
    grep -q "define BOOST_LIB_VERSION \"1_93\"" "$SRC/boost/version.hpp" || { echo "boost: non e' la $VER"; exit 1; }
    mkdir -p "$DEST/include" "$DEST/src/$NOME"
    rm -rf "$DEST/include/boost"
    cp -rp "$SRC/boost" "$DEST/include/"
    cp -p "$SRC/LICENSE_1_0.txt" "$DEST/src/$NOME/"
    # the sysroots: an old boost/ there would mix with this one
    for S in "$CROSS/$T" "$ALTRO/$T"; do rm -rf "$S/include/boost"; done
    lib_fine "$ARCHIVIO.json"
}
lib_tutte "$1"
