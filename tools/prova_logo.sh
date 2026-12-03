#!/bin/bash
# =============================================================================
# tools/prova_logo.sh - the boot logo with its bar and the graphical login
# (kernel 0.378, login 0.009, accesso 0.001, wserver 0.025, sh 0.020; voce
# 150, the user, 3 December 2026)
#
#   A  the CD: the logo with the bar while it boots, then the desktop as root
#      (no login on the CD), "LOGO: tolto (grafica)" on the serial;
#   B  the disk installed from the CD (tools/mkhd.sh, root/root mario/mario):
#      logo and bar, the login window; mario/mario -> mario's desktop, and ps
#      says wserver and pm are mario's, accesso root's; Avvio > Esci -> the
#      login window again; "Riga di comando" -> the text login on console 0;
#   C  the same disk, Esc during the logo: the text login, no accesso.
#
#     bash tools/prova_logo.sh [32|64] [dir]
#
# ! EXOS_LOGO=1: without it tools/qemu_drive.py presses Esc while the logo is
# up (every other test wants the text).
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
RADICE=$(pwd)
ARCH="${EXOS_ARCH:-i386}"
[ "${1:-}" = 64 ] && { ARCH=x86_64; shift; }
[ "${1:-}" = 32 ] && shift
D="${1:-/tmp/exos-prove/logo-$ARCH}"
rm -rf "$D"; mkdir -p "$D"
if [ "$ARCH" = x86_64 ]; then
    ISO=dist/exos64.iso; Q=qemu-system-x86_64; EXTRA="-cpu qemu64"
else
    ISO=dist/exos.iso;   Q=qemu-system-i386;   EXTRA=""
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
T=/tmp/exos/logo-$ARCH
rm -rf "$T"; mkdir -p "$T"
clic() { echo "mon:mouse_button 1; mouse_button 0@${1:-3}"; }

# c FOTO TESTO: is the text on the photo
c_e() {
    python3 -I - "$1" "$2" "$RADICE/tools" <<'PY'
import re, sys
foto, testo, attrezzi = sys.argv[1:4]
sys.path.insert(0, attrezzi)
import trova_testo
try:
    b = open(foto, "rb").read()
except OSError:
    sys.exit(2)
m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+\d+\s", b)
sys.exit(0 if trova_testo.trova(int(m.group(1)), int(m.group(2)), b[m.end():], testo, tutti=True) else 1)
PY
}

