#!/bin/bash
# =============================================================================
# tools/mariadb-connector-c-exos/intestazioni.sh - only the headers (voce 195)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# exdb.so (the grid's data sources) opens libmariadb.so.3 with dlopen when a
# program asks for a mariadb:// source: to compile it <mysql.h> is enough.
# From a bare clone the port (costruisci.sh, here) cannot be built yet, and
# the system's CD stopped for want of a header. This takes the headers from
# the official archive, the same the port is built from (its signature was
# verified then, the checksum is pinned here), into
# cross_build/intestazioni/mysql. The port's own, when there, come first.
# =============================================================================
set -u
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
VER=3.4.11
SOMMA=521c0712e9291fa96558df9e2ff431376a3a79329f13751896b694cae12765b4
CB="${EXOS_FUORI:?}/cross_build"
A="$CB/terze-parti/mariadb-connector-c/mariadb-connector-c-$VER-src.tar.gz"
D="$CB/intestazioni/mysql"
no() { echo "intestazioni: $*" >&2; exit 1; }
giusta() { [ -f "$1" ] && echo "$SOMMA  $1" | sha256sum -c --status; }

[ -f "$D/mysql.h" ] && [ -f "$D/mariadb_version.h" ] && { echo "= $D: ci sono gia'"; exit 0; }
mkdir -p "$(dirname "$A")" "$D.parte" || exit 1
if ! giusta "$A"; then
    U="https://archive.mariadb.org/connector-c-$VER/mariadb-connector-c-$VER-src.tar.gz"
    echo "  scarico $U"
    curl -fL --retry 3 --connect-timeout 20 -sS -o "$A.parte" "$U" || no "$U non si scarica"
    giusta "$A.parte" || no "$A.parte: la somma di controllo non torna, non lo uso"
    mv "$A.parte" "$A" || exit 1
fi
P="mariadb-connector-c-$VER-src/include"
for f in errmsg ma_list ma_pvio ma_tls mariadb_com mariadb_ctype mariadb_dyncol mariadb_rpl \
         mariadb_stmt mysql mysqld_error; do
    tar xzOf "$A" "$P/$f.h" > "$D.parte/$f.h" || no "$f.h non e' nell'archivio"
done
# what cmake would have written: the values of the port's own copy
tar xzOf "$A" "$P/mariadb_version.h.in" | sed \
    -e 's|@PROTOCOL_VERSION@|10|; s|@MARIADB_CLIENT_VERSION@|10.8.8|; s|@MARIADB_BASE_VERSION@|mariadb-10.8|' \
    -e 's|@MARIADB_VERSION_ID@|100808|; s|@MARIADB_PORT@|3306|; s|@MARIADB_UNIX_ADDR@|/tmp/mysql.sock|' \
    -e "s|@CPACK_PACKAGE_VERSION@|$VER|; s|@MARIADB_PACKAGE_VERSION_ID@|30411|; s|@CMAKE_SYSTEM_NAME@|Linux|" \
    -e 's|@CMAKE_SYSTEM_PROCESSOR@|i386|; s|@CMAKE_INSTALL_PREFIX@/@INSTALL_PLUGINDIR@|/exos/lib/mariadb/plugin|' \
    -e 's|@default_charset@||; s|@CC_SOURCE_REVISION@||' > "$D.parte/mariadb_version.h"
grep -q '@[A-Za-z_]*@' "$D.parte/mariadb_version.h" && no "mariadb_version.h: resta un valore da scrivere"
mkdir -p "$D" && mv "$D.parte"/*.h "$D/" && rmdir "$D.parte" || exit 1
echo "[OK] $D: $(ls "$D" | wc -l) intestazioni di MariaDB Connector/C $VER"
