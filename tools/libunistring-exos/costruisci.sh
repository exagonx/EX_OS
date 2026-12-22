#!/bin/bash
# =============================================================================
# tools/libunistring-exos/costruisci.sh - libunistring (Unicode strings) for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libunistring-exos/costruisci.sh [32|64]      both by default
#
# libunistring.so.5, for GnuTLS and so for FileZilla (voce 178). See
# tools/librerie-exos/comune.sh.
#
# The archive: libunistring-1.5.tar.xz and .sig from https://ftp.gnu.org/gnu/, signed by Bruno Haible.
#
# ! gnulib's getlocalename_l-unsafe.c reads the name of a locale_t platform
# by platform and stops with #error on one it does not know. EX-OS's libc
# has getlocalename_l (lib/include/libc.h), so the exos branch calls it, as
# gnulib's own branch for Haiku does when Haiku has it: one #elif.
# =============================================================================
NOME=libunistring
VER=1.5
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/libunistring/libunistring-1.5.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    lib_config_sub
    python3 - "$SRC/lib/getlocalename_l-unsafe.c" <<'PY' || exit 1
import sys
p = sys.argv[1]; t = open(p).read()
a = "#elif defined __ANDROID__\n      /* Android API level >= 21 */"
assert t.count(a) == 1, "getlocalename_l-unsafe.c cambiato"
t = t.replace(a, """#elif defined __exos__
      /* EX-OS: the libc names its locales (lib/include/libc.h) */
#  undef getlocalename_l
      const char *name = getlocalename_l (category, locale);
      if (strcmp (name, "POSIX") != 0)
        return (struct string_with_storage) { name, STORAGE_OBJECT };
      else
        return (struct string_with_storage) { "C", STORAGE_INDEFINITE };
""" + a)
open(p, "w").write(t)
PY
    mkdir -p "$B/obj"
    ( cd "$B/obj" && "$SRC/configure" --host=$T --build=x86_64-pc-linux-gnu \
        --prefix=/exos CC="$CC -std=gnu17" AR=$AR RANLIB=$RANLIB \
        CFLAGS="$CFLAGS" CPPFLAGS="-I$CROSS/$T/include" LDFLAGS="-L$CROSS/$T/lib" \
        --disable-shared --enable-static --with-pic  ) > "$B/configura.log" 2>&1 \
        || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    make -C "$B/obj" install DESTDIR="$OUT" > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST"/lib/*.la "$DEST/bin"
    lib_condivisa unistring 5 ""
    lib_fine
}
lib_tutte "$1"
