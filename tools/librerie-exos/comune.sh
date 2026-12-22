# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/librerie-exos/comune.sh — what every third-party library port shares
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Sourced (with ".") by tools/<library>-exos/costruisci.sh: zlib, bzip2, xz,
# lz4, zstd, pcre2, fmt. The rule (the user, 25 October 2026): before a
# program is ported, every library it needs becomes a real EX-OS library, 32
# and 64 bit, the latest public release, with its sources on the tools CD
# and in netinst. And SHARED (the user, 30 July and 3 November 2026: "tutte
# le librerie devono essere dinamiche"; static only where a program needs it
# and the shared one would cause problems): lib_condivisa makes lib<x>.so.N
# from the archive, everything is compiled -fPIC for it, and programs built
# against the sysroot link the .so (lib/libc_dl.c loads them at start). The
# .a stays next to it for -static. So each library ends the same way:
#
#     cross_build/<name>-exos32/exos/      laid out as /exos on EX-OS:
#     cross_build/<name>-exos64/exos/        lib/*.so* lib/*.a  include/  bin/
#                                            src/<name>/ (archive, signature,
#                                            the EX-OS build script)
#
# and its libraries and headers are copied into the sysroots of both cross
# toolchains of that architecture (exos-cross* and nasi5deb/exos-cross*), so
# `-l<name>` works in a cross build. tools/librerie-exos/su-cd.sh puts every
# cross_build/*-exos<bit>/exos on the tools CDs.
#
# ! NOTHING IS DOWNLOADED during a build: the archives are in
# cross_build/terze-parti/<name>/, checked (GPG or sha256) when fetched.
#
# The script that sources this sets NOME, VER, ARCHIVIO, then calls
#     lib_per BIT          T, CROSS, CC, AR..., MARCH, OUT, DEST, B (build dir)
#     lib_sorgente         a fresh copy of the sources in $B/src -> SRC
#     lib_fine FILE...     sources into $DEST/src/$NOME, sysroots, summary
# =============================================================================
set -e
R=$(cd "$(dirname "$0")/../.." && pwd)
TC=${EXOS_FUORI}/cross_build
TP=$TC/terze-parti

manca() { echo "! manca $1"; echo "    rimedio: $2"; exit 1; }

