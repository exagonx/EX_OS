#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_exide_griglia.sh - the Grid tool of exide 0.031 (voce 141)
#
# A project with two grids written as finestra.dis only: Tabella (columns
# Nome:testo:120, Pezzi:intero, Data:data:100, Pagato:sino, two rows, event
# Changed) and Elenco (no columns, event HeaderClick, no name shown). exide
# opens it, Ctrl+S generates the sources; on the host:
#   1. the columns, rows, name and check are in finestra_gen.c;
#   2. Tabella_Changed is an int with the grid's arguments in finestra.h and
#      in finestra.c (with return 0), Elenco_HeaderClick a void called on
#      EX_GRID_HEADER only;
#   3. finestra.c and finestra_gen.c compile without a warning (-Wall -Wextra)
#      and link with only ex_* left;
#   4. the saved finestra.dis keeps rows and columns (r and k lines);
#   5. a photo of the designer with the grid drawn, to be looked at.
#
#     tools/prova_exide_griglia.sh [directory]  (default /tmp/exos-ide-griglia)
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
D="${1:-/tmp/exos-ide-griglia}"
mkdir -p "$D"
IMG="$D/prova-hd.img"
OFF="$IMG?offset=1048576"
[ -f dist/exos.iso ] || { echo "manca dist/exos.iso: lancia 'make iso-exos'" >&2; exit 1; }
SFDISK=$(command -v sfdisk || echo /usr/sbin/sfdisk)
DEBUGFS=$(command -v debugfs || echo /usr/sbin/debugfs)
export EXOS_ISTANZA=idegriglia EXOS_NO_FLOPPY=1 EXOS_CDROM=dist/exos.iso
export EXOS_QEMU_EXTRA="-drive file=$IMG,format=raw,if=ide"
esito=0
ok() { echo "  [OK]  $1"; }
no() { echo "  [NO]  $1"; esito=1; }

rm -f "$IMG"
qemu-img create -f raw "$IMG" 32M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=63488, type=83, bootable\n' \
    | "$SFDISK" "$IMG" > /dev/null 2>&1
timeout 400 python3 tools/qemu_drive.py \
    "mkfs -t ext2 -L prova hd0p1@4" "si@40" \
    "mount hd0p1 /disk@6" "mkdir /disk/nuovo@2" "mkdir /disk/nuovo/src@2" "mkdir /disk/casa@2" \
    > "$D/1-disco.log" 2>&1

mkdir -p "$D/prima"
cat > "$D/prima/finestra.dis" <<'EOF'
# exide - lo scrive e lo legge solo exide
F principale 560 380 Griglie
c grid Tabella 101 10 10 520 180 0 Magazzino
r 2
k testo 120 Nome
k intero 0 Pezzi
k data 100 Data
k sino 0 Pagato
c grid Elenco 102 10 200 300 140 2
c button Button1 103 330 220 90 26 0 Premi
EOF
"$DEBUGFS" -w -R "write $D/prima/finestra.dis nuovo/src/finestra.dis" "$OFF" > /dev/null 2>&1

timeout 400 python3 tools/qemu_drive.py \
    "mount hd0p1 /disk@6" "export HOME=/disk/casa@2" \
    "exwin@20" "key:alt-f1@3" \
    "/exwin/bin/exide /disk/nuovo &@14" "key:alt-f5@4" \
    "foto:$D/aperto.ppm@2" "key:ctrl-s@8" "foto:$D/salvato.ppm@2" \
    > "$D/2-exide.log" 2>&1

G="$D/dopo"
mkdir -p "$G"
for f in finestra.c finestra.h finestra_gen.c finestra.dis; do
    : > "$G/$f"
    "$DEBUGFS" -R "dump nuovo/src/$f $G/$f" "$OFF" > /dev/null 2>&1
    [ -s "$G/$f" ] || no "$f manca"
done

