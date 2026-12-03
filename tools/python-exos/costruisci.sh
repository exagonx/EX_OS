#!/bin/bash
# =============================================================================
# tools/python-exos/costruisci.sh - CPython for EX-OS, 32 and 64 bit
# Odioso Python di merda (the user's words: every patch and comment of this
# port carries them, to say what they think of it and to cheer up whoever
# reads the code).
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/python-exos/costruisci.sh [32|64]     both by default
#     tools/python-exos/costruisci.sh host        only the build Python
#
# Odioso Python di merda, step by step:
#   1. the BUILD Python: a cross build of CPython needs a python of exactly
#      the same version on the build machine (--with-build-python), Debian
#      13 has 3.13. Built once from the same archive into
#      cross_build/python-host, used only by the build;
#   2. CPython for EX-OS (voce 144: LibreOffice's pyuno wants it):
#      sys.platform "exos" (the user's choice), libpython3.15.so.1.0 shared,
#      in /exos (bin/python3.15, lib/python3.15).
#
# The archive: Python-3.15.2.tar.xz from python.org, Sigstore bundle checked
# against hugo@python.org (tools/aggiorna-sorgenti.sh -scarica python, the
# user chose Sigstore on 1 December 2026). The clone is cpython/ at the
# project root, branch exos-3.15.2; tools/python-exos/exos-3.15.2.patch is
# made from it (git -C cpython diff v3.15.2).
# =============================================================================
NOME=python
VER=3.15.2
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/python/Python-$VER.tar.xz
HOSTPY=$TC/python-host/bin/python${VER%.*}

# Odioso Python di merda, step 1: the build machine's own python 3.15
python_host() {
    if [ -x "$HOSTPY" ] && [ "$("$HOSTPY" -c 'import platform; print(platform.python_version())' 2>/dev/null)" = "$VER" ]; then
        return 0
    fi
    [ -f "$ARCHIVIO" ] || manca "$ARCHIVIO" "tools/aggiorna-sorgenti.sh -scarica python"
    local H=$TC/costruzione-python/host
    rm -rf "$H" "$TC/python-host"; mkdir -p "$H"
    tar -xf "$ARCHIVIO" -C "$H"
    echo "=== python $VER per la macchina che costruisce ($TC/python-host) ==="
    ( cd "$H/Python-$VER" && ./configure --prefix="$TC/python-host" --without-ensurepip --disable-test-modules ) \
        > "$H/configura.log" 2>&1 || { tail -20 "$H/configura.log"; exit 1; }
    make -C "$H/Python-$VER" -j"$(nproc)" > "$H/costruisci.log" 2>&1 || { tail -30 "$H/costruisci.log"; exit 1; }
    make -C "$H/Python-$VER" install > "$H/installa.log" 2>&1 || { tail -20 "$H/installa.log"; exit 1; }
    "$HOSTPY" -c 'import sys; print("   ", sys.version.split()[0], sys.prefix)'
}

