#!/bin/bash
# =============================================================================
# tools/nss-exos/costruisci.sh - NSS for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/nss-exos/costruisci.sh [32|64]     both by default
#
# Network Security Services: certificates, signatures, TLS, PKCS#11.
# libnss3.so, libnssutil3.so, libsmime3.so, libssl3.so, libsoftokn3.so,
# libfreebl3.so, libfreeblpriv3.so, libnssckbi.so (the root certificates),
# headers in include/nss, sonames as on Linux. On the system NSPR of
# tools/nspr-exos and the system SQLite. LibreOffice takes it from the
# system (voce 144, the user's choice of 1 December 2026).
#
# NSS's make build (coreconf), the one LibreOffice uses too, with
# OS_ARCH=EXOS: coreconf/EXOS.mk (defines EXOS and HAVE_BSD_FLOCK as
# Exilla's NSS, no -lpthread/-ldl/-lc, freebl standalone), freebl with the
# x86 assembly, AES-NI/PCLMUL chosen at run time and -Bsymbolic as Linux,
# arc4random for the random numbers (Exilla's change: EX-OS's getentropy
# answers EAGAIN when asked too often). tools/nss-exos/exos-3.134.patch is
# made from the clone nss/ at the project root, branch exos-3.134
# (git -C nss diff NSS_3_134_RTM).
#
# The archive: nss-3.134.tar.gz from ftp.mozilla.org, sha256 equal to the
# SHA256SUMS of the release directory, and the clone equal to it file by
# file but the generated ones.
# =============================================================================
NOME=nss
VER=3.134
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/nss/nss-$VER.tar.gz
LIBRERIE="nssutil3 nss3 smime3 ssl3 softokn3 freebl3 freeblpriv3 nssckbi"

costruisci() {
    local P=$TC/nspr-exos$1/exos O l test64 ost dip
    lib_per "$1"
    [ -f "$P/lib/libnspr4.so" ] || manca "NSPR per EX-OS ($P)" "tools/nspr-exos/costruisci.sh $1"
    lib_sorgente
    SRC=$SRC/nss
    patch -d "$SRC" -p1 < "$R/tools/nss-exos/exos-$VER.patch" > "$B/patch.log" 2>&1 ||
        { cat "$B/patch.log"; echo "nss: la patch di EX-OS non si applica"; exit 1; }
    # nsinstall runs on the build machine: NSS's own, with the host gcc
    gcc -O2 -o "$B/nsinstall" "$SRC/coreconf/nsinstall/nsinstall.c" "$SRC/coreconf/nsinstall/pathsub.c" ||
        { echo "nss: nsinstall non si compila"; exit 1; }
    if [ "$1" = 64 ]; then test64="USE_64=1"; ost=x86_64; else test64=""; ost=i686; fi
    make -C "$SRC" all latest -j1 \
        OS_ARCH=EXOS OS_TARGET=EXOS OS_RELEASE= OS_TEST=$ost $test64 CROSS_COMPILE=1 BUILD_OPT=1 \
        CC="$CC" CCC="$CXX" AR="$AR cr \$@" RANLIB="$RANLIB" NSINSTALL="$B/nsinstall" NSDISTMODE=copy \
        NSPR_INCLUDE_DIR="$P/include/nspr" NSPR_LIB_DIR="$P/lib" \
        NSS_USE_SYSTEM_SQLITE=1 SQLITE_INCLUDE_DIR="$CROSS/$T/include" SQLITE_LIB_DIR="$CROSS/$T/lib" \
        USE_SYSTEM_ZLIB=1 ZLIB_LIBS="-L$CROSS/$T/lib -lz" EXTRA_INCLUDES="-I$CROSS/$T/include" \
        NSS_DISABLE_GTESTS=1 NSS_ENABLE_WERROR=0 \
        > "$B/costruisci.log" 2>&1 || { grep -m10 -B3 -A5 'error:\|Error [0-9]' "$B/costruisci.log"; exit 1; }
    O=$(ls -d "$SRC"/../dist/EXOS*_OPT.OBJ | head -1)
    [ -d "$O/lib" ] || { echo "nss: niente in $SRC/../dist"; exit 1; }
    mkdir -p "$DEST/lib" "$DEST/include/nss" "$DEST/bin"
    for l in $LIBRERIE; do
        [ -f "$O/lib/lib$l.so" ] || { echo "nss: manca lib$l.so"; exit 1; }
        cp "$O/lib/lib$l.so" "$DEST/lib/"
        [ -f "$O/lib/lib$l.chk" ] && cp "$O/lib/lib$l.chk" "$DEST/lib/"
        "$CROSS/bin/$T-readelf" -d "$DEST/lib/lib$l.so" | grep -q "Library soname: \[lib$l.so\]" ||
            { echo "nss: il soname di lib$l.so non e' lib$l.so"; exit 1; }
    done
    cp -r "$SRC"/../dist/public/nss/. "$DEST/include/nss/"
    for l in certutil pk12util modutil signtool; do
        [ -f "$O/bin/$l" ] && cp "$O/bin/$l" "$DEST/bin/"
    done
    # every library's undefined symbols must have an owner (comune.sh): the
    # dependencies each one names
    for l in $LIBRERIE; do
        dip=$("$CROSS/bin/$T-readelf" -d "$DEST/lib/lib$l.so" | sed -n 's/.*(NEEDED).*\[lib\(.*\)\.so[.0-9]*\]/-l\1/p' | grep -v -- '-lld-exos' | tr '\n' ' ')
        lib_controlla "$l" "" "$dip" "lib$l.so"
    done
    mkdir -p "$DEST/lib/pkgconfig"
    printf 'prefix=%s\nlibdir=${prefix}/lib\nincludedir=${prefix}/include/nss\nName: NSS\nDescription: Network Security Services (EX-OS)\nVersion: %s\nRequires: nspr >= 4.41\nLibs: -L${libdir} -lssl3 -lsmime3 -lnss3 -lnssutil3\nCflags: -I${includedir}\n' \
        "$CROSS/$T" "$VER" > "$DEST/lib/pkgconfig/nss.pc"
    lib_fine
    for S in "$CROSS/$T" "$ALTRO/$T"; do
        [ -d "$S/lib" ] || continue
        mkdir -p "$S/lib/pkgconfig"
        sed "s|^prefix=.*|prefix=$S|" "$DEST/lib/pkgconfig/nss.pc" > "$S/lib/pkgconfig/nss.pc"
    done
}
lib_tutte "$1"
