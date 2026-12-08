#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_telnet_client.sh - /bin/telnet 0.002 in QEMU (voce 167)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/prova_telnet_client.sh [32|64]
#
# The telnet just built (build/bin-cd/telnet or build-64/bin/telnet) on an
# ext2 disk, against tools/telnet_bbs_prova.py on the host (10.0.2.2 from
# inside QEMU). The CD gives kernel, kbd.drv and the console: make kernel
# iso-exos (or the 64-bit CD) first, for Ctrl+] and the colours.
#
#   1  no terminal (a pipe) on a port without telnet: lines, a 255 doubled,
#      no IAC of ours
#   2  TLS with a self-signed certificate: refused with its fingerprint,
#      accepted with -impronta, the second time a resumed session
#   3  the address book ($HOME/.app/telnet/rubrica.txt) and a Unix server in
#      UTF-8: TTYPE LINUX, e-grave and the boxes in CP437, DEC graphics
#   4  a BBS by hand: TTYPE rounds, NAWS, ESC[6n, ESC[c, the art in CP437,
#      CR NUL, Ctrl+] - manda ayt, stato, chiudi
#   5  ZMODEM downloads from lrzsz's real sz (Debian's lrzsz, fetched with
#      apt-get download into $EXOS_FUORI/note-telnet/lrzsz, never installed):
#      with BINARY into ~/scaricati; without BINARY (CR NUL) into a folder
#      holding a .parziale, which is resumed; a slow one stopped by Ctrl+X.
#      The files are read back from the disk image with debugfs.
#   6  ZMODEM uploads to lrzsz's real rz: asked on the terminal (BINARY),
#      from -invia (NVT), from the menu's "invia" to a Unix shell.
#   7  XMODEM and YMODEM from the menu, to and from lrzsz's sx, sb, rx, rb:
#      XMODEM-1K down (BINARY), YMODEM down (NVT), YMODEM-G down, XMODEM-1K
#      up (BINARY), YMODEM up (NVT: nasty.bin's CRs go as CR NUL).
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/telnet-$BIT
rm -rf "$D"; mkdir -p "$D/albero/.app/telnet" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
    BIN="$EXOS_FUORI/build-64/bin/telnet"
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
    BIN="$EXOS_FUORI/build/bin-cd/telnet"
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
[ -f "$BIN" ] || { echo "manca $BIN (make telnet, o tools/costruisci-utente64.sh telnet)" >&2; exit 1; }

# the server's certificate, made here and thrown away with the folder
openssl req -x509 -newkey rsa:2048 -nodes -days 30 -subj "/CN=bbs-di-prova" \
    -keyout "$D/chiave.pem" -out "$D/cert.pem" > /dev/null 2>&1 || exit 1
IMPRONTA=$(openssl x509 -in "$D/cert.pem" -noout -fingerprint -sha256 | cut -d= -f2 | tr -d : | tr A-F a-f)

cp "$BIN" "$D/albero/telnet"

# ZMODEM: the real sz, and the files it sends
LRZSZ="$EXOS_FUORI/note-telnet/lrzsz"
if [ ! -x "$LRZSZ/x/usr/bin/sz" ]; then
    mkdir -p "$LRZSZ" && (cd "$LRZSZ" && apt-get download lrzsz > /dev/null && dpkg -x lrzsz_*.deb x) || exit 1
fi
cp "$LRZSZ/x/usr/bin/sz" "$LRZSZ/x/usr/bin/rz" "$LRZSZ/x/usr/bin/sx" "$LRZSZ/x/usr/bin/sb" \
   "$LRZSZ/x/usr/bin/rx" "$LRZSZ/x/usr/bin/rb" "$D/"
