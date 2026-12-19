#!/bin/bash
# tools/quickjs-exos/prendi.sh [DIRECTORY]   (predefinita: quickjs)
#
# Prepara l'albero di QuickJS che il Makefile vuole: se manca lo scarica dal
# repository ufficiale (quickjs-ng), se non e' adattato lancia applica.py.
# PRIMA DI OGNI PASSO CHIEDE CONFERMA all'utente: e' codice di terzi che entra
# nella directory del progetto, e scaricarlo e' una decisione di chi compila.
#
# Perche' esiste: i sorgenti di QuickJS non stanno nel repository (vedi
# .gitignore), e chi clona EX-OS da zero deve poter ricostruire tutto con
# `make all` senza conoscere a memoria tools/quickjs-exos/leggimi.md.
#
# ! LA VERSIONE E' FISSATA, non "l'ultima". applica.py sostituisce stringhe
# esatte ed e' provato su questa versione; una piu' nuova puo' rifiutarlo.
# Per aggiornare: cambiare QJS_TAG e QJS_COMMIT qui sotto dopo aver provato
# `make prova-exqjs` e `make quickjs_so` con la versione nuova.
#
# Senza terminale (compilazione automatica) non si puo' chiedere: si esce con
# errore, a meno che QUICKJS_SI=1 nell'ambiente dia la conferma in anticipo.
#
# Uscita: 0 albero pronto, 1 rifiutato o fallito.

DIR="${1:-quickjs}"
QJS_URL="https://github.com/quickjs-ng/quickjs.git"
QJS_TAG="v0.18.0"
QJS_COMMIT="d7215b0ad3fc2c562e8317fd9bca058fd4863804"
QUI="$(cd "$(dirname "$0")" && pwd)"

chiedi() {
    [ "${QUICKJS_SI:-}" = 1 ] && return 0
    if ! { : < /dev/tty; } 2>/dev/null; then
        echo "  nessun terminale per chiedere conferma: rilancia da terminale" >&2
        echo "  oppure con QUICKJS_SI=1 per confermare in anticipo." >&2
        return 1
    fi
    local r
    printf '%s [s/N] ' "$1" > /dev/tty
    read -r r < /dev/tty
    case "$r" in s|S|si|SI|Si|y|Y) return 0 ;; *) return 1 ;; esac
}

if [ ! -f "$DIR/quickjs.c" ]; then
    echo "QuickJS: manca l'albero dei sorgenti in '$DIR'." >&2
    echo "  Si puo' scaricare da $QJS_URL (tag $QJS_TAG, licenza MIT)." >&2
    if [ -e "$DIR" ]; then
        echo "  '$DIR' esiste ma non contiene quickjs.c: spostala o cancellala tu, poi rilancia." >&2
        exit 1
    fi
    if ! chiedi "Scarico QuickJS $QJS_TAG in '$DIR'?"; then
        echo "  annullato: senza QuickJS 'make' non prosegue (vedi tools/quickjs-exos/leggimi.md)." >&2
        exit 1
    fi
    command -v git > /dev/null || { echo "  serve git per scaricare QuickJS" >&2; exit 1; }
    git -c advice.detachedHead=false clone --depth 1 --branch "$QJS_TAG" "$QJS_URL" "$DIR" >&2 || {
        echo "  scaricamento fallito" >&2; rm -rf "$DIR"; exit 1; }
    c="$(git -C "$DIR" rev-parse HEAD)"
    if [ "$c" != "$QJS_COMMIT" ]; then
        echo "  ! il tag $QJS_TAG punta a $c, atteso $QJS_COMMIT: non lo uso." >&2
        rm -rf "$DIR"; exit 1
    fi
    echo "  [OK] QuickJS $QJS_TAG scaricato (commit $c)" >&2
fi

if ! grep -q __EXOS__ "$DIR/cutils.h" 2>/dev/null; then
    echo "QuickJS: l'albero in '$DIR' non e' ancora adattato a EX-OS." >&2
    if ! chiedi "Applico le modifiche per EX-OS (tools/quickjs-exos/applica.py)?"; then
        echo "  annullato: senza adattamento 'make' non prosegue." >&2
        exit 1
    fi
    python3 "$QUI/applica.py" "$DIR" >&2 || { echo "  adattamento fallito" >&2; exit 1; }
fi
exit 0
