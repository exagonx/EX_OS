#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_irc.sh [32|64] - exirc, the IRC client (voce 166: exirc 0.001,
# wserver 0.031, exwin.so 0.045, pm 0.039)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     bash tools/prova_irc.sh 32      (dist/exos.iso: make kernel iso-exos)
#     bash tools/prova_irc.sh 64      (dist/exos64.iso: make iso64)
#
# From the CD (800x600), HOME on an ext2 disk holding only exirc.cfg: one
# server, 10.0.2.2:26697 with TLS, SASL utente/segreto, #prova, an alias,
# logging on, DCC accepted by itself. On the host tools/irc_prova.py, a
# scripted server (no real network is touched):
#   1. Avvio > Internet > exirc: the self-signed certificate is asked about
#      ("Fidati e ricorda"), the connection again with TLS, SASL 903, CAP
#      server-time, JOIN #prova, the channel in the tree and "@bot" in the
#      nick list;
#   2. "ciao a tutti" typed: the PRIVMSG reaches the server; the bot answers
#      with a highlight and offers dcc.bin, which arrives in ~/scaricati
#      whole (read back with debugfs) and is acknowledged to the last byte;
#   3. "/saluta tutti", an alias of "/me saluta $1-": the ACTION;
#   4. "fra poco", then Prova font in front: the bot's highlight 90 s later (the menu steps take about 80)
#      makes exirc's taskbar entry blink (photos of the bar that differ);
#      a click on the entry brings exirc back and the blinking stops;
#   5. /list, the channel list maximized with Alt+F10: Filtra, Aggiorna
#      and Entra at the right edge (exirc 0.002; they stayed put);
#   6. the log (~/.exwin/irc/log/ProvaNet/#prova.log) holds the lines,
#      fidati.txt the fingerprint, "/exit ciao" sends QUIT; no [FAULT].
# Photographs in /tmp/exos-prove/irc-<bit>.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/irc-$BIT
rm -rf "$D"; mkdir -p "$D/albero/casa/.exwin/config" /tmp/exos

openssl req -x509 -newkey rsa:2048 -nodes -days 30 -subj "/CN=irc-di-prova" \
    -keyout "$D/chiave.pem" -out "$D/cert.pem" > /dev/null 2>&1 || exit 1
IMPRONTA=$(openssl x509 -in "$D/cert.pem" -noout -fingerprint -sha256 | cut -d= -f2 | tr -d : | tr A-F a-f)
head -c 200000 /dev/urandom > "$D/dcc.bin"

cat > "$D/albero/casa/.exwin/config/exirc.cfg" <<'C'
[opzioni]
nick=provaexos
alt=provaexos_
nome=Prova di exirc
log=1
dcc_auto=1
[server]
nome=Prova
host=10.0.2.2
porta=26697
tls=1
sasl_utente=utente
sasl_password=segreto
canali=#prova
automatico=1
[alias]
saluta=/me saluta $1-
C
chmod 600 "$D/albero/casa/.exwin/config/exirc.cfg"
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L irc -d "$D/albero" "$IMG" 16M || exit 1

python3 tools/irc_prova.py "$D" > "$D/server.err" 2>&1 &
SRV=$!
trap 'kill $SRV 2>/dev/null' EXIT
for i in 1 2 3 4 5 6 7 8 9 10; do grep -q "in ascolto" "$D/server.log" 2>/dev/null && break; sleep 0.5; done

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=irc$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialirc$BIT.txt; rm -f "$SER"
F=/tmp/exos/irc$BIT
rm -f "$F"-*.ppm

