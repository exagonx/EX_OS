# =============================================================================
# tools/toolchain.sh — DOVE STANNO TOOLCHAIN E COSTRUZIONI DI TERZI
#
# Si include (con «.») dagli script prepara-*.sh e dagli altri che leggono o
# scrivono la toolchain incrociata, i binutils e i make nativi, OpenSSL,
# FreeBASIC, GCC costruiti. Mette in TC la directory che li contiene.
#
# ! THE RULE SINCE 22 NOVEMBER 2026: everything built lives OUTSIDE the
# project, in $EXOS_FUORI (~/ex_os, tools/fuori.sh), and TC is
# $EXOS_FUORI/cross_build. The project folder is synced by MEGA, which chokes
# on the toolchains and on links. Until 4/12/2026 this file still said "inside
# the project": tools/ricostruisci-bersaglio.sh looked for the ABI print in an
# empty cross_build/ of the project (made here by mkdir on 23/11) and `make
# iso` warned "il CD conterra' binari con l'ABI vecchia" every time.
#
# TC si puo' dare da fuori: TC=/altro/posto tools/.../prepara-x.sh
# =============================================================================

_d=$(cd "$(dirname "$0")" && pwd)
while [ "$_d" != "/" ] && [ ! -f "$_d/Makefile" ]; do _d=$(dirname "$_d"); done
EXOS_RADICE="$_d"

if [ -z "$TC" ]; then
    TC="$(sh "$EXOS_RADICE/tools/fuori.sh")/cross_build"
fi