lib_per() {
    BIT=$1
    case $BIT in
        64) T=x86_64-exos; CROSS=$TC/nasi5deb/exos-cross64; ALTRO=$TC/exos-cross64
            MARCH="" ;;
        32) T=i386-exos;   CROSS=$TC/nasi5deb/exos-cross;   ALTRO=$TC/exos-cross
            # the base CPU, as the Makefile's CPU_BASE: no cmov
            MARCH="-march=pentium-mmx -mtune=pentium-mmx" ;;
        *) echo "BIT=$BIT: 32 oppure 64" >&2; exit 2 ;;
    esac
    [ -x "$CROSS/bin/$T-gcc" ] || manca "$T-gcc ($CROSS)" "tools/exilla/leggimi.md (la toolchain con i fili)"
    [ -f "$ARCHIVIO" ] || manca "$ARCHIVIO" "lo scarica chi aggiorna la libreria: vedi il commento in testa a $0"
    export PATH="$CROSS/bin:$PATH"
    # the compiler must know -shared and link programs to .so files: the
    # specs file of tools/gcc-exos/specs-condivise.sh, lost when a toolchain
    # is rebuilt (cross64.sh writes it, the 32-bit one does not)
    local sp f
    for sp in "$CROSS/bin/$T-gcc" "$ALTRO/bin/$T-gcc"; do
        [ -x "$sp" ] || continue
        # (and the -shared-libgcc rule, December 2026, where libgcc_s is used:
        # older specs lack it)
        f="$("$sp" -print-libgcc-file-name | xargs dirname)/specs"
        { grep -q ld-exos.so "$f" 2>/dev/null &&
          { ! grep -q "as-needed -lgcc_s" "$f" || grep -q "shared-libgcc:-lgcc_s" "$f"; }; } ||
            "$R/tools/gcc-exos/specs-condivise.sh" "$sp" > /dev/null || exit 1
    done
    CC=$T-gcc; CXX=$T-g++; AR=$T-ar; RANLIB=$T-ranlib; STRIP=$T-strip
    CFLAGS="-O2 $MARCH"
    B=$TC/costruzione-$NOME/exos$BIT
    OUT=$TC/$NOME-exos$BIT
    DEST=$OUT/exos
    # ! LIB_TIENI=1: the tree of the last build stays (a script that only
    # relinks, as VLC_SOLO_COLLEGA; until 18 November 2026 this emptied it
    # first, and the "relink" was a whole build from fresh sources)
    [ "${LIB_TIENI:-}" = 1 ] || rm -rf "$B" "$OUT"
    mkdir -p "$B" "$DEST/lib" "$DEST/include" "$DEST/bin"
    # ! EVERYTHING -fPIC (3 November 2026): the libraries become shared
    # objects (lib_condivisa), and a .so is made of position-independent
    # code. Whatever build system the library has, it calls $T-gcc: a
    # wrapper of that name first in PATH adds the flag.
    mkdir -p "$B/pic"
    local c
    for c in gcc g++ cc c++; do
        [ -x "$CROSS/bin/$T-$c" ] || continue
        printf '#!/bin/sh\nexec "%s" -fPIC "$@"\n' "$CROSS/bin/$T-$c" > "$B/pic/$T-$c"
        chmod +x "$B/pic/$T-$c"
    done
    export PATH="$B/pic:$PATH"
    # ! AT 32 BIT, -fPIC with the stack protector calls __stack_chk_fail_local,
    # a hidden function each shared object must carry (glibc keeps it in
    # libc_nonshared.a): $NONSHARED calls the libc's __stack_chk_fail, and
    # goes into every 32-bit .so (lib_condivisa; FFmpeg's --extra-ldsoflags)
    # ! WEAK (7 November 2026, Mesa): meson can only pass it in c_link_args,
    # which also link the executables of its tests against libc.a, where
    # __stack_chk_fail_local exists too: "multiple definition", and every
    # check that links failed (Mesa read it as "atomics need -latomic").
    # Weak, the libc's wins in a program and this one stays in a .so.
    NONSHARED=""
    if [ "$BIT" = 32 ]; then
        printf 'extern void __stack_chk_fail(void);\n__attribute__((weak, visibility("hidden"))) void __stack_chk_fail_local(void) { __stack_chk_fail(); }\n' > "$B/nonshared.c"
        "$CROSS/bin/$T-gcc" -O2 -fPIC -fno-stack-protector -c "$B/nonshared.c" -o "$B/nonshared.o" || exit 1
        NONSHARED="$B/nonshared.o"
    fi
    lib_libm
    echo "=== $NOME $VER per $T ==="
}

# ! THE LIBC OF TODAY, NOT THE SYSROOT'S (18 November 2026, nano and VLC):
# lib/libc.c compiled here as the ported software's libc.a (the flags of
# prepara-cross.sh and cross64.sh), in $B/libc/libc.a, and lib/include
# copied to $B/libc/include, all but <limits.h>, which must come after GCC's
# (#include_next); the sysroot has the same one. A port that needs what the
# libc got after the sysroots were made puts -I$B/libc/include in CPPFLAGS
# and -L$B/libc in LDFLAGS. When the sysroots are rebuilt it changes nothing.
lib_libc_di_oggi() {
    local F
    case $BIT in
        64) F="-m64" ;;
        32) F="-m32 -march=pentium-mmx -mtune=pentium-mmx -fno-asynchronous-unwind-tables" ;;
    esac
    mkdir -p "$B/libc"
    # shellcheck disable=SC2086
    gcc $F -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -Wall -O2 -std=c11 \
        -ffunction-sections -fdata-sections -DEXOS_LIBC_PORTATI -I"$R/lib/include" \
        -c "$R/lib/libc.c" -o "$B/libc/libc.o" 2> "$B/libc/libc.log" || { tail "$B/libc/libc.log"; exit 1; }
    rm -f "$B/libc/libc.a"; ar rcs "$B/libc/libc.a" "$B/libc/libc.o"
    # and the shared one (voce 105): with -L"$B/libc" a program links to
    # /lib/ld-exos.so of today (libc.so comes before libc.a); -static still
    # takes libc.a
    bash "$R/tools/costruisci-ld.sh" $BIT "$B/libc" > /dev/null || exit 1
    rm -rf "$B/libc/include"
    cp -r "$R/lib/include" "$B/libc/include"
    rm -f "$B/libc/include/limits.h"
}

