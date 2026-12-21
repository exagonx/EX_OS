#!/bin/bash
# tools/freebasic-exos/prendi.sh [VERSIONE]   (predefinita: 1.10.1)
#
# Prepara l'albero dei sorgenti di FreeBASIC che `make iso` vuole in
# freebasic/FreeBASIC-VERSIONE-source-bootstrap (FB_SORGENTI nel Makefile):
# da li' il CD prende i .bi del compilatore e la copia in /freebasic per
# ricostruirlo dentro EX-OS. Se manca, lo scarica dal rilascio ufficiale -
# PRIMA CHIEDE CONFERMA: e' codice di terzi (GPL v2 il compilatore, LGPL v2.1
# la runtime) che entra nella directory del progetto, e scaricarlo e' una
# decisione di chi compila, come per QuickJS (tools/quickjs-exos/prendi.sh).
#
# Perche' esiste (19 December 2026, the user: «manca il sorgente di freebasic
# sembra che non ha scaricato l'ultima versione 1.10.1»): l'albero non sta nel
# repository (.gitignore: /freebasic/) e il solo rimedio era «ripristinarlo
# dall'archivio di backup.sh»; senza, `make iso` si ferma (fbc c'e', i suoi
# header no).
#
# ! L'ARCHIVIO SI CONTROLLA CON UNO SHA-256 SCRITTO QUI, non "l'ultima
# versione": FreeBASIC non firma i rilasci. Lo SHA-256 di 1.10.1 e' quello
# che SourceForge pubblica per il file (fbc/files/FreeBASIC-1.10.1/Source) e
# combacia con il file del rilascio GitHub (freebasic/fbc, 1.10.1): due fonti
# indipendenti, viste il 19 dicembre 2026. Una versione nuova va aggiunta a
# sha_di() dopo lo stesso confronto, e insieme a FB_VERSIONE nel Makefile.
#
# L'archivio resta in $EXOS_FUORI/cross_build/terze-parti/freebasic, come gli
# altri archivi di terzi: una seconda volta non si riscarica.
#
# Senza terminale non si puo' chiedere: si esce con errore, a meno che
# FREEBASIC_SI=1 nell'ambiente dia la conferma in anticipo.
#
# ! L'ALBERO SI ADATTA A EX-OS (the user, the same day: «manca anche rtlib»):
# il CD porta in /freebasic l'albero con il porting, come i CD di prima.
# Dopo lo scompattamento, e su un albero scompattato ma non adattato, si
# applicano tools/freebasic-exos/applica.py (la runtime: HOST_EXOS) e
# bersaglio-exos-110.py (il compilatore: FB_COMPTARGET_EXOS) - lo stesso
# albero di $EXOS_FUORI/cross_build/fb64/albero, da cui si costruisce fbc.
#
# Uscita: 0 albero pronto, 1 rifiutato o fallito.
set -u
RADICE=$(cd "$(dirname "$0")/../.." && pwd)
[ -n "${EXOS_FUORI:-}" ] || EXOS_FUORI=$(sh "$RADICE/tools/fuori.sh")
VER="${1:-1.10.1}"
NOME="FreeBASIC-$VER-source-bootstrap"
DIR="$RADICE/freebasic/$NOME"
TP="$EXOS_FUORI/cross_build/terze-parti/freebasic"
ARCH="$TP/$NOME.tar.xz"
URL="https://github.com/freebasic/fbc/releases/download/$VER/$NOME.tar.xz"

sha_di() {
    case "$1" in
        1.10.1) echo 2fae2c66b435240d4de11bb534843baa188574508a8a5bdaa5020bf729bf0a3e ;;
        *) return 1 ;;
    esac
}

chiedi() {
    [ "${FREEBASIC_SI:-}" = 1 ] && return 0
    if ! { : < /dev/tty; } 2>/dev/null; then
        echo "  nessun terminale per chiedere conferma: rilancia da terminale" >&2
        echo "  oppure con FREEBASIC_SI=1 per confermare in anticipo." >&2
        return 1
    fi
    local r
    printf '%s [s/N] ' "$1" > /dev/tty
    read -r r < /dev/tty
    case "$r" in s|S|si|SI|Si|y|Y) return 0 ;; *) return 1 ;; esac
}

