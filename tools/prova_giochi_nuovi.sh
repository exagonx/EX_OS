#!/bin/bash
# =============================================================================
# tools/prova_giochi_nuovi.sh - EXLander and EXSnake (voce 191, 22 December 2026)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     prova_giochi_nuovi.sh 32|64 [dir]
#
#   1. each opens from the Terminale's console, title page and menu bar;
#   2. EXLander: the demonstration lands (its line on standard output), the
#      engine answers a key held down;
#   3. EXSnake: the demonstration eats and grows, an arrow starts a game, the
#      game pauses when another window takes the keyboard;
#   4. ctrl-Q closes them, no FAULT, no PANIC.
#
# The rules and the memory (ASan, UBSan) are tried on the host; here, that the
# programs run and are seen inside EX-OS. The photos are in the directory.
# Wants dist/exos.iso or dist/exos64.iso up to date.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
B=${1:-32}; D=${2:-/tmp/exos-prove/giochi-$B}
case $B in 32) ISO=dist/exos.iso Q=qemu-system-i386 ;; 64) ISO=dist/exos64.iso Q=qemu-system-x86_64 ;; *) echo "uso: $0 32|64 [dir]" >&2; exit 2 ;; esac
mkdir -p "$D"; rm -f "$D"/*.ppm "$D"/*.png
export EXOS_ISTANZA=giocn$B EXOS_NO_FLOPPY=1 EXOS_CDROM=$ISO EXOS_QEMU=$Q EXOS_RAM=512M
[ -w /dev/kvm ] && export EXOS_QEMU_EXTRA="-enable-kvm"
SER=/tmp/exos/serial$EXOS_ISTANZA.txt
no=0; dice() { if [ "$1" = 0 ]; then echo "  [OK] $2"; else echo "  [NO] $2"; no=1; fi; }
timeout 600 python3 tools/qemu_drive.py "exwin@16" "key:alt-f1@2" \
    "/exwin/bin/exlander &@8" "key:alt-f5@3" "foto:$D/1-lander-titolo.ppm@1" "key:ret@0" "foto:$D/2-lander-volo.ppm@0" \
    "mon:sendkey up 2500@0" "foto:$D/3-lander-motore.ppm@0" "key:p@0" "foto:$D/4-lander-pausa.ppm@1" "key:ctrl-q@3" "key:alt-f1@2" \
    "/exwin/bin/exlander -dimostra > /tmp/l.txt &@75" "key:alt-f5@2" "foto:$D/5-lander-demo.ppm@1" "key:ctrl-q@3" "key:alt-f1@2" "cat /tmp/l.txt@2" \
    "/exwin/bin/exsnake &@8" "key:alt-f5@3" "foto:$D/6-snake-titolo.ppm@1" "key:down@0" "foto:$D/7-snake-gioco.ppm@0" "key:ctrl-q@3" "key:alt-f1@2" \
    "/exwin/bin/exsnake -dimostra > /tmp/s.txt &@40" "key:alt-f5@2" "foto:$D/8-snake-demo.ppm@1" "key:ctrl-q@3" "key:alt-f1@2" \
    "/exwin/bin/exsnake -bordi &@6" "key:alt-f5@3" "key:down@0" "key:alt-f1@4" "key:alt-f5@1" "foto:$D/9-snake-pausa.ppm@1" "key:ctrl-q@3" "key:alt-f1@2" \
    "ps@3" "echo FINE-GIOCHI@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" > "$D/seriale.txt"
grep -aq "^FINE-GIOCHI" "$D/seriale.txt"; dice $? "the run came to its end"
grep -aq "^exlander: livello" "$D/seriale.txt"; dice $? "EXLander's demonstration lands: $(grep -a '^exlander: livello' "$D/seriale.txt" | tail -1)"
n=$(sed -n '/^FINE-GIOCHI/q;p' "$D/seriale.txt" | awk '/> ps/ { v = 1 } v' | grep -v zombie | grep -ac "^[0-9].*\(exlander\|exsnake\)"); [ "$n" = 0 ]; dice $? "ctrl-Q closes them all"
! grep -aq "\[FAULT\]\|KERNEL PANIC\|non trovat" "$D/seriale.txt"; dice $? "no fault, no panic"
python3 - "$D" <<'PY'; dice $? "every photo differs from the one before, and shows many colours"
import glob, sys
v = None; bene = True; f = sorted(glob.glob(sys.argv[1] + '/*.ppm'))
for n in f:
    p = open(n, 'rb').read().split(maxsplit=4)[4]
    c = len({p[i:i + 3] for i in range(0, len(p), 3)})
    if p == v or c < 400: print('      ', n, 'colours', c); bene = False
    v = p
sys.exit(not (bene and len(f) == 9))
PY
# the panel in the middle of the window, at 800x600: "Pausa" is drawn in 0xFFE090
python3 - "$D" <<'PY'; dice $? "EXLander flies, burns fuel and pauses with P; EXSnake pauses when the console takes the keyboard"
import sys
def foto(n):
    d = open(sys.argv[1] + '/' + n + '.ppm', 'rb').read().split(maxsplit=4)
    w = int(d[1]); p = d[4]
    return lambda x, y: tuple(p[(y * w + x) * 3:(y * w + x) * 3 + 3])
def conta(f, x0, y0, x1, y1, c, t=12):
    return sum(all(abs(a - b) <= t for a, b in zip(f(x, y), c)) for y in range(y0, y1) for x in range(x0, x1))
g = (0xFF, 0xE0, 0x90); bene = True
for n, vuole in (('2-lander-volo', False), ('3-lander-motore', False), ('4-lander-pausa', True), ('7-snake-gioco', False), ('9-snake-pausa', True)):
    k = conta(foto(n), 180, 215, 590, 275, g)
    if (k > 100) != vuole: print('      ', n, 'yellow title', k); bene = False
# the bar of the fuel, its last pixels: full before, eaten after the engine
v = [conta(foto(n), 316, 68, 456, 77, (0x40, 0xD0, 0x88), 50) for n in ('1-lander-titolo', '4-lander-pausa')]
if not v[1] < v[0]: print('       fuel', v); bene = False
sys.exit(not bene)
PY
for f in "$D"/*.ppm; do python3 tools/ppm2png.py "$f" "${f%.ppm}.png" > /dev/null 2>&1; done
[ $no = 0 ] && echo "=== TUTTO A POSTO ($B bit, foto in $D) ===" || echo "=== NON RIUSCITA ($B bit, foto in $D) ==="
exit $no
