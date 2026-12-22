#!/bin/bash
# =============================================================================
# tools/vsftpd-exos/costruisci.sh — the FTP server of EX-OS (voce 189)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/vsftpd-exos/costruisci.sh [32|64]     both by default
#
# vsftpd 3.0.5, FTP and FTPS (explicit TLS, OpenSSL 4 of the sysroot, shared),
# laid out as on EX-OS:
#     /exos/bin/vsftpd          the server
#     /exos/bin/vsftpd-svc      the service: -install -remove -avvia -ferma
#                               -stato (tools/vsftpd-exos/vsftpd-svc.c)
#     /exos/vsftpd/             vsftpd.conf as -install writes it, the
#                               upstream README, LICENSE, the manual pages
#
# The archive: vsftpd-3.0.5.tar.gz and its .asc from
# https://security.appspot.com/downloads/ (the author's site), signed by
# Chris Evans, key 67A2AB4F41F9972C21F6BF667B89011BCAE1CFEA; sha256
# 26b602ae454b0ba6d99ef44a09b6b9e0dfa7f67228106736df1f278c70bc91d3.
#
# ! NO PATCH TO vsftpd: EX-OS gives it what it asks for. It builds through
# its generic Unix branch (sysdeputil.c: getspnam, crypt, getusershell,
# utmpx), and those came into the libc for it: lib/libc_crypt.c checks a
# password against /boot/ombra as login does. Until the sysroots are rebuilt
# the libc is today's, compiled here (lib_libc_di_oggi).
# ! builddefs.h: no PAM (EX-OS has none, the shadow branch is the check),
# SSL on, no tcp_wrappers. -std=gnu17: ssl.c declares
# `static void setup_bio_callbacks();` and calls it with an argument, which
# C23 (GCC 15's default) refuses.
# ! The Linux-only parts stay out by themselves: the seccomp sandbox, the
# clone() isolation (isolate=, isolate_network=), capabilities, sendfile():
# their #ifdefs look for __linux__, which the EX-OS compiler does not define.
# =============================================================================
NOME=vsftpd
VER=3.0.5
. "$(dirname "$0")/../librerie-exos/comune.sh"
ARCHIVIO=$TP/vsftpd/vsftpd-$VER.tar.gz

costruisci() {
    local D
    lib_per "$1"
    lib_sorgente
    lib_libc_di_oggi
    sed -i -e 's/^#define VSF_BUILD_PAM/#undef VSF_BUILD_PAM/' \
           -e 's/^#undef VSF_BUILD_SSL/#define VSF_BUILD_SSL/' "$SRC/builddefs.h"
    grep -q '^#define VSF_BUILD_SSL' "$SRC/builddefs.h" || { echo "builddefs.h cambiato"; exit 1; }
    make -C "$SRC" -j3 CC="$CC" \
        CFLAGS="$CFLAGS -std=gnu17 -Wall -W -Wshadow -Wformat-security -I$B/libc/include" \
        LINK="" LDFLAGS="-L$B/libc" LIBS="-lssl -lcrypto" \
        > "$B/costruisci.log" 2>&1 || { grep -m10 -B2 -A5 ' error\|Error ' "$B/costruisci.log"; exit 1; }
    D=$DEST
    mkdir -p "$D/bin" "$D/vsftpd/man"
    cp -p "$SRC/vsftpd" "$D/bin/vsftpd"
    $STRIP "$D/bin/vsftpd"
    $CC $CFLAGS -Wall -I"$B/libc/include" -o "$D/bin/vsftpd-svc" "$R/tools/vsftpd-exos/vsftpd-svc.c" \
        -L"$B/libc" -lcrypto > "$B/vsftpd-svc.log" 2>&1 || { cat "$B/vsftpd-svc.log"; exit 1; }
    $STRIP "$D/bin/vsftpd-svc"
    cp -p "$R/tools/vsftpd-exos/vsftpd.conf" "$D/vsftpd/vsftpd.conf"
    cp -p "$SRC/README" "$SRC/LICENSE" "$SRC/COPYING" "$SRC/Changelog" "$D/vsftpd/"
    cp -p "$SRC/vsftpd.8" "$SRC/vsftpd.conf.5" "$D/vsftpd/man/"
    mkdir -p "$D/src/vsftpd"
    cp -p "$ARCHIVIO" "$ARCHIVIO".asc "$D/src/vsftpd/"
    cp -rp "$R/tools/vsftpd-exos/." "$D/src/vsftpd/"
    rmdir "$D/lib" "$D/include" 2>/dev/null || true
    echo "    $(du -sh "$D" | cut -f1)  $(ls "$D/bin" | tr '\n' ' ')"
}
lib_tutte "$1"