# libm.so (openlibm, from the sysroot's libm.a, whose objects are already
# PIC): a library that needs sin or pow names it, and a program that opens
# that library with dlopen has no math of its own to lend it. Made once per
# architecture, in cross_build/libm-exos<bit>/exos/lib (the tools CD takes it
# from there as any other library) and in both sysroots.
lib_libm() {
    local L=$TC/libm-exos$BIT/exos/lib S
    if [ ! -f "$L/libm.so.4" ] || [ "$CROSS/$T/lib/libm.a" -nt "$L/libm.so.4" ]; then
        mkdir -p "$L"
        "$CROSS/bin/$T-gcc" -shared -Wl,-soname,libm.so.4 -o "$L/libm.so.4" \
            -Wl,--whole-archive "$CROSS/$T/lib/libm.a" -Wl,--no-whole-archive || { echo "libm.so.4 non si collega"; exit 1; }
    fi
    lib_per_ld "$L" m libm.so.4
    # ! --remove-destination: where a libm.so was a symbolic link, plain cp
    # would write through it, onto libm.so.4
    for S in "$CROSS/$T" "$ALTRO/$T"; do
        [ -d "$S/lib" ] && cp -p --remove-destination "$L"/libm.so* "$S/lib/"
    done
}

# lib_per_ld DIR NAME FILE: DIR/libNAME.so for the linker, as a two-line ld
# script, INPUT(FILE), the way glibc makes its libc.so. ! NOT A SYMBOLIC LINK:
# EX-OS has none, and the tools CD carries this directory for the native gcc.
lib_per_ld() {
    rm -f "$1/lib$2.so"
    printf '/* GNU ld script: -l%s is %s (tools/librerie-exos/comune.sh) */\nINPUT(%s)\n' "$2" "$3" "$3" > "$1/lib$2.so"
}

# lib_condivisa NAME MAJOR "DEPENDENCIES": lib/libNAME.so.MAJOR from the
# archive lib/libNAME.a, with that soname and DT_NEEDED for each -lDEP
# (found in the sysroot as .so: those libraries come first). MAJOR is the
# upstream one (libavcodec.so.63, libz.so.1...): a program that looks for a
# library by name - Firefox does, for FFmpeg - finds it. The libc is not
# named: a library takes it from the program (lib/libc_esportati.h).
lib_condivisa() {
    local a=$DEST/lib/lib$1.a so=lib$1.so.$2
    [ -f "$a" ] || { echo "lib_condivisa: manca $a"; exit 1; }
    "$CROSS/bin/$T-gcc" -shared -Wl,-soname,$so -o "$DEST/lib/$so" \
        -Wl,--whole-archive "$a" -Wl,--no-whole-archive $NONSHARED -L"$DEST/lib" -L"$CROSS/$T/lib" $3 \
        > "$B/condivisa-$1.log" 2>&1 || { cat "$B/condivisa-$1.log"; echo "lib_condivisa: $so non si collega"; exit 1; }
    lib_controlla "$1" "$2" "$3"
}

# lib_condivisa_sua NAME MAJOR "DEPENDENCIES": for a library whose own build
# makes the shared object (FFmpeg: its libraries share hidden tables that only
# its own shared build handles). The real file becomes lib/libNAME.so.MAJOR,
# the name its soname gives, the symbolic links go (EX-OS has none), then the
# same checks as lib_condivisa.
lib_condivisa_sua() {
    local so=lib$1.so.$2 f vero=""
    for f in "$DEST/lib/lib$1.so"*; do
        [ -L "$f" ] && { rm -f "$f"; continue; }
        [ -f "$f" ] && vero=$f
    done
    [ -n "$vero" ] || { echo "lib_condivisa_sua: nessun lib$1.so in $DEST/lib"; exit 1; }
    [ "$vero" = "$DEST/lib/$so" ] || mv "$vero" "$DEST/lib/$so"
    "$CROSS/bin/$T-readelf" -d "$DEST/lib/$so" | grep -q "Library soname: \[$so\]" \
        || { echo "lib_condivisa_sua: il soname di $so non e' $so"; exit 1; }
    lib_controlla "$1" "$2" "$3"
}

