#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/exos-esegui/prova.sh [32|64] - meson with exos-esegui as exe_wrapper
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# A small cross project, the way GIMP and gobject-introspection use it:
#   1. meson setup: the compiler's sanity check runs a program through the
#      wrapper (with needs_exe_wrapper meson refuses to guess);
#   2. a generator built for EX-OS runs in EX-OS during the build and writes
#      a header into the build directory (custom_target);
#   3. a program compiled with that header, run by "meson test" in EX-OS:
#      exit code 0, and a test that must fail (exit 3) seen as failed;
#   4. the second time the machine is on: how long a job takes.
# The machine stays on afterwards (exos-esegui.py -ferma stops it).
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
R="$PWD"
BIT=${1:-64}
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
TC="${EXOS_FUORI}/cross_build"
case $BIT in
    64) T=x86_64-exos; CROSS=$TC/$MACCHINA/exos-cross64; FAM=x86_64; CPU=x86_64 ;;
    32) T=i386-exos;   CROSS=$TC/$MACCHINA/exos-cross;   FAM=x86;    CPU=i386 ;;
    *)  echo "uso: $0 [32|64]" >&2; exit 2 ;;
esac
export EXOS_ESEGUI_BIT=$BIT
D="$TC/costruzione-prova-esegui/exos$BIT"
rm -rf "$D"; mkdir -p "$D/src"
cat > "$D/src/meson.build" <<'FINE'
project('provaesegui', 'c')
gen = executable('generatore', 'generatore.c', native: false)
intest = custom_target('numeri.h', output: 'numeri.h', command: [gen, '@OUTPUT@'])
prog = executable('programma', 'programma.c', intest)
test('somma', prog)
test('deve-fallire', prog, args: ['sbaglia'], should_fail: true)
FINE
cat > "$D/src/generatore.c" <<'FINE'
#include <stdio.h>
int main(int argc, char **argv)
{
    FILE *f = fopen(argv[1], "w");
    if (!f) return 1;
    fprintf(f, "#define DA_EXOS %d\n", 6 * 7);
    return fclose(f) != 0;
}
FINE
cat > "$D/src/programma.c" <<'FINE'
#include <stdio.h>
#include <string.h>
#include "numeri.h"
int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "sbaglia") == 0) return 3;
    printf("PROGRAMMA %d\n", DA_EXOS);
    return DA_EXOS == 42 ? 0 : 1;
}
FINE
cat > "$D/exos.meson" <<FINE
[binaries]
c = '$CROSS/bin/$T-gcc'
ar = '$CROSS/bin/$T-ar'
strip = '$CROSS/bin/$T-strip'
exe_wrapper = ['python3', '$R/tools/exos-esegui/exos-esegui.py']

[properties]
needs_exe_wrapper = true

[host_machine]
system = 'linux'
cpu_family = '$FAM'
cpu = '$CPU'
endian = 'little'
FINE
ok=0; no=0
si() { echo "  [OK] $1"; ok=$((ok+1)); }
no() { echo "  [NO] $1"; no=$((no+1)); }
echo "=== exos-esegui con meson ($BIT bit) ==="
python3 tools/exos-esegui/exos-esegui.py -avvia > /dev/null || { echo "  [NO] la macchina non parte"; exit 1; }
meson setup --cross-file "$D/exos.meson" "$D/obj" "$D/src" > "$D/setup.log" 2>&1
grep -q "Running test binary command:  python3 $R/tools/exos-esegui/exos-esegui.py" "$D/obj/meson-logs/meson-log.txt" 2>/dev/null \
    && grep -q "Build targets in project: 3" "$D/setup.log" \
    && si "meson setup: il controllo del compilatore gira in EX-OS" || no "meson setup (vedi $D/setup.log)"
ninja -C "$D/obj" > "$D/ninja.log" 2>&1
[ "$(cat "$D/obj/numeri.h" 2>/dev/null)" = "#define DA_EXOS 42" ] \
    && si "il generatore gira in EX-OS e scrive numeri.h nella cartella di costruzione" \
    || no "numeri.h: «$(cat "$D/obj/numeri.h" 2>/dev/null)» (vedi $D/ninja.log)"
meson test -C "$D/obj" > "$D/test.log" 2>&1
grep -q "Ok:                 1" "$D/test.log" && grep -q "Expected Fail:      1" "$D/test.log" \
    && si "meson test: somma passa, deve-fallire fallisce (codice 3)" || no "meson test (vedi $D/test.log)"
grep -q "PROGRAMMA 42" "$D/obj/meson-logs/testlog.txt" 2>/dev/null \
    && si "l'uscita del programma arriva a meson" || no "l'uscita del programma non c'e' in testlog.txt"
t0=$(date +%s%N); (cd "$D/obj" && python3 "$R/tools/exos-esegui/exos-esegui.py" ./programma > /dev/null); c=$?
ms=$(( ($(date +%s%N) - t0) / 1000000 ))
[ $c = 0 ] && si "un lavoro con la macchina accesa: $ms ms" || no "il lavoro diretto: codice $c"
echo "=== $ok riusciti, $no no ==="
[ $no = 0 ]
