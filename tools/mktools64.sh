#!/bin/sh
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/mktools64.sh — the 64-bit tools CD: gcc, g++, binutils, make, nasm
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/mktools64.sh          -> build-64/iso/ and dist/exos64-tools.iso
#
# The tree is build-64/iso, the name of the 32-bit one (build/iso): it is
# from there that tools/mknetinst.sh takes the tools for the repository, so
# `make netinst64` publishes them with the system.
#
# (@EXOS-64.) The twin of the 32-bit tools CD (`make iso`, dist/exos-tools.iso)
# with the same layout, so that `toolinst` installs it the same way:
#
#     /exos/bin/                gcc g++ cpp as ld ar nm ranlib strip objcopy
#                               objdump make nasm ndisasm
#     /exos/libexec/gcc/x86_64-exos/17.0.0/   cc1 cc1plus collect2
#     /exos/lib/gcc/x86_64-exos/17.0.0/       libgcc.a, crt*.o, gcc's headers
#     /exos/lib/                crt0.o libc.a libm.a libstdc++.a libsupc++.a
#                               and the crt*.o again (where the 32-bit CD has them)
#     /exos/include/            the EX-OS headers, and c++/17.0.0
#     /exos/x86_64-exos/bin/    as, ld: where the gcc driver looks for them first
#     /exos/strumenti.txt       the catalogue toolinst reads
#
# WHERE THE PIECES COME FROM - everything built by tools/gcc-exos/cross64.sh:
#   - the programs that RUN on EX-OS: cross_build/exos-native64/build-*
#   - the libraries and headers that programs are LINKED with: the cross
#     toolchain's sysroot, cross_build/exos-cross64/x86_64-exos, and the
#     cross GCC's lib/gcc. They are target code either way; the native
#     compiler just needs them on the disk where it runs.
#
# ! THE CATALOGUE IS THE 32-BIT ONE (tools/iso/strumenti.txt, which `make
# iso` copies unchanged as well), copied as it is. toolinst only offers a group whose `prova`
# file is on the CD, so the groups this CD does not have yet (FreeBASIC,
# OpenSSL) are simply not offered. One catalogue, not two to keep equal.
#
# ! THE PROGRAMS ARE STRIPPED: cc1plus with its debug information is several
# hundred megabytes, and nobody debugs the compiler on EX-OS.
# =============================================================================
set -e
cd "$(dirname "$0")/.." || exit 1
. tools/mancanti.sh     # manca: the parts left out, for repo-update.sh

TARGET=x86_64-exos
VER=17.0.0
TC64=${EXOS_FUORI}/cross_build/exos-cross64
N=${EXOS_FUORI}/cross_build/exos-native64
OUT=${EXOS_FUORI}/build-64/iso
E="$OUT/exos"
STRIP="$TC64/bin/$TARGET-strip"

fail() { echo "mktools64: $*" >&2; exit 1; }

for f in "$N/build-gcc/gcc/xgcc" "$N/build-gcc/gcc/cc1" "$N/build-gcc/gcc/cc1plus" \
         "$N/build-binutils/gas/as-new" "$N/build-binutils/ld/ld-new" \
         "$TC64/$TARGET/lib/libc.a" "$TC64/$TARGET/lib/libstdc++.a" \
         "$TC64/lib/gcc/$TARGET/$VER/libgcc.a" "$STRIP"; do
    [ -e "$f" ] || fail "missing $f: run tools/gcc-exos/cross64.sh first"
done
# checked before the rm below: a missing piece must not leave $OUT empty
CXX64=${EXOS_FUORI}/cross_build/cxx-exos64/exos/lib
for f in libgcc_s.so libgcc_s.so.1 libstdc++.so libstdc++.so.6; do
    [ -e "$CXX64/$f" ] || fail "missing $CXX64/$f: run tools/librerie-exos/cxx-condivise.sh 64"
done

