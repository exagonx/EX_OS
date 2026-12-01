#!/bin/bash
# =============================================================================
# tools/nspr-exos/costruisci.sh - NSPR for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/nspr-exos/costruisci.sh [32|64]     both by default
#
# Netscape Portable Runtime: threads, locks, sockets, time for NSS.
# libnspr4.so, libplc4.so, libplds4.so (sonames as on Linux, no number after
# .so), headers in include/nspr. The system NSS (tools/nss-exos) is built on
# it, and LibreOffice takes NSS from the system (voce 144, the user's choice
# of 1 December 2026: one shared copy instead of LibreOffice's own).
#
# The EX-OS port is Exilla's (firefox-main/nsprpub: md/_exos.h, _exos.cfg,
# md/unix/exos.c, the EXOS branches in _pth.h, ptio.c, prsystem.c...), there
# built by Gecko's moz.build; here NSPR's own configure learns *-exos* with
# the same defines. tools/nspr-exos/exos-4.41.patch is made from the clone
# nspr/ at the project root, branch exos-4.41 (git -C nspr diff
# NSPR_4_41_RTM).
#
# The archive: nspr-4.41.tar.gz from ftp.mozilla.org, sha256 equal to the
# SHA256SUMS of the release directory (Mozilla signs nothing else), and the
# clone equal to it file by file but the generated ones.
# =============================================================================
NOME=nspr
VER=4.41
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/nspr/nspr-$VER.tar.gz

costruisci() {
    local l
    lib_per "$1"
    lib_sorgente
    SRC=$SRC/nspr
    patch -d "$SRC" -p1 < "$R/tools/nspr-exos/exos-$VER.patch" > "$B/patch.log" 2>&1 ||
        { cat "$B/patch.log"; echo "nspr: la patch di EX-OS non si applica"; exit 1; }
    lib_config_sub
    mkdir -p "$B/obj"
    # --enable-64bit picks the 64-bit half of _exos.cfg's choices in
    # configure (the .cfg itself looks at __amd64__)
    ( cd "$B/obj" && "$SRC/configure" --host=$T --target=$T --build="$("$SRC/build/autoconf/config.guess")" \
        --prefix=/exos --includedir=/exos/include/nspr \
        $([ "$BIT" = 64 ] && echo --enable-64bit) --enable-optimize=-O2 --disable-debug \
        CC=$CC CXX=$CXX AR=$AR RANLIB=$RANLIB CFLAGS="$CFLAGS" HOST_CC=gcc HOST_CFLAGS=-O2 ) \
        > "$B/configura.log" 2>&1 || { tail -25 "$B/configura.log"; exit 1; }
    grep -q -- '-DEXOS=1' "$B/obj/config/autoconf.mk" || { echo "nspr: configure non ha preso il caso exos"; exit 1; }
    make -C "$B/obj" -j"$(nproc)" > "$B/costruisci.log" 2>&1 || { grep -m10 -B3 -A5 'error:\|Error' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    # the .a are not wanted: NSS and LibreOffice link the shared ones
    rm -f "$DEST"/lib/*.a "$DEST/bin/compile-et.pl" "$DEST/bin/prerr.properties"
    rm -rf "$DEST/share"
    for l in nspr4 plc4 plds4; do
        [ -f "$DEST/lib/lib$l.so" ] || { echo "nspr: manca lib$l.so"; exit 1; }
        "$CROSS/bin/$T-readelf" -d "$DEST/lib/lib$l.so" | grep -q "Library soname: \[lib$l.so\]" ||
            { echo "nspr: il soname di lib$l.so non e' lib$l.so"; exit 1; }
    done
    lib_controlla nspr4 "" "" libnspr4.so
    lib_controlla plc4 "" "-lnspr4" libplc4.so
    lib_controlla plds4 "" "-lnspr4" libplds4.so
    # pkg-config for NSS and LibreOffice's configure: nspr.pc of the install
    # names the target prefix, the sysroots get their own
    mkdir -p "$DEST/lib/pkgconfig"
    printf 'prefix=%s\nlibdir=${prefix}/lib\nincludedir=${prefix}/include/nspr\nName: NSPR\nDescription: The Netscape Portable Runtime (EX-OS)\nVersion: %s\nLibs: -L${libdir} -lplds4 -lplc4 -lnspr4\nCflags: -I${includedir}\n' \
        "$CROSS/$T" "$VER" > "$DEST/lib/pkgconfig/nspr.pc"
    lib_fine
    for S in "$CROSS/$T" "$ALTRO/$T"; do
        [ -d "$S/lib" ] || continue
        mkdir -p "$S/lib/pkgconfig"
        sed "s|^prefix=.*|prefix=$S|" "$DEST/lib/pkgconfig/nspr.pc" > "$S/lib/pkgconfig/nspr.pc"
    done
}
lib_tutte "$1"
