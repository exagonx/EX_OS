#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_spazio_dischi.sh [32|64] - the room on the disks in the file
# manager's status line (voce 156, filemgr 0.020)
#
#     tools/prova_spazio_dischi.sh        32 bit (dist/exos.iso)
#     tools/prova_spazio_dischi.sh 64     64 bit (dist/exos64.iso)
#
# From the CD with an ext2 disk of 32 MB on /disk, ExWin, the file manager:
#   1. at the start the second line has "/:" (the root, by default) with
#      "sola lettura" - the CD's size (kernel 0.379);
#   2. Opzioni > Spazio dei dischi...: / taken away, /disk/casa and /cdrom
#      added, Salva; the line says "/disk/casa (su /disk): ... liberi di"
#      and "/cdrom: assente" (the live CD has no /cdrom);
#   3. /disk unmounted from the text console: within the 5 s of the timer
#      "/disk/casa: assente" (on EX-OS a mount point is no folder);
#   4. filemgr.cfg has the disco lines.
# Photographs in /tmp/exos-prove/spazio-dischi-<bit>.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/spazio-dischi-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=spazio$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
IMG=$D/hd.img
SFDISK=$(command -v sfdisk || echo /usr/sbin/sfdisk)
qemu-img create -f raw "$IMG" 32M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=63488, type=83, bootable\n' \
    | "$SFDISK" "$IMG" > /dev/null 2>&1
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialspazio$BIT.txt; rm -f "$SER"
# the photographs go through /tmp/exos: a path with «@» would be a wait
F=/tmp/exos/spazio$BIT
rm -f "$F"-*.ppm

clic()  { echo "mon:mouse_button 1;mouse_button 0@${1:-3}"; }
OPZ=("punta:Opzioni@1" "mon:mouse_button 1;mouse_button 0@2")
A=("keymap us@3" "mkfs -t ext2 -L prova hd0p1@4" "si@40" "mount hd0p1 /disk@6"
   "mkdir /disk/casa@2" "export HOME=/disk/casa@1" "cd /@1"
   "exwin@14" "key:alt-f5@3"
   "punta:Avvio@1" "$(clic 3)" "punta:Applicazioni|0,0,0,0,280,230,600@1" "$(clic 3)"
   "punta:File manager@1" "$(clic 6)"
   # 1. the root by default
   "punta:/:@1" "punta:sola lettura@1" "foto:$F-1.ppm@1"
   # 2. the window: /disk and /cdrom
   "${OPZ[@]}" "punta:Spazio dei dischi...@1" "$(clic 3)"
   "punta:Togli@1" "$(clic 2)"
   "punta:Aggiungi|-120,0@1" "$(clic 1)"
   "/disk/casa@1" "punta:Aggiungi@1" "$(clic 2)"
   "/cdrom@1" "punta:Aggiungi@1" "$(clic 2)"
   "foto:$F-2.ppm@1"
   "punta:Salva@1" "$(clic 3)"
   "punta:liberi di@1" "punta:(su /disk)@1" "punta:/cdrom: assente@1" "foto:$F-3.ppm@1"
   # 3. /disk unmounted under the file manager: the timer sees it
   "key:alt-f1@2" "cd /@1" "cat /disk/casa/.exwin/config/filemgr.cfg@2"
   "umount /disk@4" "key:alt-f5@8"
   "punta:/disk/casa: assente@1" "foto:$F-4.ppm@1"
   "key:alt-f1@2" "echo FINE-SPAZIO@2")
timeout 1200 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

echo "=== spazio dei dischi nel file manager ($BIT bit) ==="
python3 -I - "$D" <<'PY'
import sys
D = sys.argv[1]
s = open(D + "/seriale.txt", "rb").read().decode("latin-1")
q = open(D + "/qemu.log", "rb").read().decode("latin-1")
esito = 0
def ok(t): print("  [OK]  " + t)
def no(t):
    global esito
    print("  [NO]  " + t); esito = 1
def trovato(n):
    return [l for l in q.split("\n") if l.startswith("PUNTA: %r" % n) and " in (" in l]
ok("all'avvio la barra dice lo spazio di /") if trovato("/:") else no("/: non c'e' nella barra")
ok("/ e' il CD: la sua misura e 'sola lettura' (kernel 0.379)") if trovato("sola lettura") \
    else no("niente 'sola lettura' per il CD")
ok("la finestra Spazio dei dischi si apre") if trovato("Aggiungi") else no("niente Aggiungi")
ok("/disk/casa (su /disk): ... liberi di ...") if trovato("(su /disk)") and trovato("liberi di") \
    else no("'(su /disk)' o 'liberi di' non trovati")
ok("/cdrom: assente") if trovato("/cdrom: assente") else no("'/cdrom: assente' non trovato")
ok("filemgr.cfg: disco = /disk/casa e disco = /cdrom, / tolto") \
    if "disco = /disk/casa" in s and "disco = /cdrom" in s and "disco = /\n" not in s \
    else no("filemgr.cfg senza le righe disco giuste")
ok("/disk smontato: la sveglia scrive '/disk/casa: assente'") if trovato("/disk/casa: assente") \
    else no("dopo umount niente '/disk/casa: assente'")
ok("arrivata alla fine") if "FINE-SPAZIO" in s else no("FINE-SPAZIO non c'e'")
ok("nessun [FAULT]") if "[FAULT]" not in s else no("un [FAULT] sulla seriale")
sys.exit(esito)
PY
E=$?
for p in "$F"-*.ppm; do
    [ -f "$p" ] && python3 tools/ppm2png.py "$p" "$D/$(basename "${p%.ppm}").png" > /dev/null 2>&1
done
echo "  fotografie: $D"
[ $E = 0 ] && echo "=== TUTTO A POSTO ($BIT bit) ===" || echo "=== QUALCOSA NON VA ($BIT bit) ==="
exit $E
