#!/bin/bash
# =============================================================================
# tools/libreoffice-exos/prova-pacchetto.sh - ExOffice installed by netupdate,
# in QEMU, as a user would (voce 144, 5 December 2026)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/libreoffice-exos/prova-pacchetto.sh                  64 bit
#     EXOS_ARCH=i386 tools/libreoffice-exos/prova-pacchetto.sh   32 bit
#     tools/libreoffice-exos/prova-pacchetto.sh 32|64 [/folder]  the same
#
# On a disk installed from the CD, with dist/netinst(_64) served at
# 10.0.2.100 by tools/prova_netupdate_http.py:
#   -  netupdate -check -yes -noverifica (brings netupdate 0.062 itself);
#   1. netupdate -install:exoffice -yes: the package and what it wants
#      ([qt5], [icu], [nss], [python]...) in the register;
#   2. the Ufficio group in the Start menu: seven entries;
#   3. the office formats open with ExOffice (/boot/tipi.cfg);
#   4. /exwin/app/exoffice/writer from the desktop: the first start makes the
#      profile, then Writer's window (photo); Esc closes the welcome, the
#      keys write in the document (photo);
#   5. netupdate -remove:exoffice -yes: the Ufficio entries go away.
# Photos in <dir>/foto.
# =============================================================================
# ! 32 AND 64 ARE THE BITS, NOT A FOLDER (15 December 2026): "prova-pacchetto.sh
# 32" made ./32 inside the project - a 6 GB disk and a whole netinst, 1.8 GB
# each for 32 and 64, staged by git add. A folder must be absolute: this
# script runs rm -rf on it, and a relative name lands in the project.
case "${1:-}" in
    32) EXOS_ARCH=i386; shift ;;
    64) EXOS_ARCH=x86_64; shift ;;
