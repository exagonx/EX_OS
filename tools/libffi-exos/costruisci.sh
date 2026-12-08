#!/bin/bash
# =============================================================================
# tools/libffi-exos/costruisci.sh - libffi for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libffi-exos/costruisci.sh [32|64]     both by default
#
# Calling a C function whose signature is known only at run time, and
# closures (a C function pointer that runs an interpreter's code).
# libffi.so.8 (-lffi), headers ffi.h and ffitarget.h. Python's ctypes is
# built on it (tools/python-exos, voce 144), so are pyuno's callbacks.
#
# Autotools with lib_config_sub; x86/unix64 at 64 bit, x86/sysv at 32 (the
# assembly is the one of Linux, EX-OS has the same calling conventions). The
# closures need memory that is writable and executable: libffi maps it with
# mmap (its default on Linux; no static trampolines, no SELinux games).
#
# The archive: libffi-3.8.2.tar.gz from the GitHub release, sha256 equal to
# the asset digest the release publishes, and equal file by file to the
# v3.8.2 tag but config.sub, config.guess (newer) and README.md (the user
# chose 3.8.2 on 1 December 2026). The clone is libffi/ at the project
# root, branch exos-3.8.2.
# =============================================================================
NOME=libffi
VER=3.8.2
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libffi/libffi-$VER.tar.gz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_config_sub
    # ! THE .so IS THE PACKAGE'S OWN (D36, December 2026): libtool links it
    # with upstream's version script; rebuilt from the .a with lib_condivisa
    # it exported every internal symbol. lib_libtool_exos: libtool learns
    # that EX-OS makes shared objects.
    lib_libtool_exos "$SRC/configure"
    mkdir -p "$B/obj"
    ( cd "$B/obj" && "$SRC/configure" --host=$T --build="$("$SRC/config.guess")" \
        --prefix=/exos CC=$CC AR=$AR RANLIB=$RANLIB CFLAGS="$CFLAGS" \
        --enable-shared --enable-static --disable-docs --disable-multi-os-directory ) \
        > "$B/configura.log" 2>&1 || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/cmake" "$DEST"/lib/*.la
    # the .pc: Python's configure looks for libffi with pkg-config
    mkdir -p "$B/pc"
    mv "$DEST/lib/pkgconfig/libffi.pc" "$B/pc/" 2>/dev/null
    rm -rf "$DEST/lib/pkgconfig"
    lib_condivisa_sua ffi 8
    mkdir -p "$DEST/lib/pkgconfig"
    printf 'prefix=%s\nlibdir=${prefix}/lib\nincludedir=${prefix}/include\nName: libffi\nDescription: Library supporting Foreign Function Interfaces (EX-OS)\nVersion: %s\nLibs: -L${libdir} -lffi\nCflags: -I${includedir}\n' \
        "$CROSS/$T" "$VER" > "$DEST/lib/pkgconfig/libffi.pc"
    lib_fine
    for S in "$CROSS/$T" "$ALTRO/$T"; do
        [ -d "$S/lib" ] || continue
        mkdir -p "$S/lib/pkgconfig"
        sed "s|^prefix=.*|prefix=$S|" "$DEST/lib/pkgconfig/libffi.pc" > "$S/lib/pkgconfig/libffi.pc"
    done
}
lib_tutte "$1"