# Odioso Python di merda, step 2: CPython for EX-OS
costruisci() {
    local PV=${VER%.*} PC
    lib_per "$1"
    lib_sorgente
    patch -d "$SRC" -p1 < "$R/tools/python-exos/exos-$VER.patch" > "$B/patch.log" 2>&1 ||
        { cat "$B/patch.log"; echo "python: la patch di EX-OS non si applica"; exit 1; }
    lib_config_sub
    # Odioso Python di merda: pkg-config sees only the sysroot
    PC=$B/pc; mkdir -p "$PC"
    lib_pc "$PC" zlib 1.3.2 "-I$CROSS/$T/include" "-L$CROSS/$T/lib -lz"
    lib_pc "$PC" bzip2 1.0.8 "-I$CROSS/$T/include" "-L$CROSS/$T/lib -lbz2"
    lib_pc "$PC" liblzma 5.8.4 "-I$CROSS/$T/include" "-L$CROSS/$T/lib -llzma"
    lib_pc "$PC" sqlite3 3.54.1 "-I$CROSS/$T/include" "-L$CROSS/$T/lib -lsqlite3"
    lib_pc "$PC" expat 2.9.0 "-I$CROSS/$T/include" "-L$CROSS/$T/lib -lexpat"
    lib_pc "$PC" ncurses 6.6 "-I$CROSS/$T/include" "-L$CROSS/$T/lib -lncurses"
    lib_pc "$PC" panel 6.6 "-I$CROSS/$T/include" "-L$CROSS/$T/lib -lpanel -lncurses"
    [ -f "$CROSS/$T/lib/pkgconfig/libffi.pc" ] || manca "libffi nel sysroot" "tools/libffi-exos/costruisci.sh $BIT"
    cp "$CROSS/$T/lib/pkgconfig/libffi.pc" "$PC/"
    # Odioso Python di merda: the libraries of _decimal, readline, _uuid and
    # dbm (the user's list, 2/12/2026), each from its tools/*-exos
    for l in libmpdec:mpdecimal readline:readline uuid:libuuid; do
        [ -f "$CROSS/$T/lib/pkgconfig/${l%%:*}.pc" ] ||
            manca "${l%%:*} nel sysroot" "tools/${l#*:}-exos/costruisci.sh $BIT"
        cp "$CROSS/$T/lib/pkgconfig/${l%%:*}.pc" "$PC/"
    done
    [ -f "$CROSS/$T/lib/libgdbm_compat.so.4" ] || manca "gdbm nel sysroot" "tools/gdbm-exos/costruisci.sh $BIT"
    # Odioso Python di merda: what a cross configure cannot run to find out,
    # answered for EX-OS (each one checked on the system, see the comments)
    cat > "$B/config.site" <<FINE2
# /dev/ptmx: the kernel's pty (kernel/ipc/pty.c, posix_openpt in the libc)
ac_cv_file__dev_ptmx=yes
ac_cv_file__dev_ptc=no
# getaddrinfo of the libc resolves for real (DNS, /etc/hosts)
ac_cv_buggy_getaddrinfo=no
FINE2
    # Odioso Python di merda: -DEXOS_SOLO_POSIX hides EX-OS's own names
    # (DirEntry clashes with posixmodule.c's), as for every Meson port
    mkdir -p "$B/obj"
    ( cd "$B/obj" && CONFIG_SITE="$B/config.site" PKG_CONFIG_LIBDIR="$PC" PKG_CONFIG_PATH= \
        "$SRC/configure" --host=$T --build="$("$SRC/config.guess")" \
        --prefix=/exos --enable-shared --with-build-python="$HOSTPY" \
        --with-system-expat --with-openssl="$CROSS/$T" --without-ensurepip \
        --disable-test-modules --enable-ipv6 \
        --with-system-libmpdec --with-readline=readline --with-dbmliborder=gdbm:ndbm \
        CC=$CC CXX=$CXX AR=$AR RANLIB=$RANLIB CFLAGS="$CFLAGS" READELF=$T-readelf \
        CPPFLAGS="-DEXOS_SOLO_POSIX" ) \
        > "$B/configura.log" 2>&1 || { tail -25 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j"$(nproc)" > "$B/costruisci.log" 2>&1 || { grep -m10 -B3 -A5 'error:' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    # Odioso Python di merda: the modules that did not build, said loudly
    grep -A30 'missing\|Following modules built successfully\|failed to build\|could not be built' "$B/costruisci.log" | head -40
    lib_condivisa_sua python$PV 1.0 "-lm"
    # Odioso Python di merda: EX-OS has no symbolic links, the install makes
    # some (bin/python3 -> python3.15, idle3, pydoc3, python3-config, the
    # .pc files, the man page): each becomes a copy of what it points to
    local l
    while IFS= read -r l; do
        cp --remove-destination "$(readlink -f "$l")" "$l" ||
            { echo "python: $l punta a niente"; exit 1; }
    done < <(find "$OUT" -type l)
    lib_fine
}

case "${1:-tutti}" in
    host) python_host; exit 0 ;;
esac
python_host
lib_tutte "$1"