rm -rf "$OUT"
mkdir -p "$E/bin" "$E/libexec/gcc/$TARGET/$VER" "$E/lib/gcc/$TARGET/$VER" \
         "$E/include" "$E/$TARGET/bin"

# --- programs that run on EX-OS -------------------------------------------------
put() {     # $1 = built file, $2 = name under /exos
    "$STRIP" -o "$E/$2" "$1" || fail "cannot strip $1"
    chmod 755 "$E/$2"
}
put "$N/build-gcc/gcc/xgcc"       bin/gcc
put "$N/build-gcc/gcc/xg++"       bin/g++
put "$N/build-gcc/gcc/cpp"        bin/cpp
put "$N/build-gcc/gcc/cc1"        "libexec/gcc/$TARGET/$VER/cc1"
put "$N/build-gcc/gcc/cc1plus"    "libexec/gcc/$TARGET/$VER/cc1plus"
put "$N/build-gcc/gcc/collect2"   "libexec/gcc/$TARGET/$VER/collect2"
B="$N/build-binutils"
put "$B/gas/as-new"               bin/as
put "$B/ld/ld-new"                bin/ld
put "$B/binutils/ar"              bin/ar
put "$B/binutils/ranlib"          bin/ranlib
put "$B/binutils/nm-new"          bin/nm
put "$B/binutils/strip-new"       bin/strip
put "$B/binutils/objcopy"         bin/objcopy
put "$B/binutils/objdump"         bin/objdump
cp "$E/bin/as" "$E/$TARGET/bin/as"
cp "$E/bin/ld" "$E/$TARGET/bin/ld"
[ -x "$N/build-make/make" ] && put "$N/build-make/make" bin/make
[ -x "$N/build-nasm/nasm" ] && put "$N/build-nasm/nasm" bin/nasm
[ -x "$N/build-nasm/ndisasm" ] && put "$N/build-nasm/ndisasm" bin/ndisasm

# --- libraries and headers that programs are linked with ------------------------
G="$TC64/lib/gcc/$TARGET/$VER"
cp -rp "$G/." "$E/lib/gcc/$TARGET/$VER/"
rm -rf "$E/lib/gcc/$TARGET/$VER/plugin" "$E/lib/gcc/$TARGET/$VER/install-tools"
# ! THE NATIVE gcc IS NOT A CROSS COMPILER (16 October 2026, on the MCP77
# laptop): the specs file copied from the cross gcc says "*cross_compile: 1",
# and with it gcc leaves <prefix>/lib out of its search paths - crt0.o and
# libc.a, which live in /exos/lib, were "not found" by a gcc that otherwise
# worked (-B/exos/lib/ made it link). With 0 gcc adds its standard startfile
# prefix itself, worked out from where the binary is, so a tree moved
# elsewhere (/cdrom/exos, a test disk) keeps working.
python3 - "$E/lib/gcc/$TARGET/$VER/specs" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
assert "*cross_compile:\n1\n" in s, "specs without *cross_compile: 1"
open(p, "w").write(s.replace("*cross_compile:\n1\n", "*cross_compile:\n0\n"))
PY
S="$TC64/$TARGET"
for f in crt0.o libc.a libm.a libstdc++.a libsupc++.a libpthread.a libdl.a librt.a; do
    [ -f "$S/lib/$f" ] && cp -p "$S/lib/$f" "$E/lib/"
done
# ! WITHOUT -static THE NATIVE gcc LINKS DYNAMIC (voce 105, 19 November 2026):
# its specs ask for -lc (the libc.so script: ld-exos.so + libexos_avvio.a)
# and -lgcc_s, and with only libc.a here every gcc on EX-OS died with
# "cannot find -lgcc_s". The program runs on the system's /lib/ld-exos.so.
for f in ld-exos.so libc.so libexos_avvio.a libm.so libm.so.4; do
    [ -e "$S/lib/$f" ] || fail "missing $S/lib/$f: run tools/gcc-exos/cross64.sh"
    cp -pL "$S/lib/$f" "$E/lib/"
