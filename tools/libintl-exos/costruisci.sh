#!/bin/bash
# =============================================================================
# tools/libintl-exos/costruisci.sh - GNU libintl (gettext) for EX-OS, 32 and 64
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libintl-exos/costruisci.sh [32|64]     both by default
#
# Message catalogs: gettext, dgettext, ngettext, bindtextdomain,
# bind_textdomain_codeset, textdomain - glibc has them in the libc, every
# other system takes libintl. LibreOffice reads its own .mo files with them
# (unotools/source/i18n/resmgr.cxx, voce 144, 2/12/2026); Python's `locale`
# module (dgettext, bindtextdomain) finds them too. Only the library of
# gettext-runtime, none of the tools: libintl.so.8 (-lintl), libintl.h.
#
# The archive: gettext-1.0.tar.xz from ftp.gnu.org (mirrors.kernel.org/gnu),
# signed by Bruno Haible (E0FFBD975397F77A32AB76ECB6301D9E1BBEAC08), checked
# with the current gnu-keyring.gpg of ftp.gnu.org on 2 December 2026 (the
# copy next to readline is older and does not have that key).
# =============================================================================
NOME=libintl
VER=1.0
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/gettext/gettext-$VER.tar.xz

costruisci() {
    lib_per "$1"
    lib_sorgente
    # only gettext-runtime is built: the tools and their examples (one with a
    # config.sub of 2001) go
    rm -rf "$SRC/gettext-tools"
    chmod +x "$SRC"/build-aux/config.* 2>/dev/null
    # gnulib asks each system how to read the name of a locale object's
    # category; EX-OS answers with POSIX 2024's getlocalename_l (libc,
    # 2/12/2026), the way Haiku does
    python3 - "$SRC/gettext-runtime/intl/gnulib-lib/getlocalename_l-unsafe.c" <<'PY'
import sys
p = sys.argv[1]; t = open(p).read()
a = "#elif defined __ANDROID__\n      /* Android API level >= 21 */"
assert t.count(a) == 1, p
t = t.replace(a, "#elif defined __exos__\n      /* EX-OS: POSIX 2024 getlocalename_l */\n"
    "      const char *name = getlocalename_l (category, locale);\n"
    "      return (struct string_with_storage) { name, STORAGE_OBJECT };\n" + a)
open(p, "w").write(t)
PY
    lib_config_sub
    mkdir -p "$B/obj"
    # NLS stays on: without it there is no libintl at all
    ( cd "$B/obj" && "$SRC/gettext-runtime/configure" --host=$T \
        --build="$("$SRC/build-aux/config.guess")" \
        --prefix=/exos --disable-shared --enable-static --with-included-gettext \
        --disable-java --disable-csharp --disable-libasprintf --disable-rpath \
        --without-emacs --without-libiconv-prefix \
        CC=$CC CXX=$CXX AR=$AR RANLIB=$RANLIB CFLAGS="$CFLAGS" ) \
        > "$B/configura.log" 2>&1 || { tail -20 "$B/configura.log"; exit 1; }
    make -C "$B/obj/gnulib-lib" -j4 > "$B/costruisci-gl.log" 2>&1 || true
    make -C "$B/obj/intl" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    mkdir -p "$DEST/lib" "$DEST/include"
    cp "$B/obj/intl/.libs/libintl.a" "$DEST/lib/"
    cp "$B/obj/intl/libintl.h" "$DEST/include/"
    lib_condivisa intl 8 ""
    lib_fine
}
lib_tutte "$1"
