#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/libreoffice-exos/configura.sh - LibreOffice for EX-OS, the work tree
# (voce 144)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libreoffice-exos/configura.sh [64|32]     64 by default
#
# Configures the clone libreoffice/ at the project root (branch
# exos-26.8.3.1, where the port is being written) out of tree, in
# cross_build/libreoffice-obj<bit>; then `make -C` there builds it. This is
# the developer's way, as tools/exilla/ for Gecko: the release build will be
# costruisci.sh, from the signed archive plus the patch made from the clone.
#
# The externals LibreOffice downloads (external/tarballs) are kept in
# cross_build/terze-parti/libreoffice/external, checked by LibreOffice
# against the sha256 in download.lst.
#
# ! FOR NOW: Java off, the help out (step 6 of voce 144); the windows
# through the Qt 5 port (qpa-exwin).
#
# ! THE MENUS IN ITALIAN (the user, 5 December 2026: "ricostruisci in
# italiano"): --with-lang=it, en-US always comes too. It wants the
# translations submodule: from the release's signed archive
# libreoffice-translations-<version>.tar.xz in $EXT/.. (236 MB; the git
# submodule is gigabytes, and its shallow fetch died of a timeout on 5/12).
# A translations/.git of its own, or LibreOffice's make runs `./g -f clone`.
# EXOS_LO_LINGUE="it de fr" for more. exoffice picks the language from LANG
# (Italian when it is C).
#
# ! PKG-CONFIG SEES ONLY EX-OS (1 December 2026): the first configure took
# fontconfig and freetype from the host's /usr/include. PKG_CONFIG_LIBDIR is
# $OBJ/pc, written here for the shared libraries of the sysroot (fontconfig
# brings its own .pc); LibreOffice unsets it for its build-machine side.
# Those libraries come from the system (--with-system-*), one shared copy as
# for every port. HarfBuzz is the system's since it is built with Graphite2
# and ICU (tools/harfbuzz-exos, tools/graphite-exos).
# =============================================================================
R=$(cd "$(dirname "$0")/../.." && pwd)
BIT=${1:-64}
[ $# -gt 0 ] && shift
TC=$EXOS_FUORI/cross_build
case $BIT in
    64) T=x86_64-exos; CROSS=$TC/nasi5deb/exos-cross64; MARCH="" ;;
    # the base CPU, as the Makefile's CPU_BASE (no cmov, no SSE2); frame
    # pointers for backtrace (SJLJ libgcc, lib/libc_gnu.c): the externals
    # built by their own configure get them through CC and CXX too
    32) T=i386-exos;   CROSS=$TC/nasi5deb/exos-cross
        MARCH=" -march=pentium-mmx -mtune=generic -fno-omit-frame-pointer" ;;
    *) echo "uso: $0 [64|32]" >&2; exit 2 ;;