done
# ! THE C++ RUNTIME COMES FROM cxx-exos64 (2 December 2026): this sysroot is
# the plain toolchain's, and tools/librerie-exos/cxx-condivise.sh puts
# libgcc_s and libstdc++.so only into the threaded one (nasi5deb). Asking
# for them there stopped tools64 after it had already wiped $OUT, and the
# netinst came out with empty packages. Same files mkiso64.sh puts in /lib.
for f in libgcc_s.so libgcc_s.so.1 libstdc++.so libstdc++.so.6; do
    cp -pL "$CXX64/$f" "$E/lib/"
done
for f in crtbegin.o crtend.o crtbeginS.o crtendS.o crti.o crtn.o libgcc.a; do
    [ -f "$G/$f" ] && cp -p "$G/$f" "$E/lib/"
done
cp -rp "$S/include/." "$E/include/"
# ! NOT EVERYTHING IN THE SYSROOT IS FOR THE USER. Boost's 16623 headers, there
# to build FileZilla, went along into the compilers' package: its list passed
# the 2 MB netupdate can hold and no 64-bit machine with gcc could update any
# more (23 December 2026, seen on a real one). At 32 bit they never travelled.
rm -rf "$E/include/boost"
find "$E" -name '*.prima-*' -delete
if [ -d "$S/include/c++" ]; then :; elif [ -d "$TC64/include/c++" ]; then
    cp -rp "$TC64/include/c++" "$E/include/"
fi

# --- OpenSSL, if tools/openssl-exos/costruisci.sh built it at 64 bit -------------
# (tools/openssl-exos/costruisci.sh 64, which also leaves the archives and
# include/ in cross_build/openssl-build-exos64). The same layout as the
# 32-bit CD: the archives in /exos/lib, the headers, the CA store, and the two
# test programs in /bin.
O=${EXOS_FUORI}/cross_build/openssl-build-exos64
if [ -f "$O/libcrypto.a" ] && [ -f "$O/libssl.a" ]; then
    cp -p "$O/libcrypto.a" "$O/libssl.a" "$E/lib/"
    mkdir -p "$E/include/openssl" "$E/ssl" "$OUT/bin"
    cp -rf "$O/include/openssl/." "$E/include/openssl/"
    [ -f /etc/ssl/certs/ca-certificates.crt ] && cp /etc/ssl/certs/ca-certificates.crt "$E/ssl/certi.pem"
    CC64="$TC64/bin/$TARGET-gcc"
    "$CC64" -O2 -I "$O/include" -o "$OUT/bin/provassl" tools/iso/prova-ssl.c \
        "$O/libcrypto.a" && "$STRIP" "$OUT/bin/provassl"
    "$CC64" -O2 -I drivers/net -I drivers/pci -I "$O/include" \
        -o "$OUT/bin/provatls" tools/iso/prova-tls.c lib/rete.c lib/dns.c \
        "$O/libssl.a" "$O/libcrypto.a" && "$STRIP" "$OUT/bin/provatls"
    echo "mktools64: OpenSSL $(sed -n 's/^VER=//p' tools/openssl-exos/costruisci.sh) - libcrypto, libssl, provassl, provatls"
else
    manca "OpenSSL a 64 bit ($O)" "tools/openssl-exos/costruisci.sh 64"
fi

# --- libgit2, if tools/libgit2-exos/costruisci.sh built it (17 October 2026) -----
# The static library and its headers next to OpenSSL's, the git2 command and
# the example: group [git] of the catalogue, which wants [ssl].
G2=${EXOS_FUORI}/cross_build/libgit2-exos64
if [ -f "$G2/lib/libgit2.a" ] && [ -f "$O/libssl.a" ]; then
    cp -p "$G2/lib/libgit2.a" "$E/lib/"
    cp -rp "$G2/include/git2.h" "$G2/include/git2" "$E/include/"
    [ -x "$G2/bin/git2" ] && put "$G2/bin/git2" bin/git2
    cp tools/libgit2-exos/prova-git.c "$OUT/prova-git.c"
    echo "mktools64: libgit2 $(sed -n 's/^#define LIBGIT2_VERSION  *"\(.*\)"/\1/p' "$G2/include/git2/version.h") - libgit2.a, git2"
