#!/bin/bash
# =============================================================================
# tools/prova_sviluppo.sh - the Sviluppo group of the Start menu, with the
# packages installed by netupdate and started by a real click (voce 165; the
# user, 7 December 2026: "procedi poi pubblica sulla 253 e prova glade dal
# menu")
#
#     tools/prova_sviluppo.sh                  64 bit
#     EXOS_ARCH=i386 tools/prova_sviluppo.sh   32 bit
#     SV_CPU=4 tools/prova_sviluppo.sh         with four processors
#
# On a disk installed from the CD, with dist/netinst(_64) served at
# 10.0.2.100 by tools/prova_netupdate_http.py:
#   1. netupdate -install:glade and -install:gtk4: the packages and what they
#      want in the register;
#   2. the menu: Sviluppo holds EX-IDE, Glade, GTK3 demo, GTK4 demo;
#   3. ExWin, Avvio > Sviluppo > Glade with the mouse: Glade's window
#      (photo), and the program alive in ps; the same for GTK3 demo and
#      GTK4 demo. No launcher, no variable: what the menu starts is
#      /exos/bin/<program> (GLib looks in /exos/share by itself, D34);
#   4. GTK4 demo has ONE title bar, GTK's (voce 168): ExWin's title, drawn
#      in font8x16, is nowhere above the taskbar, but it is IN the taskbar;
#      dragging the headerbar down moves the window (wserver's WIN_MSG_MUOVI:
#      the desktop's blue at y=40, where the headerbar was).
# Photos in <dir>/foto.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
RADICE=$PWD
ARCH="${EXOS_ARCH:-x86_64}"
D="${1:-/tmp/exos-prove/sviluppo-$ARCH}"
rm -rf "$D"; mkdir -p "$D/foto"
if [ "$ARCH" = x86_64 ]; then
    ISO=dist/exos64.iso; Q=qemu-system-x86_64; EXTRA="-cpu qemu64"; REPO=dist/netinst_64
else
    ISO=dist/exos.iso;   Q=qemu-system-i386;   EXTRA="";            REPO=dist/netinst
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
grep -q "^\[glade\]" "$REPO/app.txt" 2>/dev/null ||
    { echo "$REPO non ha [glade]: make tools64 / tools, poi make netinst64 / netinst" >&2; exit 1; }
