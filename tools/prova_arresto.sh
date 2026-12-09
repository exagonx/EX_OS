#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_arresto.sh [32|64] - the shutdown asks first (voce 169: pm's
# confirmation with a 3 s countdown, /bin/shutdown 0.002, the shell's
# reboot/halt/poweroff/shutdown through /bin)
#
#     bash tools/prova_arresto.sh 32      (dist/exos.iso)
#     bash tools/prova_arresto.sh 64      (dist/exos64.iso)
#
# From the CD (800x600), QEMU with -no-reboot (a power off ends it):
#   1. console: shutdown, Esc in the countdown -> "Annullato.", still alive;
#   2. console: reboot (the shell runs /bin/reboot), n -> "Annullato.";
#   3. console: shutdown -x shows the usage with -f (Invio would really go);
#   4. ExWin: Avvio > Spegni: the countdown (photo), Esc cancels;
#   5. Prova font open, Avvio > Riavvia: "Programmi aperti: Prova font",
#      no countdown, the Annulla button;
#   6. Avvio > Esci with Prova font open: "Chiudi i programmi ed esci":
#      fontprova closes itself, the desktop goes, the console is back;
#   7. a second boot (after Esci exwin will not start again), Spegni untouched: after 3 s the machine powers
#      off by itself (QEMU ends, "pm: spegnimento" on the serial).
# Photographs in /tmp/exos-prove/arresto-<bit>.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/arresto-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=arresto$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
export EXOS_QEMU_EXTRA="$KVM $CPU"
SER=/tmp/exos/serialarresto$BIT.txt; rm -f "$SER"
F=/tmp/exos/arresto$BIT
rm -f "$F"-*.ppm

clic() { echo "mon:mouse_button 1;mouse_button 0@${1:-3}"; }
# a click and, ~1.2 s later, a key, in one burst of monitor commands (no 2 s
# drain in between): 12 harmless "info status" are the pause
clic_poi() { echo "mon:mouse_button 1;mouse_button 0$(printf ';info status%.0s' $(seq 12));sendkey $1@${2:-3}"; }
AVVIO=("punta:Avvio@1" "$(clic 3)")
# ! TIMES: every typed line and every key: ends with a 2 s drain of the
# monitor (qemu_drive), so "shutdown@0" puts the next key about 2 s after
# Invio - inside the 3 s. A key one command later falls after them, and the
# machine really goes (it did, 8 December 2026, and looked like a kbd bug).
A=("keymap us@3"
   # 1. 2. 3. the console
   "shutdown@0" "key:esc@2" "echo VIVO-1@2"
   "reboot@0" "key:n@2" "echo VIVO-2@2"
   "shutdown -x@2"
   "exwin@14" "key:alt-f5@3"
   # 4. Spegni, Esc ~1.5 s later (the photo is the proof of the countdown)
   "${AVVIO[@]}" "punta:Spegni@1" "$(clic_poi esc 3)" "foto:$F-1.ppm@1"
   # 5. a program open: no countdown, the list, the Annulla button
   "${AVVIO[@]}" "punta:Strumenti|0,0,0,0,280,230,600@1" "$(clic 3)" "punta:Prova font@1" "$(clic 8)"
   "${AVVIO[@]}" "punta:Riavvia@1" "$(clic 6)" "foto:$F-2.ppm@1"
   "punta:Programmi aperti@1" "punta:Chiudi i programmi e riavvia@1"
   "punta:Annulla@1" "$(clic 4)"
   # 6. Esci with the program open
   "${AVVIO[@]}" "punta:Esci@1" "$(clic 3)" "foto:$F-3.ppm@1"
   "punta:Chiudi i programmi ed esci@1" "$(clic 12)"
   "key:alt-f1@2" "echo VIVO-4@2" "ps@2")
timeout 900 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
# 7. a second boot: after Esci the card is in text mode and exwin will not
# start again (see pm, "RIAVVIA STA FRA ESCI E SPEGNI"). Untouched, it goes.
rm -f "$SER"
B=("exwin@14" "key:alt-f5@3"
   "${AVVIO[@]}" "punta:Spegni@1" "$(clic 0.3)" "foto:$F-4.ppm@12"
   "echo NON-SPENTO@3")
timeout 300 python3 tools/qemu_drive.py "${B[@]}" > "$D/qemu2.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale2.txt"

echo "=== Arresto con conferma ($BIT bit) ==="
python3 -I - "$D" <<'PY'
import re, sys
D = sys.argv[1]
s = open(D + "/seriale.txt", "rb").read().decode("latin-1")
q = open(D + "/qemu.log", "rb").read().decode("latin-1")
esito = 0
def ok(t): print("  [OK]  " + t)
def no(t):
    global esito
    print("  [NO]  " + t); esito = 1
def trovato(n, k=1):
    return len([l for l in q.split("\n") if l.startswith("PUNTA: %r" % n) and " in (" in l]) >= k
def dopo(a, b):
    i = s.find(a)
    return i >= 0 and s.find(b, i) >= 0
ok("shutdown: il conto alla rovescia, Esc annulla") if dopo("Spegnimento tra 3 secondi", "Annullato.") and "VIVO-1\n" in s \
    else no("shutdown + Esc")
ok("reboot dalla shell passa per /bin/reboot, n annulla") if dopo("Riavvio tra 3 secondi", "Annullato.") and "VIVO-2\n" in s \
    else no("reboot + n")
ok("shutdown -x: l'uso dice -f") if "subito, senza i 3 secondi" in s else no("l'uso senza -f")
ok("pm: Spegni chiede, Esc annulla") if dopo("pm: spegnimento chiesto, attendo conferma", "pm: arresto annullato") \
    else no("Spegni + Esc")
ok("pm: con un programma aperto Annulla annulla") if s.count("pm: arresto annullato") >= 2 else no("Riavvia + Annulla")
ok("pm: con Prova font aperto elenca i programmi") if trovato("Programmi aperti") and trovato("Chiudi i programmi e riavvia") \
    else no("programmi aperti non elencati")
ok("pm: Esci chiude Prova font e la scrivania") if "VIVO-4" in s and "spegnimento della scrivania" in s \
    else no("Esci con un programma aperto")
i = s.rfind("VIVO-4")
ok("fontprova non c'e' piu'") if i >= 0 and "fontprova" not in s[i:s.find("exwin", i + 10) if s.find("exwin", i + 10) > 0 else None] \
    else no("fontprova ancora in ps")
s2 = open(D + "/seriale2.txt", "rb").read().decode("latin-1")
ok("pm: Spegni non toccato si spegne da solo") if "spegnimento chiesto, attendo conferma" in s2 \
    and "NON-SPENTO" not in s2 and "spengo" in s2 else no("non si e' spento da solo")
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
