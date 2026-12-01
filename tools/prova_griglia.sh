#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_griglia.sh - the grid of exwin.so 0.034 (voce 141)
#
#     tools/prova_griglia.sh [32|64]
#
# In QEMU, on the desktop of dist/exos.iso (or exos64.iso), finestreprova -g
# opens a grid "Frutta" (Nome text, Pezzi integer, Prezzo decimal, Data date,
# Pagato yes/no, F with the letters) and the keys and the mouse of a user:
# typing in a cell, Enter, a wrong value (abc in an integer: the editor
# stays, Esc), a value the program refuses (Pezzi -5), a date typed D/M/YYYY,
# a decimal with a comma, Space on a check box, a double click and text
# added, a header clicked, a column edge dragged wider, Ctrl+V of two rows of
# two cells (a row is added). F9 makes the program write every cell; the
# test checks them. Photos in /tmp/exos-prove/griglia-<bit>/.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/griglia-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=griglia$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM $CPU"
SER=/tmp/exos/serialgriglia$BIT.txt; rm -f "$SER"
CLIC="mon:mouse_button 1; mouse_button 0"
timeout 600 python3 tools/qemu_drive.py "exwin@15" "key:alt-f1@2" \
    "/exwin/bin/finestreprova -g 300 &@1" "key:alt-f5@4" "foto:$D/1-prima.ppm@1" \
    "punta:Mele@1" "$CLIC@1" \
    "key:right@1" "key:1,2,ret@1" \
    "key:a,b,c,ret@1" "foto:$D/2-sbagliato.ppm@1" "key:esc@1" \
    "key:minus,5,ret@1" \
    "key:up@1" "key:right,right@1" "key:3,slash,1,2,slash,2,0,2,6,ret@1" \
    "key:left@1" "key:2,comma,7,5,ret@1" \
    "key:up,up,right,right@1" "key:spc@1" \
    "punta:Pere@1" "mon:mouse_button 1; mouse_button 0; mouse_button 1; mouse_button 0@1" \
    "key:spc,r,o,s,s,e,ret@1" \
    "punta:Prezzo@1" "$CLIC@1" \
    "punta:Nome|60,0@1" "mon:mouse_button 1; mouse_move 20 0; mouse_move 20 0; mouse_button 0@1" \
    "punta:Fichi@1" "$CLIC@1" "key:ctrl-v@2" \
    "foto:$D/3-dopo.ppm@1" "key:f9@3" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "PUNTA:" "$D/qemu.log" | sed 's/^/    /'
echo "=== griglia ($BIT bit) ==="
grep -a "\[PID [0-9]*\] GRIGLIA" "$D/seriale.txt" | sed 's/^.*\] //' | grep -v "GRIGLIA cella\|GRIGLIA larghezza" | sed 's/^/    /'

python3 -I - "$D/seriale.txt" "$D" <<'PY'
import sys, re
ser, d = sys.argv[1], sys.argv[2]
# log_seriale puts "[PID n] " in front; printf's copy has none
righe = []
for r in open(ser, errors="replace"):
    r = re.sub(r"^.*?\[PID \d+\] ", "", r.rstrip("\n"))
    if r.startswith("GRIGLIA") and r not in righe[-1:]:
        righe.append(r)
celle = {}
for r in righe:
    m = re.match(r"GRIGLIA cella (\d+) (\d+) \[(.*)\]$", r)
    if m: celle[(int(m.group(1)), int(m.group(2)))] = m.group(3)
larg = {}
for r in righe:
    m = re.match(r"GRIGLIA larghezza (\d+) (\d+)", r)
    if m: larg[int(m.group(1))] = int(m.group(2))
esito = 0
def giudica(vero, testo):
    global esito
    print("  [%s]  %s" % ("OK" if vero else "NO", testo))
    if not vero: esito = 1
def ha(t): return any(r == t for r in righe)
attese = [
    ["Mele", "12", "1.5", "2026-11-30", "0", ""],
    ["Pere rosse", "10", "2.25", "2026-12-03", "0", ""],
    ["Kiwi", "7", "2.75", "2026-12-01", "", ""],
    ["Uva", "9", "", "", "", ""],
]
giudica("GRIGLIA pronta" in righe and not any("errore" in r for r in righe),
        "la griglia si crea; tre in Pezzi e il 31 febbraio rifiutati dal programma")
giudica(ha("GRIGLIA cambiata 0 1 12") and ha("GRIGLIA scelta 1 1"),
        "12 scritto in Pezzi, Invio conferma e scende")
giudica(celle.get((1, 1)) == "10", "abc in un intero non entra, Esc lo butta (resta 10)")
giudica(ha("GRIGLIA rifiuto 1 1 -5"), "il controllo del programma rifiuta -5")
giudica(ha("GRIGLIA cambiata 1 3 2026-12-03"), "3/12/2026 diventa 2026-12-03")
giudica(ha("GRIGLIA cambiata 2 2 2.75"), "2,75 diventa 2.75")
giudica(ha("GRIGLIA cambiata 0 4 0"), "Spazio gira la casella si/no")
giudica(ha("GRIGLIA cambiata 1 0 Pere rosse"), "doppio clic: si scrive in fondo al testo della cella")
giudica(ha("GRIGLIA intestazione 2"), "il clic sull'intestazione Prezzo")
giudica(larg.get(0, 0) > 120, "il bordo di Nome trascinato: larga %d (era 120)" % larg.get(0, 0))
giudica(len(celle) == 4 * 6, "Ctrl+V aggiunge una riga: %d celle (attese 24)" % len(celle))
tutte = all(celle.get((r, c)) == attese[r][c] for r in range(4) for c in range(6))
giudica(tutte, "ogni cella come attesa")
if not tutte:
    for r in range(4):
        print("        riga %d: %s" % (r, [celle.get((r, c)) for c in range(6)]))
giudica(ha("GRIGLIA tipi pezzi=12 prezzo*100=150"), "ex_grid_get_int ed ex_grid_get_double")
print("=== %s (foto in %s) ===" % ("TUTTO A POSTO" if esito == 0 else "QUALCOSA NON VA", d))
sys.exit(esito)
PY
