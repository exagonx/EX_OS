#!/bin/bash
# =============================================================================
# tools/prova_menu_root.sh - a program of the Start menu with <root=1> starts
# as root after the user's password (pm 0.036, exwin.so 0.040, voce 152; the
# user, 3 December 2026: ExPackage started by a user did not save its
# configuration)
#
#   1  the disk installed from the CD (tools/mkhd.sh): root/root, mario/mario,
#      mario in /boot/amministratori; the menu says <root=1> for ExPackage;
#   2  mario, ExWin, Avvio > Strumenti > ExPackage: "Serve root." asks mario's
#      password; a wrong one: "Password sbagliata.", no ExPackage;
#   3  again with "mario": ExPackage runs, and ps says it is root's;
#   4  mario taken out of /boot/amministratori (sudo from Alt+F1), ExPackage
#      once more: "non ha i privilegi di root", no password asked;
#   5  pm is mario's all along (no "non riesco a tornare"), no [FAULT].
#
#     bash tools/prova_menu_root.sh [dir]              32 bit (dist/exos.iso)
#     EXOS_ARCH=x86_64 bash tools/prova_menu_root.sh   64 bit
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
RADICE=$(pwd)
ARCH="${EXOS_ARCH:-i386}"
[ "${1:-}" = 64 ] && { ARCH=x86_64; shift; }
[ "${1:-}" = 32 ] && shift
D="${1:-/tmp/exos-prove/menuroot-$ARCH}"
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

echo "=== 1. disco installato dal CD ($ARCH) ==="
IMG="$D/hd.img"
sed "s|dist/exos.iso|$ISO|g; s|/tmp/exos-mkhd.log|$D/mkhd.log|g" tools/mkhd.sh > "$D/mkhd.sh"
env -u EXOS_MARCA -u EXOS_NO_FLOPPY -u EXOS_QEMU_EXTRA -u EXOS_RAM \
    EXOS_QEMU=$Q EXOS_ISTANZA=mr$ARCH EXOS_SUPPORTO=cd EXOS_HD="$IMG" bash "$D/mkhd.sh" 256 > "$D/install.log" 2>&1 || {
    no "l'installazione dal CD non e' riuscita (vedi $D/install.log)"
    echo "=== $ok riusciti, $no no ===";
    echo "=== QUALCOSA NON VA ($ARCH) ==="; exit 1; }

echo "=== 2-5. mario avvia ExPackage dal menu ==="
T=/tmp/exos/menuroot-$ARCH
rm -rf "$T"; mkdir -p "$T"
clic() { echo "mon:mouse_button 1; mouse_button 0@${1:-3}"; }
# Avvio > Strumenti > ExPackage, FROM THE KEYBOARD: Ctrl+Esc opens the menu on
# Applicazioni, down twice is Strumenti, right enters it on its first item and
# up wraps to the last, ExPackage. ! Not with the pointer: over a lit menu row
# qemu_drive.py's correction misread it and the click opened "Prova font"
# (step 4, 32 and 64 bit, 3 December 2026)
MENU=("key:ctrl-esc@2" "key:down@1" "key:down@1" "key:right@2" "key:up@1" "key:ret@4")
A=("mario@2" "mario@6" "keymap us@3"
   "echo PRIMA; cat /boot/amministratori; grep -a root /exwin/lib/applicazioni.cfg; echo FINE-PRIMA@3"
   "exwin@25" "key:alt-f5@3"
   "${MENU[@]}" "foto:$T/1-chiede.ppm@1"
   "sbagliata@6" "foto:$T/2-sbagliata.ppm@1" "key:ret@2"
   "key:alt-f1@3" "echo DOPO-NO; ps; echo FINE-DOPO-NO@3" "key:alt-f5@3"
   "${MENU[@]}" "mario@10" "foto:$T/3-partito.ppm@1"
   "key:alt-f1@3" "echo DOPO-SI; ps; echo FINE-DOPO-SI@3"
   "sudo /bin/sh -c 'echo nessuno > /boot/amministratori'@3" "mario@4"
   "echo AMM; cat /boot/amministratori; echo FINE-AMM@2" "key:alt-f5@3"
   "${MENU[@]}" "foto:$T/4-niente.ppm@1" "key:ret@2"
   "key:alt-f1@3" "echo FINE; dmesg | grep -a tornare; echo FINE-FINE@4")
