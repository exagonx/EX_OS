#!/bin/bash
# =============================================================================
# tools/fzssh-exos/costruisci.sh - fzssh (FileZilla's SSH/SFTP client
# libraries) for EX-OS, 32 and 64 bit
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/fzssh-exos/costruisci.sh [32|64]      both by default
#
# libfzssh-crypt, libfzssh and libfzssh-client .so.16.1.0, on libfilezilla,
# Nettle, GMP and libargon2: FileZilla 3.72 needs them for SFTP (voce 178).
# See tools/librerie-exos/comune.sh.
#
# The archive: fzssh_1.5.2.orig.tar.xz from Debian's pool, sha256 equal to
# the one in fzssh_1.5.2-1.dsc, signed by Anibal Monsalve Salazar
# (C6045C813887B77C2DFF97A57C56ACFE947897D8).
#
# ! LICENCE: AGPLv3 with an added term: whoever ships it in binary form
# writes "This software incorporates components from fzssh, copyright (c)
# 2025-2026 Tim Kosse and Business Follows Srl" in the documentation. The
# [filezilla] package's README and boot/help.txt carry it.
# =============================================================================
NOME=fzssh
VER=1.5.2
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/fzssh/fzssh_$VER.orig.tar.xz

costruisci() {
    local I L l
    lib_per "$1"
    for l in filezilla argon2 nettle hogweed gmp; do
        ls "$CROSS/$T/lib/lib$l.so".[0-9]* > /dev/null 2>&1 || manca "lib$l a $BIT bit" "tools/{libfilezilla,argon2,nettle,gmp}-exos/costruisci.sh $BIT"
    done
    lib_sorgente
    # ! TWO INCLUDES IT NEVER MADE: asn1.hpp uses std::string and mac.hpp
    # uint32_t, both came in through libstdc++'s own headers until GCC 15
    # (bits/align.h dropped <stdint.h>); Debian's g++ 14 fails on asn1.hpp
    # too. Upstream's bug, not EX-OS's.
    grep -q '^#include <string>' "$SRC/lib/asn1.hpp" ||
        sed -i 's/^#include <string_view>$/#include <string>\n#include <string_view>/' "$SRC/lib/asn1.hpp"
    grep -q '^#include <cstdint>' "$SRC/lib/mac.hpp" ||
        sed -i 's/^#include <memory>$/#include <cstdint>\n#include <memory>/' "$SRC/lib/mac.hpp"
    grep -q '^#include <string>' "$SRC/lib/asn1.hpp" && grep -q '^#include <cstdint>' "$SRC/lib/mac.hpp" ||
        { echo "fzssh: gli include di asn1.hpp e mac.hpp non entrano"; exit 1; }
    I=$CROSS/$T/include L=$CROSS/$T/lib
    lib_pc "$B/pc" libfilezilla 0.59.0 "-I$I" "-L$L -lfilezilla"
    lib_pc "$B/pc" nettle 4.0 "-I$I" "-L$L -lnettle"
    lib_pc "$B/pc" hogweed 4.0 "-I$I" "-L$L -lhogweed"
    lib_pc "$B/pc" gmp 6.3.0 "-I$I" "-L$L -lgmp"
    lib_pc "$B/pc" libargon2 20190702 "-I$I" "-L$L -largon2"
    lib_meson_cross "$B/pc"
    # b_pie=false: its meson.build asks for PIE programs (client, bench,
    # chatter_client, not installed), and the kernel loads only ET_EXEC
    # (kernel/loader/elf.c); at 64 bit gcc paired -pie with crtbegin.o.
    meson setup "$B/obj" "$SRC" --cross-file "$B/exos.meson" --prefix=/exos --libdir=lib \
        --buildtype=release -Db_ndebug=true --wrap-mode=nodownload -Ddefault_library=shared -Db_pie=false \
        > "$B/configura.log" 2>&1 || { tail -30 "$B/configura.log"; exit 1; }
    ninja -C "$B/obj" -j4 > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 'rror' "$B/costruisci.log"; exit 1; }
    DESTDIR="$OUT" meson install -C "$B/obj" --no-rebuild > "$B/installa.log" 2>&1 || { tail -20 "$B/installa.log"; exit 1; }
    rm -rf "$DEST/share" "$DEST/lib/pkgconfig" "$DEST/bin"
    lib_condivisa_sua fzssh-crypt 16.1.0 "-lfilezilla -lnettle -lhogweed -lgmp -largon2 -lstdc++ -lgcc_s -lm"
    lib_condivisa_sua fzssh 16.1.0 "-lfzssh-crypt -lfilezilla -lnettle -lhogweed -lgmp -largon2 -lstdc++ -lgcc_s -lm"
    lib_condivisa_sua fzssh-client 16.1.0 "-lfzssh -lfzssh-crypt -lfilezilla -lnettle -lhogweed -lgmp -lstdc++ -lgcc_s -lm"
    lib_fine
}
lib_tutte "$1"
