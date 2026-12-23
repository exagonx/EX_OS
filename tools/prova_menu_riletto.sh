#!/bin/bash
# =============================================================================
# tools/prova_menu_riletto.sh 32|64 - the Start menu follows its file (pm 0.041)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     EXOS_ISO=other.iso  another CD
#
# A program installed with the desktop open was not in the menu until the next
# login. Here: the desktop on, the menu opened; the file is replaced from the
# console, as netupdate does (a new file and a rename); the menu opened again
# has one group more; then a file that does not read leaves the menu there was.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=${1:-}; case "$BIT" in 32|64) ;; *) echo "uso: $0 32|64" >&2; exit 2 ;; esac
D=/tmp/exos-prove/menu-riletto-$BIT; rm -rf "$D"; mkdir -p "$D/a" /tmp/exos
if [ $BIT = 64 ]; then ISO=${EXOS_ISO:-$PWD/dist/exos64.iso}; export EXOS_QEMU=qemu-system-x86_64
else ISO=${EXOS_ISO:-$PWD/dist/exos.iso}; fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
voce() { printf '  <submenu=%s>\n    <program>\n      <programname=%s>\n      <programpath=/exwin/bin/orologio>\n    </program>\n  </submenu>\n' "$1" "$2"; }
{ echo "<mainmenu>"; voce Uno Prima; echo "</mainmenu>"; } > "$D/a/m.cfg"
{ echo "<mainmenu>"; voce Uno Prima; voce Due Seconda; voce Tre Terza; echo "</mainmenu>"; } > "$D/a/n.cfg"
{ echo "<mainmenu>"; voce Uno Prima; echo "  <submenu=Rotto>"; echo "<che>"; } > "$D/a/r.cfg"
grep -q '^<mainmenu>' exwin/lib/applicazioni.cfg || echo "! applicazioni.cfg non ha piu' <mainmenu>: guardare i file di questa prova"
/usr/sbin/mke2fs -q -t ext2 -b 1024 -d "$D/a" "$D/hd.img" 4M || exit 1
export EXOS_ISTANZA=mr$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$ISO" EXOS_RAM=1024M
export EXOS_QEMU_EXTRA="-enable-kvm -nic none -drive file=$D/hd.img,format=raw,if=ide,index=0"
giro() { echo "key:alt-f5@2"; echo "key:ctrl-esc@2"; echo "foto:$D/$1.ppm@1"; echo "key:ctrl-esc@1"; echo "key:alt-f1@1"; }
{ echo "mount hd0 /disk@~6"; echo "export EXWIN_MENU=/disk/m.cfg@1"; echo "exwin@12"
  giro 1; echo "mv /disk/n.cfg /disk/m.cfg@~5"; giro 2; giro 3; echo "mv /disk/r.cfg /disk/m.cfg@~5"; giro 4; } > "$D/passi.txt"
mapfile -t A < "$D/passi.txt"
timeout 200 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < /tmp/exos/serialmr$BIT.txt | sed 's/\x1b\[[0-9;]*[A-Za-z]//g' > "$D/seriale.txt"
python3 -I - "$D" <<'PY'
import re, sys
d = sys.argv[1]; no = 0
def alto(n):    # the menu's height: rows of column 215 that are not the closed desktop's colour, from the bar up
    b = open("%s/%d.ppm" % (d, n), "rb").read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+\d+\s", b); w, h = int(m.group(1)), int(m.group(2)); o = m.end()
    px = lambda x, y: b[o + (y * w + x) * 3:o + (y * w + x) * 3 + 3]
    y = h - 34; c = 0
    while y > 0 and px(215, y) != px(420, y): y -= 1; c += 1
    return c
def dice(s, v):
    global no
    print("  [%s] %s" % ("OK" if v else "NO", s)); no += not v
try: a = [alto(n) for n in (1, 2, 3, 4)]
except Exception as e: print("  [NO] mancano le fotografie (%s)" % e); sys.exit(1)
print("  altezze del menu:", a)
dice("il menu si apre", a[0] > 100)
dice("cambiato il file, due gruppi in piu' senza uscire dalla scrivania", a[1] - a[0] >= 30)
dice("riaperto senza cambiamenti resta quello", a[2] == a[1])
dice("un file che non si legge lascia il menu di prima", a[3] == a[1])
sys.exit(no != 0)
PY
e=$?
if grep -aqE 'PANIC|FAULT' "$D/seriale.txt"; then echo "  [NO] un guasto in $D/seriale.txt"; e=1; fi
echo "=== $BIT bit: $([ $e = 0 ] && echo A POSTO || echo "NON A POSTO, $D") ==="; exit $e
