#!/bin/sh
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/mknetinst.sh
# EX-OS — Extensible Operating System
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
# =============================================================================
#
# Costruisce dist/netinst/: il sistema intero, gia' compilato e funzionante,
# nella forma in cui va appoggiato su un server FTP o HTTP perche' `netupdate`
# lo possa leggere da dentro EX-OS.
#
#     make netinst
#
# COSA C'E' DENTRO
#
#     dist/netinst/
#       versione.txt     la prima cosa che netupdate legge: versione del
#                        sistema, data, e l'impronta degli altri due file
#       catalogo.txt     i pacchetti: nome, cosa contengono, da cosa dipendono
#       elenco.txt       un file per riga: percorso, byte, impronta, pacchetto
#       file/...         l'albero pubblicato, coi percorsi che avra' sul disco
#
# -----------------------------------------------------------------------------
# ! L'ALBERO NON SI RIFA' QUI, SI PRENDE DA build/iso-exos
#
# Quella directory e' gia' il sistema intero — la compone `make iso-exos`, che
# sa quali programmi, driver, librerie e font ci vanno. Rifare l'elenco qui
# dentro vorrebbe dire DUE elenchi che dicono la stessa cosa, e il giorno che
# un programma nuovo entra nel primo e non nel secondo nessuno se ne accorge:
# il CD ce l'ha, la rete no, e il difetto si vede sei mesi dopo come «quel
# comando sul disco installato dalla rete non c'e'». E' la stessa regola per
# cui il catalogo degli strumenti sta sul CD e non dentro toolinst.
#
# ! UN FILE PER FILE, E L'IMPRONTA E' PER FILE. Non e' una semplificazione: e'
# il punto. Se sul server sono cambiati solo `ls` e `fdisk`, netupdate deve
# proporre e scaricare SOLO QUEI DUE, e per saperlo gli serve un'impronta per
# ognuno. Un'impronta per pacchetto farebbe riscaricare l'intero sistema per
# due programmi, e su una linea lenta e' la differenza fra un aggiornamento che
# si fa e uno che si rimanda per sempre. Con un file per file, in piu', il
# server e' una directory e basta e lo serve qualunque cosa.
#
# ! PER LE APP CI VORRA' UN ARCHIVIO, ed e' un altro compito (@NET-TARGZ): una
# app e' una o piu' directory, e scaricarne i file uno per uno vuol dire un
# giro di rete per ognuno. La strada e' tar.gz, e costa poco perche' il pezzo
# difficile c'e' gia' — lib/eximg/inflate.c fa DEFLATE, lo usano PNG e GIF.
# Le due cose convivono: file per file per il sistema e per gli alberi grossi
# (inflate vuole tutto il buffer in memoria, e gli strumenti sono 150 MB),
# tar.gz per una app e le sue librerie.
#
# ! I PERCORSI SOTTO file/ SONO QUELLI CHE AVRANNO SUL DISCO. netupdate non
# deve tradurre niente: prende una riga di elenco.txt, ci mette davanti l'URL e
# «/file», e ha l'indirizzo da cui scaricare; ci mette davanti «/» e ha il
# posto dove scriverlo. Una tabella di conversione in mezzo sarebbe una terza
# cosa da tenere allineata alle altre due.
# One exception, a rule and not a table: a name ending in .gz or .tgz is
# _gz / _tgz on the server (Altervista would send it decompressed; see the
# renaming after elenco.txt), and netupdate 0.035 knows the same rule.
# =============================================================================

set -e

RADICE=$(cd "$(dirname "$0")/.." && pwd)
cd "$RADICE"
. tools/mancanti.sh     # manca: the parts left out, for repo-update.sh

# ! DUE ARCHITETTURE, DUE REPOSITORY (10 ottobre 2026). ARCH dice per quale
# macchina si pubblica: i386 (di serie: tutto resta com'era) oppure x86_64.
# I binari non sono intercambiabili, quindi stanno in due alberi e in due
# directory - dist/netinst e dist/netinst_64 - e versione.txt dice di chi e'
# («arch = ...»): netupdate rifiuta un repository che non e' per la sua
# macchina, e quello a 64 bit va a cercare da solo la directory con «_64».
ARCH="${ARCH:-i386}"
case "$ARCH" in
    i386)   CODA="";    COSTR=${EXOS_FUORI}/build ;;
    x86_64) CODA="_64"; COSTR=${EXOS_FUORI}/build-64 ;;
    *) echo "mknetinst: ARCH=$ARCH non la conosco (i386 o x86_64)." >&2; exit 1 ;;
esac
ALBERO=$COSTR/iso-exos         # il sistema, composto da `make iso-exos`
STRUMENTI=$COSTR/iso           # il CD degli strumenti, composto da `make iso`
FUORI=dist/netinst$CODA

VERSIONE=$(sed -n 's/^#define EXOS_VERSION *"\(.*\)".*/\1/p' kernel/include/version.h)
DATA=$(date -u +%Y-%m-%dT%H:%M:%SZ)

[ -d "$ALBERO" ] || {
    echo "mknetinst: manca $ALBERO. Lancia prima 'make iso-exos'." >&2
    exit 1
}
[ -n "$VERSIONE" ] || {
    echo "mknetinst: non riesco a leggere EXOS_VERSION da version.h." >&2
    exit 1
}

echo "=== $FUORI: il sistema $VERSIONE ($ARCH) da pubblicare ==="

# the app.txt before: its builds stay for the applications that did not change
# (tools/netinst/archivio_app.py)
APP_PRIMA=$(mktemp)
if [ -f "$FUORI/app.txt" ]; then cp "$FUORI/app.txt" "$APP_PRIMA"; else rm -f "$APP_PRIMA"; fi

rm -rf "$FUORI"
mkdir -p "$FUORI/file"

# --- l'albero ---------------------------------------------------------------
#
# ! SI COPIA, NON SI COLLEGA. Un collegamento simbolico dentro dist/netinst
# funziona finche' la directory resta su questa macchina; appena la si carica
# su un server diventa un file di zero byte o un errore, e il sistema che lo
# scarica non parte. Si paga lo spazio una volta.
cp -a "$ALBERO"/. "$FUORI/file/"

# --- kernel e secondo stadio: i due file che cambiano nome ------------------
#
# ! SUL CD STANNO ALLA RADICE, SU UN DISCO INSTALLATO STANNO IN /boot E CON UN
# ALTRO NOME. `install` copia /KERNEL.BIN in /boot/kernel.bin e /LOADER.BIN in
# /boot/stage2.bin (bin/install/install.c), perche' sul CD il caricatore li
# cerca dove El Torito li mette e su ext2 no. Pubblicandoli com'erano, l'elenco
# prometteva due percorsi CHE SU NESSUNA MACCHINA INSTALLATA ESISTONO: il
# registro li segnava «non ci sono» e un aggiornamento li avrebbe scritti alla
# radice, dove non li guarda nessuno.
#
# Qui si pubblicano col nome che avranno: la riga in testa a questo file — «i
# percorsi sotto file/ sono quelli che avranno sul disco» — o e' vera per
# tutti o non serve a niente.
AVVIO="boot/kernel.bin boot/stage2.bin"
mkdir -p "$FUORI/file/boot"
[ -f "$FUORI/file/KERNEL.BIN" ] && mv "$FUORI/file/KERNEL.BIN" "$FUORI/file/boot/kernel.bin"
[ -f "$FUORI/file/LOADER.BIN" ] && mv "$FUORI/file/LOADER.BIN" "$FUORI/file/boot/stage2.bin"

