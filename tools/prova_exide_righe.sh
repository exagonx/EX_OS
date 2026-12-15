#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_exide_righe.sh [32|64] - line numbers and "Riga, Col" in
# exide's editor (voce 176, exide 0.032, exwin.so 0.046)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The user, 14 December 2026: "non ci sono i numeri di riga e le colonne nel
# editor del codice di ex-ide". A project made on the host (sources of 12
# lines); exide opens it, Strumenti > Files, Enter opens the first file
# (finestra.dis), Ctrl+O opens uno.c in a second tab.
# Down, Down, End: the status line must say "Riga 3, Col 11" (line 3 is
# "int terza;"), the strip must show the numbers 1..12 left of the text.
# Read on the screen photos with tools/trova_testo.py. Photos and logs in
# /tmp/exos-prove/exide-righe-<bit>/.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/exide-righe-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
SFDISK=$(command -v sfdisk || echo /usr/sbin/sfdisk)
DEBUGFS=$(command -v debugfs || echo /usr/sbin/debugfs)
IMG="$D/hd.img"
OFF="$IMG?offset=1048576"
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=iderighe$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=128M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialiderighe$BIT.txt

qemu-img create -f raw "$IMG" 32M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=63488, type=83, bootable\n' \
    | "$SFDISK" "$IMG" > /dev/null 2>&1
timeout 300 python3 tools/qemu_drive.py "mkfs -t ext2 -L prova hd0p1@4" "si@40" > "$D/0.log" 2>&1
printf 'f 300 200 Prova\n' > "$D/finestra.dis"
for f in uno due; do
    { echo "int a1;"; echo "int b2;"; echo "int terza;"
      for i in $(seq 4 12); do echo "int riga$i;"; done; } > "$D/$f.c"
done
for c in "mkdir pr" "mkdir pr/src" "write $D/finestra.dis pr/src/finestra.dis" \
         "write $D/uno.c pr/src/uno.c" "write $D/due.c pr/src/due.c"; do
    "$DEBUGFS" -w -R "$c" "$OFF" > /dev/null 2>&1
done

rm -f "$SER"
timeout 500 python3 tools/qemu_drive.py "mount hd0p1 /disk@6" "exwin@14" "key:alt-f1@2" \
    "/exwin/bin/exide /disk/pr &@12" "key:alt-f5@4" "key:f10@2" "key:right@1" "key:right@1" \
    "key:down@1" "key:down@1" "key:down@1" "key:down@1" "key:ret@4" "key:ret@4" \
    "key:ctrl-o@4" $(for i in $(seq 1 40); do echo "key:backspace@0"; done) \
    "/disk/pr/src/uno.c@5" \
    "foto:$D/1-aperto.ppm@1" "key:down@1" "key:down@1" "key:end@2" \
    "foto:$D/2-riga3.ppm@1" "key:alt-f1@2" > "$D/1.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
echo "=== exide, numeri di riga ($BIT bit) ==="
python3 -I - "$D" "$PWD/tools" <<'PY'
import sys
d, tools = sys.argv[1], sys.argv[2]
sys.path.insert(0, tools)
import trova_testo
def dove(foto, testo):
    try: w, h, px = trova_testo.leggi_ppm(d + "/" + foto)
    except OSError: return []
    return trova_testo.trova(w, h, px, testo, tutti=True)
esito = 0
def giudica(vero, testo):
    global esito
    print("  [%s]  %s" % ("OK" if vero else "NO", testo))
    if not vero: esito = 1
giudica(bool(dove("1-aperto.ppm", "Riga 1, Col 1")), "aperto: Riga 1, Col 1")
giudica(bool(dove("2-riga3.ppm", "Riga 3, Col 11")), "Giu', Giu', Fine: Riga 3, Col 11")
# the numbers: "12" left of "int riga12;" on the same row
t = dove("2-riga3.ppm", "riga12")   # "int" and ";" are coloured apart
n = dove("2-riga3.ppm", "12")
giudica(bool(t) and any(abs(y - t[0][1]) <= 1 and x < t[0][0] for x, y in n),
        "il numero 12 a sinistra della riga 12")
a1 = dove("2-riga3.ppm", "a1")
giudica(bool(a1) and any(abs(y - a1[0][1]) <= 1 and x < a1[0][0] for x, y in dove("2-riga3.ppm", "1")),
        "il numero 1 a sinistra della riga 1")
print("=== %s (foto in %s) ===" % ("TUTTO A POSTO" if esito == 0 else "QUALCOSA NON VA", d))
sys.exit(esito)
PY
r=$?
grep -aq "PANIC\|\[FAULT\]" "$D/seriale.txt" && { echo "  [NO]  PANIC o FAULT in $D/seriale.txt"; r=1; }
exit $r
