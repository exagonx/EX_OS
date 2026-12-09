#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/glib-exos/prova-rete.sh [32|64] - GLib's network monitor (D20c)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# prova-rete.c inside EX-OS on the sysroot's GLib (built with
# <linux/netlink.h>: tools/glib-exos/costruisci.sh after D20c), with the
# libc of that build: the default monitor must be a GNetworkMonitorNetlink
# (2.90's GNetworkMonitorSystemd is one: without systemd-networkd on D-Bus it
# runs on netlink), available with QEMU's gateway once the loop runs (FALSE
# before, by design), can_reach yes; ipcfg takes the gateway
# away: "network-changed" FALSE and 8.8.8.8 unreachable, 10.0.2.3 (on the
# card's network) still reachable; the gateway back: TRUE.
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
BIT=${1:-64}
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
TC="${EXOS_FUORI}/cross_build"
case $BIT in
    64) T=x86_64-exos; CROSS=$TC/$MACCHINA/exos-cross64; export EXOS_ARCH=x86_64 ;;
    32) T=i386-exos;   CROSS=$TC/$MACCHINA/exos-cross;   unset EXOS_ARCH ;;
    *)  echo "uso: $0 [32|64]" >&2; exit 2 ;;
esac
L="$CROSS/$T/lib"; I="$CROSS/$T/include"
LC="${RPROVA_LIBC:-$TC/costruzione-glib/exos$BIT/libc}"
[ -f "$LC/ld-exos.so" ] || { echo "manca $LC/ld-exos.so (tools/glib-exos/costruisci.sh $BIT)" >&2; exit 1; }
D="$TC/$MACCHINA/prova-rete-$BIT"; rm -rf "$D"; mkdir -p "$D"
"$CROSS/bin/$T-gcc" -O2 -o "$D/prova-rete" tools/glib-exos/prova-rete.c -I"$I/glib-2.0" -I"$I" \
    -L"$LC" -L"$L" -Wl,-rpath-link,"$L" -Wl,--dynamic-linker=/disk/ld-exos.so -lgio-2.0 -lgobject-2.0 -lglib-2.0 || exit 1
cp "$LC/ld-exos.so" "$D/"
ALTRI="$D/ld-exos.so"
python3 - "$CROSS/bin/$T-readelf" "$L" "$D" "$D/prova-rete" > "$D/librerie.txt" <<'PY' || exit 1
import os, re, shutil, subprocess, sys
readelf, sysroot, dest = sys.argv[1:4]
da_fare, visti = [sys.argv[4]], set()
while da_fare:
    f = da_fare.pop()
    for n in re.findall(r"\(NEEDED\).*\[(.*)\]", subprocess.run([readelf, "-d", f], capture_output=True, text=True).stdout):
        if n in visti or n in ("libc.so", "ld-exos.so"):
            continue
        visti.add(n); p = os.path.join(sysroot, n)
        if not os.path.exists(p):
            sys.exit("manca %s" % n)
        shutil.copy(os.path.realpath(p), os.path.join(dest, n)); da_fare.append(p)
print(" ".join(os.path.join(dest, n) for n in sorted(visti)))
PY
ALTRI="$ALTRI $(cat "$D/librerie.txt")"
uscita=$(ALTRI="$ALTRI" AMBIENTE="LD_LIBRARY_PATH=/disk" ATTESA=400 DOPO="ipcfg@3" \
         tools/exilla/esegui-in-exos.sh "$D/prova-rete")
echo "$uscita" | grep "^RETE" | tr -d '\r'
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
u=$(echo "$uscita" | tr -d '\r')
echo "=== GLib: il monitor della rete ($BIT bit) ==="
echo "$u" | grep -q "^RETE monitor .* netlink 1" && si "$(echo "$u" | grep '^RETE monitor' | cut -d' ' -f3), un GNetworkMonitorNetlink" || no "monitor: $(echo "$u" | grep '^RETE monitor')"
echo "$u" | grep -q "^RETE disponibile nel ciclo 1" && si "disponibile col gateway" || no "disponibile: $(echo "$u" | grep '^RETE disponibile nel')"
echo "$u" | grep -q "^RETE can_reach 8.8.8.8: 1" && si "can_reach 8.8.8.8 col gateway" || no "can_reach: $(echo "$u" | grep -m1 '^RETE can_reach')"
echo "$u" | grep -q "^RETE cambiata: disponibile 0" && si "senza gateway: network-changed FALSE" || no "nessun network-changed FALSE"
echo "$u" | grep -q "^RETE can_reach 8.8.8.8: 0" && si "senza gateway 8.8.8.8 non si raggiunge" || no "8.8.8.8 senza gateway: $(echo "$u" | grep '^RETE can_reach 8.8.8.8' | tail -1)"
echo "$u" | grep -q "^RETE can_reach 10.0.2.3: 1" && si "10.0.2.3 (la rete della scheda) si' " || no "10.0.2.3: $(echo "$u" | grep '^RETE can_reach 10.0.2.3')"
echo "$u" | grep -q "^RETE fine: tolto 1 rimesso 1" && si "il gateway rimesso: network-changed TRUE" || no "$(echo "$u" | grep '^RETE fine')"
f=$(echo "$u" | grep -a -m1 "FAULT\|PANIC\|CRITICAL")
[ -z "$f" ] && si "nessun FAULT, PANIC o CRITICAL" || no "$f"
echo "=== $ok riusciti, $no no ==="
[ $no = 0 ]