# ! CHI E' DEL SISTEMA SI SEGNA ADESSO, PRIMA CHE GLI STRUMENTI SI STENDANO
# SOPRA. Dividere i due alberi guardando il percorso — «sotto exos/ e' degli
# strumenti» — sembra ovvio e SBAGLIA: il sistema ha un exos/ suo, ci tiene
# per esempio exos/ssl/certi.pem, i 150 certificati per https. Con la regola
# del percorso quel file finiva nel pacchetto del compilatore C, e chi avesse
# tolto il C si sarebbe ritrovato senza https senza capire perche'. Qui
# l'origine si sa per certo, e sapere costa una `find`.
TEMP=$(mktemp -d)
trap 'rm -rf "$TEMP"' EXIT INT TERM
( cd "$FUORI/file" && find . -type f -printf '%P\n' | LC_ALL=C sort ) > "$TEMP/sistema"

# Gli strumenti, se ci sono. Vanno sotto /exos, che e' il percorso in cui
# `toolinst` li mette e da cui gcc calcola il proprio prefisso — vedi il
# commento in testa a bin/toolinst/toolinst.c: cambiarlo vuol dire un
# compilatore che non parte.
# ! LA PROVA E' gcc, NON «la directory esiste». Prima qui c'era «exos/ non e'
# vuota», e non bastava: build/iso/exos contiene header, stub e libc.so anche
# quando i compilatori non ci sono, quindi il controllo diceva di si' e si
# pubblicavano 74 file di strumenti SENZA UN SOLO COMPILATORE. Chi lo scarica
# non se ne accorge finche' non prova a compilare. E' la stessa idea della
# chiave `prova` del catalogo: un percorso che, se c'e', dice che il gruppo
# c'e' DAVVERO.
STRUM_CI_SONO=no
if [ -x "$STRUMENTI/exos/bin/gcc" ]; then
    mkdir -p "$FUORI/file/exos"
    cp -a "$STRUMENTI/exos"/. "$FUORI/file/exos/"
    STRUM_CI_SONO=si
fi

# ! A LINK THAT CAME IN WITH cp -a BECOMES A COPY (22/11/2026): the CD of the
# tools still had exos/include/ncurses.h -> curses.h from 25/10, cp -a brought
# it here, and a server or MEGA turns it into nothing. A broken one stops.
# (plain sh: this script runs under dash, no < <(...) and no read -d)
ROTTI=$(find "$FUORI/file" -type l ! -exec test -e {} \; -print)
if [ -n "$ROTTI" ]; then
    echo "! collegamenti rotti in $FUORI/file:"
    echo "$ROTTI"
    exit 1
fi
find "$FUORI/file" -type l | while IFS= read -r l; do
    cp -rL "$l" "$l.copia$$" && rm -f "$l" && mv "$l.copia$$" "$l" &&
        echo "  collegamento diventato copia: ${l#"$FUORI"/}"
done

