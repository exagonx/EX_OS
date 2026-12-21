#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/libjxl-exos/cjxl-host.sh - cjxl for the build machine (voce 186)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libjxl-exos/cjxl-host.sh        -> cross_build/libjxl-host/bin/cjxl
#
# The tests need a JPEG XL picture and nothing on the build machine writes
# one (no cjxl, no Highway, no Little CMS among its packages). Built from
# the same archives as EX-OS's libraries (terze-parti/lcms2, highway,
# libjxl), static, into its own prefix: it never touches the host system.
# tools/gimp-exos/prova-netinst.sh uses it when it is there.
# =============================================================================
set -e
TC=$EXOS_FUORI/cross_build
TP=$TC/terze-parti
H=$TC/libjxl-host
B=$H/costruzione
[ -x "$H/bin/cjxl" ] && { echo "[OK] $H/bin/cjxl c'e' gia'"; exit 0; }
rm -rf "$B"; mkdir -p "$B" "$H"
J=$(nproc)

tar -xf "$TP/lcms2/lcms2-2.20.tar.gz" -C "$B"
(cd "$B/lcms2-2.20" && ./configure --prefix="$H" --disable-shared --enable-static > "$B/lcms2.log" 2>&1 &&
    make -j"$J" >> "$B/lcms2.log" 2>&1 && make install >> "$B/lcms2.log" 2>&1)

tar -xf "$TP/highway/highway-1.4.0.tar.gz" -C "$B"
cmake -S "$B/highway-1.4.0" -B "$B/hwy" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$H" \
    -DBUILD_SHARED_LIBS=OFF -DHWY_ENABLE_TESTS=OFF -DHWY_ENABLE_EXAMPLES=OFF -DHWY_ENABLE_CONTRIB=OFF \
    -DBUILD_TESTING=OFF > "$B/hwy.log" 2>&1
make -C "$B/hwy" -j"$J" install >> "$B/hwy.log" 2>&1

tar -xf "$TP/libjxl/libjxl-0.13.0.tar.gz" -C "$B"
PKG_CONFIG_PATH="$H/lib/pkgconfig" cmake -S "$B/libjxl-0.13.0" -B "$B/jxl" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$H" -DCMAKE_INSTALL_PREFIX="$H" -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF \
    -DJPEGXL_FORCE_SYSTEM_HWY=ON -DJPEGXL_FORCE_SYSTEM_BROTLI=ON -DJPEGXL_FORCE_SYSTEM_LCMS2=ON \
    -DJPEGXL_ENABLE_SKCMS=OFF -DJPEGXL_ENABLE_TOOLS=ON -DJPEGXL_ENABLE_DOXYGEN=OFF \
    -DJPEGXL_ENABLE_MANPAGES=OFF -DJPEGXL_ENABLE_BENCHMARK=OFF -DJPEGXL_ENABLE_EXAMPLES=OFF \
    -DJPEGXL_ENABLE_JNI=OFF -DJPEGXL_ENABLE_SJPEG=OFF -DJPEGXL_ENABLE_OPENEXR=OFF \
    -DJPEGXL_ENABLE_JPEGLI=OFF -DJPEGXL_ENABLE_TCMALLOC=OFF > "$B/jxl.log" 2>&1
make -C "$B/jxl" -j"$J" cjxl >> "$B/jxl.log" 2>&1
mkdir -p "$H/bin"
cp "$(find "$B/jxl" -name cjxl -type f -perm -u+x | head -1)" "$H/bin/cjxl"
rm -rf "$B"
echo "[OK] $H/bin/cjxl"
