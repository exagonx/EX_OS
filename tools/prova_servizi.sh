#!/bin/bash
# =============================================================================
# tools/prova_servizi.sh - the services box of the login screen (accesso
# 0.004, voce 163; the user, 7 December 2026)
#
#   1  a disk installed from the CD (tools/mkhd.sh);
#   2  first boot, text login: telnetd turned on in /boot/telnetd.cfg
#      (avvio = login, the QEMU network allowed);
#   3  second boot with the logo and the network: the login screen shows
#      "Servizi", telnetd on port 23 (an e1000: hwconfig wrote its driver
#      into avvio.sh at install time) with 0 connected; a TCP connection from
#      the host through a forwarded port; two seconds later "1 connesso".
#
#     bash tools/prova_servizi.sh [32|64] [dir]
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
RADICE=$(pwd)
ARCH="${EXOS_ARCH:-i386}"
[ "${1:-}" = 64 ] && { ARCH=x86_64; shift; }
[ "${1:-}" = 32 ] && shift
D="${1:-/tmp/exos-prove/servizi-$ARCH}"
rm -rf "$D"; mkdir -p "$D"
if [ "$ARCH" = x86_64 ]; then
    ISO=dist/exos64.iso; Q=qemu-system-x86_64; EXTRA="-cpu qemu64"
else
    ISO=dist/exos.iso;   Q=qemu-system-i386;   EXTRA=""
fi
[ -f "$ISO" ] || { echo "manca $ISO" >&2; exit 1; }
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
PORTA="${SV_PORTA:-2324}"
if ss -Hltn "sport = :$PORTA" | grep -q .; then
    echo "la porta $PORTA dell'host e' occupata: SV_PORTA=<altra> $0" >&2; exit 2
fi
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
T=/tmp/exos/servizi-$ARCH
rm -rf "$T"; mkdir -p "$T"

# c_e FOTO TESTO: is the text on the photo (tools/trova_testo.py)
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

echo "=== 1. il disco installato dal CD ($ARCH) ==="
IMG="$D/hd.img"
sed "s|dist/exos.iso|$ISO|g; s|/tmp/exos-mkhd.log|$D/mkhd.log|g" tools/mkhd.sh > "$D/mkhd.sh"
env -u EXOS_MARCA -u EXOS_NO_FLOPPY -u EXOS_QEMU_EXTRA -u EXOS_RAM -u EXOS_LOGO \
    EXOS_QEMU=$Q EXOS_ISTANZA=sv$ARCH EXOS_SUPPORTO=cd EXOS_HD="$IMG" bash "$D/mkhd.sh" 256 > "$D/install.log" 2>&1 || {
    no "l'installazione dal CD non e' riuscita (vedi $D/install.log)"
    echo "=== QUALCOSA NON VA ($ARCH) ==="; exit 1; }
si "disco installato"

echo "=== 2. telnetd acceso in /boot/telnetd.cfg ($ARCH) ==="
P=("aspetta:utente:@120" "root@2" "root@6" "keymap us@3"
   "echo avvio = login > /boot/telnetd.cfg@2" "echo porta = 23 >> /boot/telnetd.cfg@1"
   "echo shell = /bin/login >> /boot/telnetd.cfg@1" "echo da = 10.0.0.0/24 >> /boot/telnetd.cfg@1"
   "cat /boot/telnetd.cfg@2" "sync@4")
EXOS_QEMU=$Q EXOS_ISTANZA=sa$ARCH EXOS_NO_FLOPPY=1 EXOS_RAM=512M EXOS_MARCA="LOGO: acceso" \
EXOS_QEMU_EXTRA="$KVM $EXTRA -drive file=$IMG,format=raw,if=ide -nic none" \
    timeout 300 python3 tools/qemu_drive.py "${P[@]}" > "$D/a-qemu.log" 2>&1
tr -d '\r' < /tmp/exos/serialsa$ARCH.txt 2>/dev/null > "$D/a-seriale.txt"
grep -aq "^avvio = login" "$D/a-seriale.txt" && si "telnetd.cfg scritto" || no "telnetd.cfg non scritto"

echo "=== 3. l'accesso grafico con la rete ($ARCH) ==="
SER=/tmp/exos/serialsb$ARCH.txt; rm -f "$SER"
# ! THE PHOTOS WAIT FOR accesso's OWN LINE, not for a clock: a photo taken
# at a fixed time came before the connection and showed "0 connessi"
B=("aspetta:in ascolto, 0 connessi, rete si@150" "foto:$T/s0.ppm@2"
   "aspetta:in ascolto, 1 connessi@60" "foto:$T/s1.ppm@3")
EXOS_LOGO=1 EXOS_QEMU=$Q EXOS_ISTANZA=sb$ARCH EXOS_NO_FLOPPY=1 EXOS_RAM=512M EXOS_MARCA="LOGO: acceso" \
EXOS_QEMU_EXTRA="$KVM $EXTRA -drive file=$IMG,format=raw,if=ide -netdev user,id=n1,net=10.0.0.0/24,host=10.0.0.2,dhcpstart=10.0.0.15,hostfwd=tcp::$PORTA-:23 -device e1000,netdev=n1" \
    timeout 400 python3 tools/qemu_drive.py "${B[@]}" > "$D/b-qemu.log" 2>&1 &
QPID=$!
# the connection: once the login window is up and the first photo taken
for i in $(seq 1 100); do grep -aq "in ascolto, 0 connessi" "$SER" 2>/dev/null && break; sleep 2; done
sleep 6
python3 -I - "$PORTA" > "$D/connessione.txt" 2>&1 <<'PY' &
import socket, sys, time
s = socket.create_connection(("127.0.0.1", int(sys.argv[1])), timeout=10)
s.settimeout(3)
try:
    print("ricevuto:", s.recv(200)[:40])
except OSError as e:
    print("niente:", e)
time.sleep(40)
s.close()
PY
CPID=$!
wait $QPID 2>/dev/null
kill $CPID 2>/dev/null
tr -d '\r' < "$SER" > "$D/b-seriale.txt" 2>/dev/null

c_e "$T/s0.ppm" "Servizi" && si "il riquadro dei servizi" || no "niente riquadro dei servizi"
c_e "$T/s0.ppm" "telnetd" && si "telnetd fra i servizi" || no "telnetd non c'e' fra i servizi"
c_e "$T/s0.ppm" "0 connessi" && si "prima della connessione: 0 connessi" || no "prima: non dice 0 connessi"
c_e "$T/s1.ppm" "1 connesso" && si "con una connessione: 1 connesso" || no "con una connessione: non dice 1 connesso ($(cat "$D/connessione.txt" | head -1))"
c_e "$T/s1.ppm" "Accedi" && si "la scheda dell'accesso c'e' ancora" || no "la scheda dell'accesso non c'e' piu'"
for f in a-seriale.txt b-seriale.txt; do
    grep -a "\[FAULT\]" "$D/$f" > /dev/null 2>&1 && no "un [FAULT] in $f"
done
for p in "$T"/*.ppm; do
    [ -f "$p" ] || continue
    python3 tools/ppm2png.py "$p" "$D/$(basename "${p%.ppm}").png" > /dev/null 2>&1 && rm -f "$p"
done
rm -f "$IMG"
echo "  fotografie: $D"
echo "=== $ok riusciti, $no no ($ARCH) ==="
[ $no = 0 ] && echo "=== TUTTO A POSTO ($ARCH) ===" || echo "=== QUALCOSA NON VA ($ARCH) ==="
[ $no = 0 ]
