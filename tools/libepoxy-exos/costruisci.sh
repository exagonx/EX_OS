#!/bin/bash
# =============================================================================
# tools/libepoxy-exos/costruisci.sh - libepoxy for EX-OS, 32 and 64 bit
# (voce 160)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libepoxy-exos/costruisci.sh [32|64]     both by default
#
# The OpenGL function loader GTK3 and GTK4 are built on: libepoxy.so.0,
# headers in include/epoxy. EGL only (Mesa's libEGL and libGLESv2, voce 88,
# found with dlopen at run time, as on Linux); no GLX, no X11.
#
# The archive: libepoxy-1.5.10.tar.gz, the source archive of the 1.5.10 tag
# on https://github.com/anholt/libepoxy (the release has no files of its
# own, so no published digest): sha256 a7ced37f4102b745ac86d6a70a9da399cc139ff168ba6b8002b4d8d43c900c15
# when fetched (5 December 2026); checked below.
# =============================================================================
NOME=libepoxy
VER=1.5.10
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libepoxy/libepoxy-$VER.tar.gz

costruisci() {
    echo "a7ced37f4102b745ac86d6a70a9da399cc139ff168ba6b8002b4d8d43c900c15  $ARCHIVIO" | sha256sum -c --quiet ||
        { echo "libepoxy: l'archivio non e' quello scaricato il 5/12/2026"; exit 1; }
    lib_per "$1"
    lib_sorgente
    lib_pc "$B/pc" egl 26.2.6 "-I$CROSS/$T/include" "-L$CROSS/$T/lib -lEGL"
    lib_meson_cross_oggi "$B/pc"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared \
        -Dglx=no -Degl=yes -Dx11=false -Dtests=false -Ddocs=false \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig"
    # ! D36 (6/12/2026): the .so its own build makes, with upstream's
    # link options (-Bsymbolic...); relinked from the archive they were lost
    rm -f "$DEST"/lib/*.a
    lib_condivisa_sua epoxy 0 ""
    lib_fine
}
lib_tutte "$1"