echo "=== 1. il codice che crea le griglie ==="
for r in 'ex_create("grid", "Magazzino"' \
         'ex_grid_set_col(Tabella, 0, "Nome", EX_GRID_TEXT, 120);' \
         'ex_grid_set_col(Tabella, 1, "Pezzi", EX_GRID_INT, 0);' \
         'ex_grid_set_col(Tabella, 2, "Data", EX_GRID_DATE, 100);' \
         'ex_grid_set_col(Tabella, 3, "Pagato", EX_GRID_BOOL, 0);' \
         'ex_grid_set_rows(Tabella, 2);' 'ex_grid_show_name(Tabella, 1);' \
         'ex_grid_on_change(Tabella, Tabella_Changed);'; do
    grep -qF "$r" "$G/finestra_gen.c" && ok "$r" || no "manca: $r"
done
grep -q 'ex_grid_show_name(Elenco' "$G/finestra_gen.c" && no "Elenco senza testo non deve mostrare il nome" \
    || ok "Elenco senza testo: il nome non si mostra"
grep -A2 'case ID_ELENCO:' "$G/finestra_gen.c" | grep -q 'EX_GRID_EVENT(lp) == EX_GRID_HEADER) Elenco_HeaderClick();' \
    && ok "Elenco_HeaderClick solo su EX_GRID_HEADER" || no "il comando di Elenco non guarda l'evento"
grep -q 'case ID_TABELLA' "$G/finestra_gen.c" && no "Changed di Tabella non e' un comando" || ok "Changed di Tabella non passa da EXM_COMMAND"

echo "=== 2. gli handler ==="
grep -q '^int Tabella_Changed(ExWindow grid, unsigned int row, unsigned int col,' "$G/finestra.h" \
    && ok "finestra.h: int Tabella_Changed(grid, row, col, text)" || no "finestra.h: Tabella_Changed sbagliato"
grep -q '^int Tabella_Changed(ExWindow grid, unsigned int row, unsigned int col, const char \*text)' "$G/finestra.c" \
    && grep -A5 '^int Tabella_Changed' "$G/finestra.c" | grep -q 'return 0;' \
    && ok "finestra.c: Tabella_Changed con return 0" || no "finestra.c: Tabella_Changed manca o senza return 0"
[ "$(grep -c 'Tabella_Changed(' "$G/finestra.c")" = 1 ] && ok "un solo Tabella_Changed in finestra.c" \
    || no "Tabella_Changed piu' volte in finestra.c"
grep -q '^void Elenco_HeaderClick(void)' "$G/finestra.c" && ok "finestra.c: void Elenco_HeaderClick(void)" \
    || no "finestra.c: Elenco_HeaderClick manca"

echo "=== 3. compila pulito e si collega ==="
INC="-I $G -I lib/include -I lib/exwin -I drivers/wserver -I drivers/kbd"
CC="gcc -m32 -ffreestanding -fno-builtin -fno-pic -fno-pie -std=c11 -Wall -Wextra -nostdlib"
for f in finestra.c finestra_gen.c; do
    if $CC -DEXWIN_SENZA_NOMI_ITALIANI $INC -c "$G/$f" -o "$G/${f%.c}.o" > "$G/$f.log" 2>&1 && [ ! -s "$G/$f.log" ]; then
        ok "$f compila senza avvisi"
    else
        no "$f non compila pulito"; head -5 "$G/$f.log" | sed 's/^/        /'
    fi
done
if [ -s "$G/finestra.o" ] && [ -s "$G/finestra_gen.o" ]; then
    ld -m elf_i386 -r "$G/finestra.o" "$G/finestra_gen.o" -o "$G/tutto.o" 2> "$G/ld.log"
    fuori=$(nm -u "$G/tutto.o" | awk '{print $2}' | grep -v '^ex_' | tr '\n' ' ')
    [ -z "$fuori" ] && ok "restano solo le funzioni ex_*" || no "senza definizione: $fuori"
fi

echo "=== 4. il disegno salvato tiene righe e colonne ==="
for r in 'r 2' 'k testo 120 Nome' 'k intero 0 Pezzi' 'k data 100 Data' 'k sino 0 Pagato'; do
    grep -qx "$r" "$G/finestra.dis" && ok "finestra.dis: $r" || no "finestra.dis senza: $r"
done
python3 -c "
from PIL import Image
Image.open('$D/salvato.ppm').save('$D/salvato.png')" 2>/dev/null && echo "  (foto: $D/salvato.png)"
[ $esito = 0 ] && echo "=== TUTTO A POSTO ===" || echo "=== QUALCOSA NON VA ($D) ==="
exit $esito
