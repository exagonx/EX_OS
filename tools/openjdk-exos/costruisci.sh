#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/openjdk-exos/costruisci.sh [64|32] [configure|tutto] - OpenJDK 27 for EX-OS
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# D58 (the user, 17 December 2026: "la 1 e' la via migliore basta
# implementare quello che manca"): the JDK is built as a LINUX target with
# EX-OS's compiler - make/autoconf/platform.m4 maps *exos* to VAR_OS=linux
# (branch exos-27.0.1.1 of the clone openjdk/), HotSpot and the JDK's
# libraries are Linux's as they are, and what they use that EX-OS lacks is
# made in the system, never skipped. os.name comes from uname at run time.
# D29: the JIT (server) at 64 bit, Zero at 32.
# The boot JDK: Temurin 26.0.2.1 in cross_build/strumenti/jdk-avvio.
#
#   configure   only configure, to see what the system still lacks (default)
#   tutto       configure and make images
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
R=$(pwd)
BIT=64; [ "${1:-}" = 32 ] && BIT=32
COSA=${2:-configure}
TC=$EXOS_FUORI/cross_build
if [ $BIT = 64 ]; then
    T=x86_64-exos; CROSS=$TC/nasi5deb/exos-cross64; JVM=server
else
    T=i386-exos; CROSS=$TC/nasi5deb/exos-cross; JVM=zero
fi
AVVIO=$(ls -d "$TC"/strumenti/jdk-avvio/jdk-26* 2>/dev/null | head -1)
B=$TC/costruzione-openjdk/exos$BIT
[ -d openjdk/make ] || { echo "! manca il clone openjdk/ (tools/cloni.txt)"; exit 1; }
[ -x "$CROSS/bin/$T-gcc" ] || { echo "! manca $T-gcc ($CROSS)"; exit 1; }
[ -x "$AVVIO/bin/java" ] || { echo "! manca il JDK di avvio in $TC/strumenti/jdk-avvio"; exit 1; }
grep -q "\*exos\*" openjdk/make/autoconf/platform.m4 ||
    { echo "! openjdk/ non e' sul ramo exos-27.0.1.1 (platform.m4 senza *exos*)"; exit 1; }
export PATH="$CROSS/bin:$PATH"
mkdir -p "$B"
cd "$B" || exit 1
echo "=== OpenJDK 27 per $T ($JVM) in $B ==="
# our sysroot has lib/ and include/, no usr/: the libraries' own --with-*
# options say where (tools/alsa-exos and tools/cups-exos put libasound and libcups there)
bash "$R/openjdk/configure" \
    --openjdk-target=$T \
    --with-sysroot="$CROSS/$T" \
    --with-toolchain-path="$CROSS/bin" \
    --with-boot-jdk="$AVVIO" \
    --with-jvm-variants=$JVM \
    --enable-headless-only \
    --disable-warnings-as-errors \
    --with-native-debug-symbols=none \
    --with-debug-level=release \
    --with-version-opt=exos \
    --with-alsa-include="$CROSS/$T/include" --with-alsa-lib="$CROSS/$T/lib" \
    --with-cups-include="$CROSS/$T/include" \
    --with-freetype=system --with-freetype-include="$CROSS/$T/include" --with-freetype-lib="$CROSS/$T/lib" \
    > "$B/configura.log" 2>&1
r=$?
tail -40 "$B/configura.log"
[ $r = 0 ] || { echo "! configure: $r ($B/configura.log)"; exit 1; }
[ "$COSA" = tutto ] || exit 0
make images > "$B/make.log" 2>&1; r=$?
tail -30 "$B/make.log"
exit $r