esac
SRC=$R/libreoffice
OBJ=$TC/libreoffice-obj$BIT
QTB=$TC/costruzione-qt5/exos$BIT/host
EXT=$TC/terze-parti/libreoffice/external
[ -f "$SRC/configure.ac" ] || { echo "manca $SRC: git clone --depth 1 --branch libreoffice-26.8.3.1 https://git.libreoffice.org/core libreoffice"; exit 1; }
[ -x "$CROSS/bin/$T-g++" ] || { echo "manca $CROSS/bin/$T-g++: tools/exilla/leggimi.md (la toolchain con i fili)"; exit 1; }
[ -x "$QTB/bin/qmake" ] || { echo "manca $QTB/bin/qmake: tools/qt5-exos/costruisci.sh $BIT"; exit 1; }
mkdir -p "$OBJ" "$EXT"
export PATH="$CROSS/bin:$PATH"
SR=$CROSS/$T
PC=$OBJ/pc
rm -rf "$PC"; mkdir -p "$PC"
pc() {      # NAME VERSION "CFLAGS" "LIBS" ["REQUIRES"]
    printf 'Name: %s\nDescription: %s (EX-OS sysroot)\nVersion: %s\nRequires: %s\nCflags: %s\nLibs: %s\n' \
        "$1" "$1" "$2" "${5:-}" "$3" "$4" > "$PC/$1.pc"
}
[ -f "$SR/lib/pkgconfig/fontconfig.pc" ] || { echo "manca fontconfig nel sysroot: tools/fontconfig-exos/costruisci.sh $BIT"; exit 1; }
cp "$SR/lib/pkgconfig/fontconfig.pc" "$PC/"
pc freetype2 26.5.20 "-I$SR/include/freetype2" "-lfreetype"
pc zlib      1.3.2   "" "-lz"
pc expat     2.9.0   "" "-lexpat"
pc libpng    1.6.59  "-I$SR/include/libpng16" "-lpng16"
pc libzstd   1.5.7   "" "-lzstd"
pc icu-uc    79.1    "" "-licuuc"
pc icu-i18n  79.1    "" "-licui18n" "icu-uc"
[ -f "$SR/lib/pkgconfig/graphite2.pc" ] || { echo "manca graphite2 nel sysroot: tools/graphite-exos/costruisci.sh $BIT"; exit 1; }
cp "$SR/lib/pkgconfig/graphite2.pc" "$PC/"
[ -f "$SR/lib/libharfbuzz-icu.so.0" ] || { echo "manca libharfbuzz-icu: tools/harfbuzz-exos/costruisci.sh $BIT"; exit 1; }
pc harfbuzz        15.0.0 "-I$SR/include/harfbuzz" "-lharfbuzz" "freetype2 graphite2"
pc harfbuzz-icu    15.0.0 "" "-lharfbuzz-icu" "harfbuzz icu-uc"
pc harfbuzz-subset 15.0.0 "" "-lharfbuzz-subset" "harfbuzz"
# NSS and NSPR of the system (tools/nss-exos, tools/nspr-exos: the user's
# choice of 1 December 2026, one shared copy instead of LibreOffice's own)
for f in nss nspr; do
    [ -f "$SR/lib/pkgconfig/$f.pc" ] || { echo "manca $f nel sysroot: tools/$f-exos/costruisci.sh $BIT"; exit 1; }
    cp "$SR/lib/pkgconfig/$f.pc" "$PC/"
done
# OpenSSL of the system (4.1, shared; LibreOffice would build its own 3.5
# for postgresql, openldap, mariadb)
[ -f "$SR/include/openssl/opensslv.h" ] || { echo "manca OpenSSL nel sysroot"; exit 1; }
OSV=$(sed -n 's/.*define OPENSSL_VERSION_STR "\(.*\)"/\1/p' "$SR/include/openssl/opensslv.h")
pc libcrypto "$OSV" "" "-lcrypto"
pc libssl    "$OSV" "" "-lssl" "libcrypto"
pc openssl   "$OSV" "" "" "libssl libcrypto"
# Python of the system for pyuno (tools/python-exos, CPython 3.15 for EX-OS)
[ -f "$SR/include/python3.15/Python.h" ] || { echo "manca Python nel sysroot: tools/python-exos/costruisci.sh $BIT"; exit 1; }
# a cross configure cannot ask that Python: LibreOffice takes the three
# variables (configure.ac, "How to find out the cross-compilation Python")
PYV=3.15
# EXOS_SOLO_POSIX: the libc hides EX-OS's own names (MemInfo, Mutex, the
# environ macro...) from LibreOffice and its libraries, as for CPython and NSS
SOLO=-DEXOS_SOLO_POSIX
export PKG_CONFIG_LIBDIR=$PC
unset PKG_CONFIG_PATH PKG_CONFIG_SYSROOT_DIR
# the sysroot's include and lib are the system's, as /usr/include on Linux:
# pkg-config leaves them out. Given as -isystem they came before libstdc++'s
# headers, and <cstdlib>'s #include_next <stdlib.h> found nothing after it.
# The variable replaces pkg-config's own list and reaches the build
# machine's configure too: its system dirs stay in.
SYSI=$(env -u PKG_CONFIG_LIBDIR pkg-config --variable pc_system_includedirs pkg-config 2>/dev/null); SYSI=${SYSI:-/usr/include}
SYSL=$(env -u PKG_CONFIG_LIBDIR pkg-config --variable pc_system_libdirs pkg-config 2>/dev/null); SYSL=${SYSL:-/usr/lib:/lib}
export PKG_CONFIG_SYSTEM_INCLUDE_PATH=$SR/include:$SYSI PKG_CONFIG_SYSTEM_LIBRARY_PATH=$SR/lib:$SYSL
LINGUE=${EXOS_LO_LINGUE:-it}
# ! THE TRANSLATIONS WANT msgfmt ON THIS MACHINE (configure: "msgfmt not
# found"): when the host has no GNU gettext, a native one from the archive
# libintl-exos already uses (cross_build/terze-parti/gettext), the whole
# tree (gettext-tools alone wants libtextstyle's headers from the top), in
# cross_build/gettext-host.
if ! command -v msgfmt > /dev/null; then
    GH=$TC/gettext-host
    if [ ! -x "$GH/inst/bin/msgfmt" ]; then
        GA=$(ls "$TC"/terze-parti/gettext/gettext-*.tar.xz 2>/dev/null | sort -V | tail -1)
        [ -n "$GA" ] || { echo "manca msgfmt: apt install gettext, o l'archivio in $TC/terze-parti/gettext"; exit 1; }
        echo "=== msgfmt nativo da $(basename "$GA") ==="
        rm -rf "$GH"; mkdir -p "$GH"
        tar -xJf "$GA" -C "$GH" || exit 1
        GS=$(ls -d "$GH"/gettext-*/ | head -1)
        ( unset PKG_CONFIG_LIBDIR PKG_CONFIG_SYSTEM_INCLUDE_PATH PKG_CONFIG_SYSTEM_LIBRARY_PATH
          cd "$GS" && ./configure --prefix="$GH/inst" --disable-shared --disable-java \
              --disable-csharp --disable-nls --without-emacs --without-git --disable-libasprintf \
              > "$GH/configura.log" 2>&1 && make -j"$(nproc)" > "$GH/costruisci.log" 2>&1 \
              && make install > "$GH/installa.log" 2>&1 ) \
            || { echo "gettext nativo non costruito: $GH/*.log"; exit 1; }
    fi
    # absolute: configure would record a bare "msgfmt" and the make has
    # another PATH
    export MSGFMT=$GH/inst/bin/msgfmt MSGUNIQ=$GH/inst/bin/msguniq
