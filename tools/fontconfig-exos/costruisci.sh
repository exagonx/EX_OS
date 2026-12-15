#!/bin/bash
# =============================================================================
# tools/fontconfig-exos/costruisci.sh - Fontconfig for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/fontconfig-exos/costruisci.sh [32|64]     both by default
#
# Which fonts the system has and which one to use for a name, a language, a
# missing character: libfontconfig.so.1 (-lfontconfig) over FreeType and
# expat, headers in include/fontconfig, and the tools fc-cache, fc-list,
# fc-match, fc-query, fc-scan, fc-pattern, fc-cat, fc-validate, fc-conflist.
# LibreOffice on Unix takes it from the system, never bundled (voce 144).
#
# ! THE PLACES ON EX-OS (there is no /etc, /usr or /var):
#     /exos/fontconfig/fonts.conf             the configuration
#     /exos/fontconfig/conf.d                 the active rules
#     /exos/fontconfig/conf.avail             the templates
#     /exos/fontconfig/cache                  the cache of the system
#   ! /exos/fontconfig AND NOT /exwin/lib/fontconfig (15 December 2026): the
#   [fontconfig] package installs it there (tools/librerie-exos/su-cd.sh),
#   and the library looked in /exwin/lib - every program installed from the
#   network said "Fontconfig error: Cannot load default config file" and drew
#   with the built-in fallback unless it set FONTCONFIG_PATH itself (ExOffice
#   did; GIMP, Glade and every GTK program did not)
#     $HOME/.cache/fontconfig                 the user's (fontconfig's XDG default)
#     fonts: /exwin/font (the system's TTF, Makefile FONT_TTF_DIR) and
#            /exos/qt5/lib/fonts (DejaVu of the Qt port), then $HOME/.fonts
#
# Built with Meson (tools/librerie-exos/comune.sh lib_meson_cross): FreeType
# and expat through .pc files written here for the sysroot (lib_pc), never
# the host's pkg-config; no iconv (fontconfig's own default), no
# Fontations (Rust), no NLS, no documentation, no tests.
#
# The archive: fontconfig-2.18.4.tar.xz from gitlab.freedesktop.org's
# packages (from 2.17 the project publishes there only), sha256 equal to the
# published .sha256sum (tools/aggiorna-sorgenti.sh -scarica fontconfig: the
# user chose the sha256, as for Qt, on 1 December 2026). The clone is
# fontconfig/ at the project root, branch exos-2.18.4.
# =============================================================================
NOME=fontconfig
VER=2.18.4
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/fontconfig/fontconfig-$VER.tar.xz

# ! MESON 1.11 OR LATER (fontconfig 2.18 asks for it; Debian 13 has 1.7):
# the official one from PyPI in its own environment, not in the host system,
# as the Sigstore client of tools/aggiorna-sorgenti.sh
MESON=$EXOS_FUORI/strumenti/meson/bin/meson
[ -x "$MESON" ] || manca "$MESON" "python3 -m venv --without-pip $EXOS_FUORI/strumenti/meson; python3 -I get-pip.py (bootstrap.pypa.io) col python di li'; pip install 'meson>=1.11'"

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_pc "$B/pc" freetype2 26.5.20 "-I$CROSS/$T/include/freetype2 -I$CROSS/$T/include" "-L$CROSS/$T/lib -lfreetype"
    lib_pc "$B/pc" expat 2.9.0 "-I$CROSS/$T/include" "-L$CROSS/$T/lib -lexpat"
    lib_meson_cross "$B/pc"
    "$MESON" setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exwin --libdir=lib \
        --sysconfdir=/exwin/lib --localstatedir=/exwin/lib --datadir=/exwin/lib \
        --buildtype=release --wrap-mode=nodownload -Ddefault_library=static \
        -Dxml-backend=expat -Diconv=disabled -Dfontations=disabled -Dnls=disabled \
        -Ddoc=disabled -Dtests=disabled -Dtools=enabled -Dcache-build=disabled \
        -Dbaseconfig-dir=/exos/fontconfig -Dconfig-dir=/exos/fontconfig/conf.d \
        -Dtemplate-dir=/exos/fontconfig/conf.avail -Dxml-dir=/exos/fontconfig \
        -Dcache-dir=/exos/fontconfig/cache \
        -Ddefault-fonts-dirs=/exwin/font,/exos/qt5/lib/fonts \
        -Dadditional-fonts-dirs=/exwin/font \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    rm -rf "$B/inst"
    DESTDIR="$B/inst" "$MESON" install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    # library and headers in the sysroot layout, the rest as on the disk
    cp -p "$B/inst/exwin/lib/libfontconfig.a" "$DEST/lib/"
    cp -rp "$B/inst/exwin/include/fontconfig" "$DEST/include/"
    lib_condivisa fontconfig 1 "-lfreetype -lexpat -lm"
    mkdir -p "$OUT/disco/exwin/bin" "$OUT/disco/exwin/lib"
    cp -p "$B"/inst/exwin/bin/fc-* "$OUT/disco/exwin/bin/"
    # ! -L: conf.d is made of links into conf.avail, and EX-OS follows none
    # (the reads said EPERM: every rule of conf.d lost, 4 December 2026)
    mkdir -p "$OUT/disco/exos"
    cp -rpL "$B/inst/exos/fontconfig" "$OUT/disco/exos/"
    cp -p "$DEST/lib/libfontconfig.so.1" "$OUT/disco/exwin/lib/"
    mkdir -p "$OUT/disco/exos/fontconfig/cache"
    # pkg-config for the ports that look for it (LibreOffice's configure)
    mkdir -p "$DEST/lib/pkgconfig"
    printf 'prefix=%s\nlibdir=${prefix}/lib\nincludedir=${prefix}/include\nName: Fontconfig\nDescription: Font configuration and customization library (EX-OS)\nVersion: %s\nRequires: freetype2\nRequires.private: expat\nLibs: -L${libdir} -lfontconfig\nCflags: -I${includedir}\n' \
        "$CROSS/$T" "$VER" > "$DEST/lib/pkgconfig/fontconfig.pc"
    lib_fine
    # lib_fine copies lib/*.so* and lib/*.a, not the .pc: into the sysroot here
    for S in "$CROSS/$T" "$ALTRO/$T"; do
        [ -d "$S/lib" ] || continue
        mkdir -p "$S/lib/pkgconfig"
        sed "s|^prefix=.*|prefix=$S|" "$DEST/lib/pkgconfig/fontconfig.pc" > "$S/lib/pkgconfig/fontconfig.pc"
    done
}
lib_tutte "$1"
