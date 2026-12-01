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
# ! FOR NOW: Java and Python off, the help and the translations out (steps 6
# of voce 144); the windows through the Qt 5 port (qpa-exwin).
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
cd "$OBJ" || exit 1
export QT5DIR=$QTB
"$SRC/autogen.sh" \
    --build=x86_64-pc-linux-gnu --host=$T \
    CC="$T-gcc$MARCH" CXX="$T-g++$MARCH" AR=$T-ar NM=$T-nm OBJDUMP=$T-objdump RANLIB=$T-ranlib STRIP=$T-strip \
    --with-external-tar="$EXT" \
    --enable-qt5 --disable-gtk3 --disable-kf5 --disable-qt6 --disable-kf6 \
    --without-java --disable-python --without-help --without-myspell-dicts \
    --without-doxygen --disable-cups --disable-dbus --disable-gstreamer-1-0 \
    --disable-online-update --disable-skia --disable-odk --without-gssapi \
    --with-parallelism="$(nproc)" \
    --with-build-platform-configure-options="--disable-python" \
    "$@" 2>&1 | tee "$OBJ/configura.log"
exit "${PIPESTATUS[0]}"
