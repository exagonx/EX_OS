#!/bin/bash
# =============================================================================
# tools/libreoffice-exos/prova-cursore.sh - the three things the user saw in
# ExOffice on 5 December 2026, in QEMU
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libreoffice-exos/prova-cursore.sh                  64 bit
#     EXOS_ARCH=i386 tools/libreoffice-exos/prova-cursore.sh   32 bit
#
# The user: "non si vede il cursore ne statico ne lampeggiante"; "calc ...
# quando scrivo =somma si blocca a =s mostrando i suggerimenti"; "facendo
# click su nuovo selezionando un tipo di documento ... non carica la nuova
# applicazione".
#
# Starts from the disk prova-pacchetto.sh left (a copy: the original stays),
# installs ExOffice again from the same server, and:
#   1. Writer: the text cursor blinks (12 photos 0.13 s apart: some differ
#      in the document's area);
#   2. File > Nuovo > Foglio elettronico from Writer: a Calc window comes;
#   3. in Calc "=somma(" goes in whole, past the hint under "=s".
# Photos in <dir>/foto.
#
#   CURSORE_DISCO=img     start from a disk that already has ExOffice (the
#                         hd.img of an earlier run): no netupdate at all
#   CURSORE_METTI="host=/guest ..."   files written on the disk's ext2 with
#                         debugfs before it boots (a wserver, a Qt plugin
#                         not yet in any package)
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
RADICE=$PWD
ARCH="${EXOS_ARCH:-x86_64}"
[ -n "${EXOS_FUORI:-}" ] || EXOS_FUORI="$HOME/ex_os"
BASE="$EXOS_FUORI/prove/exoffice-$ARCH"
D="${1:-/tmp/exos-prove/cursore-$ARCH}"
rm -rf "$D"; mkdir -p "$D/foto"
if [ "$ARCH" = x86_64 ]; then
    ISO=dist/exos64.iso; Q=qemu-system-x86_64; EXTRA="-cpu qemu64"; REPO=dist/netinst_64
else
    ISO=dist/exos.iso;   Q=qemu-system-i386;   EXTRA="";            REPO=dist/netinst
fi
[ -n "${CURSORE_DISCO:-}" ] && BASE=$(dirname "$CURSORE_DISCO")
[ -f "${CURSORE_DISCO:-$BASE/hd.img}" ] || { echo "manca $BASE/hd.img: prima tools/libreoffice-exos/prova-pacchetto.sh $BASE" >&2; exit 1; }
[ -w /dev/kvm ] && EXTRA="$EXTRA -enable-kvm"

ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
# changed pixels between two pictures, every pixel (a caret is one column);
# with a box x0 y0 x1 y1 only inside it, "fuori" = only outside it
diversi() {
    python3 - "$@" <<'PY'
import sys
def leggi(n):
    d = open(n, 'rb').read().split(maxsplit=4)
    return int(d[1]), int(d[2]), d[4]
try:
    w, h, a = leggi(sys.argv[1]); _, _, b = leggi(sys.argv[2])
except (OSError, IndexError, ValueError):
    print(0); sys.exit()
box = [int(v) for v in sys.argv[3:7]] if len(sys.argv) >= 7 else None
fuori = len(sys.argv) > 7
c = 0
for y in range(h):
    for x in range(w):
        dentro = box is None or (box[0] <= x < box[2] and box[1] <= y < box[3])
        if dentro == fuori and box is not None:
            continue
        i = 3 * (y * w + x)
        if a[i:i + 3] != b[i:i + 3]:
            c += 1
print(c)
PY
}