# the checks of a shared object, and its ld script.
# A 4th argument is the exact file (1/12/2026, NSPR and NSS): their sonames
# are libnspr4.so, libnss3.so with no number after .so, as on Linux; such a
# library is itself what -lNAME finds, so no ld script is written over it
lib_controlla() {
    local so=${4:-lib$1.so.$2}
    # ! A .so THAT EXPORTS NOTHING: built with -fvisibility=hidden and the
    # export marks of its static build (expat, 3 November 2026)
    if [ "$("$CROSS/bin/$T-nm" -D --defined-only "$DEST/lib/$so" | wc -l)" -lt 2 ]; then
        echo "lib_condivisa: $so non esporta niente (visibility hidden?)"; exit 1
    fi
    if "$CROSS/bin/$T-readelf" -d "$DEST/lib/$so" | grep -q TEXTREL; then
        echo "lib_condivisa: $so ha rilocazioni nel codice (oggetti senza -fPIC)"; exit 1
    fi
    # ! EVERY UNDEFINED SYMBOL MUST HAVE AN OWNER: the libc's table (what a
    # program offers, lib/libc_esportati.h), libm.so, or a DEPENDENCY named
    # here. A dependency left out would only show at run time, as "undefined
    # symbol" from whoever loads the library first. Symbol versions
    # (av_free@LIBAVUTIL_61) are left out: lib/libc_dl.c binds by name.
    local d f mancano
    mancano=$( {
        python3 - "$R/lib/libc_esportati.h" "$BIT" <<'PY'
import re, sys
t = open(sys.argv[1]).read()
inizio = "#elif defined(__x86_64__) && defined(EXOS_LIBC_PORTATI)" if sys.argv[2] == "64" else "#elif defined(EXOS_LIBC_PORTATI)"
s = t.split(inizio, 1)[1].split("#elif", 1)[0]
for n in re.findall(r'\.asciz \\"([^\\"]+)\\"', s): print(n)
PY
        "$CROSS/bin/$T-nm" -D --defined-only "$TC/libm-exos$BIT/exos/lib/libm.so.4" | awk '{print $3}'
        for d in $3; do
            case $d in -l*) ;; *) continue ;; esac
            f=$(ls "$DEST/lib/lib${d#-l}.so".[0-9]* "$CROSS/$T/lib/lib${d#-l}.so".[0-9]* 2>/dev/null | head -1)
            # NSPR/NSS: the soname is lib*.so itself, an ELF and not an ld script
            for f in $f "$DEST/lib/lib${d#-l}.so" "$CROSS/$T/lib/lib${d#-l}.so"; do
                [ -f "$f" ] && head -c4 "$f" | grep -q ELF && break
            done
            [ -n "$f" ] && "$CROSS/bin/$T-nm" -D --defined-only "$f" | awk '{print $3}'
        done
    } | sed 's/@.*//' | sort -u | comm -13 - <("$CROSS/bin/$T-nm" -D --undefined-only "$DEST/lib/$so" \
          | awk '$1 == "U" {print $2}' | sed 's/@.*//' | sort -u) )
    if [ -n "$mancano" ]; then
        echo "lib_condivisa: $so usa simboli che nessuno gli da':"; echo "$mancano" | head -20 | sed 's/^/        /'
        exit 1
    fi
    [ "$so" = "lib$1.so" ] || lib_per_ld "$DEST/lib" "$1" "$so"
}

