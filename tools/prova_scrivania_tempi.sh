#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_scrivania_tempi.sh [32|64] - how long the desktop takes to answer
# a click (voce 108, domanda D11)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The user, 21 November 2026: "quando faccio un click su una icona del
# desktop o il doppio click e' lentissimo"; 3 December: "sembra che il
# problema sia stato risolto ... ma se puoi controllare e' meglio". So:
# measured, from the CD (800x600), with a disk holding $HOME/desktop:
#   1. one click on nota.txt: how long until the icon shows it is chosen;
#   2. a double click on Editor (a .lnk): until the editor's window is up;
#   3. a double click on the drive "disk": until the file manager's window.
# The clicks and 40 screen photos go in ONE burst of monitor commands, 0.1 s
# apart (qemu_drive's drain costs 2 s and would hide everything under it):
# photo i is taken about 0.4 + 0.1*i s after the first press. A window is
# "up" when the active title bar's colour shows (as tools/prova_desktop.sh).
# Fails when an answer takes more than SOGLIA seconds (default 1.5).
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
SOGLIA=${SOGLIA:-1.5}
D=/tmp/exos-prove/scrivania-tempi-$BIT
rm -rf "$D"; mkdir -p "$D"
IMG="$D/hd.img"; OFF="$IMG?offset=1048576"
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"

# the disk: an ext2 made by EX-OS, the desktop folder written with debugfs
qemu-img create -f raw "$IMG" 32M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=63488, type=83, bootable\n' | /sbin/sfdisk "$IMG" > /dev/null 2>&1
EXOS_ISTANZA=st$BIT timeout 300 python3 tools/qemu_drive.py "mkfs -t ext2 -L prova hd0p1@4" "si@40" > "$D/0.log" 2>&1
printf 'una nota\n' > "$D/nota.txt"
printf '# collegamento\npercorso = /exwin/bin/exeditor\nnome = Editor\n' > "$D/editor.lnk"
for c in "mkdir casa" "mkdir casa/desktop" "write $D/nota.txt casa/desktop/nota.txt" \
         "write $D/editor.lnk casa/desktop/editor.lnk"; do
    /sbin/debugfs -w -R "$c" "$OFF" > /dev/null 2>&1
done
/sbin/debugfs -R "ls /casa/desktop" "$OFF" 2>/dev/null | grep -q editor.lnk || { echo "il disco di prova non si prepara ($D/0.log)" >&2; exit 1; }

# giro NAME CAPTION CLICKS(1|2)
giro() {
    local b="mouse_button 1;mouse_button 0" s="" i
    [ "$3" = 2 ] && b="$b;mouse_button 1;mouse_button 0"
    for i in $(seq -w 0 39); do s="$s;screendump $D/$1-$i.ppm"; done
    EXOS_ISTANZA=st$BIT timeout 400 python3 tools/qemu_drive.py \
        "mount hd0p1 /disk@6" "export HOME=/disk/casa@1" "exwin@14" "key:alt-f5@4" \
        "punta:$2@2" "foto:$D/$1-prima.ppm@2" "mon:$b$s@4" > "$D/$1.log" 2>&1
}
giro scelta nota.txt 1
giro editor Editor 2
giro disco disk 2

ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
# quando NAME MODE: the seconds until the answer shows, or "mai"
#   cambia: the first photo different from "prima" outside the taskbar
#   finestra: the first photo with the active title bar's colour
quando() {
    python3 - "$D" "$1" "$2" <<'PY'
import os, sys
D, nome, modo = sys.argv[1:4]
def leggi(n):
    d = open(n, "rb").read().split(b"\n", 3)
    w, h = map(int, d[1].split())
    return w, h, d[3]
if not os.path.exists("%s/%s-prima.ppm" % (D, nome)):
    print("mai"); sys.exit()
w, h, p = leggi("%s/%s-prima.ppm" % (D, nome))
fine = (h - 30) * w * 3          # the taskbar's clock may tick
for i in range(40):
    f = "%s/%s-%02d.ppm" % (D, nome, i)
    if not os.path.exists(f):
        continue
    _, _, q = leggi(f)
    if modo == "cambia":
        trovato = q[:fine] != p[:fine]
    else:
        trovato = any(q[k] == 49 and q[k + 1] == 77 and q[k + 2] == 139 for k in range(0, fine, 3 * 7))
    if trovato:
        print("%.1f" % (0.4 + 0.1 * i)); sys.exit()
print("mai")
PY
}
entro() { [ "$1" != mai ] && python3 -c "import sys; sys.exit(0 if float('$1') <= float('$SOGLIA') else 1)"; }
echo "=== I tempi della scrivania ($BIT bit, soglia $SOGLIA s) ==="
t=$(quando scelta cambia)
entro "$t" && si "un clic su nota.txt: l'icona si accende in ${t} s" || no "un clic su nota.txt: ${t} s"
t=$(quando editor finestra)
entro "$t" && si "doppio clic su Editor: la finestra dell'editor in ${t} s" || no "doppio clic su Editor: ${t} s"
t=$(quando disco finestra)
entro "$t" && si "doppio clic sull'unita' disk: il file manager in ${t} s" || no "doppio clic sull'unita' disk: ${t} s"
grep -a "\[FAULT\]\|KERNEL PANIC" /tmp/exos/serialst$BIT.txt > /dev/null 2>&1 && no "un [FAULT] sulla seriale"
for f in "$D"/*-prima.ppm; do python3 tools/ppm2png.py "$f" "${f%.ppm}.png" > /dev/null 2>&1; done
echo "=== $ok riusciti, $no no ($BIT bit; le foto in $D) ==="
[ $no = 0 ]