else
    manca "libgit2 a 64 bit ($G2)" "tools/libgit2-exos/costruisci.sh"
fi

# --- ncurses, if tools/ncurses-exos/costruisci.sh built it (25 October 2026) ------
# Group [curses]: the libraries, headers, terminfo, tic/tput..., the sources.
# The same script as the 32-bit CD (make iso).
sh tools/ncurses-exos/su-cd.sh "$OUT" 64 | sed 's/^ *//; s/^/mktools64: /'
# and zlib, bzip2, xz, lz4, zstd, PCRE2, {fmt}: tools/librerie-exos/su-cd.sh
sh tools/librerie-exos/su-cd.sh "$OUT" 64 | sed 's/^ *//; s/^/mktools64: /'

# --- FreeBASIC, if tools/freebasic-exos/prepara-fb110.sh 64 built it ------------
# (@FB-64, 16 October 2026) The layout of the 32-bit CD, under the target name
# fbc composes itself: bin/fbc, include/freebasic, lib/freebasic/exos-x86_64.
# At 64 bit fbc goes through C (-gen gcc), so it wants the gcc group as well.
F=${EXOS_FUORI}/cross_build/fb64/fb-build-exos64
if [ -x "$F/fbc" ] && [ -f "$F/libfb.a" ] && [ -f "$F/fbrt0.o" ]; then
    put "$F/fbc" bin/fbc
    mkdir -p "$E/include/freebasic" "$E/lib/freebasic/exos-x86_64"
    cp -rp ${EXOS_FUORI}/cross_build/fb64/albero/inc/. "$E/include/freebasic/"
    cp -p "$F/libfb.a" "$F/fbrt0.o" "$E/lib/freebasic/exos-x86_64/"
    [ -f "$F/fbextra.x" ] && cp -p "$F/fbextra.x" "$E/lib/freebasic/exos-x86_64/"
    [ -f "$F/libfbmt.a" ] && cp -p "$F/libfbmt.a" "$E/lib/freebasic/exos-x86_64/"   # fbc -mt (voce 173)
    cp tools/freebasic-exos/prova64.bas "$OUT/prova-fb.bas"
    echo "mktools64: FreeBASIC $("$F/../albero/bin/fbc" -version | sed -n 's/.*Version \([0-9.]*\).*/\1/p') - fbc, libfb, $(ls "$E/include/freebasic" | wc -l) voci di .bi"
else
    manca "FreeBASIC a 64 bit ($F)" "tools/freebasic-exos/prepara-fb110.sh 64"
fi

# --- Rust, if tools/rust-exos/rustc-nativo/costruisci-exos.sh built it -----------
# (@RUST-64, 17 October 2026) rustc for host x86_64-unknown-exos - one static
# program, LLVM inside - and the std for the same target in the sysroot
# layout rustc finds from where it runs: bin/rustc, lib/rustlib/<target>/lib.
# It links with the gcc of this CD. The std files are those of x.py's stamp.
RB="${EXOS_FUORI}/cross_build/$(hostname | tr 'A-Z' 'a-z')/rustc-build"
RS="$RB/x86_64-unknown-linux-gnu/stage1-std/x86_64-unknown-exos/dist/.libstd-stamp"
if [ -x "$RB/x86_64-unknown-exos/stage2/bin/rustc" ] && [ -f "$RS" ]; then
    put "$RB/x86_64-unknown-exos/stage2/bin/rustc" bin/rustc
    RL="$E/lib/rustlib/x86_64-unknown-exos/lib"
    rm -rf "$RL"; mkdir -p "$RL"
    tr '\0' '\n' < "$RS" | sed -n 's/^t//p' | grep -E '\.(rlib|rmeta)$' | while read -r f; do cp -p "$f" "$RL/"; done
    cp tools/rust-exos/rustc-nativo/ciao.rs "$OUT/prova-rust.rs"
    echo "mktools64: Rust $("$RB/x86_64-unknown-linux-gnu/stage1/bin/rustc" -V | cut -d' ' -f2) - rustc, std ($(ls "$RL" | wc -l) file)"