# a fresh copy for each architecture: zlib, bzip2, lz4 and zstd build in
# their own tree
lib_sorgente() {
    mkdir -p "$B/src"
    case "$ARCHIVIO" in
        *.zip) unzip -q "$ARCHIVIO" -d "$B/src" ;;
        *)     tar -xf "$ARCHIVIO" -C "$B/src" ;;
    esac
    SRC=$(ls -d "$B"/src/*/ | head -1)
    SRC=${SRC%/}
}

# autoconf's config.sub learns "exos" (one line, as for binutils, make,
# nasm, ncurses): every config.sub of the tree, the copy is ours
lib_config_sub() {
    local f
    find "$SRC" -name config.sub | while read -r f; do
        # three layouts: one system per line (config.sub of 2023 and later),
        # several on one line ending with "| mint* \" (older ones), or with a
        # dash and the list ending "| -tirtos*)" (2015: libmypaint 1.6), or
        # older still, with no tirtos: "| -aos* | -aros* \" (2012: libmng),
        # or 2018's "| -midnightbsd*)"
        grep -q '| exos\* \|| -exos\*' "$f" || sed -i -e 's/^\t| mint\* \\$/\t| mint* \\\n\t| exos* \\/' \
            -e 's/^\(\t *| .*\)| mint\* \\$/\1| mint* | exos* \\/' \
            -e 's/| -tirtos\*)$/| -tirtos* | -exos*)/' "$f"
        grep -q '| exos\* \|| -exos\*' "$f" || sed -i -e 's/^\(\t *| -aos\* | -aros\*\) \\$/\1 | -exos* \\/' "$f"
        # 2018's, the list ending "| -midnightbsd*)" (libfilezilla, and the
        # png, tiff, expat and pcre copies inside wxWidgets, December 2026)
        grep -q '| exos\* \|| -exos\*' "$f" || sed -i -e 's/| -midnightbsd\*)$/| -midnightbsd* | -exos*)/' "$f"
        [ "$("$f" $T)" = "${T%-exos}-pc-exos" ] || { echo "$f non riconosce exos"; exit 1; }
    done
}

# libtool learns that EX-OS makes shared objects (voce 105, 20 November 2026):
# an ELF system with GNU ld and a dynamic linker (/lib/ld-exos.so), so in
# every per-system case of libtool's code in configure exos* goes where
# linux* is. Without it libtool says "dynamic_linker=no" and builds only
# static archives. On the disk there are no symbolic links: the real file
# goes under its soname name (lib_condivisa_sua does it).
# ! EVERY CASE, NOT TWO FORMS (December 2026, D36): libtool 2.5 writes
# "linux* | ironclad*-gnu | k*bsd*-gnu..." and the old two patterns hit only
# "gnu* | linux* | tpf*" - expat, libpng and xz said "dynamic linker
# characteristics... no" and built no .so. So exos* goes after every
# "linux* |" and every bare "linux*)" at the start of a case line.
lib_libtool_exos() {
    local f=${1:-$SRC/configure}
    grep -q 'dynamic_linker' "$f" || return 0
    grep -q '^[[:space:]]*linux\* | exos\* ' "$f" && return
    sed -i -E -e 's/^([ \t]*)linux\* \| /\1linux* | exos* | /' \
        -e 's/^([ \t]*)linux\*\)/\1linux* | exos*)/' \
        -e 's/^([ \t]*)gnu\* \| linux\* \| tpf\*/\1gnu* | linux* | exos* | tpf*/' "$f"
    grep -q '^[[:space:]]*linux\* | exos\* ' "$f" || { echo "$f: libtool non ha imparato exos"; exit 1; }
}

