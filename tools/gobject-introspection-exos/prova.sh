#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/gobject-introspection-exos/prova.sh [32|64] - GLib's typelibs in EX-OS
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# prova.c built for EX-OS, run in EX-OS through tools/exos-esegui with the
# sysroot's typelibs (made by tools/glib-exos/costruisci.sh once GI is
# there): require Gio, a GType through the library the typelib names, two
# calls through libffi. The libc is the one GLib was built with (EXOS_ESEGUI_LIBC).
# =============================================================================
cd "$(dirname "$0")/../.." || exit 1
R="$PWD"
BIT=${1:-64}
MACCHINA="${MACCHINA:-$(hostname | tr 'A-Z' 'a-z')}"
TC="${EXOS_FUORI}/cross_build"
case $BIT in
    64) T=x86_64-exos; CROSS=$TC/$MACCHINA/exos-cross64 ;;
    32) T=i386-exos;   CROSS=$TC/$MACCHINA/exos-cross ;;
    *)  echo "uso: $0 [32|64]" >&2; exit 2 ;;
esac
S=$CROSS/$T
LC=$TC/costruzione-glib/exos$BIT/libc
D=$TC/costruzione-prova-gi/exos$BIT
echo "=== GObject Introspection in EX-OS ($BIT bit) ==="
[ -f "$S/lib/girepository-1.0/Gio-2.0.typelib" ] || { echo "  [NO] manca $S/lib/girepository-1.0/Gio-2.0.typelib (glib-exos dopo gobject-introspection-exos)"; exit 1; }
[ -f "$LC/ld-exos.so" ] || { echo "  [NO] manca la libc di GLib in $LC (LIB_TIENI=1 bash tools/glib-exos/costruisci.sh $BIT)"; exit 1; }
rm -rf "$D"; mkdir -p "$D"
"$CROSS/bin/$T-gcc" -O2 -isystem "$LC/include" -I"$S/include/glib-2.0" -I"$S/include/glib-2.0/girepository" \
    -o "$D/prova" tools/gobject-introspection-exos/prova.c -L"$LC" -L"$S/lib" -Wl,-rpath-link,"$S/lib" \
    -lgirepository-2.0 -lgobject-2.0 -lglib-2.0 > "$D/gcc.log" 2>&1 || { echo "  [NO] compilazione:"; head -20 "$D/gcc.log"; exit 1; }
cp -p "$S"/lib/girepository-1.0/*.typelib "$D/"
# libgio is dlopen'ed by name (the typelib's shared-library): sent with it
EXOS_ESEGUI_BIT=$BIT EXOS_ESEGUI_LIBC="$LC" EXOS_ESEGUI_COPIA="" \
    python3 tools/exos-esegui/exos-esegui.py "$D/prova" "$D" > "$D/uscita.txt" 2> "$D/errori.txt"
c=$?
sed 's/^OK /  [OK] /; s/^NO /  [NO] /' "$D/uscita.txt" | grep -v "^FINE"
[ -s "$D/errori.txt" ] && { echo "  stderr:"; head -10 "$D/errori.txt"; }
n_ok=$(grep -c "^OK " "$D/uscita.txt"); n_no=$(grep -c "^NO " "$D/uscita.txt")
[ $c = 0 ] && grep -q "^FINE 0" "$D/uscita.txt" && [ "$n_ok" = 6 ] || { echo "=== NO (codice $c, $n_ok riusciti, $n_no no) ==="; exit 1; }
echo "=== $n_ok riusciti, 0 no ==="
