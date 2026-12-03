#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_esegui.sh [32|64] - Esegui and Esegui nella shell in the right
# button of the file manager (voce 146, filemgr 0.018, term 0.003, exwin.so
# 0.037 ex_terminal_create)
#
#     tools/prova_esegui.sh        32 bit (dist/exos.iso)
#     tools/prova_esegui.sh 64     64 bit (dist/exos64.iso)
#
# From the CD with an ext2 disk on /disk, HOME=/disk/casa, ExWin. In
# /disk/casa/sotto: prova.sh (`pwd >> /disk/casa/es.txt; echo SCRITTO-DA-PROVA`)
# and note.txt (no x). By name on the screen (punta:):
#   1. File manager, into sotto, right button on note.txt: no "Esegui";
#   2. right button on prova.sh: Esegui - es.txt gets /disk/casa/sotto;
#   3. right button on prova.sh: Esegui nella shell - a Terminale shows
#      SCRITTO-DA-PROVA and "fine, codice 0", and its shell is still there:
#      `pwd > /disk/casa/dopo.txt` must be /disk/casa/sotto.
# Photographs in /tmp/exos-prove/esegui-<bit>.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/esegui-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=esegui$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
IMG=$D/hd.img
SFDISK=$(command -v sfdisk || echo /usr/sbin/sfdisk)
qemu-img create -f raw "$IMG" 32M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=63488, type=83, bootable\n' \
    | "$SFDISK" "$IMG" > /dev/null 2>&1
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialesegui$BIT.txt; rm -f "$SER"

clic()   { echo "mon:mouse_button 1;mouse_button 0@${1:-3}"; }
destro() { echo "mon:mouse_button 2;mouse_button 0@${1:-2}"; }
A=("keymap us@3" "mkfs -t ext2 -L prova hd0p1@4" "si@40" "mount hd0p1 /disk@6"
   "mkdir /disk/casa@2" "mkdir /disk/casa/sotto@2" "export HOME=/disk/casa@1"
   "echo 'pwd >> /disk/casa/es.txt; echo SCRITTO-DA-PROVA' > /disk/casa/sotto/prova.sh@2"
   "echo nota > /disk/casa/sotto/note.txt@2"
   "exwin@14" "key:alt-f5@3"
   "punta:Avvio@1" "$(clic 3)" "punta:Applicazioni|0,0,0,0,280,230,600@1" "$(clic 3)"
   "punta:File manager@1" "$(clic 6)"
   "punta:/disk/casa@1"
   "punta:sotto@1" "mon:mouse_button 1;mouse_button 0;mouse_button 1;mouse_button 0@3"
   "foto:$D/1-sotto.ppm@1"
   "punta:note.txt@1" "$(clic 1)" "$(destro 2)" "foto:$D/2-destro-note.ppm@1"
   "punta:Esegui nella shell@1" "key:esc@2"
   "punta:prova.sh@1" "$(clic 1)" "$(destro 2)" "foto:$D/3-destro-prova.ppm@1"
   "punta:Esegui nella shell@1" "punta:Esegui@1" "$(clic 4)"
   "foto:$D/4-eseguito.ppm@1"
   "punta:prova.sh@1" "$(clic 1)" "$(destro 2)"
   "punta:Esegui nella shell@1" "$(clic 6)"
   "foto:$D/5-nella-shell.ppm@1"
   "punta:SCRITTO-DA-PROVA@1" "punta:fine, codice 0@1"
   "pwd > /disk/casa/dopo.txt@3"
   "foto:$D/6-dopo.ppm@1"
   "key:alt-f1@2"
   "echo ES; cat /disk/casa/es.txt@2" "echo DOPO; cat /disk/casa/dopo.txt@2"
   "echo FINE-ESEGUI@2")
timeout 1200 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
for p in "$D"/*.ppm; do
    [ -f "$p" ] && python3 tools/ppm2png.py "$p" "${p%.ppm}.png" > /dev/null 2>&1 && rm -f "$p"
done

echo "=== Esegui ed Esegui nella shell ($BIT bit) ==="
python3 -I - "$D/seriale.txt" "$D/qemu.log" <<'PY'
import sys
s = open(sys.argv[1], "rb").read().decode("latin-1")
q = open(sys.argv[2], "rb").read().decode("latin-1")
esito = 0
def ok(t): print("  [OK]  " + t)
def no(t):
    global esito
    print("  [NO]  " + t); esito = 1
def dopo(chiave, fino):
    i = s.rfind("\n" + chiave + "\n")
    if i < 0: return []
    j = s.find(fino, i + len(chiave) + 2)
    return [r.strip() for r in s[i + len(chiave) + 2: j if j > 0 else None].split("\n")
            if r.strip() and not r.strip().startswith(("ex-os", "echo", "["))]
def trovato(n):
    return [l for l in q.split("\n") if l.startswith("PUNTA: %r" % n)]
# the PUNTA lines in order: the first "Esegui nella shell" is on note.txt
e = trovato("Esegui nella shell")
ok("note.txt (senza x): niente Esegui") if e and "non c'e'" in e[0] \
    else no("note.txt: 'Esegui nella shell' nel menu (%r)" % e[:1])
ok("prova.sh: Esegui ed Esegui nella shell nel menu") if len(e) >= 3 and " in (" in e[1] and " in (" in e[2] \
    else no("prova.sh: le voci non ci sono (%r)" % e[1:3])
es = dopo("ES", "DOPO\n")
ok("Esegui e nella shell: prova.sh gira in /disk/casa/sotto, due volte") if es == ["/disk/casa/sotto"] * 2 \
    else no("es.txt = %r (atteso due volte /disk/casa/sotto)" % es)
for n in ("SCRITTO-DA-PROVA", "fine, codice 0"):
    t = trovato(n)
    ok("nel Terminale: %s" % n) if t and " in (" in t[0] else no("nel Terminale manca %r" % n)
d = dopo("DOPO", "FINE-ESEGUI")
ok("la shell resta aperta, in /disk/casa/sotto") if d == ["/disk/casa/sotto"] \
    else no("dopo.txt = %r (attesa la shell rimasta aperta in /disk/casa/sotto)" % d)
ok("nessun [FAULT]") if "[FAULT]" not in s else no("un [FAULT] sulla seriale")
sys.exit(esito)
PY
E=$?
echo "  fotografie: $D"
[ $E = 0 ] && echo "=== TUTTO A POSTO ($BIT bit) ===" || echo "=== QUALCOSA NON VA ($BIT bit) ==="
exit $E