esac
case "${1:-/}" in
    /*) ;;
    *) echo "uso: $0 [32|64] [/cartella/assoluta]  (non \"$1\": rm -rf la cancella)" >&2; exit 1 ;;
esac
cd "$(dirname "$0")/../.." || exit 1
RADICE=$PWD
ARCH="${EXOS_ARCH:-x86_64}"
D="${1:-/tmp/exos-prove/exoffice-$ARCH}"
rm -rf "$D"; mkdir -p "$D/foto"
if [ "$ARCH" = x86_64 ]; then
    ISO=dist/exos64.iso; Q=qemu-system-x86_64; EXTRA="-cpu qemu64"; REPO=dist/netinst_64
else
    ISO=dist/exos.iso;   Q=qemu-system-i386;   EXTRA="";            REPO=dist/netinst
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
[ -f "$REPO/pacchetti/exoffice.txt" ] ||
    { echo "$REPO non ha [exoffice]: make tools64 / tools, poi make netinst64 / netinst" >&2; exit 1; }
[ -w /dev/kvm ] && EXTRA="$EXTRA -enable-kvm"

ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
diversi() {     # changed sampled pixels between two pictures (a percentage, or "punti")
    python3 - "$@" <<'PY'
import sys
def pixel(n):
    return open(n, 'rb').read().split(maxsplit=4)[4]
try:
    a, b = pixel(sys.argv[1]), pixel(sys.argv[2])
except (OSError, IndexError):
    print(0); sys.exit()
n = min(len(a), len(b)) // 3
c = sum(1 for i in range(0, n, 5) if a[3 * i:3 * i + 3] != b[3 * i:3 * i + 3]) * 5
print(c if len(sys.argv) > 3 else c * 100 // max(n, 1))
PY
}

echo "=== disco installato dal CD ($ARCH) ==="
IMG="$D/hd.img"
sed "s|dist/exos.iso|$ISO|g; s|/tmp/exos-mkhd.log|$D/mkhd.log|g" tools/mkhd.sh > "$D/mkhd.sh"
# 6 GB: ExOffice with Qt, Python, ICU and NSS is about 1.5 GB
env -u EXOS_MARCA -u EXOS_NO_FLOPPY -u EXOS_QEMU_EXTRA -u EXOS_RAM \
    EXOS_QEMU=$Q EXOS_ISTANZA=xo$ARCH EXOS_SUPPORTO=cd EXOS_HD="$IMG" bash "$D/mkhd.sh" 6144 > "$D/install.log" 2>&1 || {
    no "l'installazione dal CD non e' riuscita (vedi $D/install.log)"
    echo "=== $ok riusciti, $no no ==="; exit 1; }

NOME=$(basename "$REPO")
mkdir -p "$D/srv"
# ! SYMBOLIC LINKS: /tmp is another filesystem (see prova_menu_netupdate.sh)
cp -as "$RADICE/$REPO" "$D/srv/$NOME" || exit 1
printf 'exec python3 %s/tools/prova_netupdate_http.py %s\n' "$RADICE" "$D/srv" > "$D/http.sh"
chmod +x "$D/http.sh"

F=/tmp/exos/foto-xo$ARCH; rm -rf "$F"; mkdir -p "$F"
EXOS_QEMU=$Q EXOS_ISTANZA=xo$ARCH EXOS_NO_FLOPPY=1 EXOS_RAM=3072M EXOS_MARCA="utente:" \
EXOS_QEMU_EXTRA="$EXTRA -drive file=$IMG,format=raw,if=ide -nic user,model=e1000,guestfwd=tcp:10.0.2.100:80-cmd:$D/http.sh" \
    timeout 9000 python3 tools/qemu_drive.py "root@2" "root@6" "keymap us@3" \
    "echo tipo = HTTP > /boot/netupdate.cnf@2" "echo url = 10.0.2.100/$NOME >> /boot/netupdate.cnf@2" \
    "netupdate -check -yes -noverifica@~1800" \
    "netupdate -version@3" \
    "echo INIZIO-INSTALLA@2" \
    "netupdate -install:exoffice -yes@~5400" \
    "echo INIZIO-REGISTRO@2" "netupdate -registro@~120" \
    "echo INIZIO-MENU@2" "grep -i ufficio /exwin/lib/applicazioni.cfg@5" "grep exoffice /exwin/lib/applicazioni.cfg@5" \
    "echo INIZIO-TIPI@2" "cat /boot/tipi.cfg@3" \
    "echo INIZIO-FINESTRA@2" \
    "exwin@14" "key:alt-f5@4" "foto:$F/fondo.ppm@2" "key:alt-f1@2" \
    "/exwin/app/exoffice/writer &@1" "key:alt-f5@${PAUSA_AVVIO:-240}" \
    "foto:$F/writer.ppm@2" "key:esc@5" "foto:$F/documento.ppm@2" \
    "key:c,i,a,o,spc,e,x,o,f,f,i,c,e@4" "foto:$F/scritto.ppm@2" \
    "key:alt-f1@2" "cat /root/.exoffice/exoffice.log@3" "ps@3" \
    "echo INIZIO-TOGLI@2" \
    "netupdate -remove:exoffice -yes@~600" \
    "echo INIZIO-DOPO@2" "grep -c exoffice /exwin/lib/applicazioni.cfg@5" \
    "echo FINE-XO@2" "sync@5" > "$D/giro.log" 2>&1
tr -d '\r' < "$D/giro.log" | sed 's/\x1b\[[0-9;]*m//g' | sed -n '/^=== seriale dal prompt/,$p' > "$D/giro.txt"
T="$D/giro.txt"
tratto() { sed -n "/> echo $1/,/> echo $2/p" "$T"; }
tratto INIZIO-INSTALLA INIZIO-REGISTRO > "$D/installa.txt"
tratto INIZIO-REGISTRO INIZIO-MENU > "$D/registro.txt"
tratto INIZIO-MENU INIZIO-TIPI > "$D/menu.txt"
tratto INIZIO-TIPI INIZIO-FINESTRA > "$D/tipi.txt"
tratto INIZIO-FINESTRA INIZIO-TOGLI > "$D/finestra.txt"
tratto INIZIO-DOPO FINE-XO > "$D/dopo.txt"
for f in "$F"/*.ppm; do python3 tools/ppm2png.py "$f" "$D/foto/$(basename "${f%.ppm}").png" > /dev/null 2>&1; done
grep -a "netupdate 0\.\|exoffice\|Installo\|installat" "$D/installa.txt" | sed 's/^/      /' | head -12

mancano=""
for p in exoffice qt5 icu nss nspr fontconfig python; do
    grep -aq "^  $p  *[0-9]" "$D/registro.txt" || mancano="$mancano $p"
done
[ -z "$mancano" ] && si "1. [exoffice] e cio' che vuole nel registro" \
    || no "1. mancano nel registro:$mancano ($D/registro.txt, $D/installa.txt)"
n=$(grep -ac "exwin/app/exoffice/" "$D/menu.txt")
[ "$n" -ge 7 ] && si "2. il gruppo Ufficio nel menu: $n voci" || no "2. nel menu $n voci di ExOffice invece di 7 ($D/menu.txt)"
grep -aq "odt.*exoffice\|exoffice.*odt" "$D/tipi.txt" && si "3. i documenti .odt si aprono con ExOffice" \
    || no "3. .odt non va a ExOffice ($D/tipi.txt)"
c=$(diversi "$F/fondo.ppm" "$F/writer.ppm")
[ "${c:-0}" -ge 20 ] && si "4. la finestra di Writer dal lanciatore: $c% dello schermo ($D/foto/writer.png)" \
    || no "4. Writer non si vede: $c% ($D/foto/writer.png, $D/finestra.txt)"
c=$(diversi "$F/documento.ppm" "$F/scritto.ppm" punti)
[ "${c:-0}" -ge 200 ] && si "4. la tastiera scrive nel documento ($c punti, $D/foto/scritto.png)" \
    || no "4. le lettere non si vedono ($D/foto/scritto.png)"
n=$(grep -a "^[0-9]" "$D/dopo.txt" | tail -1)
[ "${n:-1}" = 0 ] && si "5. -remove:exoffice toglie il gruppo Ufficio" || no "5. dopo -remove restano $n righe di ExOffice nel menu ($D/dopo.txt)"
grep -a "\[FAULT\]\|KERNEL PANIC" /tmp/exos/serialxo$ARCH.txt > /dev/null 2>&1 && no "un [FAULT] sulla seriale"
echo "=== $ok riusciti, $no no ==="
[ $no = 0 ]
