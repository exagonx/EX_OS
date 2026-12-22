#!/bin/bash
# =============================================================================
# tools/gcc-exos/sorgenti.sh — the third-party sources of the two toolchains,
# fetched from their own sites into the places the scripts look for them
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/gcc-exos/sorgenti.sh             everything that is missing
#     tools/gcc-exos/sorgenti.sh NAME...     gcc binutils gmp mpfr mpc openlibm
#                                            make nasm
#
# WHY (voce 195, 22 December 2026): from a bare clone of EX-OS the compiler
# could not be built at all, its sources lived in one backup archive only.
#
# ! THE VERSIONS ARE PINNED and the checksums are the ones of the archives the
# toolchain in use was built from (GMP, MPFR, MPC, openlibm: the same bytes;
# binutils and make: the same tree). applica.py replaces exact strings, a
# newer tree may refuse it. GCC is the trunk of 1 August 2026: one commit,
# fetched alone, and git itself checks it.
#
# A tree already there is left alone (applica.py is idempotent and runs on
# it). An archive half downloaded, or not the expected one, is thrown away.
# =============================================================================
set -u
: "${TC:=}"
. "$(dirname "$0")/../toolchain.sh"
cd "$EXOS_RADICE" || exit 1
N="$TC/exos-native"
mkdir -p "$N" || exit 1

GCC_COMMIT=6bf6dad534766300376dec6d093d49b89a452ea1
GCC_URL="https://github.com/gcc-mirror/gcc.git https://gcc.gnu.org/git/gcc.git"
GNU="https://ftp.gnu.org/gnu https://ftpmirror.gnu.org"

no() { echo "sorgenti: $*" >&2; exit 1; }
command -v curl > /dev/null || no "serve curl (sudo apt install curl)"
command -v git > /dev/null  || no "serve git (sudo apt install git)"

# scarica FILE SHA256 URL...
scarica() {
    local f="$1" somma="$2" u; shift 2
    [ -f "$f" ] && echo "$somma  $f" | sha256sum -c --status && return 0
    for u in "$@"; do
        echo "  scarico $u"
        curl -fL --retry 3 --connect-timeout 20 -sS -o "$f.parte" "$u" || continue
        if echo "$somma  $f.parte" | sha256sum -c --status; then mv "$f.parte" "$f"; return 0; fi
        echo "  ! $u: la somma di controllo non torna, non lo uso" >&2
    done
    rm -f "$f.parte"
    return 1
}

# albero DESTINAZIONE PROVA ARCHIVIO SHA256 URL...   (unpacked aside, then renamed:
# an interrupted tar does not look like a finished tree)
albero() {
    local dest="$1" prova="$2" arch="$3" somma="$4"; shift 4
    [ -f "$dest/$prova" ] && { echo "  = $dest"; return 0; }
    [ -e "$dest" ] && no "$dest c'e' ma non e' l'albero atteso (manca $prova): spostala tu, poi rilancia"
    scarica "$N/$arch" "$somma" "$@" || no "$arch non scaricato"
    rm -rf "$dest.nuovo"; mkdir -p "$dest.nuovo" || exit 1
    tar -xf "$N/$arch" -C "$dest.nuovo" --strip-components=1 || no "$arch non si apre"
    mv "$dest.nuovo" "$dest" || exit 1
    echo "  + $dest"
}

applica() { python3 "$1" "$2" > "$N/applica.log" 2>&1 || { tail -5 "$N/applica.log" >&2; no "$1 non si applica a $2"; }; }

un_gnu() {  # NAME-VERSION/ARCHIVE -> the two GNU addresses
    local g; for g in $GNU; do echo "$g/$1"; done
}

for p in ${*:-gcc binutils gmp mpfr mpc openlibm make nasm}; do
echo "== $p"
case "$p" in
gcc)
    if [ ! -f gcc/gcc/config.gcc ]; then
        [ -e gcc ] && no "gcc/ c'e' ma non e' l'albero di GCC: spostala tu, poi rilancia"
        rm -rf gcc.nuovo; git init -q gcc.nuovo || exit 1
        ok=0
        for u in $GCC_URL; do
            echo "  scarico $u, commit $GCC_COMMIT"
            git -C gcc.nuovo fetch -q --depth 1 "$u" "$GCC_COMMIT" && { ok=1; break; }
        done
        [ $ok = 1 ] || { rm -rf gcc.nuovo; no "GCC non scaricato"; }
        git -C gcc.nuovo -c advice.detachedHead=false checkout -q FETCH_HEAD || no "GCC: checkout fallito"
        [ "$(git -C gcc.nuovo rev-parse HEAD)" = "$GCC_COMMIT" ] || no "GCC: non e' il commit chiesto"
        rm -rf gcc.nuovo/.git           # 300 MB nobody reads again
        mv gcc.nuovo gcc && echo "  + gcc/"
    else echo "  = gcc/"; fi
    applica tools/gcc-exos/applica.py gcc ;;
binutils)
    albero "$N/binutils-2.44" configure binutils-2.44.tar.xz \
        ce2017e059d63e67ddb9240e9d4ec49c2893605035cd60e92ad53177f4377237 $(un_gnu binutils/binutils-2.44.tar.xz)
    applica tools/binutils-exos/applica.py "$N/binutils-2.44" ;;
gmp)
    albero "$N/gmp-6.3.0" configure gmp-6.3.0.tar.xz \
        a3c2b80201b89e68616f4ad30bc66aee4927c3ce50e33929ca819d5c43538898 $(un_gnu gmp/gmp-6.3.0.tar.xz) ;;
mpfr)
    albero "$N/mpfr-4.2.1" configure mpfr-4.2.1.tar.xz \
        277807353a6726978996945af13e52829e3abd7a9a5b7fb2793894e18f1fcbb2 $(un_gnu mpfr/mpfr-4.2.1.tar.xz) ;;
mpc)
    albero "$N/mpc-1.3.1" configure mpc-1.3.1.tar.gz \
        ab642492f5cf882b74aa0cb730cd410a81edcdbec895183ce930e706c1c759b8 $(un_gnu mpc/mpc-1.3.1.tar.gz) ;;
openlibm)
    albero "$N/openlibm-0.8.7" Make.inc openlibm-0.8.7.tar.gz \
        e328a1d59b94748b111e022bca6a9d2fc0481fb57d23c87d90f394b559d4f062 \
        https://github.com/JuliaMath/openlibm/archive/refs/tags/v0.8.7.tar.gz ;;
make)
    albero make job.c make-4.2.tar.gz \
        e968ce3c57ad39a593a92339e23eb148af6296b9f40aa453a9a9202c99d34436 $(un_gnu make/make-4.2.tar.gz)
    applica tools/make-exos/applica.py make ;;
nasm)
    albero nasm asm/nasm.c nasm-3.02.tar.xz \
        87336eba53b4acfe917424ab5d500d2b0054d9f5148d35c2273ccf2cfb712f0d \
        https://www.nasm.us/pub/nasm/releasebuilds/3.02/nasm-3.02.tar.xz
    applica tools/nasm-exos/applica.py nasm ;;
*) no "'$p' non lo conosco (gcc binutils gmp mpfr mpc openlibm make nasm)" ;;
esac
done
echo "[OK] sorgenti delle toolchain pronti"