mkdir -p "$D/zm" "$D/albero/giu2"
head -c 300000 /dev/urandom > "$D/zm/grande.bin"
python3 -c "open('$D/zm/nasty.bin','wb').write(b'\r\x00\xff\xff\x18\x18\x18\x18\x18\x11\x13\x91\x93\x7f\x8d*\x18A\x10\x90' * 5000)"
printf 'ciao\r\nmondo\n' > "$D/zm/testo.txt"
head -c 4000000 /dev/urandom > "$D/zm/big.bin"
head -c 100000 "$D/zm/grande.bin" > "$D/albero/giu2/grande.bin.parziale"
mkdir -p "$D/albero/su"
cp "$D/zm/grande.bin" "$D/zm/nasty.bin" "$D/zm/testo.txt" "$D/albero/su/"
printf 'un file con uno spazio\n' > "$D/albero/su/con spazio.txt"
printf 'riga uno\nnbsp \377\n' > "$D/albero/righe.txt"
: > "$D/albero/vuoto.txt"
printf '# prova\nprova  10.0.2.2  24232\n' > "$D/albero/.app/telnet/rubrica.txt"
IMG=$D/hd.img
/usr/sbin/mke2fs -q -t ext2 -b 1024 -L telnet -d "$D/albero" "$IMG" 16M || exit 1

python3 tools/telnet_bbs_prova.py "$D" > "$D/server.log" 2>&1 &
SRV=$!
trap 'kill $SRV 2>/dev/null' EXIT
for i in 1 2 3 4 5 6 7 8 9 10; do grep -q PRONTO "$D/risultati.txt" 2>/dev/null && break; sleep 0.5; done

KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=tnc$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=256M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialtnc$BIT.txt; rm -f "$SER"
T=/disk/telnet
timeout 600 python3 tools/qemu_drive.py "mount hd0 /disk@4" "export HOME=/disk@1" "uname -a@2" \
    "$T -cs cp437 -attesa 2 10.0.2.2 24233 < /disk/righe.txt@~25" \
    "$T -tls 10.0.2.2 24992 < /disk/vuoto.txt@~25" \
    "$T -tls -impronta $IMPRONTA -attesa 2 10.0.2.2 24992 < /disk/vuoto.txt@~25" \
    "$T -tls -impronta $IMPRONTA -attesa 2 10.0.2.2 24992 < /disk/vuoto.txt@~25" \
    "$T prova@8" "ls -l@~15" \
    "$T -bbs 10.0.2.2 24231@15" "foto:$D/bbs.ppm" "mario@4" \
    "key:ctrl-bracket_right@2" "manda ayt@4" \
    "key:ctrl-bracket_right@2" "stato@3" "chiudi@~10" \
    "$T -bbs 10.0.2.2 24234@3" "aspetta:FATTO ZMB@180" "aspetta:Connessione chiusa@20" \
    "$T -scarica /disk/giu2 10.0.2.2 24235@3" "aspetta:FATTO ZMN@180" "aspetta:Connessione chiusa@20" \
    "$T -scarica /disk/giu3 10.0.2.2 24236@6" "key:ctrl-x@2" "aspetta:FATTO ZML@60" "aspetta:Connessione chiusa@20" \
    "$T -bbs 10.0.2.2 24237@3" "aspetta:Invio da solo@20" "/disk/su/grande.bin /disk/su/nasty.bin \"/disk/su/con spazio.txt\"@2" \
        "aspetta:FATTO ZUB@180" "aspetta:Connessione chiusa@20" \
    "$T -invia \"/disk/su/grande.bin /disk/su/testo.txt /disk/su/manca.bin\" 10.0.2.2 24238@3" "aspetta:FATTO ZUN@180" "aspetta:Connessione chiusa@20" \
    "$T 10.0.2.2 24239@4" "key:ctrl-bracket_right@2" "invia /disk/su/testo.txt@2" "aspetta:FATTO ZUS@120" "aspetta:Connessione chiusa@20" \
    "$T 10.0.2.2 24240@4" "key:ctrl-bracket_right@2" "xscarica nasty.x@2" "aspetta:FATTO XDB@120" "aspetta:Connessione chiusa@20" \
    "$T -scarica /disk/giu4 10.0.2.2 24241@4" "key:ctrl-bracket_right@2" "yscarica@2" "aspetta:FATTO YDN@180" "aspetta:Connessione chiusa@20" \
    "$T -scarica /disk/giu5 10.0.2.2 24242@4" "key:ctrl-bracket_right@2" "yscarica g@2" "aspetta:FATTO YGB@120" "aspetta:Connessione chiusa@20" \
    "$T 10.0.2.2 24243@4" "key:ctrl-bracket_right@2" "xinvia 1k /disk/su/nasty.bin@2" "aspetta:FATTO XUB@120" "aspetta:Connessione chiusa@20" \
    "$T 10.0.2.2 24244@4" "key:ctrl-bracket_right@2" "yinvia /disk/su/grande.bin /disk/su/nasty.bin \"/disk/su/con spazio.txt\"@2" \
        "aspetta:FATTO YUN@180" "aspetta:Connessione chiusa@20" \
    "umount /disk@4" > "$D/qemu.log" 2>&1