fi
if [ ! -d "$SRC/translations/source/${LINGUE%% *}" ]; then
    LOV=$(sed -n 's/^AC_INIT(\[LibreOffice\],\[\([0-9.]*\)\].*/\1/p' "$SRC/configure.ac")
    TR=$(dirname "$EXT")/libreoffice-translations-$LOV.tar.xz
    [ -f "$TR" ] || { echo "manca $TR"; echo "    rimedio: wget https://download.documentfoundation.org/libreoffice/src/${LOV%.*}/$(basename "$TR") (e .asc) in $(dirname "$TR")"; exit 1; }
    if command -v gpg > /dev/null && [ -f "$TR.asc" ]; then
        gpg --verify "$TR.asc" "$TR" 2>&1 | grep -q "Good signature\|Firma valida" \
            || echo "! la firma di $(basename "$TR") non si verifica (chiave della Document Foundation non importata?)"
    fi
    echo "=== le traduzioni da $(basename "$TR") ==="
    rm -rf "$SRC/translations"; mkdir -p "$SRC/translations"
    tar -xJf "$TR" -C "$SRC/translations" --strip-components=2 "libreoffice-$LOV/translations" || exit 1
    git -C "$SRC/translations" init -q || exit 1
fi
cd "$OBJ" || exit 1
export QT5DIR=$QTB
"$SRC/autogen.sh" \
    --build=x86_64-pc-linux-gnu --host=$T \
    PYTHON_VERSION=$PYV PYTHON_CFLAGS="-I$SR/include/python$PYV" PYTHON_LIBS="-lpython$PYV" \
    CC="$T-gcc$MARCH $SOLO" CXX="$T-g++$MARCH $SOLO" AR=$T-ar NM=$T-nm OBJDUMP=$T-objdump RANLIB=$T-ranlib STRIP=$T-strip \
    --with-external-tar="$EXT" \
    --enable-qt5 --disable-gtk3 --disable-kf5 --disable-qt6 --disable-kf6 \
    --without-java --enable-python=system --without-help --without-myspell-dicts \
    --with-lang="$LINGUE" \
    --without-doxygen --disable-cups --disable-dbus --disable-gstreamer-1-0 \
    --disable-online-update --disable-skia --disable-odk --without-gssapi \
    --with-parallelism="$(nproc)" \
    --with-system-zlib --with-system-expat --with-system-libpng \
    --with-system-zstd --with-system-icu \
    --with-system-graphite --with-system-harfbuzz --with-system-nss --with-system-openssl \
    --with-build-platform-configure-options="--disable-python" \
    "$@" 2>&1 | tee "$OBJ/configura.log"
exit "${PIPESTATUS[0]}"
