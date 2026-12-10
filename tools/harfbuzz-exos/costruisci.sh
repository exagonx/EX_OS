#!/bin/bash
# =============================================================================
# tools/harfbuzz-exos/costruisci.sh - HarfBuzz for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/harfbuzz-exos/costruisci.sh [32|64]     both by default
#
# The text shaper: which glyph, where, for a string of a given script and
# font. libharfbuzz.so.0 (-lharfbuzz) over FreeType, libharfbuzz-subset.so.0,
# headers in include/harfbuzz. Qt shapes all its text with it (voce 85), and
# Pango does for GTK 3 (voce 42).
#
# Built with Meson (tools/librerie-exos/comune.sh lib_meson_cross): FreeType
# is found through a .pc written here for the sysroot (lib_pc), never the
# host's pkg-config, and --wrap-mode=nodownload: nothing is fetched during a
# build. No Cairo, no tests or
# utilities; the newer raster/vector/gpu libraries are left out (nobody asks
# for them). with_libstdcxx=false is upstream's default: HarfBuzz uses no
# libstdc++ at all, so it does not depend on libstdc++.so.
# ! WITH GRAPHITE2 AND ICU (1 December 2026, voce 144): LibreOffice takes
# the system HarfBuzz only if hb_graphite2_* is there and harfbuzz-icu
# exists. libharfbuzz.so.0 now needs libgraphite2.so.3 ([graphite] in
# tools/iso/strumenti.txt, wanted by [harfbuzz]); libharfbuzz-icu.so.0 is a
# library of its own, so Qt and VLC do not drag ICU along.
# ! WITH GLIB (D32, December 2026: the user's answer 1): GTK 4 calls
# hb_glib_script_to_script (gtk/gtkmain.c), and that part lives INSIDE
# libharfbuzz.so.0, as on every distribution. libharfbuzz.so.0 now needs
# libglib-2.0.so.0 too ([harfbuzz] wants [glib]). Tried first apart
# (cross_build/harfbuzz-glib-exos*): GTK 4 10/10 at 32 and 64 bit.
# ! THE .so ARE MESON'S OWN (D36, answer 1): rebuilt from the .a with
# lib_condivisa they lost upstream's -Bsymbolic (HarfBuzz's calls to itself
# could go to another library's function of the same name).
#
# The archive: harfbuzz-15.0.0.tar.xz from
# https://github.com/harfbuzz/harfbuzz/releases/tag/15.0.0, sha256 equal to
# the digest of the release (968536e9...a44df).
# =============================================================================
NOME=harfbuzz
VER=15.0.0
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/harfbuzz/harfbuzz-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_pc "$B/pc" graphite2 1.3.15 "-I$CROSS/$T/include" "-L$CROSS/$T/lib -lgraphite2"
    lib_pc "$B/pc" icu-uc 79.1 "-I$CROSS/$T/include" "-L$CROSS/$T/lib -licuuc"
    lib_pc "$B/pc" freetype2 26.5.20 "-I$CROSS/$T/include/freetype2 -I$CROSS/$T/include" "-L$CROSS/$T/lib -lfreetype"
    local I=$CROSS/$T/include L=$CROSS/$T/lib g
    for g in glib-2.0 gobject-2.0; do
        lib_pc "$B/pc" $g 2.90.2 "-I$I/glib-2.0" "-L$L -l$g -lglib-2.0 -lintl"
    done
    # today's libc first, its headers as system headers: GLib's needs it
    lib_meson_cross_oggi "$B/pc"
    # HarfBuzz-0.0.gir (Pango's includes it, and GIMP's through Pango) is
    # libharfbuzz-gobject's: both when GI is there
    lib_gi "$B/pc"
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release --wrap-mode=nodownload -Ddefault_library=both \
        -Dfreetype=enabled -Dglib=enabled -Dgobject=$GI -Dcairo=disabled -Dchafa=disabled \
        -Dicu=enabled -Dgraphite2=enabled -Dpng=disabled -Dzlib=disabled -Draster=disabled -Dvector=disabled -Dgpu=disabled \
        -Dsubset=enabled -Dtests=disabled -Dintrospection=$GI -Ddocs=disabled -Dutilities=disabled \
        -Dbenchmark=disabled > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    grep -q "FreeType *: YES\|freetype.*: YES" "$B/configura.log" ||
        { grep -i freetype "$B/configura.log"; echo "harfbuzz: senza FreeType"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    # meson puts it in $OUT/exos already (DESTDIR + prefix)
    lib_gi_installa HarfBuzz-0.0
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST/lib/cmake"
    grep -q "Graphite2 *: YES\|graphite2.*: YES" "$B/configura.log" ||
        { grep -i graphite "$B/configura.log"; echo "harfbuzz: senza Graphite2"; exit 1; }
    grep -q "GLib *: YES\|glib.*: YES" "$B/configura.log" ||
        { grep -i glib "$B/configura.log"; echo "harfbuzz: senza GLib"; exit 1; }
    lib_condivisa_sua harfbuzz 0 "-lfreetype -lgraphite2 -lglib-2.0 -lm"
    lib_condivisa_sua harfbuzz-icu 0 "-lharfbuzz -licuuc -lm"
    lib_condivisa_sua harfbuzz-subset 0 "-lharfbuzz -lm"
    [ "$GI" = enabled ] && lib_condivisa_sua harfbuzz-gobject 0 "-lharfbuzz -lgobject-2.0 -lglib-2.0"
    lib_fine
}
lib_tutte "$1"
