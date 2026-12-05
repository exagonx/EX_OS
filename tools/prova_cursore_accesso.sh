#!/bin/bash
# =============================================================================
# tools/prova_cursore_accesso.sh - the text cursor of the login window
# (exwin.so 0.043, wserver 0.028)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/prova_cursore_accesso.sh [dir]                 64 bit
#     EXOS_ARCH=i386 tools/prova_cursore_accesso.sh [dir]  32 bit
#
# The user, 5 December 2026: "nel login scrive ma non mostra il cursore",
# "il cursore si vede dopo che scrivi il primo carattere". The caret was one
# pixel glued to the focus ring: in the empty name box the two were one line.
#
# Starts from an installed disk with a user (ACCESSO_DISCO, by default the
# one tools/libreoffice-exos/prova-cursore.sh leaves), puts on it the
# exwin.so and wserver just built, boots with the logo to the login window
# and takes bursts of 12 photos 0.13 s apart:
#   1. the empty name box: the caret blinks there;
#   2. after "mario": it still blinks;
#   3. after Tab: it blinks in the password box, and no longer in the name.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
ARCH="${EXOS_ARCH:-x86_64}"
[ -n "${EXOS_FUORI:-}" ] || EXOS_FUORI="$HOME/ex_os"
if [ "$ARCH" = x86_64 ]; then
    Q=qemu-system-x86_64; EXTRA="-cpu qemu64"; B=$EXOS_FUORI/build-64; BIT=64
else
    Q=qemu-system-i386;   EXTRA="";            B=$EXOS_FUORI/build;    BIT=32
fi
DISCO="${ACCESSO_DISCO:-$EXOS_FUORI/prove/cursore-prima-$BIT/hd.img}"
D="${1:-/tmp/exos-prove/accesso-cursore-$ARCH}"
[ -f "$DISCO" ] || { echo "manca $DISCO (un disco installato con l'utente mario)" >&2; exit 1; }
[ -w /dev/kvm ] && EXTRA="$EXTRA -enable-kvm"
rm -rf "$D"; mkdir -p "$D/foto"
IMG="$D/hd.img"
cp --sparse=always "$DISCO" "$IMG" || exit 1

ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }

# the first partition starts at sector 2048 (tools/mkhd.sh)
P="$IMG?offset=1048576"
for coppia in "$B/exwin/lib/exwin.so=/exwin/lib/exwin.so" "$B/iso-exos/exwin/bin/wserver=/exwin/bin/wserver"; do
    da=${coppia%%=*}; a=${coppia#*=}
    [ "$BIT" = 32 ] && [ "$a" = /exwin/bin/wserver ] && da=$B/exwin/bin/wserver
    [ -f "$da" ] || { echo "manca $da: prima make netinst / netinst64" >&2; exit 1; }
    /sbin/debugfs -w -R "rm $a" "$P" > /dev/null 2>&1
    printf 'write %s %s\nsif %s mode 0100755\n' "$da" "$a" "$a" | /sbin/debugfs -w -f - "$P" > "$D/metti.log" 2>&1
    /sbin/debugfs -R "stat $a" "$P" 2>/dev/null | grep -q "Size: $(stat -c %s "$da")" ||
        { echo "$a non scritto sul disco ($D/metti.log)" >&2; exit 1; }
    echo "  messo $a ($(stat -c %s "$da") byte)"
done
# LibreOffice's socket from an earlier run, if the disk had one
for t in $(/sbin/debugfs -R "ls /tmp" "$P" 2>/dev/null | tr ' ' '\n' | grep '^OSL_PIPE_'); do
    /sbin/debugfs -w -R "rm /tmp/$t" "$P" > /dev/null 2>&1
done

IST=ac$ARCH
F=/tmp/exos/foto-$IST; rm -rf "$F"; mkdir -p "$F"
EXOS_LOGO=1 EXOS_QEMU=$Q EXOS_ISTANZA=$IST EXOS_NO_FLOPPY=1 EXOS_RAM=1024M EXOS_MARCA="LOGO: acceso" \
EXOS_QEMU_EXTRA="$EXTRA -drive file=$IMG,format=raw,if=ide -nic none" \
    timeout 600 python3 tools/qemu_drive.py "aspetta:la finestra dell'accesso@120" "foto:$F/a0.ppm@3" \
    "raffica:$F/v|12|0.13@1" "mario@n1" "raffica:$F/s|12|0.13@1" "key:tab@1" "raffica:$F/p|12|0.13@1" \
    > "$D/qemu.log" 2>&1
for f in "$F"/a0.ppm "$F"/v000.ppm "$F"/s000.ppm "$F"/p000.ppm; do
    python3 tools/ppm2png.py "$f" "$D/foto/$(basename "${f%.ppm}").png" > /dev/null 2>&1
done

# the boxes: the two white rows of the card, found in the photo (the card is
# centred, its place depends on the screen and on the logo)
R=$(python3 - "$F" <<'PY'
import sys
F = sys.argv[1]
def leggi(n):
    d = open(n, 'rb').read().split(maxsplit=4)
    return int(d[1]), int(d[2]), d[4]
def px(a, w, x, y):
    i = 3 * (y * w + x)
    return a[i:i + 3]
w, h, a = leggi(F + "/a0.ppm")
# a box: a run of >= 150 white pixels on a row; the boxes are the first two
# groups of such rows from the top
righe = []
for y in range(h):
    run = best = 0; x0 = bx = 0
    for x in range(w):
        if px(a, w, x, y) == b'\xff\xff\xff':
            if run == 0: x0 = x
            run += 1
            if run > best: best, bx = run, x0
        else:
            run = 0
    if best >= 150:
        righe.append((y, bx, bx + best))
gruppi = []
for y, x0, x1 in righe:
    if gruppi and y - gruppi[-1][1] <= 2:
        gruppi[-1][1] = y
    else:
        gruppi.append([y, y, x0, x1])
# the light edges of the card's relief are white rows too: a box is taller
gruppi = [g for g in gruppi if g[1] - g[0] >= 10]
if len(gruppi) < 2:
    print("0"); sys.exit()
def cambi(serie, g):
    y0, y1, x0, x1 = g
    _, _, p = leggi(F + "/%s000.ppm" % serie)
    n = 0
    for i in range(1, 12):
        _, _, q = leggi(F + "/%s%03d.ppm" % (serie, i))
        if any(px(p, w, x, y) != px(q, w, x, y)
               for y in range(y0 - 3, y1 + 4) for x in range(x0 - 3, x1 + 4)):
            n += 1
    return n
n1, n2 = gruppi[0], gruppi[1]
print(cambi("v", n1), cambi("s", n1), cambi("p", n2), cambi("p", n1))
PY
)
set -- $R
[ "${1:-0}" -gt 0 ] && si "1. casella vuota: il cursore lampeggia ($1 foto su 11 diverse, $D/foto/v000.png)" \
    || no "1. casella vuota: nessun cursore che lampeggia ($D/foto/v000.png)"
[ "${2:-0}" -gt 0 ] && si "2. dopo \"mario\" il cursore lampeggia ($2 su 11, $D/foto/s000.png)" \
    || no "2. dopo \"mario\" niente lampeggio ($D/foto/s000.png)"
[ "${3:-0}" -gt 0 ] && [ "${4:-1}" = 0 ] && si "3. dopo Tab lampeggia nella password ($3 su 11) e non piu' nel nome" \
    || no "3. dopo Tab: password ${3:-?} cambi, nome ${4:-?} ($D/foto/p000.png)"
grep -a "\[FAULT\]\|KERNEL PANIC" /tmp/exos/serial$IST.txt > /dev/null 2>&1 && no "un [FAULT] sulla seriale"
echo "=== $ok riusciti, $no no ($ARCH) ==="
[ $no = 0 ]