[ -w /dev/kvm ] && EXTRA="$EXTRA -enable-kvm"
# SV_CPU=4: as many processors as the .253 (Glade stopped at its first
# window there, 7 December 2026, and not in QEMU with one)
EXTRA="$EXTRA -smp ${SV_CPU:-1}"

ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
diversi() {     # changed sampled pixels between two pictures, a percentage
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
print(c * 100 // max(n, 1))
PY
}

echo "=== disco installato dal CD ($ARCH) ==="
IMG="$D/hd.img"
sed "s|dist/exos.iso|$ISO|g; s|/tmp/exos-mkhd.log|$D/mkhd.log|g" tools/mkhd.sh > "$D/mkhd.sh"
env -u EXOS_MARCA -u EXOS_NO_FLOPPY -u EXOS_QEMU_EXTRA -u EXOS_RAM \
    EXOS_QEMU=$Q EXOS_ISTANZA=sw$ARCH EXOS_SUPPORTO=cd EXOS_HD="$IMG" bash "$D/mkhd.sh" 4096 > "$D/install.log" 2>&1 || {
    no "l'installazione dal CD non e' riuscita (vedi $D/install.log)"
    echo "=== $ok riusciti, $no no ==="; exit 1; }

NOME=$(basename "$REPO")
mkdir -p "$D/srv"
# ! SYMBOLIC LINKS: /tmp is another filesystem (see prova_menu_netupdate.sh)
cp -as "$RADICE/$REPO" "$D/srv/$NOME" || exit 1
printf 'exec python3 %s/tools/prova_netupdate_http.py %s\n' "$RADICE" "$D/srv" > "$D/http.sh"
chmod +x "$D/http.sh"

# Avvio, then Sviluppo (the fourth group), then the entry by its name
apri() {
    echo "punta:Avvio@1"; echo "mon:mouse_button 1; mouse_button 0@3"
    echo "punta:Sviluppo@1"; echo "mon:mouse_button 1; mouse_button 0@3"
    echo "punta:$1@1"; echo "mon:mouse_button 1; mouse_button 0@${2:-60}"
}
F=/tmp/exos/foto-sw$ARCH; rm -rf "$F"; mkdir -p "$F"
mapfile -t G < <(
    echo "root@2"; echo "root@6"; echo "keymap us@3"
    echo "echo tipo = HTTP > /boot/netupdate.cnf@2"; echo "echo url = 10.0.2.100/$NOME >> /boot/netupdate.cnf@2"
    echo "netupdate -check -yes -noverifica@~1800"
    echo "echo INIZIO-INSTALLA@2"
    echo "netupdate -install:glade -yes@~1800"
    echo "netupdate -install:gtk4 -yes@~1800"
    echo "echo INIZIO-REGISTRO@2"; echo "netupdate -registro@~120"
    echo "echo INIZIO-MENU@2"; echo "grep -n 'submenu\\|programpath' /exwin/lib/applicazioni.cfg@5"
    echo "echo INIZIO-FINESTRE@2"
    echo "exwin@14"; echo "key:alt-f5@4"; echo "foto:$F/fondo.ppm@2"
    apri Glade 90;          echo "foto:$F/glade.ppm@2"
    echo "key:alt-f1@2"; echo "ps > /tmp/ps1.txt@3"; echo "key:alt-f5@3"
    echo "key:ctrl-q@8";    echo "foto:$F/dopo-glade.ppm@2"
    apri "GTK3 demo" 60;    echo "foto:$F/gtk3.ppm@2"
    echo "key:alt-f1@2"; echo "ps > /tmp/ps2.txt@3"; echo "key:alt-f5@3"
    echo "key:ctrl-q@8"
    apri "GTK4 demo" 60;    echo "foto:$F/gtk4.ppm@2"
    # the headerbar's empty part, right of the title: home, then (560, 50)
    # (the window starts at y 23: y 20 was the desktop)
    for i in 1 2 3 4 5; do echo "mon:mouse_move -600 -600@0"; done
    for i in 1 2; do echo "mon:mouse_move 10 10@0"; done
    for i in 1 2 3; do echo "mon:mouse_move 0 10@0"; done
    for i in $(seq 1 54); do echo "mon:mouse_move 10 0@0"; done
    echo "mon:mouse_button 1@1"
    for i in $(seq 1 12); do echo "mon:mouse_move 0 10@0.1"; done
    echo "mon:mouse_button 0@3"; echo "foto:$F/gtk4-mossa.ppm@2"
    echo "key:alt-f1@2"; echo "ps > /tmp/ps3.txt@3"
    echo "echo INIZIO-PS@2"; echo "cat /tmp/ps1.txt /tmp/ps2.txt /tmp/ps3.txt@3"
    echo "echo FINE-SW@2"; echo "sync@5")
EXOS_QEMU=$Q EXOS_ISTANZA=sw$ARCH EXOS_NO_FLOPPY=1 EXOS_RAM=3072M EXOS_MARCA="utente:" \
EXOS_QEMU_EXTRA="$EXTRA -drive file=$IMG,format=raw,if=ide -nic user,model=e1000,guestfwd=tcp:10.0.2.100:80-cmd:$D/http.sh" \
    timeout 9000 python3 tools/qemu_drive.py "${G[@]}" > "$D/giro.log" 2>&1
tr -d '\r' < "$D/giro.log" | sed 's/\x1b\[[0-9;]*m//g' | sed -n '/^=== seriale dal prompt/,$p' > "$D/giro.txt"
T="$D/giro.txt"
tratto() { sed -n "/> echo $1/,/> echo $2/p" "$T"; }
tratto INIZIO-REGISTRO INIZIO-MENU > "$D/registro.txt"
tratto INIZIO-MENU INIZIO-FINESTRE > "$D/menu.txt"
tratto INIZIO-PS FINE-SW > "$D/ps.txt"
for f in "$F"/*.ppm; do python3 tools/ppm2png.py "$f" "$D/foto/$(basename "${f%.ppm}").png" > /dev/null 2>&1; done

mancano=""
for p in glade gtk3 gtk4 glib cairo pango; do
    grep -aq "^  $p  *[0-9]" "$D/registro.txt" || mancano="$mancano $p"
done
[ -z "$mancano" ] && si "1. glade, gtk3, gtk4 e cio' che vogliono nel registro" \
    || no "1. mancano nel registro:$mancano ($D/registro.txt)"
python3 - "$D/menu.txt" <<'PY' && si "2. Sviluppo: EX-IDE, Glade, GTK3 demo, GTK4 demo" || no "2. il gruppo Sviluppo non e' giusto ($D/menu.txt)"
import re, sys
gruppo, dentro = None, {}
for r in open(sys.argv[1], errors="replace"):
    m = re.search(r"<submenu=([^>]*)>", r)
    if m: gruppo = m.group(1)
    m = re.search(r"<programpath=([^>]*)>", r)
    if m: dentro.setdefault(gruppo, []).append(m.group(1))
s = dentro.get("Sviluppo", [])
vuole = ["/exwin/bin/exide", "/exos/bin/glade", "/exos/bin/gtk3-demo", "/exos/bin/gtk4-demo"]
print("      Sviluppo:", s)
print("      Strumenti:", dentro.get("Strumenti", []))
sys.exit(0 if all(v in s for v in vuole) and "/exwin/bin/exide" not in dentro.get("Strumenti", []) else 1)
PY
for p in glade:glade gtk3:gtk3-demo gtk4:gtk4-demo; do
    foto=${p%%:*}; prog=${p##*:}
    c=$(diversi "$F/fondo.ppm" "$F/$foto.ppm")
    [ "${c:-0}" -ge 10 ] && si "3. $prog dal menu: la finestra ($c% dello schermo, $D/foto/$foto.png)" \
        || no "3. $prog dal menu: niente finestra ($c%, $D/foto/$foto.png)"
    grep -aq "/exos/bin/$prog" "$D/ps.txt" && si "3. $prog e' vivo in ps" || no "3. $prog non e' in ps ($D/ps.txt)"
done
python3 -I - "$F/gtk4.ppm" "$RADICE/tools" <<'PY' && si "4. GTK4 demo: una barra sola, nessun titolo di ExWin" || no "4. GTK4 demo ha ancora il titolo di ExWin ($D/foto/gtk4.png)"
import re, sys
sys.path.insert(0, sys.argv[2])
import trova_testo
b = open(sys.argv[1], "rb").read()
m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+\d+\s", b)
w, h = int(m.group(1)), int(m.group(2))
sys.exit(1 if trova_testo.trova(w, h, b[m.end():], "GTK Demo", tutti=True, zona=(0, 0, w, h - 40)) else 0)
PY
python3 -I - "$F/gtk4.ppm" "$RADICE/tools" <<'PY' && si "4. GTK4 demo e' nella barra delle applicazioni" || no "4. GTK4 demo manca dalla barra delle applicazioni ($D/foto/gtk4.png)"
import re, sys
sys.path.insert(0, sys.argv[2])
import trova_testo
b = open(sys.argv[1], "rb").read()
m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+\d+\s", b)
w, h = int(m.group(1)), int(m.group(2))
sys.exit(0 if trova_testo.trova(w, h, b[m.end():], "GTK Demo", zona=(0, h - 30, w, h)) else 1)
PY
python3 -I - "$F/gtk4.ppm" "$F/gtk4-mossa.ppm" <<'PY' && si "4. trascinata per la headerbar, la finestra scende" || no "4. la headerbar non sposta la finestra ($D/foto/gtk4-mossa.png)"
import re, sys
def leggi(n):
    b = open(n, "rb").read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+\d+\s", b)
    w, h = int(m.group(1)), int(m.group(2))
    return w, h, b[m.end():]
w, h, a = leggi(sys.argv[1])
_, _, b = leggi(sys.argv[2])
# the window's rows 100-300 before: where are they after? (another GTK
# window may sit behind it, so no "desktop colour" test)
def riga(p, y):
    return p[(y * w) * 3 + 300 * 3:(y * w) * 3 + 600 * 3]
meglio = 0
for dy in range(0, 250):
    if all(riga(a, y) == riga(b, y + dy) for y in range(100, 300, 10) if y + dy < h - 30):
        meglio = dy
        break
print("      la finestra e' scesa di %d pixel (chiesti 120)" % meglio)
sys.exit(0 if 80 <= meglio <= 160 else 1)
PY
grep -a "\[FAULT\]\|KERNEL PANIC\|abort\|CRITICAL" /tmp/exos/serialsw$ARCH.txt > "$D/guasti.txt" 2>/dev/null
[ -s "$D/guasti.txt" ] && no "sulla seriale: $(head -2 "$D/guasti.txt" | tr '\n' ' ')"
echo "=== $ok riusciti, $no no ==="
[ $no = 0 ]
