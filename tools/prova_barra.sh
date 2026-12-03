#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_barra.sh [32|64] - the tool bar of the file manager (voce 128,
# filemgr 0.019: Taglia, Copia, Incolla, Cancella, Nuovo file, Nuova
# cartella, Cerca, with the icons of /exwin/icon/strumenti)
#
#     tools/prova_barra.sh        32 bit (dist/exos.iso)
#     tools/prova_barra.sh 64     64 bit (dist/exos64.iso)
#
# From the CD with an ext2 disk on /disk, ExWin, the file manager in
# /disk/casa/barra (b1, and the folder dest). The buttons are reached from
# the word File of the menu (the bar is under it):
#   1. the pointer resting on Cancella: the hint "Cancella (Canc)";
#   2. b1 chosen, Copia; into dest, Incolla: dest/b1 exists;
#   3. Nuova cartella, "nuova" and Invio: dest/nuova exists;
#   4. Indietro: back in /disk/casa/barra (the status line).
# Photographs in /tmp/exos-prove/barra-<bit>.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/barra-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=barra$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
IMG=$D/hd.img
SFDISK=$(command -v sfdisk || echo /usr/sbin/sfdisk)
qemu-img create -f raw "$IMG" 32M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=63488, type=83, bootable\n' \
    | "$SFDISK" "$IMG" > /dev/null 2>&1
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialbarra$BIT.txt; rm -f "$SER"

clic()  { echo "mon:mouse_button 1;mouse_button 0@${1:-3}"; }
muovi() { local v="" i; for ((i = 0; i < $3; i++)); do v="$v;mouse_move $1 $2"; done; echo "mon:${v#;}@1"; }
# from the centre of "File" to button n (0..6): the bar starts 4 px in, 27 px
# a button, 8 more before Cancella, Nuovo file and Cerca
bottone() {
    local n=$1 x=$((4 + 13 + 27 * $1))
    # 8 more before Taglia (3), Cancella (6), Nuovo file (8), Cerca (10)
    [ $n -ge 3 ] && x=$((x + 8)); [ $n -ge 6 ] && x=$((x + 8))
    [ $n -ge 8 ] && x=$((x + 8)); [ $n -ge 10 ] && x=$((x + 8))
    # "File" is drawn from x 14, its centre about 30; the bar's centre 12 px under the menu's
    echo "punta:File|$((x - 30)),23@1"
}
# Indietro 0, Copia 4, Incolla 5, Cancella 6, Nuova cartella 9
mapfile -t B3 < <(bottone 6); mapfile -t B1 < <(bottone 4); mapfile -t B2 < <(bottone 5); mapfile -t B5 < <(bottone 9)
mapfile -t B0 < <(bottone 0)
A=("keymap us@3" "mkfs -t ext2 -L prova hd0p1@4" "si@40" "mount hd0p1 /disk@6"
   "mkdir /disk/casa@2" "mkdir /disk/casa/barra@2" "mkdir /disk/casa/barra/dest@2"
   "echo uno > /disk/casa/barra/b1@1" "export HOME=/disk/casa@1"
   "exwin@14" "key:alt-f5@3"
   "punta:Avvio@1" "$(clic 3)" "punta:Applicazioni|0,0,0,0,280,230,600@1" "$(clic 3)"
   "punta:File manager@1" "$(clic 6)"
   "punta:/disk/casa@1"
   "punta:barra@1" "mon:mouse_button 1;mouse_button 0;mouse_button 1;mouse_button 0@3"
   "foto:$D/1-barra.ppm@1"
   # 1. the hint
   "${B3[@]}" "mon:mouse_move 1 0@2" "foto:$D/2-suggerimento.ppm@1"
   # 2. copy b1, paste into dest
   "punta:b1@1" "$(clic 2)" "${B1[@]}" "$(clic 2)" "foto:$D/3-copiato.ppm@1"
   "punta:dest@1" "mon:mouse_button 1;mouse_button 0;mouse_button 1;mouse_button 0@3"
   "${B2[@]}" "$(clic 3)" "foto:$D/4-incollato.ppm@1"
   # 3. a new folder in dest
   "${B5[@]}" "$(clic 3)" "foto:$D/5-chiede.ppm@1" "nuova@n1" "key:ret@3" "foto:$D/6-nuova.ppm@1"
   # 4. Indietro: from dest back to barra, where b1 and dest are listed
   "${B0[@]}" "$(clic 3)" "foto:$D/7-indietro.ppm@1" "punta:barra  -  2 voci@1"
   "key:alt-f1@2"
   "echo DEST; ls /disk/casa/barra/dest@3" "echo FINE-BARRA@2")
timeout 1200 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
for p in "$D"/*.ppm; do
    [ -f "$p" ] && python3 tools/ppm2png.py "$p" "${p%.ppm}.png" > /dev/null 2>&1 && rm -f "$p"
done

echo "=== barra di strumenti del file manager ($BIT bit) ==="
python3 - "$D/seriale.txt" "$D/qemu.log" <<'PY'
import sys
s = open(sys.argv[1], "rb").read().decode("latin-1")
q = open(sys.argv[2], "rb").read().decode("latin-1")
esito = 0
def ok(t): print("  [OK]  " + t)
def no(t):
    global esito
    print("  [NO]  " + t); esito = 1
def trovato(n):
    return [l for l in q.split("\n") if l.startswith("PUNTA: %r" % n)]
# the hint's box: the toolkit's pale yellow (0xFFF8DC), in the band under the bar
from PIL import Image
im = Image.open(sys.argv[1].rsplit("/", 1)[0] + "/2-suggerimento.png").convert("RGB")
w, h = im.size
giallo = sum(1 for y in range(40, 110) for x in range(0, 400) if im.getpixel((x, y)) == (255, 248, 220))
ok("il suggerimento sul pulsante Cancella (%d pixel del riquadro)" % giallo) if giallo > 300 \
    else no("nessun suggerimento sotto la barra (%d pixel)" % giallo)
i = s.rfind("\nDEST\n"); j = s.find("FINE-BARRA", i)
d = s[i:j] if i >= 0 else ""
ok("Copia e Incolla: dest/b1 c'e'") if "b1" in d else no("dest/b1 non c'e': %r" % d[-200:])
ok("Nuova cartella: dest/nuova c'e'") if "nuova" in d else no("dest/nuova non c'e': %r" % d[-200:])
t = trovato("barra  -  2 voci")
ok("Indietro torna in /disk/casa/barra") if t and " in (" in t[0] else no("Indietro: %r" % t[:1])
ok("nessun [FAULT]") if "[FAULT]" not in s else no("un [FAULT] sulla seriale")
sys.exit(esito)
PY
E=$?
echo "  fotografie: $D"
[ $E = 0 ] && echo "=== TUTTO A POSTO ($BIT bit) ===" || echo "=== QUALCOSA NON VA ($BIT bit) ==="
exit $E
