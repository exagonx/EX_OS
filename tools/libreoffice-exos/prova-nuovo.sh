#!/bin/bash
# =============================================================================
# tools/libreoffice-exos/prova-nuovo.sh - ExOffice, File > Nuovo opens the
# other program, both ways (voce 190)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     prova-nuovo.sh prepara   the disk: a copy of the one prova-pacchetto.sh
#                              left, brought to the repository of dist/ with
#                              netupdate, ExOffice installed again (long)
#     prova-nuovo.sh           the test, on a copy of that disk
#     EXOS_ARCH=i386 ...       32 bit
#     TRACCIA=1 ...            every event of Qt's windows
#     WSERVER=file ...         with this window server instead of the disk's
#     QEXWIN=file ...          and this libqexwin.so
#
# The user, 22 December 2026: "se da calc faccio nuovo documento testo non
# funziona e viceversa". Writer first, then Nuovo > Foglio elettronico; in
# another boot Calc first, then Nuovo > Documento di testo. The screen must
# change and one more document be named in the window titles; the photos say
# the rest (<dir>/foto-*).
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
RADICE=$PWD
ARCH="${EXOS_ARCH:-x86_64}"
[ -n "${EXOS_FUORI:-}" ] || EXOS_FUORI="$HOME/ex_os"
D="$EXOS_FUORI/prove/nuovo-$ARCH"; mkdir -p "$D"
if [ "$ARCH" = x86_64 ]; then Q=qemu-system-x86_64; EXTRA="-cpu qemu64"; REPO=dist/netinst_64
else                          Q=qemu-system-i386;   EXTRA="";            REPO=dist/netinst; fi
[ -w /dev/kvm ] && EXTRA="$EXTRA -enable-kvm"
gira() {    # $1 instance, $2 image, $3 network, then the commands
    local ist=$1 img=$2 rete=$3; shift 3
    EXOS_QEMU=$Q EXOS_ISTANZA=$ist EXOS_NO_FLOPPY=1 EXOS_RAM=${RAM:-3072M} EXOS_MARCA="utente:" \
    EXOS_QEMU_EXTRA="$EXTRA -drive file=$img,format=raw,if=ide -nic $rete" \
        timeout 7000 python3 tools/qemu_drive.py "root@2" "root@6" "keymap us@3" "$@"
}
if [ "$1" = prepara ]; then
    rm -rf "$D/srv"; mkdir -p "$D/srv"
    cp -as "$RADICE/$REPO" "$D/srv/$(basename $REPO)" || exit 1
    printf 'exec python3 %s/tools/prova_netupdate_http.py %s\n' "$RADICE" "$D/srv" > "$D/http.sh"; chmod +x "$D/http.sh"
    cp --sparse=always "$EXOS_FUORI/prove/exoffice-$ARCH/hd.img" "$D/pronto.tmp" || exit 1
    for t in $(/sbin/debugfs -R "ls /tmp" "$D/pronto.tmp?offset=1048576" 2>/dev/null | tr ' ' '\n' | grep '^OSL_PIPE_'); do
        /sbin/debugfs -w -R "rm /tmp/$t" "$D/pronto.tmp?offset=1048576" > /dev/null 2>&1
    done
    gira nup$ARCH "$D/pronto.tmp" "user,model=e1000,guestfwd=tcp:10.0.2.100:80-cmd:$D/http.sh" \
        "netupdate -check -yes -noverifica@~1800" "netupdate -install:exoffice -yes@~5000" \
        "echo ESITO \$?@2" "poweroff@20" > "$D/prepara.log" 2>&1
    # poweroff ends QEMU and qemu_drive.py with it: the serial file says how it went
    tr -d '\r' < /tmp/exos/serialnup$ARCH.txt > "$D/prepara.txt"
    grep -aq "^ESITO 0" "$D/prepara.txt" || { echo "netupdate non riuscito: $D/prepara.txt"; exit 1; }
    mv "$D/pronto.tmp" "$D/pronto.img"; echo "disco pronto: $D/pronto.img"; exit 0