# --- chi possiede cosa -------------------------------------------------------
#
# ! IL PACCHETTO DI UN FILE SI DEDUCE DAL CATALOGO, NON SI SCRIVE DUE VOLTE.
# Prima qui c'era «tutto quel che sta sotto exos/ e' del pacchetto strumenti»,
# e strumenti NON ESISTEVA nel catalogo: elenco.txt e catalogo.txt dicevano due
# cose diverse sulla stessa directory, e chi legge il primo non trova nel
# secondo il pacchetto che gli viene nominato. Adesso l'assegnazione segue le
# stesse chiavi che legge toolinst — `solo` (un percorso che appartiene SOLO a
# quel gruppo) e `file` (un NOME di file, ovunque stia) — con la stessa regola
# di chiusura: quel che nessuno rivendica e' della base.
#
# ! E LA BASE E' DIVERSA NEI DUE ALBERI: sotto exos/ e' [base] degli strumenti
# (il C: gcc, as, ld), fuori e' [sistema]. Sono due cataloghi cuciti in uno.
REGOLE=$(awk '
    /^\[/                    { id = $0; gsub(/[][]/, "", id); next }
    /^[ \t]*solo[ \t]*=/     { sub(/^[^=]*=[ \t]*/, ""); print "solo " id ":" $0 }
    /^[ \t]*file[ \t]*=/     { sub(/^[^=]*=[ \t]*/, ""); print "file " id ":" $0 }
' tools/iso/strumenti.txt 2>/dev/null || true)
printf '%s\n' "$REGOLE" > "$TEMP/regole"

ELE="$FUORI/elenco.txt"

( cd "$FUORI/file" && find . -type f -printf '%P\n' | LC_ALL=C sort ) > "$TEMP/tutti"

# La mappa percorso -> pacchetto, in un passo solo. In fondo c'e' la regola di
# chiusura del catalogo degli strumenti: quel che nessun gruppo rivendica e'
# della base, che li' dentro e' il C.
awk -v R="$TEMP/regole" -v S="$TEMP/sistema" -v AVVIO="$AVVIO" '
    FILENAME == R {
        tipo = $1
        sub(/^[^ ]+ +/, "")
        i = index($0, ":")
        if (i == 0) next
        id = substr($0, 1, i - 1)
        val = substr($0, i + 1)
        if (tipo == "solo") { n_solo++; solo_id[n_solo] = id; solo_p[n_solo] = val }
        if (tipo == "file") { n_nome++; nome_id[n_nome] = id; nome_n[n_nome] = val }
        next
    }
    FILENAME == S { sis[$0] = 1; next }
    BEGIN { n = split(AVVIO, a, " "); for (i = 1; i <= n; i++) avvio[a[i]] = 1 }
    {
        p = $0
        if (p in avvio) { print p "\tavvio"; next }
        if (p in sis)   { print p "\tsistema"; next }

        rel = p;  sub(/^exos\//, "", rel)
        base = rel;  sub(/.*\//, "", base)

        for (i = 1; i <= n_solo; i++)
            if (rel == solo_p[i] || index(rel, solo_p[i] "/") == 1) {
                print p "\t" solo_id[i]; next
            }
        for (i = 1; i <= n_nome; i++)
            if (base == nome_n[i]) { print p "\t" nome_id[i]; next }

        print p "\tbase"
    }
' "$TEMP/regole" "$TEMP/sistema" "$TEMP/tutti" > "$TEMP/mappa"

# --- gli archivi: un giro di rete invece di trenta ---------------------------
#
# ! UN'APPLICAZIONE E' UNA DIRECTORY, NON UN FILE. Scaricarne i pezzi uno per
# uno vuol dire un giro di rete per ognuno: su una linea lenta e' la differenza
# fra installare e rinunciare. Per i pacchetti che ci stanno si pubblica anche
# un tar.gz, e chi installa fa UN giro.
#
# ! MA NON PER TUTTI, E LA RIGA DI TAGLIO E' LA MEMORIA. inflate() vuole il
# buffer d'uscita INTERO dal chiamante (lib/eximg/inflate.h: su EX-OS free()
# non restituisce niente, quindi allocare dentro un ciclo e' una perdita
# permanente), e netupdate tiene l'archivio compresso in un buffer da due
# megabyte. Quindi: archivio per una app, file per file per il sistema di base
# e per gli alberi grossi — gli strumenti sono 150 MB e non ci staranno mai.
# Le due strade convivono, e non e' un ripiego: sono due casi diversi.
#
# ! E IL SISTEMA NON HA ARCHIVIO NEMMENO SE CI STESSE. [sistema] e [avvio] si
# aggiornano FILE PER FILE, perche' `-check` deve poter scaricare i due che
# sono cambiati e non i centosettanta che ci sono.
ARC_TETTO=1572864          # 1,5 MB: sta comodo nel buffer di netupdate
# ! .tar_gz E NON .tar.gz (21 ottobre 2026): un .gz Altervista lo serve con
# Content-Encoding: gzip e Cloudflare lo consegna DECOMPRESSO a chi non chiede
# gzip (nasm.tar.gz 561 KB -> 2,4 MB), l'impronta non torna e netupdate
# ripiegava in silenzio sul file per file. netupdate apre l'archivio in
# memoria dal contenuto: il nome non conta. Vedi tools/mknetinstsrc.sh.
mkdir -p "$FUORI/pacchetti"
: > "$TEMP/archivi"

for id in $(cut -f2 "$TEMP/mappa" | LC_ALL=C sort -u); do
    case "$id" in sistema|avvio) continue ;; esac

    awk -F'\t' -v p="$id" '$2 == p { print $1 }' "$TEMP/mappa" > "$TEMP/lista"
    [ -s "$TEMP/lista" ] || continue

    # ! FORMATO ustar E NIENTE ESTENSIONI GNU: il lettore dall'altra parte e'
    # un'intestazione da 512 byte letta in ottale, e deve restare tale. Se un
    # percorso non ci sta, tar lo dice e l'archivio non si pubblica — meglio
    # un pacchetto senza archivio che un archivio che il lettore non sa aprire.
    if ! tar --format=ustar -czf "$FUORI/pacchetti/$id.tar_gz" \
             -C "$FUORI/file" -T "$TEMP/lista" 2>/dev/null; then
        rm -f "$FUORI/pacchetti/$id.tar_gz"
        echo "     ! $id: tar non riesce a fare l'archivio (percorsi troppo lunghi?)"
        continue
    fi

    arcb=$(stat -c %s "$FUORI/pacchetti/$id.tar_gz")
    if [ "$arcb" -gt "$ARC_TETTO" ]; then
        rm -f "$FUORI/pacchetti/$id.tar_gz"
        continue                    # troppo grosso: resta il file per file
    fi
    srot=$(while IFS= read -r f; do stat -c %s "$FUORI/file/$f"; done < "$TEMP/lista" \
           | awk '{ s += $1 } END { print s + 0 }')
    printf '%s\t%s\t%s\t%s\n' "$id" "$arcb" \
        "$(sha256sum "$FUORI/pacchetti/$id.tar_gz" | cut -d' ' -f1)" "$srot" \
        >> "$TEMP/archivi"
done

# elenco_a_parte ID PEZZO DOVE: pacchetti/ID.txt, l'elenco di un pacchetto
# che non sta in elenco.txt (vedi Exilla, sotto). DOVE e' una directory sotto
# file/ o un file con un percorso per riga; i file piu' grossi di PEZZO byte
# restano sul server solo a pezzi (.p000, .p001, ...).
elenco_a_parte() {
    local id=$1 pezzo=$2 dove=$3 p b h
    {
        echo "# percorso<TAB>byte<TAB>sha256<TAB>pacchetto[<TAB>pezzi=<byte per pezzo>]"
        if [ -f "$dove" ]; then LC_ALL=C sort "$dove"
        else ( cd "$FUORI/file" && find "$dove" -type f -printf '%p\n' | LC_ALL=C sort ); fi \
        | while IFS= read -r p; do
            b=$(stat -c %s "$FUORI/file/$p")
            h=$(sha256sum "$FUORI/file/$p" | cut -d' ' -f1)
            if [ "$b" -gt "$pezzo" ]; then
                # split numera da 000 e non lascia l'intero: sul server ci
                # vanno solo i pezzi.
                split -b "$pezzo" -d -a 3 "$FUORI/file/$p" "$FUORI/file/$p.p"
                rm -f "$FUORI/file/$p"
                printf '%s\t%s\t%s\t%s\tpezzi=%s\n' "$p" "$b" "$h" "$id" "$pezzo"
            else
                printf '%s\t%s\t%s\t%s\n' "$p" "$b" "$h" "$id"
            fi
        done
    } > "$FUORI/pacchetti/$id.txt"
}
mb_di() {
    awk -F'\t' '!/^#/ { s += $2 } END { printf "%d", (s + 1048575) / 1048576 }' \
        "$FUORI/pacchetti/$1.txt"
}

# --- Exilla: un pacchetto con l'ELENCO SUO e i file grossi A PEZZI -----------
#
# ! EXILLA (Firefox per EX-OS) E' UN PACCHETTO COME GLI ALTRI PER CHI LO
# INSTALLA - `netupdate -install:exilla` - E NON LO E' PER CHI LO PUBBLICA, per
# due ragioni che sono due numeri: pesa 300 MB contro i 12 del sistema, e uno
# dei suoi file ne fa 190 da solo.
#
# ! I SUOI FILE NON STANNO IN elenco.txt, MA IN pacchetti/exilla.txt. Quel che
# sta in elenco.txt e' cio' che `-check -yesall` porta su ogni macchina: con
# Exilla li' dentro, aggiornare un portatile del 2004 vorrebbe dire scaricargli
# trecento megabyte di un navigatore che non puo' far girare. Il catalogo dice
# dove sta l'elenco del pacchetto (chiave `elenco`, con la sua impronta in
# `elimpronta`); netupdate lo va a prendere solo se il pacchetto e' installato
# o lo si sta installando, e da li' in poi lo tratta come le altre righe. Un
# netupdate vecchio vede un pacchetto senza file e lo dice: non rompe niente.
#
# ! E I FILE SOPRA I 16 MB SI PUBBLICANO A PEZZI: firefox.p000, .p001, ...
# Uno spazio web ha un tetto per file che non sta scritto da nessuna parte
# finche' non lo si tocca, e una linea di casa che cade a meta' di 190 MB
# ricomincia da un pezzo, non da capo. La riga dell'elenco porta l'impronta e
# i byte del file INTERO - e' quello che finisce sul disco, ed e' quello che
# -check confronta - piu' una quinta colonna, `pezzi=<byte>`: quanto e' lungo
# ogni pezzo. netupdate li mette in fila nello stesso .new.
#
# ! firefox (e dal 30/11 le sue .so) SI PUBBLICA SENZA SIMBOLI: 192 MB invece di 274. La copia con i
# simboli resta in cross_build, dove servono (nm, objdump, addr2line).
#
# Da dove si prende: EXILLA_DIST, che tools/exilla/costruisci-privato.sh
# esporta perche' la sua copia dell'albero non ha cross_build; altrimenti il
# posto dove lo lascia tools/exilla/prova-gecko.sh. Se non c'e', il repository
# si pubblica senza Exilla e lo dice.
EXILLA_DIST="${EXILLA_DIST:-${EXOS_FUORI}/cross_build/exilla-obj/gecko/dist/firefox}"
EXILLA_LANCIA=${EXOS_FUORI}/build/exilla/exilla
# 64 bit (16 October 2026): the Firefox built for x86_64-exos (EXOS_ARCH=x86_64
# tools/exilla/gecko-costruisci.sh, packaged by prova-gecko.sh) and the
# launcher that make utente64 builds with the desktop
if [ "$ARCH" = x86_64 ]; then
    EXILLA_DIST="${EXILLA_DIST64:-${EXOS_FUORI}/cross_build/exilla-obj/gecko64/dist/firefox}"
    EXILLA_LANCIA=${EXOS_FUORI}/build-64/exwin/bin/exilla
fi
EXILLA_ICONE=exwin/bin/exilla
EXILLA_DOVE=exwin/app/exilla
EXILLA_PEZZO=16777216
EXILLA_CI_E=no
EXILLA_MB=0
SIS_MB=$(du -sm "$FUORI/file" | cut -f1)

if [ -f "$EXILLA_DIST/firefox" ] && [ -f "$EXILLA_LANCIA" ]; then
    EXILLA_CI_E=si
    E="$FUORI/file/$EXILLA_DOVE"
    mkdir -p "$E" "$FUORI/pacchetti"

    # firefox-bin e' una seconda copia di firefox che qui nessuno lancia;
    # pingsender manda la telemetria, che e' spenta.
    ( cd "$EXILLA_DIST" && find . -type f ! -name firefox ! -name firefox-bin \
          ! -name pingsender -print0 | cpio -0 -pdm --quiet "$RADICE/$E" )
    strip -o "$E/firefox" "$EXILLA_DIST/firefox"
    # ! THE LIBRARIES TOO (30/11/2026): Gecko is shared now, as on Linux, and
    # libxul.so with its symbols is 306 MB at 64 bit. strip keeps .dynsym,
    # which is what the loader needs; the full copies stay in cross_build.
    find "$E" -name '*.so' -type f -exec strip {} \;
    cp "$EXILLA_LANCIA" "$E/exilla"
    cp "$EXILLA_ICONE"/exilla_64.ico "$EXILLA_ICONE"/exilla_128.ico "$E/"
    # Which CJK font for each language (serif, sans-serif, monospace): the
    # names of the faces of [font-cjk], read by Gecko from defaults/pref.
    mkdir -p "$E/defaults/pref"
    cp tools/font-cjk/exos-cjk.js "$E/defaults/pref/"
    # audio and video with several processes: see the file
    cp tools/exilla/exos-media.js "$E/defaults/pref/"

    elenco_a_parte exilla "$EXILLA_PEZZO" "$EXILLA_DOVE"
    EXILLA_MB=$(mb_di exilla)
fi

# --- Exbird: la posta (Thunderbird 161), un pacchetto come Exilla ------------
#
# ! NEVER IN THE BASE SYSTEM (the user, 30/11/2026): whoever wants it runs
# netupdate -install:exbird. Same rules as Exilla: its own list
# (pacchetti/exbird.txt), files over 16 MB in pieces, program and .so
# stripped (the copies with symbols stay in cross_build). The name and the
# icons are ours (tools/branding-exos.py): "Thunderbird" is Mozilla's mark.
EXBIRD_DIST="${EXBIRD_DIST:-${EXOS_FUORI}/cross_build/thunderbird-obj/tb/dist/thunderbird}"
EXBIRD_LANCIA=${EXOS_FUORI}/build/exbird/exbird
if [ "$ARCH" = x86_64 ]; then
    EXBIRD_DIST="${EXBIRD_DIST64:-${EXOS_FUORI}/cross_build/thunderbird-obj/tb64/dist/thunderbird}"
    EXBIRD_LANCIA=${EXOS_FUORI}/build-64/exwin/bin/exbird
fi
EXBIRD_DOVE=exwin/app/exbird
EXBIRD_CI_E=no
EXBIRD_MB=0
if [ -f "$EXBIRD_DIST/thunderbird" ] && [ -f "$EXBIRD_LANCIA" ]; then
    EXBIRD_CI_E=si
    E="$FUORI/file/$EXBIRD_DOVE"
    mkdir -p "$E" "$FUORI/pacchetti"
    # thunderbird-bin is a second copy nobody starts; pingsender is telemetry
    ( cd "$EXBIRD_DIST" && find . -type f ! -name thunderbird ! -name thunderbird-bin \
          ! -name pingsender -print0 | cpio -0 -pdm --quiet "$RADICE/$E" )
    strip -o "$E/thunderbird" "$EXBIRD_DIST/thunderbird"
    find "$E" -name '*.so' -type f -exec strip {} \;
    cp "$EXBIRD_LANCIA" "$E/exbird"
    cp exwin/bin/exbird/exbird_64.ico exwin/bin/exbird/exbird_128.ico "$E/"
    mkdir -p "$E/defaults/pref"
    cp tools/font-cjk/exos-cjk.js "$E/defaults/pref/"
    elenco_a_parte exbird "$EXILLA_PEZZO" "$EXBIRD_DOVE"
    EXBIRD_MB=$(mb_di exbird)
fi

# --- ExOffice: LibreOffice for EX-OS, a package like Exbird (5 December 2026) ---
#
# ! NEVER IN THE BASE SYSTEM, AND NOT UNDER ITS OWN NAME: "LibreOffice" and its
# logos are The Document Foundation's marks, the build is changed by us (the
# user: "Chiamalo ExOffice"). The tree LibreOffice installs
# (cross_build/libreoffice-obj<bit>/instdir) goes to exwin/app/exoffice with
# the name changed in its data - ooName in share/registry/main.xcd, which
# every %PRODUCTNAME of the interface reads, ProductKey in bootstraprc,
# UpdateID in versionrc - and our pictures (tools/libreoffice-exos/icone.py:
# the splash, the About and Start Center logos, the menu icons). No rebuild:
# the name is data. Its own list (pacchetti/exoffice.txt), files over 16 MB in
# pieces, every ELF stripped (the copies with symbols stay in cross_build).
# The launcher (exwin/bin/exoffice) and six copies of it, one per component:
# the program reads the component from its name.
EXOFFICE_DIST="${EXOFFICE_DIST:-${EXOS_FUORI}/cross_build/libreoffice-obj32/instdir}"
EXOFFICE_LANCIA=${EXOS_FUORI}/build/exoffice/exoffice
if [ "$ARCH" = x86_64 ]; then
    EXOFFICE_DIST="${EXOFFICE_DIST64:-${EXOS_FUORI}/cross_build/libreoffice-obj64/instdir}"
    EXOFFICE_LANCIA=${EXOS_FUORI}/build-64/exwin/bin/exoffice
fi
EXOFFICE_DOVE=exwin/app/exoffice
EXOFFICE_CI_E=no
EXOFFICE_MB=0
if [ -f "$EXOFFICE_DIST/program/soffice.bin" ] && [ -f "$EXOFFICE_LANCIA" ]; then
    EXOFFICE_CI_E=si
    E="$FUORI/file/$EXOFFICE_DOVE"
    mkdir -p "$E" "$FUORI/pacchetti"
    # user/ is the profile the tests left in the tree: everyone gets his own
    ( cd "$EXOFFICE_DIST" && find . -path ./user -prune -o -type f -print0 \
          | cpio -0 -pdm --quiet "$RADICE/$E" )
    find "$E" -type f \( -name '*.so' -o -name '*.so.*' -o -name '*.bin' -o -name oosplash \) \
        -exec strip {} \; 2> /dev/null
    # the name, in the data
    sed -i 's|<prop oor:name="ooName"><value>LibreOffice[A-Za-z]*</value>|<prop oor:name="ooName"><value>ExOffice</value>|' \
        "$E/share/registry/main.xcd"
    sed -i 's|^ProductKey=LibreOffice[A-Za-z]* |ProductKey=ExOffice |' "$E/program/bootstraprc"
    sed -i 's|^UpdateID=LibreOffice[A-Za-z]*_|UpdateID=ExOffice_|' "$E/program/versionrc"
    grep -q '<value>ExOffice</value>' "$E/share/registry/main.xcd" ||
        { echo "! ExOffice: ooName non trovato in main.xcd"; exit 1; }
    # the pictures
    IC=$(mktemp -d)
    python3 tools/libreoffice-exos/icone.py "$IC" > /dev/null || { echo "! ExOffice: icone.py"; exit 1; }
    cp "$IC/intro.png" "$IC/intro-highres.png" "$E/program/"
    cp "$IC"/shell/*.svg "$E/program/shell/"
    for n in exoffice writer calc impress draw base math; do
        cp "$IC/${n}_64.ico" "$IC/${n}_128.ico" "$E/"
    done
    rm -rf "$IC"
    # the launcher and its copies
    for n in exoffice writer calc impress draw base math; do
        cp "$EXOFFICE_LANCIA" "$E/$n"
    done
    elenco_a_parte exoffice "$EXILLA_PEZZO" "$EXOFFICE_DOVE"
    EXOFFICE_MB=$(mb_di exoffice)
fi
# --- i caratteri cinesi, giapponesi e coreani: [font-cjk], voluto da Exilla ---
#
# ! NOVANTATRE MEGABYTE DI CARATTERI NON VANNO SU OGNI MACCHINA: come Exilla,
# hanno l'elenco loro (pacchetti/font-cjk.txt) e i file a pezzi da 16 MB, e li
# porta solo `netupdate -install:font-cjk` - o -install:exilla, che li vuole.
# Senza, Exilla scrive le pagine cinesi, giapponesi e coreane a quadratini.
#
# ! STANNO IN /exwin/font, ACCANTO AGLI ALTRI, perche' e' li' che Gecko cerca
# (gfxExosPlatform: /exwin/font, poi /cdrom/exwin/font). ExWin non li apre:
# lib/exwin/exwin.c carica la sua lista di nomi, non la directory.
#
# Da dove: tools/font-cjk/prepara.sh (Noto Sans CJK e Noto Serif CJK, Regular
# e Bold, con la licenza OFL).
FONT_CJK_DIST="${FONT_CJK_DIST:-${EXOS_FUORI}/cross_build/terze-parti/noto-cjk/scelti}"
FONT_CJK_CI_E=no
FONT_CJK_MB=0
if [ -f "$FONT_CJK_DIST/NotoSansCJK-Regular.ttc" ] && [ "$EXILLA_CI_E" = si ]; then
    FONT_CJK_CI_E=si
    mkdir -p "$FUORI/file/exwin/font"
    cp "$FONT_CJK_DIST"/*.ttc "$FONT_CJK_DIST/NotoCJK-LICENSE.txt" "$FUORI/file/exwin/font/"
    ( cd "$FONT_CJK_DIST" && ls *.ttc NotoCJK-LICENSE.txt | sed 's|^|exwin/font/|' ) > "$TEMP/cjk"
    elenco_a_parte font-cjk "$EXILLA_PEZZO" "$TEMP/cjk"
    FONT_CJK_MB=$(mb_di font-cjk)
fi

# --- il catalogo ------------------------------------------------------------
#
# ! IL FORMATO E' QUELLO DI tools/iso/strumenti.txt, e non e' pigrizia: quel
# file e' gia' un catalogo di pacchetti con le dipendenze (`vuole`), le prove
# di presenza (`prova`) e i pesi, ed e' gia' letto da toolinst. Due formati per
# la stessa cosa vuol dire due parser, e il secondo sbaglia dove il primo
# aveva gia' imparato.
#
# ! IL SISTEMA SI CHIAMA [sistema] E NON [base], e la ragione e' che [base]
# ESISTE GIA': e' il gruppo C del CD degli strumenti. Due blocchi con la stessa
# etichetta nello stesso catalogo vuol dire che il secondo cancella il primo,
# e nessuno se ne accorge finche' `-install:base` non installa la cosa
# sbagliata. Gli id dei gruppi degli strumenti restano quelli del CD: due nomi
# per la stessa cosa e' il modo di far divergere due elenchi.
CAT="$FUORI/catalogo.txt"
{
    echo "# ============================================================="
    echo "# catalogo.txt — i pacchetti pubblicati, per netupdate"
    echo "#"
    echo "# Stesse chiavi di tools/iso/strumenti.txt: nome, dice, prova,"
    echo "# vuole, mbyte, sempre. Le righe che non cominciano con una chiave"
    echo "# nota si ignorano, cosi' un catalogo scritto per un netupdate piu'"
    echo "# nuovo non rompe quello vecchio."
    echo "#"
    echo "# I percorsi di prova e solo sono quelli che i file avranno SUL"
    echo "# DISCO, senza la barra davanti: la stessa forma di elenco.txt."
    echo "#"
    echo "# Un pacchetto che ha anche un ARCHIVIO porta quattro chiavi in piu':"
    echo "#   archivio      dove sta il tar.gz (.tar_gz), sotto la radice del server"
    echo "#   arcbyte       quanto pesa compresso"
    echo "#   arcimpronta   la sua sha256"
    echo "#   arcsrotolato  quanto occupa aperto: chi lo apre deve sapere"
    echo "#                 PRIMA se ci sta in memoria"
    echo "# Chi non ce le ha si scarica file per file, ed e' il caso del"
    echo "# sistema di base: -check deve poter prendere i due file cambiati e"
    echo "# non i centosettanta che ci sono."
    echo "# ============================================================="
    echo ""
    echo "[avvio]"
    echo "nome   = Avvio"
    echo "dice   = il kernel e il secondo stadio del caricatore"
    echo "prova  = boot/kernel.bin"
    echo "sempre = si"
    echo "mbyte  = 1"
    echo "nota   = ! QUESTI DUE NON SONO FILE COME GLI ALTRI. Su ext2 il"
    echo "nota   = kernel non e' contiguo, e il settore di avvio contiene la"
    echo "nota   = MAPPA DEI SETTORI del file: copiarci sopra senza rifare la"
    echo "nota   = mappa da' un disco che non parte piu'. Si scarica accanto,"
    echo "nota   = si verifica, si rifa' la mappa, e il settore di avvio si"
    echo "nota   = tocca per ULTIMO."
    echo ""
    echo "[sistema]"
    echo "nome   = Sistema di base"
    echo "dice   = shell, programmi, driver, librerie, configurazione"
    echo "vuole  = avvio"
    echo "prova  = bin/sh"
    echo "sempre = si"
    echo "mbyte  = $SIS_MB"
    echo ""
    if [ "$STRUM_CI_SONO" = si ] && [ -f tools/iso/strumenti.txt ]; then
        echo "# --- gli strumenti di sviluppo, dal catalogo del CD ---"
        echo "# Copiato da tools/iso/strumenti.txt: e' lo stesso elenco, e"
        echo "# tenerne uno solo e' il punto. Cambiano tre cose e solo quelle:"
        echo "# i percorsi di prova/solo prendono davanti exos/, che e' dove"
        echo "# l'albero vive sul disco, e la riga «sempre» se ne va — li'"
        echo "# voleva dire «se prendi gli strumenti prendi anche il C», qui"
        echo "# vorrebbe dire «non si puo' togliere», che e' un'altra cosa e"
        echo "# non e' vera: a tenere in piedi le dipendenze ci pensa vuole."
        echo ""
        sed -n '/^\[/,$p' tools/iso/strumenti.txt \
            | sed -e 's|^solo *= *|solo   = exos/|' \
                  -e 's|^prova *= *|prova  = exos/|' \
                  -e '/^sempre *= */d' \
            | awk -v A="$TEMP/archivi" '
                BEGIN {
                    while ((getline riga < A) > 0) {
                        split(riga, c, "\t")
                        arc[c[1]] = c[2] "\t" c[3] "\t" c[4]
                    }
                }
                /^\[/ {
                    print
                    id = $0; gsub(/[][]/, "", id)
                    if (id in arc) {
                        split(arc[id], c, "\t")
                        print "archivio = pacchetti/" id ".tar_gz"
                        print "arcbyte  = " c[1]
                        print "arcimpronta = " c[2]
                        print "arcsrotolato = " c[3]
                    }
                    next
                }
                { print }
            '
    fi
    if [ "$EXILLA_CI_E" = si ]; then
        echo ""
        echo "# --- Exilla: l'elenco dei suoi file sta a parte (vedi mknetinst.sh) ---"
        echo "[exilla]"
        echo "nome   = Exilla"
        echo "dice   = Firefox per EX-OS: vuole almeno 2 GB di memoria"
        echo "prova  = $EXILLA_DOVE/firefox"
        echo "mbyte  = $EXILLA_MB"
        echo "elenco = pacchetti/exilla.txt"
        echo "elimpronta = $(sha256sum "$FUORI/pacchetti/exilla.txt" | cut -d' ' -f1)"
        echo "menu   = Internet/Exilla (Firefox) | /$EXILLA_DOVE/exilla | /$EXILLA_DOVE/exilla_64.ico | ram=2048"
        # web addresses open in Exilla, if the user has not chosen (netupdate 0.055)
        echo "tipi   = http: https:"
        [ "$FONT_CJK_CI_E" = si ] && echo "vuole  = font-cjk"
    fi
    if [ "$EXBIRD_CI_E" = si ]; then
        echo ""
        echo "# --- Exbird, la posta: l'elenco dei suoi file sta a parte (vedi mknetinst.sh) ---"
        echo "[exbird]"
        echo "nome   = Exbird"
        echo "dice   = La posta di EX-OS (Thunderbird per EX-OS): vuole almeno 1 GB di memoria"
        echo "prova  = $EXBIRD_DOVE/thunderbird"
        echo "mbyte  = $EXBIRD_MB"
        echo "elenco = pacchetti/exbird.txt"
        echo "elimpronta = $(sha256sum "$FUORI/pacchetti/exbird.txt" | cut -d' ' -f1)"
        echo "menu   = Internet/Exbird (posta) | /$EXBIRD_DOVE/exbird | /$EXBIRD_DOVE/exbird_64.ico | ram=1024"
    fi
    if [ "$EXOFFICE_CI_E" = si ]; then
        echo ""
        echo "# --- ExOffice, l'ufficio: l'elenco dei suoi file sta a parte (vedi mknetinst.sh) ---"
        echo "[exoffice]"
        echo "nome   = ExOffice"
        echo "dice   = L'ufficio di EX-OS (LibreOffice per EX-OS): testi, fogli, presentazioni, disegni; vuole almeno 1 GB di memoria"
        echo "prova  = $EXOFFICE_DOVE/program/soffice.bin"
        echo "mbyte  = $EXOFFICE_MB"
        echo "elenco = pacchetti/exoffice.txt"
        echo "elimpronta = $(sha256sum "$FUORI/pacchetti/exoffice.txt" | cut -d' ' -f1)"
        # what its libraries link (DT_NEEDED, tools/libreoffice-exos/prova.sh)
        for v in qt5 icu nss nspr sqlite fontconfig libintl python harfbuzz graphite freetype \
                 libpng expat zlib bzip2 zstd ssl; do
            echo "vuole  = $v"
        done
        # ! THE MAIN ONE LAST: a netupdate before 0.062 keeps only the last
        # menu line, and that one must be the suite
        for c in "Writer (testi):writer" "Calc (fogli di calcolo):calc" "Impress (presentazioni):impress" \
                 "Draw (disegni):draw" "Base (database):base" "Math (formule):math" "ExOffice:exoffice"; do
            echo "menu   = Ufficio/${c%%:*} | /$EXOFFICE_DOVE/${c##*:} | /$EXOFFICE_DOVE/${c##*:}_64.ico | ram=1024"
        done
        echo "tipi   = odt ott ods ots odp otp odg otg odb odf doc dot docx xls xlsx ppt pptx rtf csv"
    fi
    if [ "$FONT_CJK_CI_E" = si ]; then
        echo ""
        echo "# --- i caratteri CJK di Exilla: anche loro con l'elenco a parte ---"
        echo "[font-cjk]"
        echo "nome   = Caratteri cinesi, giapponesi e coreani"
        echo "dice   = Noto Sans CJK e Noto Serif CJK per le pagine di Exilla (licenza OFL)"
        echo "prova  = exwin/font/NotoSansCJK-Regular.ttc"
        echo "mbyte  = $FONT_CJK_MB"
        echo "elenco = pacchetti/font-cjk.txt"
        echo "elimpronta = $(sha256sum "$FUORI/pacchetti/font-cjk.txt" | cut -d' ' -f1)"
    fi
} > "$CAT"

# --- l'elenco dei file ------------------------------------------------------
#
# ! L'IMPRONTA C'E' PER OGNI FILE, e serve a una cosa sola ma indispensabile:
# distinguere uno scaricamento riuscito da uno interrotto a meta'. Senza, un
# file troncato ha la data giusta e la dimensione sbagliata, e la volta dopo
# non viene riscaricato perche' «c'e' gia'».
#
# ! LA COLONNA `essenziale` (netupdate 0.031, kernel 0.263). I file che
# corrispondono a tools/netinst/essenziali.txt - kernel, secondo stadio, ogni
# dev/*.mod, libc, sh, login, mount, install, netupdate - finiscono con una
# quinta colonna: a una macchina che non li ha arrivano con i file cambiati,
# anche con `-check -yes`. Senza, il kernel 0.263 arrivava senza il suo modulo
# (un file «mai installato», quindi facoltativo) e il disco partiva in sola
# lettura. I netupdate piu' vecchi ignorano la colonna.
ESS=$(grep -v '^#' tools/netinst/essenziali.txt | grep -v '^[[:space:]]*$' || true)
set -f                  # the patterns are for `case`, not for the shell here
{
    echo "# percorso<TAB>byte<TAB>sha256<TAB>pacchetto[<TAB>essenziale]"
    while IFS='	' read -r p pac; do
        b=$(stat -c %s "$FUORI/file/$p")
        h=$(sha256sum "$FUORI/file/$p" | cut -d' ' -f1)
        e=""
        for m in $ESS; do
            # shellcheck disable=SC2254
            case "$p" in $m) e="	essenziale"; break ;; esac
        done
        printf '%s\t%s\t%s\t%s%s\n' "$p" "$b" "$h" "$pac" "$e"
    done < "$TEMP/mappa"
} > "$ELE"
set +f

# ! A .gz OR .tgz FILE GOES ON THE SERVER AS _gz / _tgz (26 October 2026), as
# the packages and the source archive already do (see ARC_TETTO above): the
# sources under exos/src (ncurses-6.6.tar.gz, mariadb-11.8.9.tar.gz...) would
# reach netupdate decompressed through Altervista and Cloudflare, with the
# wrong hash. elenco.txt keeps the real name, the one written on the disk;
# netupdate 0.035 asks the server for the other (nome_sul_server). Done after
# the package archives, which hold the files under their real names.
# ! AND .gz IN THE MIDDLE TOO (28 October 2026, netupdate 0.036, the user's
# choice): openssl-4.1.0.tar.gz.asc, zstd-1.5.7.tar.gz.sha256 become
# .tar_gz.asc, .tar_gz.sha256 - no ".gz" before a dot or at the end of a
# name on the server. Same rule as gz_nome in netupdate and nome_server in
# exagonx/comune.sh.
while IFS='	' read -r p pac; do
    b=${p##*/}
    nb=$(printf '%s' "$b" | sed -E ':a;s/\.(t?gz)(\.|$)/_\1\2/;ta')
    [ "$nb" = "$b" ] || mv "$FUORI/file/$p" "$FUORI/file/${p%"$b"}$nb"
done < "$TEMP/mappa"

# Se nessun pacchetto ha meritato un archivio, la directory non ci va: una
# directory vuota su un server e' una domanda a cui nessuno sa rispondere.
rmdir "$FUORI/pacchetti" 2>/dev/null || true

N_FILE=$(grep -vc '^#' "$ELE" || true)

# ! IL CONTO PER PACCHETTO SI STAMPA, e non e' decorazione: un pacchetto del
# catalogo che non possiede NESSUN file e' un errore che si vede solo cosi'
# — vuol dire che i suoi `solo` non combaciano piu' con l'albero, e chi lo
# installasse scaricherebbe zero file credendo di averlo installato.
CONTI=$(cat "$ELE" "$FUORI"/pacchetti/*.txt 2>/dev/null | grep -v '^#' | cut -f4 | LC_ALL=C sort | uniq -c | sort -rn)

# ! A "vuole" TOWARDS A PACKAGE WITH NO FILE ON THIS ARCHITECTURE GOES (D38,
# the user's answer 2): librsvg, rust and git are built at 64 bit only, and at
# 32 bit [icone-adwaita] wanting [librsvg] would make netupdate -check report
# a package missing for ever. Taken out of the catalog before app.txt is made
# from it and before the signature; said in the summary.
VUOLE_TOLTI=""
for id in $(grep '^\[' "$CAT" | tr -d '[]'); do
    printf '%s\n' "$CONTI" | awk -v i="$id" '$2 == i { trovato = 1 } END { exit !trovato }' && continue
    grep -q "^vuole *= *$id *\$" "$CAT" || continue
    VUOLE_TOLTI="$VUOLE_TOLTI $id"
    sed -i "/^vuole *= *$id *\$/d" "$CAT"
done

# --- le verifiche (netupdate 0.044) -----------------------------------------
#
# tools/netinst/verifiche/*.sh: the scripts netupdate downloads and runs with
# /bin/sh after an update, to check that the machine is fit for what arrived
# or to say what to do by hand (see LE VERIFICHE in bin/netupdate/netupdate.c).
# Each one names its package on a line `# pacchetto = <id>` ("sistema" for
# every machine). verifiche.txt lists them with their fingerprint, and
# versione.txt names verifiche.txt by its own: the same chain as the files.
# ! A SCRIPT WITHOUT ITS PACKAGE LINE STOPS THE BUILD: published, it would
# never run, and nobody would see why.
rm -rf "$FUORI/verifiche" "$FUORI/verifiche.txt"
VER_SHA=""
if ls tools/netinst/verifiche/*.sh > /dev/null 2>&1; then
    # ! /bin/sh OF EX-OS HAS "if" AND NOTHING ELSE. A "for" in sistema.sh (17
    # December 2026) left $p empty, grep read the keyboard and netupdate hung
    # there: such a script does not leave this machine.
    if grep -nE '(^|;)[[:space:]]*(for|while|until|case|select|function|continue|break|do|done|esac)([[:space:];]|$)' \
        tools/netinst/verifiche/*.sh; then
        echo "mknetinst: ! le righe qui sopra non sono per la shell di EX-OS, che conosce solo if/elif/else" >&2
        exit 1
    fi
    mkdir -p "$FUORI/verifiche"
    {
        echo "# verifiche.txt - <pacchetto> TAB <file> TAB <sha256>; vedi netupdate -verifica"
        for v in tools/netinst/verifiche/*.sh; do
            pv=$(sed -n 's/^# *pacchetto *= *\([a-z0-9_-]*\).*/\1/p' "$v" | head -1)
            [ -n "$pv" ] || { echo "mknetinst: $v non dice '# pacchetto = ...'" >&2; exit 1; }
            LC_ALL=C grep -q '[^[:print:][:space:]]' "$v" && { echo "mknetinst: $v non e' ASCII" >&2; exit 1; }
            cp "$v" "$FUORI/verifiche/"
            printf '%s\t%s\t%s\n' "$pv" "${v##*/}" "$(sha256sum "$v" | cut -d' ' -f1)"
        done
    } > "$FUORI/verifiche.txt" || exit 1
    VER_SHA=$(sha256sum "$FUORI/verifiche.txt" | cut -d' ' -f1)
fi

# --- l'archivio per applicazione (netupdate 0.050, voce 107) ----------------
#
# app.txt and app/<id>.txt: every application with its version, its build and
# its own list of files. The netupdates before 0.050 keep reading catalogo.txt
# and elenco.txt, which from here on name only [avvio] and [sistema]: they
# bring the system - and the new netupdate in it - up to date, and the new one
# reads app.txt. See tools/netinst/archivio_app.py.
BYTE_TUTTI=$(grep -v "^#" "$ELE" | awk -F"\t" "{ s += \$2 } END { printf \"%d\", s }")
python3 tools/netinst/archivio_app.py "$FUORI" "$VERSIONE" "${APP_PRIMA:--}" \
    "$(date -u +%Y%m%d%H%M)" || { echo "mknetinst: app.txt non si scrive" >&2; exit 1; }
rm -f "$APP_PRIMA"
# ! EVERY LIBRARY ASKED FOR MUST COME WITH ITS CHAIN OF vuole (20 November
# 2026): Qt 5 wanted libpng16, freetype and harfbuzz, which had no package,
# and a VLC installed by netupdate did not start. Said loudly, not fatal.
python3 tools/netinst/controlla_dipendenze.py "$FUORI" \
    || echo "mknetinst: ! qui sopra, librerie che i programmi chiedono e che netupdate non porta"

# --- il file di versione ----------------------------------------------------
#
# ! E' IL PRIMO E IL PIU' PICCOLO, ed e' voluto: netupdate lo scarica a ogni
# controllo, anche quando non c'e' niente da fare. Ci sta dentro l'impronta
# degli altri due, cosi' un controllo che non trova niente di nuovo costa UN
# giro di rete e non trecento.
{
    echo "# versione.txt — la prima cosa che netupdate legge"
    echo "versione  = $VERSIONE"
    echo "arch      = $ARCH"
    echo "data      = $DATA"
    echo "file      = $N_FILE"
    echo "byte      = $BYTE_TUTTI"
    echo "catalogo  = $(sha256sum "$CAT" | cut -d' ' -f1)"
    echo "elenco    = $(sha256sum "$ELE" | cut -d' ' -f1)"
    echo "app       = $(sha256sum "$FUORI/app.txt" | cut -d' ' -f1)"
    [ -z "$VER_SHA" ] || echo "verifiche = $VER_SHA"
} > "$FUORI/versione.txt"

# ! FIRMATO (debug/bug_NETUPD001, 25/11/2026): la riga "firma" in fondo e'
# ed25519 di tutto cio' che la precede, con la chiave in ~/ex_os/chiavi. Senza
# firma il netupdate nuovo rifiuta il server: un versione.txt in chiaro
# decideva cosa installare ed eseguire come root.
python3 tools/netinst/firma.py firma "$FUORI/versione.txt" \
    || echo "mknetinst: ! VERSIONE.TXT NON FIRMATO: netupdate rifiutera' questo albero (tools/netinst/firma.py crea)"

echo ""
cat "$FUORI/versione.txt" | grep -v '^#' | sed 's/^/  /'
echo ""
echo "  i file, per pacchetto:"
printf '%s\n' "$CONTI" | sed 's/^/    /'

# I pacchetti dichiarati nel catalogo che non possiedono nessun file. Vedi il
# commento sopra CONTI: si vedono solo contando.
VUOTI=""
for id in $(grep '^\[' "$FUORI/app.txt" | tr -d '[]'); do
    printf '%s\n' "$CONTI" | awk -v i="$id" '$2 == i { trovato = 1 }
                                              END { exit !trovato }' || VUOTI="$VUOTI $id"
done
if [ -n "$VUOTI" ]; then
    echo ""
    echo "  ! PACCHETTI SENZA NESSUN FILE:$VUOTI"
    echo "    Sono nel catalogo e non possiedono niente: i loro 'solo' non"
    echo "    combaciano con l'albero. Chi li installasse scaricherebbe zero"
    echo "    file credendo di aver installato qualcosa."
fi
if [ -n "$VUOLE_TOLTI" ]; then
    echo ""
    echo "  vuole tolti (pacchetti senza file a $ARCH, D38):$VUOLE_TOLTI"
fi
# =============================================================================
# IL PUNTO DI RACCOLTA DEI REFERTI — report/
#
# ! VIAGGIA CON netinst PERCHE' E' LO STESSO SERVER, ed e' l'unica ragione. Non
# c'entra niente con l'aggiornamento del sistema: e' un posto dove una macchina
# di prova puo' POSARE un referto invece di venirlo a prendere. Ma chi pubblica
# netinst ha gia' quella cartella sul suo spazio web, e chiedergli di caricare
# due cose in due posti diversi vuol dire che una delle due, prima o poi, resta
# indietro.
#
# ! E LO SCRIPT NON SI GENERA QUI: si copia da tools/netinst/report/. Il PHP e'
# codice, sta nel repository e si legge come ogni altro file; scriverlo dentro
# un heredoc qui dentro lo renderebbe invisibile a chi cerca chi scrive dove.
if [ -d tools/netinst/report ]; then
    mkdir -p "$FUORI/report"
    cp -r tools/netinst/report/. "$FUORI/report/"
    echo "     report/: il punto di raccolta dei referti (index.php)"
else
    echo "     ! tools/netinst/report non c'e': niente punto di raccolta."
fi

echo ""
echo "[OK] $FUORI pronto: $N_FILE file, $(du -sh "$FUORI" | cut -f1)"
if [ -s "$TEMP/archivi" ]; then
    echo ""
    echo "  archivi (un giro di rete invece di tanti):"
    while IFS='	' read -r id arcb arch srot; do
        echo "    $(printf '%-12s' "$id") $((arcb / 1024)) KB compresso, $((srot / 1024)) KB aperto"
    done < "$TEMP/archivi"
fi
if [ "$EXOFFICE_CI_E" = si ]; then
    echo ""
    echo "  ExOffice: $EXOFFICE_MB MB, $(grep -vc '^#' "$FUORI/pacchetti/exoffice.txt") file" \
         "($(find "$FUORI/file/$EXOFFICE_DOVE" -name '*.p[0-9][0-9][0-9]' | wc -l) pezzi). Si installa con:  netupdate -install:exoffice"
else
    echo ""
    echo "  ! SENZA EXOFFICE: manca $EXOFFICE_DIST/program/soffice.bin o $EXOFFICE_LANCIA (tools/libreoffice-exos)"
fi
if [ "$EXBIRD_CI_E" = si ]; then
    echo ""
    echo "  Exbird: $EXBIRD_MB MB, $(grep -vc '^#' "$FUORI/pacchetti/exbird.txt") file" \
         "($(find "$FUORI/file/$EXBIRD_DOVE" -name '*.p[0-9][0-9][0-9]' | wc -l) pezzi). Si installa con:  netupdate -install:exbird"
else
    echo ""
    echo "  ! SENZA EXBIRD: manca $EXBIRD_DIST/thunderbird o $EXBIRD_LANCIA (tools/thunderbird-exos/costruisci.sh package)"
fi
if [ "$EXILLA_CI_E" = si ]; then
    echo ""
    echo "  Exilla: $EXILLA_MB MB, $(grep -vc '^#' "$FUORI/pacchetti/exilla.txt") file" \
         "($(find "$FUORI/file/$EXILLA_DOVE" -name '*.p[0-9][0-9][0-9]' | wc -l) pezzi da $((EXILLA_PEZZO / 1048576)) MB)."
    echo "    Si installa con:  netupdate -install:exilla"
    if [ "$FONT_CJK_CI_E" = si ]; then
        echo "  Caratteri CJK: $FONT_CJK_MB MB, $(grep -vc '^#' "$FUORI/pacchetti/font-cjk.txt") file:" \
             "netupdate -install:font-cjk (o con Exilla)."
    else
        echo "     ! SENZA CARATTERI CJK: manca $FONT_CJK_DIST."
        manca "caratteri CJK ($FONT_CJK_DIST)" "tools/font-cjk/prepara.sh"
    fi
else
    echo "     ! SENZA EXILLA: manca $EXILLA_DIST/firefox o $EXILLA_LANCIA."
    if [ "$ARCH" = x86_64 ]; then
        manca "Exilla a 64 bit ($EXILLA_DIST)" "EXOS_ARCH=x86_64 tools/exilla/gecko-costruisci.sh build && EXOS_ARCH=x86_64 tools/exilla/gecko-costruisci.sh package"
    else
        manca "Exilla a 32 bit ($EXILLA_DIST)" "tools/exilla/gecko-costruisci.sh build && tools/exilla/gecko-costruisci.sh package"
    fi
fi
if [ "$STRUM_CI_SONO" != si ]; then
    echo "     ! SENZA GLI STRUMENTI: $STRUMENTI/exos/bin/gcc non c'e'."
    echo "       Il sistema di base e' pubblicato e si aggiorna; per i"
    echo "       compilatori serve prima 'make iso'."
fi
# ! EVERYTHING READABLE BY THE WEB SERVER (5 November 2026). The files copied
# from the working tree keep its modes, and on a tree synchronised by MEGA
# that is -rw-------: the local server answered 403 to unistd.h, pthread.h
# and audio.h, and netupdate on the CQ60 said "3 non riusciti". Directories
# get x, files r, for everybody; nothing gets w.
chmod -R a+rX "$FUORI"
# ! WHAT THE NETUPDATE OUT THERE CANNOT HOLD. The installed ones read every
# list into 2 MB (BUF_MAX): one byte more and that machine does not update any
# longer, not even to get the netupdate that could.
GROSSI=$(find "$FUORI" -path "$FUORI/file" -prune -o -name '*.txt' -size +2097151c -print)
if [ -n "$GROSSI" ]; then
    echo "mknetinst: ! elenchi oltre i 2 MB, il netupdate installato non li legge:" >&2
    for g in $GROSSI; do echo "    $g: $(stat -c %s "$g") byte" >&2; done
    rm -f "$FUORI/versione.txt"
    exit 1
fi
echo ""
echo "Da pubblicare cosi' com'e': la radice del server e' $FUORI,"
echo "e netupdate cerchera' versione.txt, app.txt, app/ e file/ (catalogo.txt"
echo "ed elenco.txt, col solo sistema, per i netupdate prima della 0.050)."
if [ -d "$FUORI/report" ]; then
    echo ""
    echo "  E report/ e' il punto di raccolta dei referti:"
    echo "    senderror <url-del-server>/report/ /SIS900.TXT"
    echo "  Ha i suoi tetti scritti in cima a index.php - leggi"
    echo "  report/leggimi.txt prima di pubblicarlo: e' un posto dove"
    echo "  chiunque puo' scrivere."
fi