# a CMake toolchain file for EX-OS in $B/exos.cmake. ! CMake is told the
# system is "Linux", as for libgit2 and LLVM: it has no idea of EX-OS, and
# "Linux" gets the POSIX paths; every function is still checked at configure
# time. __unix__ and EXOS_SOLO_POSIX (libc.h's own names out of the way).
# lib_itstool: itstool on the PATH (the translations of XML files: Glade,
# appstream). Debian's when installed; else itstool 2.0.7, pure Python over
# python3-libxml2, fetched once into cross_build/strumenti and checked
# against the release's sha256.
LIB_ITS_VER=2.0.7
LIB_ITS_SHA=6b9a7cd29a12bb95598f5750e8763cee78836a1a207f85b74d8b3275b27e87ca
lib_itstool() {
    command -v itstool > /dev/null && return
    local d=$TC/strumenti/itstool-$LIB_ITS_VER a=$TP/itstool/itstool-$LIB_ITS_VER.tar.bz2
    export PATH="$d/bin:$PATH"
    [ -x "$d/bin/itstool" ] && return
    python3 -c "import libxml2" 2> /dev/null || manca "libxml2 per Python (itstool)" "apt install python3-libxml2"
    mkdir -p "$TP/itstool" "$TC/strumenti"
    [ -f "$a" ] || curl -sSfL -o "$a" "https://files.itstool.org/itstool/itstool-$LIB_ITS_VER.tar.bz2" \
        || { echo "non scarico itstool $LIB_ITS_VER"; exit 1; }
    echo "$LIB_ITS_SHA  $a" | sha256sum -c --quiet || { echo "$a: sha256 diverso dalla release"; exit 1; }
    rm -rf "$d"; tar xjf "$a" -C "$TC/strumenti" || exit 1
    mkdir -p "$d/bin" "$d/share/itstool"
    cp -r "$d/its" "$d/share/itstool/"
    sed -e "s|@PYTHON@|/usr/bin/python3|" -e "s|@VERSION@|$LIB_ITS_VER|" -e "s|@DATADIR@|$d/share|" \
        "$d/itstool.in" > "$d/bin/itstool" && chmod +x "$d/bin/itstool"
}

# lib_cmake_toolchain [PCDIR]: pkg-config sees PCDIR (lib_pc) or the
# sysroot's lib/pkgconfig, never the host's - curl took Debian's
# /usr/include for Brotli and zstd (OpenSSL 3 headers came along: #error)
lib_cmake_toolchain() {
    cat > "$B/exos.cmake" <<FINE
set(ENV{PKG_CONFIG_LIBDIR} "${1:-$CROSS/$T/lib/pkgconfig}")
set(ENV{PKG_CONFIG_PATH} "")
set(ENV{PKG_CONFIG_SYSROOT_DIR} "")
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR ${T%-exos})
set(CMAKE_C_COMPILER $CC)
set(CMAKE_CXX_COMPILER $CXX)
set(CMAKE_AR $CROSS/bin/$AR)
set(CMAKE_RANLIB $CROSS/bin/$RANLIB)
set(CMAKE_FIND_ROOT_PATH $CROSS/$T)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_C_FLAGS_INIT "$MARCH -D__unix__ -DEXOS_SOLO_POSIX")
set(CMAKE_CXX_FLAGS_INIT "$MARCH -D__unix__ -DEXOS_SOLO_POSIX")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static")
FINE
}

# a Meson cross file for EX-OS in $B/exos.meson (4 November 2026, HarfBuzz).
# ! system = 'linux', for the same reason as CMake above: Meson knows nothing
# of EX-OS and picks the POSIX ways for "linux"; every function is still
# checked at configure time. The compilers are the -fPIC wrappers in PATH.
# lib_meson_cross [PCDIR]: with PCDIR, pkg-config reads only the .pc files
# there (written by the caller for libraries of the sysroot), never the host's.
# ! C++ LINKS WITH -shared-libgcc, as g++ on Linux always does: the
# unwinder from libgcc_s.so.1, never the hidden copy in libgcc.a
# (tools/gcc-exos/specs-condivise.sh; meson's find_library failed on it).
lib_meson_cross() {
    local pc=${1:-}
    local cpu=${T%-exos} fam=x86_64
    [ "$cpu" = i386 ] && fam=x86
    local f=""
    for x in $MARCH -D__unix__ -DEXOS_SOLO_POSIX; do f="$f'$x', "; done
    cat > "$B/exos.meson" <<FINE
[binaries]
c = '$B/pic/$CC'
cpp = '$B/pic/$CXX'
ar = '$CROSS/bin/$AR'
strip = '$CROSS/bin/$STRIP'
pkg-config = '$( [ -n "$pc" ] && echo pkg-config || echo false )'

[properties]
pkg_config_libdir = '${pc:-/nessuno}'

[built-in options]
c_args = [${f%, }]
cpp_args = [${f%, }]
cpp_link_args = ['-shared-libgcc']

[host_machine]
system = 'linux'
cpu_family = '$fam'
cpu = '$cpu'
endian = 'little'
FINE
}