EXOS_QEMU=$Q EXOS_ISTANZA=mr$ARCH EXOS_NO_FLOPPY=1 EXOS_RAM=512M EXOS_MARCA="utente:" \
EXOS_QEMU_EXTRA="$KVM $EXTRA -drive file=$IMG,format=raw,if=ide -nic none" \
    timeout 900 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
L=$(tr -d '\r' < "$D/qemu.log")
tra() { echo "$L" | sed -n "/^$1\$/,/^$2\$/p"; }

tra PRIMA FINE-PRIMA | grep -aq '^mario' && si "mario e' in /boot/amministratori" \
    || no "mario non e' in /boot/amministratori"
tra PRIMA FINE-PRIMA | grep -aq '<root=1>' && si "il menu installato dice <root=1>" \
    || no "il menu installato non ha <root=1>"
tra DOPO-NO FINE-DOPO-NO | grep -aq 'expackage' && no "password sbagliata ma ExPackage gira" \
    || si "password sbagliata: ExPackage non parte"
R=$(tra DOPO-SI FINE-DOPO-SI | grep -a 'expackage' | head -1)
echo "  ps: $R"
echo "$R" | awk '{print $3}' | grep -qx root && si "password giusta: ExPackage gira da root" \
    || no "ExPackage non gira da root: '$R'"
tra DOPO-SI FINE-DOPO-SI | grep -a '/exwin/bin/pm' | awk '{print $3}' | grep -qx mario \
    && si "pm resta di mario" || no "pm non e' di mario: $(tra DOPO-SI FINE-DOPO-SI | grep -a pm)"
tra AMM FINE-AMM | grep -aq '^mario' && no "mario e' ancora amministratore" \
    || si "mario tolto da /boot/amministratori"
tra FINE FINE-FINE | grep -aq 'non riesco a tornare' && no "pm non e' tornato a mario" \
    || si "pm torna sempre a mario"

python3 -I - "$T" "$RADICE/tools" <<'PY'
import re, sys
d, attrezzi = sys.argv[1], sys.argv[2]
sys.path.insert(0, attrezzi)
import trova_testo
def c(n, testo):
    b = open("%s/%s.ppm" % (d, n), "rb").read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+\d+\s", b)
    return len(trova_testo.trova(int(m.group(1)), int(m.group(2)), b[m.end():], testo, tutti=True))
esito = 0
for n, testo, cosa in (("1-chiede", "Serve root.", "la finestra chiede la password di mario"),
                       ("2-sbagliata", "Password sbagliata.", "password sbagliata: lo dice"),
                       ("4-niente", "non ha i privilegi di root", "non amministratore: lo dice")):
    try:
        v = c(n, testo)
    except Exception as e:
        print("  [NO] %s: manca la fotografia (%s)" % (cosa, e)); esito = 1; continue
    print("  [%s] %s" % ("OK" if v else "NO", cosa))
    if not v: esito = 1
sys.exit(esito)
PY
[ $? = 0 ] && ok=$((ok+3)) || no=$((no+1))
grep -a "\[FAULT\]" /tmp/exos/serialmr$ARCH.txt > /dev/null 2>&1 && no "un [FAULT] sulla seriale" || si "nessun [FAULT]"

for p in "$T"/*.ppm; do
    [ -f "$p" ] || continue
    python3 tools/ppm2png.py "$p" "$D/$(basename "${p%.ppm}").png" > /dev/null 2>&1 && rm -f "$p"
done
rm -f "$IMG"
echo "  fotografie: $D"
echo "=== $ok riusciti, $no no ($ARCH) ==="
[ $no = 0 ] && echo "=== TUTTO A POSTO ($ARCH) ===" || echo "=== QUALCOSA NON VA ($ARCH) ==="
[ $no = 0 ]