sleep 1
cp "$SER" "$D/seriale.raw"
tr -d '\r' < "$SER" > "$D/seriale.txt"

ok=0; male=0
prova() {   # prova "description" command...
    local d=$1; shift
    if "$@" > /dev/null 2>&1; then echo "  ok    $d"; ok=$((ok+1)); else echo "  MALE  $d"; male=$((male+1)); fi
}
R=$D/risultati.txt
S=$D/seriale.raw
echo "=== /bin/telnet $BIT bit ==="
prova "tubo: le righe arrivano con CR LF"            grep -qF "ECO RIGA b'riga uno\\r\\n'" "$R"
prova "tubo: il 255 raddoppiato (arriva uno solo)"   grep -qF "ECO RIGA b'nbsp \\xff\\r\\n'" "$R"
prova "tubo: nessun IAC nostro fuori da telnet"      grep -qF "ECO COMANDI nessuno" "$R"
prova "tubo: l'eco del server a schermo"             grep -qaF "ECO: riga uno" "$S"
prova "TLS: certificato ignoto rifiutato, impronta"  grep -qaF "telnet -impronta $IMPRONTA" "$S"
prova "TLS: con -impronta entra (TLS 1.3)"           grep -qE "TLS VERSIONE TLSv1.3 .* RIPRESA False" "$R"
prova "TLS: il testo arriva cifrato"                 grep -qaF "TLS OK" "$S"
prova "TLS: la seconda volta la sessione e' ripresa" grep -qE "TLS VERSIONE .* RIPRESA True" "$R"
prova "rubrica: 'prova' e' 10.0.2.2 24232"            grep -qF "CONNESSO 24232" "$R"
prova "Unix: TTYPE LINUX"                            grep -qF "UNIX TTYPE LINUX" "$R"
prova "Unix: UTF-8 e grafica DEC in CP437"           grep -qaF "$(printf 'Caff\212 \304\304 \332\304\277 UNIX PRONTO')" "$S"
prova "Unix: Invio = CR NUL"                         grep -qF "UNIX RIGA b'ls -l\\r\\x00'" "$R"
prova "Unix: chiuso dal server"                      grep -qaF "Connessione chiusa dal server" "$S"
prova "BBS: TTYPE in giro, l'ultimo due volte"       grep -qF "BBS TTYPE ANSI,ANSI-BBS,VT100,VT100" "$R"
NAWS=$(grep -o "BBS NAWS [0-9]*x[0-9]*" "$R" | cut -d' ' -f3)
prova "BBS: NAWS ($NAWS)"                            test -n "$NAWS"
C=${NAWS%x*}; RR=${NAWS#*x}
prova "BBS: ESC[6n dopo ESC[255;255H = la misura"    grep -qF "BBS DSR b'\\x1b[$RR;${C}R'" "$R"
prova "BBS: ESC[c risponde VT100"                    grep -qF "BBS DA b'\\x1b[?1;2c'" "$R"
prova "BBS: l'arte CP437 e il 255 a schermo"         grep -qaF "$(printf '\311\315\315\273\033[0m BBS PRONTA \377\001')" "$S"
prova "BBS: il nome con CR NUL"                      grep -qF "BBS NOME b'mario\\r\\x00'" "$R"
prova "BBS: Ctrl+] e manda ayt"                      grep -qF "BBS AYT 1" "$R"
prova "BBS: la risposta all'AYT a schermo"           grep -qaF "[si', ci sono]" "$S"
prova "BBS: stato dal menu"                          grep -qaF "codifica del server CP437" "$S"
prova "BBS: chiudi dal menu"                         grep -qaF "Chiuso." "$S"
prova "BBS: ESC[5;44m, sfondo azzurro brillante (iCE)" python3 -c "
from PIL import Image; import sys
sys.exit(Image.open('$D/bbs.ppm').convert('RGB').getpixel((2, 4)) != (85, 85, 255))"
uguale() {  # uguale PERCORSO_NEL_DISCO FILE_DELL_HOST
    rm -f "$D/letto"
    /usr/sbin/debugfs -R "dump $1 $D/letto" "$IMG" > /dev/null 2>&1 && cmp -s "$D/letto" "$2"
}
prova "ZMODEM: BINARY, tre file in ~/scaricati"       grep -qaF "ZMODEM finito: 3 file scaricati" "$S"
prova "ZMODEM: grande.bin uguale (BINARY)"           uguale /scaricati/grande.bin "$D/zm/grande.bin"
prova "ZMODEM: nasty.bin uguale (IAC, CAN, CR NUL)"  uguale /scaricati/nasty.bin "$D/zm/nasty.bin"
prova "ZMODEM: testo.txt uguale"                     uguale /scaricati/testo.txt "$D/zm/testo.txt"
prova "ZMODEM: sz contento (BINARY)"                 grep -qF "ZMB SZ ESCE 0" "$R"
prova "ZMODEM: senza BINARY ripreso da 100000"       grep -qaF "ripreso da 100000 byte" "$S"
prova "ZMODEM: grande.bin uguale (NVT, ripreso)"     uguale /giu2/grande.bin "$D/zm/grande.bin"
prova "ZMODEM: nasty.bin uguale (NVT, CR NUL)"       uguale /giu2/nasty.bin "$D/zm/nasty.bin"
prova "ZMODEM: sz contento (NVT)"                    grep -qF "ZMN SZ ESCE 0" "$R"
prova "ZMODEM: Ctrl+X ferma"                         grep -qaF "fermato da te" "$S"
prova "ZMODEM: sz annullato (Ctrl+X)"                bash -c "grep -q 'ZML SZ ESCE [1-9]' '$R'"
prova "ZMODEM: il pezzo resta in .parziale"          bash -c "/usr/sbin/debugfs -R 'stat /giu3/big.bin.parziale' '$IMG' 2>/dev/null | grep -q 'Size: [1-9]'"
prova "ZMODEM su: chiesti a schermo, tre file"      grep -qaF "ZMODEM finito: 3 file mandati" "$S"
prova "ZMODEM su: grande.bin arrivato (BINARY)"      cmp -s "$D/zm/grande.bin" "$D/su-ZUB/grande.bin"
prova "ZMODEM su: nasty.bin arrivato (BINARY)"       cmp -s "$D/zm/nasty.bin" "$D/su-ZUB/nasty.bin"
prova "ZMODEM su: il nome con lo spazio"             cmp -s "$D/albero/su/con spazio.txt" "$D/su-ZUB/con spazio.txt"
prova "ZMODEM su: rz contento (BINARY)"              grep -qF "ZUB RZ ESCE 0" "$R"
prova "ZMODEM su: -invia senza BINARY (NVT)"         cmp -s "$D/zm/grande.bin" "$D/su-ZUN/grande.bin"
prova "ZMODEM su: testo.txt (NVT)"                   cmp -s "$D/zm/testo.txt" "$D/su-ZUN/testo.txt"
prova "ZMODEM su: il file che manca, saltato"        grep -qaF "/disk/su/manca.bin non e' un file" "$S"
prova "ZMODEM su: rz contento (NVT)"                 grep -qF "ZUN RZ ESCE 0" "$R"
prova "ZMODEM su: invia dal menu avvia rz"           grep -qF "ZUS RIGA b'rz\\r'" "$R"
prova "ZMODEM su: testo.txt dal menu"                cmp -s "$D/zm/testo.txt" "$D/su-ZUS/testo.txt"
imbottito() {  # imbottito FILE_ARRIVATO ORIGINALE: the same, then XMODEM's SUBs
    python3 -c "import sys
a = open(sys.argv[2], 'rb').read(); b = open(sys.argv[1], 'rb').read()
sys.exit(not (b[:len(a)] == a and set(b[len(a):]) <= {26} and len(b) - len(a) < 1024))" "$1" "$2"
}
uguale_imb() { rm -f "$D/letto"; /usr/sbin/debugfs -R "dump $1 $D/letto" "$IMG" > /dev/null 2>&1 && imbottito "$D/letto" "$2"; }
prova "XMODEM-1K giu': nasty.x (BINARY, IAC, CAN)"   uguale_imb /scaricati/nasty.x "$D/zm/nasty.bin"
prova "XMODEM-1K giu': sx contento"                  grep -qF "XDB ESCE 0" "$R"
prova "YMODEM giu': grande.bin (NVT)"                uguale /giu4/grande.bin "$D/zm/grande.bin"
prova "YMODEM giu': nasty.bin tagliato alla misura"  uguale /giu4/nasty.bin "$D/zm/nasty.bin"
prova "YMODEM giu': testo.txt"                       uguale /giu4/testo.txt "$D/zm/testo.txt"
prova "YMODEM giu': sb contento (NVT)"               grep -qF "YDN ESCE 0" "$R"
prova "YMODEM-G giu': grande.bin"                    uguale /giu5/grande.bin "$D/zm/grande.bin"
prova "YMODEM-G giu': testo.txt"                     uguale /giu5/testo.txt "$D/zm/testo.txt"
prova "YMODEM-G giu': sb contento"                   grep -qF "YGB ESCE 0" "$R"
prova "XMODEM-1K su: nasty.bin (BINARY)"             imbottito "$D/su-XUB/x.bin" "$D/zm/nasty.bin"
prova "XMODEM-1K su: rx contento"                    grep -qF "XUB ESCE 0" "$R"
prova "YMODEM su: grande.bin (NVT)"                  cmp -s "$D/zm/grande.bin" "$D/su-YUN/grande.bin"
prova "YMODEM su: nasty.bin, i CR come CR NUL"       cmp -s "$D/zm/nasty.bin" "$D/su-YUN/nasty.bin"
prova "YMODEM su: il nome con lo spazio"             cmp -s "$D/albero/su/con spazio.txt" "$D/su-YUN/con spazio.txt"
prova "YMODEM su: rb contento (NVT)"                 grep -qF "YUN ESCE 0" "$R"
prova "nessun guasto"                                bash -c "! grep -qaE 'EXCEPTION|PAGE FAULT|#PF|General Protection' '$S'"
command -v convert > /dev/null && [ -f "$D/bbs.ppm" ] && convert "$D/bbs.ppm" "$D/bbs.png" 2>/dev/null
echo "=== $ok ok, $male male ($BIT bit) - $D (risultati.txt, seriale.txt, bbs.png) ==="
[ $male -eq 0 ]