# lib_meson_cross_oggi [PCDIR]: lib_meson_cross against the libc of today
# (lib_libc_di_oggi, voce 160): what is built over GLib calls what the libc
# got for it (eventfd, memmem, getresuid...), and the sysroot's libc.a is
# older. Headers from $B/libc/include (-isystem), libc.a and libc.so from $B/libc, the
# NONSHARED object at 32 bit (see lib_per). Calls lib_libc_di_oggi itself.
lib_meson_cross_oggi() {
    local pc=${1:-} cpu=${T%-exos} fam=x86_64 f="" x
    [ "$cpu" = i386 ] && fam=x86
    lib_libc_di_oggi
    # ! -isystem, NOT -I: the libc's headers stay system headers, so a port
    # built with -Werror=redundant-decls (Pango) does not stop on them; still
    # searched before the sysroot's older ones (the compiler's own directory)
    for x in $MARCH -D__unix__ -DEXOS_SOLO_POSIX -isystem "$B/libc/include"; do f="$f'$x', "; done
    cat > "$B/exos.meson" <<FINE
[binaries]
c = '$B/pic/$CC'
cpp = '$B/pic/$CXX'
ar = '$CROSS/bin/$AR'
strip = '$CROSS/bin/$STRIP'
pkg-config = '$( [ -n "$pc" ] && echo pkg-config || echo false )'

[properties]
pkg_config_libdir = '${pc:-/nessuno}'
needs_exe_wrapper = true

[built-in options]
c_args = [${f%, }]
cpp_args = [${f%, }]
c_link_args = ['-L$B/libc'$( [ -n "$NONSHARED" ] && echo ", '$NONSHARED'" )]
cpp_link_args = ['-L$B/libc', '-shared-libgcc'$( [ -n "$NONSHARED" ] && echo ", '$NONSHARED'" )]

[host_machine]
system = 'linux'
cpu_family = '$fam'
cpu = '$cpu'
endian = 'little'
FINE
}

# lib_pc DIR NAME VERSION "CFLAGS" "LIBS": a .pc of a library of the sysroot,
# for a configure that only finds its dependencies through pkg-config
lib_pc() {
    mkdir -p "$1"
    printf 'Name: %s\nDescription: %s (EX-OS sysroot)\nVersion: %s\nCflags: %s\nLibs: %s\n' \
        "$2" "$2" "$3" "$4" "$5" > "$1/$2.pc"
}

