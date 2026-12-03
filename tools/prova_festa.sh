#!/bin/bash
# =============================================================================
# tools/prova_festa.sh - the end of a won game in the three card games and
# EXCell (voce 147, 2 December 2026)
#
#   1. EXKlondike -festa, EXSpider -festa, EXCell -festa: the deal is solved
#      at once and the celebration plays, slowed 5 times (EXGIOCO_FESTA_MS):
#      a picture every ~3.6 s.
#      Each must show the cards moving (pictures differ from each other) and
#      cards spread over the table (white of the card faces far from where
#      the foundations are), then stop (the last two pictures equal: the
#      "Hai vinto" dialog waits);
#   2. EXCell -partita 1: the window with eight columns of face-up cards;
#   3. no [FAULT] on the serial line.
#
#     tools/prova_festa.sh [32|64]      (32 by default)
#
# Wants: dist/exos.iso or dist/exos64.iso up to date. The pictures stay in
# /tmp/exos-prove/festa-<bit>: they are the thing to look at.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/festa-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }

export EXOS_ISTANZA=festa$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM=$CD EXOS_RAM=512M
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_QEMU_EXTRA="$KVM"
SER=/tmp/exos/serialfesta$BIT.txt; rm -f "$SER"
N_FOTO=16

esito=0
ok() { echo "  [OK]  $1"; }
no() { echo "  [NO]  $1"; esito=1; }

apri() { printf '%s\n' "key:alt-f1@2" "/exwin/bin/$1 &@1" "key:alt-f5@1"; }
{
    # slow motion: a screenshot through QEMU costs ~3 s, a celebration ~7
    echo "export EXGIOCO_FESTA_MS=200@1"
    echo "exwin@16"
    for g in exklondike exspider excell; do
        apri "$g -festa"
        for i in $(seq 1 $N_FOTO); do echo "foto:$D/$g-$i.ppm@0.8"; done
        echo "key:esc@2"; echo "key:ctrl-q@3"
    done
    apri "excell -partita 1"; echo "foto:$D/partita1.ppm@8"; echo "key:ctrl-q@3"
} > "$D/args.txt"
mapfile -t A < "$D/args.txt"
timeout 1500 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1

# pixels that differ between two pictures, on the whole screen
diverse() {
    python3 - "$1" "$2" <<'FINEPY'
import sys
a, b = open(sys.argv[1], "rb").read().split(b"\n", 3), open(sys.argv[2], "rb").read().split(b"\n", 3)
pa, pb = a[3], b[3]
print(sum(1 for i in range(0, min(len(pa), len(pb)), 3) if pa[i:i + 3] != pb[i:i + 3]))
FINEPY
}
# white of card faces in the lower half of the screen (the foundations are
# at the top of every game's window)
bianco_sotto() {
    python3 - "$1" <<'FINEPY'
import sys
d = open(sys.argv[1], "rb").read().split(b"\n", 3)
w, h = map(int, d[1].split()); px = d[3]
print(sum(1 for y in range(h // 2, h) for x in range(w)
          if px[(y * w + x) * 3] > 245 and px[(y * w + x) * 3 + 1] > 245 and px[(y * w + x) * 3 + 2] > 245))
FINEPY
}

for g in exklondike exspider excell; do
    echo "=== $g -festa ==="
    if [ ! -f "$D/$g-$N_FOTO.ppm" ]; then no "$g: mancano le fotografie"; continue; fi
    mosse=0; sparse=0
    for i in $(seq 2 $N_FOTO); do
        n=$(diverse "$D/$g-$((i - 1)).ppm" "$D/$g-$i.ppm")
        [ "$n" -gt 3000 ] && mosse=$((mosse + 1))
        b=$(bianco_sotto "$D/$g-$i.ppm")
        [ "$b" -gt "$sparse" ] && sparse=$b
    done
    [ $mosse -ge 2 ] && ok "le carte si muovono ($mosse fotografie su $((N_FOTO - 1)) cambiate)" ||
        no "le carte non si muovono ($mosse cambiate)"
    [ $sparse -gt 4000 ] && ok "carte sparse sul tavolo (fino a $sparse pixel bianchi nella meta' bassa)" ||
        no "nessuna carta sparsa sul tavolo ($sparse)"
    n=$(diverse "$D/$g-$((N_FOTO - 1)).ppm" "$D/$g-$N_FOTO.ppm")
    [ "$n" -lt 500 ] && ok "finita (le ultime due fotografie uguali)" || no "non si ferma ($n pixel cambiati alla fine)"
done

echo "=== excell -partita 1 ==="
if [ -f "$D/partita1.ppm" ]; then
    b=$(bianco_sotto "$D/partita1.ppm")
    [ "$b" -gt 20000 ] && ok "otto colonne di carte scoperte ($b pixel bianchi)" || no "le colonne non ci sono ($b)"
else
    no "manca la fotografia"
fi

echo "=== la seriale ==="
grep -a "\[FAULT\]" "$SER" > /dev/null 2>&1 && no "un [FAULT] sulla seriale (vedi $SER)" || ok "nessun [FAULT]"

echo
[ $esito = 0 ] && echo "=== TUTTO A POSTO ($BIT bit) ===" || echo "=== QUALCOSA NON VA ($BIT bit): $D ==="
exit $esito