clic() { echo "mon:mouse_button 1;mouse_button 0@${1:-3}"; }
# ! THE PHOTOS OF THE BLINK GO IN ONE BURST of monitor commands, 0.1 s apart:
# qemu_drive ends every item with 2 s of drain, and photos 2 s apart all
# fall on the same phase of a 1 s blink (a first run "saw" a blink that was
# the clock's minute changing)
LAMPI=""; for i in $(seq -w 0 11); do LAMPI="$LAMPI${LAMPI:+;}screendump $F-l$i.ppm"; done
FERMI=""; for i in $(seq -w 0 7); do FERMI="$FERMI${FERMI:+;}screendump $F-f$i.ppm"; done
# exirc's taskbar entry: the first after Avvio (it opened before Prova font)
BARRA="0,0,0,76,572,236,598"
A=("keymap us@3" "mount hd0 /disk@4" "export HOME=/disk/casa@1"
   "exwin@14" "key:alt-f5@3"
   # 1. from the menu; the certificate; the channel
   "punta:Avvio@1" "$(clic 3)" "punta:Internet|0,0,0,0,280,230,600@1" "$(clic 3)"
   "punta:exirc|0,0,0,0,280,500,600@1" "$(clic 10)"
   "foto:$F-1.ppm@1" "punta:Fidati e ricorda@1" "$(clic 10)"
   "punta:ProvaNet|0,0,0,0,40,200,560@1" "punta:provaexos|0,0,0,600,40,800,560@1" "foto:$F-2.ppm@1"
   # 2. a line; the highlight and the DCC
   "ciao a tutti@8" "foto:$F-3.ppm@1"
   # 3. the alias
   "/saluta tutti@3"
   # 4. behind another window: the taskbar blinks
   "fra poco@1"
   "punta:Avvio@1" "$(clic 3)" "punta:Strumenti|0,0,0,0,280,230,600@1" "$(clic 3)"
   "punta:Prova font@1" "$(clic 14)"
   "foto:$F-dietro.ppm@10" "mon:$LAMPI@3"
   "punta:exirc|0,0,0,0,568,800,600@1" "$(clic 3)"
   "mon:$FERMI@3" "foto:$F-4.ppm@1"
   # 5. the channel list, maximized: its buttons follow the edge
   "/list@4" "foto:$F-lista.ppm@1" "key:alt-f10@3" "foto:$F-lista-max.ppm@2" "key:esc@3"
   # 6. out
   "/exit ciao@4"
   "key:alt-f1@2" "cat /disk/casa/.app/exhttp/fidati.txt@2" "echo FINE-IRC@2" "umount /disk@4")
timeout 900 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
sleep 1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
mkdir -p "$D/estratto"
/usr/sbin/debugfs -R "rdump /casa $D/estratto" "$IMG" > /dev/null 2>&1

echo "=== exirc ($BIT bit) ==="
python3 -I - "$D" "$F" "$IMPRONTA" "$BARRA" <<'PY'
import glob, os, re, sys
D, F, IMP, BARRA = sys.argv[1:5]
s = open(D + "/seriale.txt", "rb").read().decode("latin-1")
q = open(D + "/qemu.log", "rb").read().decode("latin-1")
sv = open(D + "/server.log", "rb").read().decode("utf-8", "replace")
esito = 0
def ok(t): print("  [OK]  " + t)
def no(t):
    global esito
    print("  [NO]  " + t); esito = 1
def trovato(n):
    return any(l.startswith("PUNTA: %r" % n) and " in (" in l for l in q.split("\n"))
def ppm(p):
    try:
        b = open(p, "rb").read()
    except OSError:
        return None
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", b)
    return int(m.group(1)), int(m.group(2)), b[m.end():]
def zona(p, z):
    r = ppm(p)
    if not r:
        return None
    w, h, d = r
    x0, y0, x1, y1 = z
    return b"".join(d[(y * w + x0) * 3:(y * w + min(w, x1)) * 3] for y in range(y0, min(h, y1)))