# lib_fine [extra file for src/]: the sources next to the binaries, the
# sysroots, a line of summary
lib_fine() {
    local S f
    mkdir -p "$DEST/src/$NOME"
    for f in "$ARCHIVIO" "$ARCHIVIO".sig "$ARCHIVIO".asc "$ARCHIVIO".sha256 "$0" "$@"; do
        [ -f "$f" ] && cp -p "$f" "$DEST/src/$NOME/"
    done
    cp -p "$R/tools/librerie-exos/comune.sh" "$DEST/src/$NOME/"
    for S in "$CROSS/$T" "$ALTRO/$T"; do
        [ -d "$S/lib" ] || continue
        ls "$DEST"/lib/*.a > /dev/null 2>&1 && cp -p "$DEST"/lib/*.a "$S/lib/"
        # the .so and their ld scripts: `-lname` then finds the shared one,
        # and -static still the archive
        ls "$DEST"/lib/*.so* > /dev/null 2>&1 && cp -p --remove-destination "$DEST"/lib/*.so* "$S/lib/"
        cp -rp "$DEST/include/." "$S/include/"
    done
    rmdir "$DEST/bin" 2>/dev/null || true
    echo "    $(cd "$DEST" && ls lib/*.so.* lib/*.a bin/* 2>/dev/null | tr '\n' ' ')"
}

# lib_gi: introspection for a meson port, when GI is in the sysroot
# (tools/gobject-introspection-exos), as tools/glib-exos does. GI=enabled or
# disabled; call after lib_meson_cross_oggi. The dumpers run in EX-OS through
# exos-esegui (exe_wrapper), the scanner is g-ir-scanner-exos.
# ! GIMP 3 WANTS IT (9 December 2026): libgimp's .gir includes Babl, Gegl,
# GdkPixbuf, GExiv2, Pango, and libgimpui's Gtk-3.0; without them GIMP's
# build cannot run gimp-console, and a cross build of GIMP stops there.
lib_gi() {
    local gipc="$CROSS/$T/lib/pkgconfig/gobject-introspection-1.0.pc" E g
    GI=disabled
    # LIB_GI=no: without, as before GI (GEGL while exos-esegui cannot run
    # its dumper, domande D49)
    [ "${LIB_GI:-}" = no ] && return 0
    [ -f "$gipc" ] || return 0
    GI=enabled
    E=$(readlink -f "$R/tools/exos-esegui")
    cp "$gipc" "$1/"
    # its Requires: glib-2.0 and gobject-2.0, and the scanner's dumper
    # links gio-2.0 and gmodule-2.0 (a port may have its own .pc)
    for g in glib-2.0 gobject-2.0 gmodule-2.0 gio-2.0; do
        [ -f "$1/$g.pc" ] || lib_pc "$1" $g 2.90.2 "-I$CROSS/$T/include/glib-2.0" \
            "-L$CROSS/$T/lib -l$g$([ $g = gio-2.0 ] && echo ' -lgobject-2.0 -lgmodule-2.0') -lglib-2.0 -lintl"
    done
    # ! the dumper is linked with the .pc's Libs and our ld wants every
    # library named (no DT_NEEDED copying): a port's own glib-2.0.pc often
    # lacks libintl (ATK) and libm (gexiv2)
    grep -q '^Libs:.*-lintl' "$1/glib-2.0.pc" || sed -i 's/^Libs:.*/& -lintl/' "$1/glib-2.0.pc"
    grep -q '^Libs:.*-lm\b' "$1/glib-2.0.pc" || sed -i 's/^Libs:.*/& -lm/' "$1/glib-2.0.pc"
    # find_program('g-ir-scanner') reads [binaries], not the .pc
    grep -q '^exe_wrapper' "$B/exos.meson" || sed -i "/^\[binaries\]/a exe_wrapper = ['$E/esegui']" "$B/exos.meson"
    sed -i "/^\[binaries\]/a g-ir-scanner = '$E/g-ir-scanner-exos'" "$B/exos.meson"
    sed -i "/^\[binaries\]/a g-ir-compiler = '$E/g-ir-compiler-exos'" "$B/exos.meson"
    export EXOS_ESEGUI_BIT=$BIT EXOS_ESEGUI_LIBC="$B/libc"
}

# lib_gi_installa NAME.gir...: the .gir and .typelib the build made, into
# both sysroots (lib_fine copies only .so, .a and headers); before anything
# removes $DEST/share
lib_gi_installa() {
    local S n
    [ "$GI" = enabled ] || return 0
    for n in "$@"; do
        [ -f "$DEST/share/gir-1.0/$n.gir" ] && [ -f "$DEST/lib/girepository-1.0/$n.typelib" ] ||
            { echo "introspezione: manca $n (.gir o .typelib)"; exit 1; }
    done
    echo "    gir: $(cd "$DEST/share/gir-1.0" && ls | tr '\n' ' ')"
    for S in "$CROSS/$T" "$ALTRO/$T"; do
        [ -d "$S/lib" ] || continue
        mkdir -p "$S/share/gir-1.0" "$S/lib/girepository-1.0"
        cp -p "$DEST"/share/gir-1.0/*.gir "$S/share/gir-1.0/"
        cp -p "$DEST"/lib/girepository-1.0/*.typelib "$S/lib/girepository-1.0/"
    done
}

# lib_tutte: "costruisci.sh [32|64]", both by default
lib_tutte() {
    case "${1:-tutti}" in
        32|64) costruisci "$1" ;;
        tutti) costruisci 32; costruisci 64 ;;
        *) echo "uso: $0 [32|64]" >&2; exit 2 ;;
    esac
}