else
    manca "rustc per EX-OS ($RB)" "tools/rust-exos/rustc-nativo/costruisci-exos.sh"
fi

# --- what exide's compila.sh links (20 November 2026) ------------------------------
# ! THE 64-BIT CD HAD NONE OF IT: a new exide project on the .253 died with
# "/exos/start.S: no such file" and "exwin.h: no such file". The same files
# the 32-bit CD gets in the Makefile: the public headers and the stubs of the
# optional libraries (ESOS_STUB, read from the Makefile: one list, not two),
# the C++ and FreeBASIC headers of ExWin, win_proto.h, the program's start
# and libexos_avvio.a at the root of the tree, where exide looks for them.
STUB=$(sed -n '/^ESOS_STUB :=/,/^$/p' Makefile | sed 's/^ESOS_STUB :=//; s/\\//g')
[ -n "$STUB" ] || fail "ESOS_STUB not found in the Makefile"
for f in $STUB lib/exwin/exwin.hpp lib/exwin/exwin.bi drivers/wserver/win_proto.h; do
    cp -p "$f" "$E/include/" || fail "missing $f"
done
# ! EVERY QUOTED #include OF THEM MUST BE THERE TOO (voce 174, 14 December
# 2026): exwin.h includes "appmenu.h", the list lacked it, and ExIDE on the
# .253 stopped on "appmenu.h: no such file" for three weeks.
for f in $STUB lib/exwin/exwin.hpp; do
    for h in $(sed -n 's/^[[:space:]]*#[[:space:]]*include[[:space:]]*"\([^"]*\)".*/\1/p' "$f"); do
        [ -f "$E/include/$h" ] || fail "$(basename "$f") includes \"$h\", not in the tools: add it to ESOS_STUB"
    done
done
cp -p lib/start.S "$E/start.S"
[ -f ${EXOS_FUORI}/build-64/ld/libexos_avvio.a ] || fail "missing ${EXOS_FUORI}/build-64/ld/libexos_avvio.a: make utente64"
cp -p ${EXOS_FUORI}/build-64/ld/libexos_avvio.a "$E/libexos_avvio.a"
cp -p lib/programma64.ld "$E/programma.ld"
echo "mktools64: exide - $(echo $STUB | wc -w) header e stub, start.S, libexos_avvio.a"

# --- the catalogue, the test sources, a note -------------------------------------
cp tools/iso/strumenti.txt "$E/strumenti.txt"     # the Makefile copies it as it is too
for f in tools/iso/prova-gcc.c tools/iso/prova-cpp.cpp tools/iso/prova-mat.c tools/iso/prova-make \
         tools/iso/prova-nasm.asm; do
    [ -f "$f" ] && cp "$f" "$OUT/"
done
printf 'EX-OS 64-bit tools: gcc and g++ %s, binutils 2.44, GNU make, NASM, OpenSSL, FreeBASIC.\r\nInstall them with  toolinst  (or install -tools).\r\n' "$VER" \
    > "$OUT/leggimi.txt"

mkdir -p dist
python3 tools/mkiso.py dist/exos64-tools.iso --da "$OUT" --etichetta "EXOS64 TOOLS" > /dev/null
echo "mktools64: dist/exos64-tools.iso ($(du -sh "$OUT" | cut -f1) of tools, $(stat -c%s dist/exos64-tools.iso) bytes)"