ok("Avvio > Internet > exirc, il certificato chiesto") if trovato("Fidati e ricorda") else no("la domanda sul certificato")
ok("collegato con TLS, SASL riuscito") if "# collegato TLS" in sv and "# SASL OK" in sv else no("TLS o SASL")
ok("CAP REQ con server-time") if re.search(r"C> CAP REQ :.*server-time", sv) else no("CAP REQ")
ok("JOIN #prova, la rete nell'albero, il proprio nick nella lista") \
    if "C> JOIN #prova" in sv and trovato("ProvaNet") and trovato("provaexos") else no("il canale o la lista dei nick")
ok("la riga scritta arriva al server") if "C> PRIVMSG #prova :ciao a tutti" in sv else no("PRIVMSG ciao a tutti")
giu = os.path.join(D, "estratto", "casa", "scaricati", "dcc.bin")
uguale = os.path.exists(giu) and open(giu, "rb").read() == open(D + "/dcc.bin", "rb").read()
ok("DCC: dcc.bin in ~/scaricati, intero, confermato fino all'ultimo byte") if uguale and "# DCC OK 200000" in sv \
    else no("DCC: %s, %s" % ("uguale" if uguale else "diverso o mancante", re.findall(r"# DCC [^\n]*", sv)))
ok("l'alias /saluta manda l'ACTION") if "C> PRIVMSG #prova :\x01ACTION saluta tutti\x01" in sv else no("l'alias")
z = [int(v) for v in BARRA.split(",")[3:]]
lampi = [zona(F + "-l%02d.ppm" % k, z) for k in range(12)]
lampi = [l for l in lampi if l]
ok("dietro Prova font, la voce di exirc lampeggia nella barra (%d foto, %d diverse)" % (len(lampi), len(set(lampi)))) \
    if len(set(lampi)) >= 2 else no("la barra non cambia (%d foto)" % len(lampi))
fermi = [zona(F + "-f%d.ppm" % k, z) for k in range(8)]
fermi = [f for f in fermi if f]
ok("un clic sulla voce: exirc davanti, il lampo si ferma (%d foto in 0,8 s, uguali)" % len(fermi)) \
    if len(fermi) == 8 and len(set(fermi)) == 1 \
    else no("dopo il clic la barra cambia ancora")
log = "".join(open(p, "rb").read().decode("utf-8", "replace")
              for p in glob.glob(os.path.join(D, "estratto", "casa", ".exwin", "irc", "log", "*", "*.log")))
ok("il registro di #prova ha le righe di anna, che non ti nomina") if "versione nuova?" in log and "funziona bene" in log \
    else no("righe di anna (un altro utente) non nel registro di #prova")
ok("il registro di #prova ha le righe del bot") if "benvenuto!" in log and "sei dietro?" in log \
    else no("il registro: %r" % log[-300:])
try:
    fid = open(os.path.join(D, "estratto", "casa", ".app", "exhttp", "fidati.txt"), errors="replace").read()
except OSError:
    fid = ""
ok("fidati.txt ha l'impronta") if IMP in fid else no("fidati.txt senza l'impronta")
sys.path.insert(0, os.path.join(os.getcwd(), "tools"))
import trova_testo
def dove(foto, testo):
    try: w, h, px = trova_testo.leggi_ppm(foto)
    except OSError: return None
    t = trova_testo.trova(w, h, px, testo)
    return t[0] if t else None
a0, a1 = dove(F + "-lista.ppm", "Aggiorna"), dove(F + "-lista-max.ppm", "Aggiorna")
e1, f1 = dove(F + "-lista-max.ppm", "Entra"), dove(F + "-lista-max.ppm", "Filtra")
ok("elenco dei canali ingrandito: Filtra, Aggiorna ed Entra sul bordo destro (%s -> %s, %s, %s)" % (a0, a1, f1, e1)) \
    if a0 and a1 and e1 and f1 and a1[0] > 700 and e1[0] > 700 and e1[1] > 500 and f1[0] > 610 \
    else no("elenco dei canali ingrandito: pulsanti %s %s %s %s" % (a0, a1, f1, e1))
ok("/exit manda QUIT") if "# QUIT ciao" in sv else no("QUIT")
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