fi
[ -f "$D/pronto.img" ] || { echo "prima: $0 prepara" >&2; exit 1; }
# QEMU's mouse is relative: from the top left corner in steps of 10 pixels
# (tools/prova_giochi.sh), $1 $2 = where; then from there with muovi.
passi_a() {
    local dx=$(( $1 + 9 )) dy=$(( $2 + 9 )) i
    for i in 1 2 3 4 5; do echo "mon:mouse_move -600 -600@0"; done
    muovi $dx $dy
}
muovi() {   # $1 $2 = by how much
    local x=$1 y=$2 sx=1 sy=1
    [ $x -lt 0 ] && { sx=-1; x=$(( -x )); }; [ $y -lt 0 ] && { sy=-1; y=$(( -y )); }
    while [ $x -gt 0 ] || [ $y -gt 0 ]; do
        local a=$(( x > 10 ? 10 : x )) b=$(( y > 10 ? 10 : y ))
        echo "mon:mouse_move $(( a * sx )) $(( b * sy ))@0.05"; x=$(( x - a )); y=$(( y - b ))
    done
}
clic() { echo "mon:mouse_button 1@0"; echo "mon:mouse_button 0@${1:-2}"; }
# how the menu is reached: tasti, mouse (File > Nuovo > ...), freccia (the
# arrow next to the toolbar's first button)
apri_menu() {   # $1 how, $2 the entry's index in Nuovo, $3 where the photos go
    local i
    case "$1" in
    tasti)   echo "key:alt-f@3"; echo "key:right@3"; for ((i = 0; i < $2; i++)); do echo "key:down@1"; done ;;
    mouse)   passi_a 21 33; clic 3; muovi 70 -17; echo "mon:mouse_move 1 0@3"; clic 2
             muovi 400 0; muovi 0 $(( $2 * 27 )); echo "mon:mouse_move 1 0@2" ;;
    freccia) passi_a 43 65; clic 3; echo "foto:$3/2b-tendina.ppm@0"; muovi 40 $(( 28 + $2 * 27 )); echo "mon:mouse_move 1 0@2" ;;
    esac
}
metti() {   # $1 file, $2 its path on the disk, $3 image
    [ -n "$1" ] || return 0
    printf 'rm %s\nwrite %s %s\nsif %s mode 0100755\n' "$2" "$1" "$2" "$2" | /sbin/debugfs -w -f /dev/stdin "$3?offset=1048576" > /dev/null 2>&1
    /sbin/debugfs -R "stat $2" "$3?offset=1048576" 2>/dev/null | grep -q "Size: $(stat -c %s "$1")" || echo "  ! $2 non sostituito"
}
verso() {   # $1 name, $2 program, $3 the entry's index in Nuovo, $4 tasti|mouse|freccia
    local n=$1 p=$2 giu F=/tmp/exos/foto-nu$1$ARCH i scegli="key:ret@${PAUSA_NUOVO:-45}"
    mapfile -t giu < <(apri_menu $4 $3 "$F")
    local premi=
    [ $4 = tasti ] || { premi="mon:mouse_button 1@0"; scegli="mon:mouse_button 0@${PAUSA_NUOVO:-45}"; }
    rm -rf "$F" "$D/foto-$n"; mkdir -p "$F" "$D/foto-$n"
    cp --sparse=always "$D/pronto.img" "$D/$n.img"
    # WSERVER=file, QEXWIN=file: this window server, this Qt plugin, in
    # place of the disk's
    metti "$WSERVER" /exwin/bin/wserver "$D/$n.img"
    metti "$QEXWIN" /exos/qt5/plugins/platforms/libqexwin.so "$D/$n.img"
    gira nu$n$ARCH "$D/$n.img" none "exwin@14" "key:alt-f5@4" "key:alt-f1@2" ${TRACCIA:+"export QT_EXWIN_DEBUG=1@1"} \
        "/exwin/app/exoffice/$p &@1" "key:alt-f5@${PAUSA_AVVIO:-60}" "foto:$F/1-$p.ppm@2" "key:esc@4" \
        "foto:$F/2-prima.ppm@1" "${giu[@]}" "foto:$F/3-menu.ppm@1" ${premi:+"$premi"} "$scegli" \
        "foto:$F/4-dopo.ppm@2" "key:c,i,a,o@4" "foto:$F/5-scritto.ppm@1" "key:alt-f1@2" "/exwin/bin/wserver -version@2" "ps@3" \
        ${TRACCIA:+"grep evento /root/.exoffice/exoffice.log@6"} "echo FINE-NU@2" > "$D/$n.log" 2>&1
    for i in "$F"/*.ppm; do python3 tools/ppm2png.py "$i" "$D/foto-$n/$(basename "${i%.ppm}").png" > /dev/null 2>&1; done
    c=$(python3 - "$F/2-prima.ppm" "$F/4-dopo.ppm" <<'PY'
import sys
try:
    a, b = (open(n, 'rb').read().split(maxsplit=4)[4] for n in sys.argv[1:3])
    print(sum(a[i:i + 3] != b[i:i + 3] for i in range(0, len(a), 3)))
except (OSError, IndexError): print(0)
PY
)
    rm -f "$D/$n.img"
    grep -aq "\[FAULT\]\|KERNEL PANIC" /tmp/exos/serialnu$n$ARCH.txt && { echo "  [NO] $n: un FAULT o un PANIC"; return 1; }
    [ "$c" -ge 40000 ] && echo "  [OK] $n: lo schermo cambia ($c punti, $D/foto-$n)" || { echo "  [NO] $n: non si apre ($c punti, $D/foto-$n)"; return 1; }
}
# prova-nuovo.sh [tasti|mouse|freccia ...]   (default: all three, six machines)
[ $# -gt 0 ] || set -- tasti mouse freccia
no=0; pid=()
for m in "$@"; do
    s=; [ $m = tasti ] || s=-$m
    verso writer-calc$s writer 1 $m & pid+=($!)
    verso calc-writer$s calc 0 $m & pid+=($!)
done
for a in "${pid[@]}"; do wait $a || no=1; done
[ $no = 0 ] && echo "=== TUTTO A POSTO ($ARCH) ===" || echo "=== NON RIUSCITA ($ARCH) ==="
exit $no
