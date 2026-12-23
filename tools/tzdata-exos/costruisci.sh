#!/bin/bash
# =============================================================================
# tools/tzdata-exos/costruisci.sh - the time zones of the world for EX-OS,
# 32 and 64 bit (listabug L8, 23 December 2026)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/tzdata-exos/costruisci.sh [32|64]     both by default
#
# tzdata, IANA's (public domain): every zone and its history since 1970 and
# before, as TZif files in exos/share/zoneinfo, where lib/libc_tempo.c looks
# for TZ=Europe/Rome. The same files at 32 and 64 bit. zic, which makes
# them, is built here for this machine from the tzcode of the same release:
# data newer than the host's zic may use what that one does not know.
# "-b slim": the rule at the end instead of its dates one by one up to 2037.
#
# The archives: https://data.iana.org/time-zones/releases/, fetched if they
# are not there and checked against the sums below. 2026f of 28 October
# 2026: GPG signatures good, Paul Eggert,
# 7E3792A9D8ACF7D633BC1588ED97E90E62AA7E34, kept next to them.
# A NEW RELEASE: check its signatures, then VER and the two sums.
# =============================================================================
NOME=tzdata
VER=2026f
DATI_SHA=01b4a91cec5167ed48c11e8ab78f2048cead78ce94b0cafcad0ae8c5a3044d3d
CODICE_SHA=5a18da01393679ef2559214dc687563f7f3d05691f6f58b7fbc0166f3e796cd6
set -e
cd "$(dirname "$0")/../.."
[ -n "${EXOS_FUORI:-}" ] || . tools/fuori.sh
TC=$EXOS_FUORI/cross_build; TP=$TC/terze-parti/tzdata; B=$TC/costruzione-tzdata
mkdir -p "$TP"
prendi() {      # NAME SUM
    local a=$TP/$1$VER.tar.gz f
    for f in "$a" "$a.asc"; do
        [ -s "$f" ] && continue
        curl -sSfL -o "$f.parte" "https://data.iana.org/time-zones/releases/$(basename "$f")" && mv "$f.parte" "$f" ||
            { rm -f "$f.parte"; echo "! non scarico $(basename "$f")"; echo "    rimedio: metterlo a mano in $TP"; exit 1; }
    done
    echo "$2  $a" | sha256sum -c --quiet || { echo "! $a: sha256 diverso dalla release"; exit 1; }
}
prendi tzdata $DATI_SHA
prendi tzcode $CODICE_SHA
rm -rf "$B"; mkdir -p "$B/src"
tar xzf "$TP/tzcode$VER.tar.gz" -C "$B/src"; tar xzf "$TP/tzdata$VER.tar.gz" -C "$B/src"
make -C "$B/src" zic > "$B/zic.log" 2>&1 || { tail -5 "$B/zic.log"; echo "! zic non compila ($B/zic.log)"; exit 1; }
(cd "$B/src" && ./zic -b slim -d "$B/zoneinfo" africa antarctica asia australasia europe northamerica southamerica \
    etcetera factory backward)
cp -p "$B/src/"{zone1970.tab,zone.tab,iso3166.tab,version} "$B/zoneinfo/"
[ "$(TZDIR="$B/zoneinfo" TZ=Europe/Rome date -d @1782000000 +%H%Z)" = 02CEST ] || { echo "! Europe/Rome non torna"; exit 1; }

case "${1:-}" in 32) L=32 ;; 64) L=64 ;; "") L="32 64" ;; *) echo "uso: $0 [32|64]" >&2; exit 2 ;; esac
for BIT in $L; do
    E=$TC/tzdata-exos$BIT/exos
    rm -rf "$TC/tzdata-exos$BIT"; mkdir -p "$E/share" "$E/src/tzdata"
    cp -r "$B/zoneinfo" "$E/share/"
    cp -p "$TP/"tz{data,code}$VER.tar.gz "$TP/"tz{data,code}$VER.tar.gz.asc "$B/src/LICENSE" tools/tzdata-exos/costruisci.sh "$E/src/tzdata/"
    echo "tzdata $VER, $BIT bit: $(find "$E/share/zoneinfo" -type f | wc -l) file in $E/share/zoneinfo"
done