IMG="$D/hd.img"
cp --sparse=always "${CURSORE_DISCO:-$BASE/hd.img}" "$IMG" || exit 1
# the first partition starts at sector 2048 (tools/mkhd.sh)
for coppia in ${CURSORE_METTI:-}; do
    da=${coppia%%=*}; a=${coppia#*=}
    [ -f "$da" ] || { echo "manca $da" >&2; exit 1; }
    /sbin/debugfs -w -R "rm $a" "$IMG?offset=1048576" > /dev/null 2>&1
    printf 'write %s %s\nsif %s mode 0100755\n' "$da" "$a" "$a" |
        /sbin/debugfs -w -f - "$IMG?offset=1048576" > "$D/metti.log" 2>&1
    /sbin/debugfs -R "stat $a" "$IMG?offset=1048576" 2>/dev/null | grep -q "Size: $(stat -c %s "$da")" ||
        { echo "$a non scritto sul disco ($D/metti.log)" >&2; exit 1; }
    echo "  messo $a ($(stat -c %s "$da") byte)"
done
# ! A DISK THAT RAN EXOFFICE BEFORE keeps /tmp/OSL_PIPE_* (LibreOffice's
# single-instance socket, left by a power-off): kernel 0.383 writes it as a
# plain file, LibreOffice removes an orphan only when stat() says socket,
# bind() then says EADDRINUSE and soffice ends with 1 at once. Kernel 0.384
# writes it as a socket; a disk that ran an older kernel still has the file.
# Every disk: the test runs ExOffice before any reboot, under the kernel
# the disk had, and netupdate runs here with -noverifica (the check that
# removes it on a real machine).
if true; then
    for t in $(/sbin/debugfs -R "ls /tmp" "$IMG?offset=1048576" 2>/dev/null | tr ' ' '\n' | grep '^OSL_PIPE_'); do
        /sbin/debugfs -w -R "rm /tmp/$t" "$IMG?offset=1048576" > /dev/null 2>&1 && echo "  tolto /tmp/$t"
    done
fi
INSTALLA=("netupdate -check -yes -noverifica@~1800" "netupdate -install:exoffice -yes@~5400")
[ -n "${CURSORE_DISCO:-}" ] && INSTALLA=("echo GIA-INSTALLATO@1")
# CURSORE_DEBUG=1: the Qt plugin says who has the focus (QT_EXWIN_DEBUG)
GUARDA=("echo NIENTE-DEBUG@1")
[ -n "${CURSORE_DEBUG:-}" ] && GUARDA=("export QT_EXWIN_DEBUG=1@1")
# CURSORE_ENV="A=1 B=2": more variables for ExOffice (a backend to compare)
for v in ${CURSORE_ENV:-}; do GUARDA+=("export $v@1"); done
NOME=$(basename "$REPO")
mkdir -p "$D/srv"
cp -as "$RADICE/$REPO" "$D/srv/$NOME" || exit 1
printf 'exec python3 %s/tools/prova_netupdate_http.py %s\n' "$RADICE" "$D/srv" > "$D/http.sh"
chmod +x "$D/http.sh"

IST=cu${CURSORE_NOME:-}$ARCH
F=/tmp/exos/foto-$IST; rm -rf "$F"; mkdir -p "$F"
EXOS_QEMU=$Q EXOS_ISTANZA=$IST EXOS_NO_FLOPPY=1 EXOS_RAM=3072M EXOS_MARCA="utente:" \
EXOS_QEMU_EXTRA="$EXTRA -drive file=$IMG,format=raw,if=ide -nic user,model=e1000,guestfwd=tcp:10.0.2.100:80-cmd:$D/http.sh" \
    timeout 9000 python3 tools/qemu_drive.py "root@2" "root@6" "keymap us@3" \
    "${INSTALLA[@]}" \
    "echo INIZIO-FINESTRA@2" \
    "exwin@14" "key:alt-f5@4" "key:alt-f1@2" \
    "${GUARDA[@]}" "/exwin/app/exoffice/writer &@1" "key:alt-f5@${PAUSA_AVVIO:-240}" \
    "foto:$F/writer.ppm@2" "key:esc@5" \
    "key:c,i,a,o@4" "raffica:$F/r|12|0.13@1" "foto:$F/c4.ppm@0.3" \
    "key:alt-f@3" "foto:$F/menu.ppm@1" "key:right@3" "foto:$F/nuovo.ppm@1" "key:down@1" "key:ret@${PAUSA_CALC:-120}" \
    "foto:$F/calc.ppm@2" \
    "key:equal,s@4" "foto:$F/s.ppm@2" "key:o,m,m,a,shift-9@4" "foto:$F/somma.ppm@2" \
    "key:alt-f1@2" "grep -e attiva -e fuoco -e evento.13 -e EXOS /root/.exoffice/exoffice.log@8" "ps@3" \
    "echo FINE-CU@2" > "$D/giro.log" 2>&1
tr -d '\r' < "$D/giro.log" | sed 's/\x1b\[[0-9;]*m//g' | sed -n '/^=== seriale dal prompt/,$p' > "$D/giro.txt"
for f in "$F"/*.ppm; do python3 tools/ppm2png.py "$f" "$D/foto/$(basename "${f%.ppm}").png" > /dev/null 2>&1; done
sed -n '/> echo INIZIO-FINESTRA/,/> echo FINE-CU/p' "$D/giro.txt" > "$D/finestra.txt"

# 1. the caret: of 12 photos 0.13 s apart (four photos a second apart can
#    all fall on the same phase of a 1 s blink), some differ from the first
#    in the document's text area
lamp=0
for i in 001 002 003 004 005 006 007 008 009 010 011; do
    n=$(diversi "$F/r000.ppm" "$F/r$i.ppm" 20 160 740 560)
    [ "${n:-0}" -gt 0 ] && lamp=$((lamp+1))
done
[ $lamp -ge 1 ] && si "1. il cursore di Writer lampeggia ($lamp foto su 11 diverse dalla prima, $D/foto/r000.png)" \
    || no "1. nessun cursore che lampeggia nel documento ($D/foto/r000.png, r005.png)"
c=$(diversi "$F/c4.ppm" "$F/calc.ppm")
calc=0; [ "${c:-0}" -ge 40000 ] && calc=1
[ $calc = 1 ] && si "2. File > Nuovo > Foglio elettronico: la finestra cambia ($c punti, $D/foto/calc.png)" \
    || no "2. File > Nuovo non apre Calc ($c punti, $D/foto/nuovo.png, $D/foto/calc.png)"
# 3. only in a Calc that came: with Writer still there "omma(" changes Writer
c=$(diversi "$F/s.ppm" "$F/somma.ppm")
if [ $calc = 0 ]; then
    no "3. senza Calc non si prova =somma"
elif [ "${c:-0}" -ge 100 ]; then
    si "3. in Calc si scrive oltre =s ($c punti, $D/foto/somma.png)"
else
    no "3. Calc fermo a =s ($c punti, $D/foto/s.png, $D/foto/somma.png)"
fi
grep -a "\[FAULT\]\|KERNEL PANIC" /tmp/exos/serial$IST.txt > /dev/null 2>&1 && no "un [FAULT] sulla seriale"
echo "=== $ok riusciti, $no no ==="
[ $no = 0 ]
