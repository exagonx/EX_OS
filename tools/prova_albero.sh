#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_albero.sh - the tree of exwin.so 0.035/0.036 (voce 140)
#
#     tools/prova_albero.sh [32|64]
#
# finestreprova -a on the desktop: a tree like the Start menu (Accessori,
# Internet with Posta inside, Giochi empty folder, Prova). The keys and the
# mouse of a user: Right opens, Down chooses, Enter activates, a double click
# opens and activates, a letter jumps, Prova dragged onto Giochi goes inside,
# a click on Accessori's triangle closes it. F9 makes the program write the
# tree; the test checks the events and the shape. Photos in
# /tmp/exos-prove/albero-<bit>/.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/albero-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=albero$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM $CPU"
SER=/tmp/exos/serialalbero$BIT.txt; rm -f "$SER"
CLIC="mon:mouse_button 1; mouse_button 0"
timeout 600 python3 tools/qemu_drive.py "exwin@15" "key:alt-f1@2" \
    "/exwin/bin/finestreprova -a 300 &@1" "key:alt-f5@4" "foto:$D/1-prima.ppm@1" \
    "key:right@1" "key:down@1" "key:down@1" "key:down@1" "key:ret@1" \
    "key:up@1" \
    "punta:Internet@1" "mon:mouse_button 1; mouse_button 0; mouse_button 1; mouse_button 0@1" \
    "key:p@1" "foto:$D/2-aperto.ppm@1" \
    "punta:Prova@1" "mon:mouse_button 1; mouse_move 0 -6; mouse_move 0 -6; mouse_move 0 -6@1" \
    "foto:$D/3-trascina.ppm@1" "mon:mouse_button 0@1" \
    "punta:Accessori|-64,0@1" "$CLIC@1" \
    "foto:$D/4-dopo.ppm@1" "key:f9@3" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "PUNTA:" "$D/qemu.log" | sed 's/^/    /'
echo "=== albero ($BIT bit) ==="
python3 -I - "$D/seriale.txt" "$D" <<'PY'
import sys, re
ser, d = sys.argv[1], sys.argv[2]
righe = []
for r in open(ser, errors="replace"):
    r = re.sub(r"^.*?\[PID \d+\] ", "", r.rstrip("\n"))
    if r.startswith("ALBERO") and r not in righe[-1:]:
        righe.append(r)
for r in righe: print("    " + r)
esito = 0
def giudica(vero, testo):
    global esito
    print("  [%s]  %s" % ("OK" if vero else "NO", testo))
    if not vero: esito = 1
def ha(t): return t in righe
def dopo(a, b):
    try: return righe.index(b, righe.index(a) + 1) > righe.index(a)
    except ValueError: return False
giudica(ha("ALBERO pronto") and not any("errore" in r for r in righe),
        "l'albero si crea; insert in testa, niente spostamento dentro se stesso, conta dopo remove")
giudica(ha("ALBERO aperta Accessori"), "Destra apre Accessori")
giudica(dopo("ALBERO scelta Calcolatrice", "ALBERO scelta Editor") and ha("ALBERO scelta Internet"),
        "Giu' scende nei figli e oltre")
giudica(ha("ALBERO attivata Internet"), "Invio attiva")
giudica(righe.count("ALBERO attivata Internet") >= 2 and ha("ALBERO aperta Internet"),
        "doppio clic su Internet: si apre e si attiva")
giudica(ha("ALBERO scelta Posta"), "la lettera p va a Posta")
giudica(ha("ALBERO spostata Prova"), "Prova trascinata su Giochi")
giudica(ha("ALBERO chiusa Accessori") and not ha("ALBERO aperta Prova"),
        "il triangolo chiude Accessori e l'evento dice quale ramo (ex_tree_event_item)")
s = [r for r in righe if r.startswith("ALBERO struttura ")]
atteso = "ALBERO struttura Accessori-(Calcolatrice,Editor),Internet+(Exilla,Posta-(Exbird)),Giochi+(Prova)"
giudica(s and s[-1] == atteso, "la forma dell'albero alla fine (Accessori chiuso dal triangolo, Prova in Giochi)")
if s and s[-1] != atteso: print("        attesa:  " + atteso + "\n        trovata: " + s[-1])
giudica(ha("ALBERO scelto Prova (dato 0) voci 9"), "scelta e numero di voci")
print("=== %s (foto in %s) ===" % ("TUTTO A POSTO" if esito == 0 else "QUALCOSA NON VA", d))
sys.exit(esito)
PY
