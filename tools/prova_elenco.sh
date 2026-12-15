#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_elenco.sh [32|64] - a combo of 300 long entries (voce 175)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# exwin.so 0.046: finestreprova -e on the desktop. The user, 14 December
# 2026: "nel toolkit il select se ha un testo esce fuori dal suo interno se
# e' lungo" - and with the 7896 comuni of a codice fiscale program the
# drop-down ran off the window, every name cut at 31 characters.
# Checked on the screen photos (tools/trova_testo.py) and the serial line:
#   1 closed: the choice ends inside the control, ACCANTO beside it whole
#   2 open: 16 rows (Voce 015 there, Voce 016 not), text inside
#   3 two wheel notches down: the view moves, the choice does not
#   4 a click in the scroll bar's gutter: one page down, still open
#   5 the thumb dragged 100 pixels down: the view follows (row ~154)
#   6 a click on a row chooses it
#   7 "rom" typed fast chooses Roma (RM), "r" again Romano (BG)
#   8 PgDn, End; Space opens with the choice in view, Esc closes
#   9 the 69-letter entry comes back whole (it was cut at 31)
# 4-gola.ppm has the pointer on the list's scroll bar above a text box: it
# must be the arrow, not the I-beam (looked at on the photo).
# Photos in /tmp/exos-prove/elenco-<bit>/.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/elenco-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=elenco$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM $CPU"
SER=/tmp/exos/serialelenco$BIT.txt; rm -f "$SER"
CLIC="mon:mouse_button 1; mouse_button 0"
# COMBO's middle is 30 px into the window; the combo's arrow 209 px right of
# it, the drop-down's scroll bar 210, its rows from 13 px below
timeout 600 python3 tools/qemu_drive.py "exwin@15" "key:alt-f1@2" \
    "/exwin/bin/finestreprova -e 300 &@1" "key:alt-f5@4" "foto:$D/1-chiuso.ppm@1" \
    "punta:COMBO|209,0@1" "$CLIC@2" "foto:$D/2-aperto.ppm@1" \
    "mon:mouse_move 0 0 -1; mouse_move 0 0 -1@2" "foto:$D/3-rotella.ppm@1" \
    "punta:COMBO|210,141@1" "$CLIC@2" "foto:$D/4-gola.ppm@1" \
    "punta:COMBO|210,50@1" "mon:mouse_button 1; mouse_move 0 50; mouse_move 0 50; mouse_button 0@2" \
    "foto:$D/5-trascina.ppm@1" \
    "punta:COMBO|110,69@1" "$CLIC@2" "foto:$D/6-scelta.ppm@1" \
    "mon:sendkey r; sendkey o; sendkey m@3" "mon:sendkey r@2" \
    "key:pgdn@1" "key:end@1" "key:spc@1" "foto:$D/7-spazio.ppm@1" \
    "key:esc@1" "foto:$D/8-esc.ppm@1" "key:f9@3" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
grep -a "PUNTA:" "$D/qemu.log" | sed 's/^/    /'
echo "=== elenco ($BIT bit) ==="
python3 -I - "$D/seriale.txt" "$D" "$PWD/tools" <<'PY'
import sys, re
ser, d, tools = sys.argv[1], sys.argv[2], sys.argv[3]
sys.path.insert(0, tools)
import trova_testo
righe = []
for r in open(ser, errors="replace"):
    r = re.sub(r"^.*?\[PID \d+\] ", "", r.rstrip("\n"))
    if r.startswith("ELENCO") and r not in righe[-1:]:
        righe.append(r)
for r in righe: print("    " + r)
def c_e(foto, testo):
    try: w, h, px = trova_testo.leggi_ppm(d + "/" + foto)
    except OSError: return False
    return len(trova_testo.trova(w, h, px, testo)) > 0
esito = 0
def giudica(vero, testo):
    global esito
    print("  [%s]  %s" % ("OK" if vero else "NO", testo))
    if not vero: esito = 1
scelte = [r.split(" ", 3) for r in righe if r.startswith("ELENCO scelta ")]
giudica("ELENCO pronto" in righe, "finestreprova -e parte con 300 voci")
giudica(c_e("1-chiuso.ppm", "Voce 000") and c_e("1-chiuso.ppm", "ACCANTO")
        and not c_e("1-chiuso.ppm", "non sta"),
        "chiuso: il testo finisce dentro il controllo, ACCANTO intero")
giudica(c_e("2-aperto.ppm", "Voce 015") and not c_e("2-aperto.ppm", "Voce 016")
        and not c_e("2-aperto.ppm", "non sta"),
        "aperto: sedici righe, il testo dentro la tendina")
giudica(c_e("3-rotella.ppm", "Voce 021") and not c_e("3-rotella.ppm", "Voce 005"),
        "la rotella sposta la vista (Voce 006-021)")
giudica(c_e("4-gola.ppm", "Voce 022") and not c_e("4-gola.ppm", "Voce 021"),
        "un clic nella gola sotto il cursore della barra: una pagina giu' (Voce 022-037), aperta")
giudica(c_e("5-trascina.ppm", "Voce 160") and not c_e("5-trascina.ppm", "Voce 037"),
        "il cursore della barra trascinato in giu' porta la vista verso Voce 154-169")
prima = scelte[0] if scelte else None
giudica(prima is not None and 140 <= int(prima[2]) < 180,
        "un clic su una riga la sceglie (%s)" % (" ".join(prima[2:]) if prima else "nessuna scelta"))
giudica(any(s[2] == "250" and s[3] == "Roma (RM)" for s in scelte),
        "rom scritto in fretta sceglie Roma (RM)")
giudica(any(s[2] == "251" for s in scelte), "r di nuovo va a Romano (BG)")
giudica(any(s[2] == "266" for s in scelte) and any(s[2] == "299" for s in scelte),
        "PagGiu' (251 -> 266) e Fine (299)")
giudica(c_e("7-spazio.ppm", "Ultima voce") and not c_e("8-esc.ppm", "Voce 298"),
        "lo spazio apre con la scelta in vista, Esc chiude")
giudica("ELENCO fine sel 299 lunga 69" in righe, "la voce di 69 lettere torna intera")
print("=== %s (foto in %s) ===" % ("TUTTO A POSTO" if esito == 0 else "QUALCOSA NON VA", d))
sys.exit(esito)
PY