pronto() { [ -f "$DIR/makefile" ] && [ -d "$DIR/src/compiler" ] && [ -d "$DIR/src/rtlib" ] && [ -f "$DIR/version.mk" ]; }
adattato() { grep -q HOST_EXOS "$1/src/rtlib/fb_config.h" 2>/dev/null && grep -q FB_COMPTARGET_EXOS "$1/src/compiler/fbc.bas" 2>/dev/null; }

adatta() {
    echo "FreeBASIC: adatto a EX-OS l'albero in $1" >&2
    python3 "$RADICE/tools/freebasic-exos/applica.py" "$1" >&2 &&
        python3 "$RADICE/tools/freebasic-exos/bersaglio-exos-110.py" "$1" >&2 &&
        adattato "$1" || { echo "  ! adattamento fallito" >&2; return 1; }
    echo "  [OK] porting di EX-OS applicato (applica.py, bersaglio-exos-110.py)" >&2
}

if pronto; then adattato "$DIR" && exit 0; adatta "$DIR"; exit $?; fi
# the old place at the root counts too (the Makefile looks there as well)
if [ -f "$RADICE/$NOME/makefile" ] && [ -d "$RADICE/$NOME/src/compiler" ]; then
    adattato "$RADICE/$NOME" && exit 0; adatta "$RADICE/$NOME"; exit $?
fi

echo "FreeBASIC: manca l'albero dei sorgenti $VER (freebasic/$NOME)." >&2
SHA=$(sha_di "$VER") || {
    echo "  non conosco lo SHA-256 di FreeBASIC $VER: va aggiunto in tools/freebasic-exos/prendi.sh (sha_di)." >&2
    exit 1; }
if [ -e "$DIR" ]; then
    echo "  '$DIR' esiste ma non e' un albero di sorgenti (makefile, src/compiler, src/rtlib):" >&2
    echo "  spostalo o cancellalo tu, poi rilancia." >&2
    exit 1
fi

if [ ! -f "$ARCH" ] || [ "$(sha256sum "$ARCH" | cut -d' ' -f1)" != "$SHA" ]; then
    echo "  Si puo' scaricare il pacchetto ufficiale «source-bootstrap» (15 MB):" >&2
    echo "  $URL" >&2
    chiedi "Scarico FreeBASIC $VER (sorgenti) e lo scompatto in freebasic/?" || {
        echo "  annullato: senza i sorgenti di FreeBASIC 'make iso' non prosegue." >&2; exit 1; }
    command -v curl > /dev/null || { echo "  serve curl per scaricare FreeBASIC" >&2; exit 1; }
    mkdir -p "$TP"
    curl -fL --retry 3 -o "$ARCH.parziale" "$URL" >&2 || {
        echo "  scaricamento fallito" >&2; rm -f "$ARCH.parziale"; exit 1; }
    c=$(sha256sum "$ARCH.parziale" | cut -d' ' -f1)
    if [ "$c" != "$SHA" ]; then
        echo "  ! lo SHA-256 dell'archivio e' $c, atteso $SHA: non lo uso." >&2
        rm -f "$ARCH.parziale"; exit 1
    fi
    mv "$ARCH.parziale" "$ARCH"
    echo "  [OK] archivio scaricato e controllato (sha256 $SHA)" >&2
else
    echo "  uso l'archivio gia' scaricato e controllato: $ARCH" >&2
fi

# into a temporary folder first: a half unpacked tree must never look ready
mkdir -p "$RADICE/freebasic"
TMP=$(mktemp -d "$RADICE/freebasic/.scompatta.XXXXXX")
trap 'rm -rf "$TMP"' EXIT
tar -xJf "$ARCH" -C "$TMP" || { echo "  scompattamento fallito" >&2; exit 1; }
[ -d "$TMP/$NOME/src/compiler" ] || { echo "  ! l'archivio non contiene $NOME/src/compiler" >&2; exit 1; }
mv "$TMP/$NOME" "$DIR"
pronto || { echo "  ! $DIR non e' completo dopo lo scompattamento" >&2; exit 1; }
v=$(sed -n 's/^FBVERSION *:*= *//p' "$DIR/version.mk" | head -1)
[ "$v" = "$VER" ] || { echo "  ! version.mk dice $v, atteso $VER" >&2; exit 1; }
echo "  [OK] FreeBASIC $VER in freebasic/$NOME" >&2
adatta "$DIR" || exit 1
exit 0