# logo FOTO...: how many photos show the logo (a crystal in the middle of
# the night blue) and how wide the bar grows, as "n w1 w2 ..."
logo_e_barra() {
    python3 -I - "$@" <<'PY'
import re, sys
n = 0; barre = []
for foto in sys.argv[1:]:
    try:
        b = open(foto, "rb").read()
    except OSError:
        continue
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+\d+\s", b)
    w, h = int(m.group(1)), int(m.group(2)); p = b[m.end():]
    px = lambda x, y: p[(y * w + x) * 3:(y * w + x) * 3 + 3]
    # the night blue around it, and something bright in the middle
    fondo = px(5, 5)
    if fondo[2] < fondo[0] or max(fondo) > 60:
        continue
    chiari = sum(1 for y in range(h // 4, h // 2, 4) for x in range(w // 3, 2 * w // 3, 4)
                 if sum(px(x, y)) > 300)
    if chiari < 20:
        continue
    n += 1
    # the bar: its frame is a long bright run in the lower part; the filled
    # part is counted on the row in the middle of the frame
    righe = []
    for y in range(h // 2, h - 4):
        run = best = 0
        for x in range(w):
            if sum(px(x, y)) > 250:
                run += 1; best = max(best, run)
            else:
                run = 0
        if best >= 150:
            righe.append(y)
    larga = 0
    # only the lowest frame (the logo has long bright lines too)
    righe = [y for y in righe if y >= (righe[-1] - 30 if righe else 0)]
    if len(righe) >= 2:
        y = (righe[0] + righe[-1]) // 2
        larga = max(0, sum(1 for x in range(w) if sum(px(x, y)) > 250) - 2)
    barre.append(larga)
print(n, " ".join(str(v) for v in barre))
PY
}

# ---------------------------------------------------------------------------
echo "=== A. il CD: logo, barra, scrivania di root ($ARCH) ==="
A=("raffica:$T/a|24|0.5" "foto:$T/a-fine.ppm@40")
EXOS_LOGO=1 EXOS_QEMU=$Q EXOS_ISTANZA=lg$ARCH EXOS_NO_FLOPPY=1 EXOS_CDROM=$ISO EXOS_RAM=512M \
EXOS_MARCA="LOGO: acceso" EXOS_QEMU_EXTRA="$KVM $EXTRA -nic none" \
    timeout 400 python3 tools/qemu_drive.py "${A[@]}" > "$D/a-qemu.log" 2>&1
cp /tmp/exos/seriallg$ARCH.txt "$D/a-seriale.txt" 2>/dev/null
R=$(logo_e_barra "$T"/a0*.ppm)
echo "  logo in $(echo $R | cut -d' ' -f1) foto, barra: $(echo $R | cut -d' ' -f2-)"
[ "$(echo $R | cut -d' ' -f1)" -gt 0 ] 2>/dev/null && si "il logo si vede durante l'avvio" || no "il logo non si vede"
python3 -c "import sys; v=[int(x) for x in sys.argv[1:]]; sys.exit(0 if len(v) > 1 and v[-1] > v[0] else 1)" \
    $(echo $R | cut -d' ' -f2-) && si "la barra cresce" || no "la barra non cresce"
c_e "$T/a-fine.ppm" "Avvio" && si "dopo il logo la scrivania" || no "dopo il logo niente scrivania"
grep -aq "LOGO: tolto (grafica)" "$D/a-seriale.txt" && si "il logo lascia il posto alla grafica" \
    || no "il logo non se ne va per la grafica: $(grep -a 'LOGO:' "$D/a-seriale.txt" | tr '\n' ' ')"

# ---------------------------------------------------------------------------
echo "=== B. il disco installato: accesso grafico ($ARCH) ==="
IMG="$D/hd.img"
sed "s|dist/exos.iso|$ISO|g; s|/tmp/exos-mkhd.log|$D/mkhd.log|g" tools/mkhd.sh > "$D/mkhd.sh"
env -u EXOS_MARCA -u EXOS_NO_FLOPPY -u EXOS_QEMU_EXTRA -u EXOS_RAM -u EXOS_LOGO \
    EXOS_QEMU=$Q EXOS_ISTANZA=lh$ARCH EXOS_SUPPORTO=cd EXOS_HD="$IMG" bash "$D/mkhd.sh" 256 > "$D/install.log" 2>&1 || {
    no "l'installazione dal CD non e' riuscita (vedi $D/install.log)"
    echo "=== $ok riusciti, $no no ($ARCH) ==="; echo "=== QUALCOSA NON VA ($ARCH) ==="; exit 1; }
cp "$IMG" "$D/hd-pulito.img"

B=("raffica:$T/b|16|0.5"
   "aspetta:la finestra dell'accesso@120" "foto:$T/b1-accesso.ppm@3"
   "mario@n1" "key:tab@1" "mario@15" "foto:$T/b2-scrivania.ppm@1"
   "key:alt-f2@3" "root@2" "root@5" "keymap us@3" "cls@1" "ps | grep -a exwin@4" "foto:$T/b2b-ps.ppm@1" "key:alt-f5@3"
   "punta:Avvio@1" "$(clic 3)" "punta:Esci@1" "$(clic 3)" "foto:$T/b3-esci.ppm@1"
   "punta:Esci@1" "$(clic 8)"
   "aspetta:la finestra dell'accesso@60" "foto:$T/b4-di-nuovo.ppm@3"
   "punta:Riga di comando@1" "$(clic 8)" "foto:$T/b5-testo.ppm@1")
EXOS_LOGO=1 EXOS_QEMU=$Q EXOS_ISTANZA=lb$ARCH EXOS_NO_FLOPPY=1 EXOS_RAM=512M EXOS_MARCA="LOGO: acceso" \
EXOS_QEMU_EXTRA="$KVM $EXTRA -drive file=$IMG,format=raw,if=ide -nic none" \
    timeout 600 python3 tools/qemu_drive.py "${B[@]}" > "$D/b-qemu.log" 2>&1
cp /tmp/exos/seriallb$ARCH.txt "$D/b-seriale.txt" 2>/dev/null
L=$(tr -d '\r' < "$D/b-qemu.log")
R=$(logo_e_barra "$T"/b0*.ppm)
echo "  logo in $(echo $R | cut -d' ' -f1) foto, barra: $(echo $R | cut -d' ' -f2-)"
[ "$(echo $R | cut -d' ' -f1)" -gt 0 ] 2>/dev/null && si "il disco: il logo si vede" || no "il disco: il logo non si vede"
c_e "$T/b1-accesso.ppm" "Accedi" && si "la finestra dell'accesso" || no "niente finestra dell'accesso"
c_e "$T/b2-scrivania.ppm" "Avvio" && si "mario entra nella scrivania" || no "mario non arriva alla scrivania"
# ! ps FROM THE PHOTO: console 1 does not go to the serial. The owner is the
# word on the same row as the program.
python3 -I - "$T/b2b-ps.ppm" "$RADICE/tools" <<'PY'
import re, sys
foto, attrezzi = sys.argv[1:3]
sys.path.insert(0, attrezzi)
import trova_testo
b = open(foto, "rb").read()
m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+\d+\s", b)
w, h, p = int(m.group(1)), int(m.group(2)), b[m.end():]
def righe(t):
    return [y for x, y in trova_testo.trova(w, h, p, t, tutti=True)]
esito = 0
for prog, chi, cosa in (("/exwin/bin/wserver", "mario", "wserver della sessione e' di mario"),
                        ("/exwin/bin/pm", "mario", "pm e' di mario"),
                        ("/exwin/bin/accesso", "root", "accesso e' di root")):
    ok = bool(set(righe(prog)) & set(righe(chi)))
    print("  [%s] %s" % ("OK" if ok else "NO", cosa))
    esito |= 0 if ok else 1
sys.exit(esito)
PY
[ $? = 0 ] && ok=$((ok+3)) || no=$((no+1))
grep -aq "accesso: mario e' uscito" "$D/b-seriale.txt" && si "Esci chiude la sessione" || no "la sessione non si chiude con Esci"
c_e "$T/b4-di-nuovo.ppm" "Accedi" && si "dopo Esci di nuovo l'accesso" || no "dopo Esci niente accesso"
grep -aq "accesso: riga di comando" "$D/b-seriale.txt" && si "Riga di comando lascia l'accesso grafico" \
    || no "Riga di comando non torna al testo"
c_e "$T/b5-testo.ppm" "utente" && si "sulla console 0 l'accesso in testo" || no "niente accesso in testo"

# ---------------------------------------------------------------------------
echo "=== C. Esc durante il logo: l'accesso in testo ($ARCH) ==="
cp "$D/hd-pulito.img" "$IMG"
C=("aspetta:utente:@120" "foto:$T/c1-testo.ppm@2")
EXOS_QEMU=$Q EXOS_ISTANZA=lc$ARCH EXOS_NO_FLOPPY=1 EXOS_RAM=512M EXOS_MARCA="LOGO: acceso" \
EXOS_QEMU_EXTRA="$KVM $EXTRA -drive file=$IMG,format=raw,if=ide -nic none" \
    timeout 300 python3 tools/qemu_drive.py "${C[@]}" > "$D/c-qemu.log" 2>&1
cp /tmp/exos/seriallc$ARCH.txt "$D/c-seriale.txt" 2>/dev/null
grep -aq "LOGO: tolto (testo)" "$D/c-seriale.txt" && si "Esc toglie il logo" || no "Esc non toglie il logo"
grep -aq "accesso: la finestra" "$D/c-seriale.txt" && no "dopo Esc parte lo stesso l'accesso grafico" \
    || si "dopo Esc niente accesso grafico"
c_e "$T/c1-testo.ppm" "utente" && si "dopo Esc l'accesso in testo" || no "dopo Esc niente accesso in testo"

for f in a-seriale.txt b-seriale.txt c-seriale.txt; do
    grep -a "\[FAULT\]" "$D/$f" > /dev/null 2>&1 && no "un [FAULT] in $f"
done
for p in "$T"/*.ppm; do
    [ -f "$p" ] || continue
    python3 tools/ppm2png.py "$p" "$D/$(basename "${p%.ppm}").png" > /dev/null 2>&1 && rm -f "$p"
done
rm -f "$IMG" "$D/hd-pulito.img"
echo "  fotografie: $D"
echo "=== $ok riusciti, $no no ($ARCH) ==="
[ $no = 0 ] && echo "=== TUTTO A POSTO ($ARCH) ===" || echo "=== QUALCOSA NON VA ($ARCH) ==="
[ $no = 0 ]
