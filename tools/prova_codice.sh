#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_codice.sh [32|64] - exeditor as a code editor (voce 185,
# exeditor 0.011, excodice.so 0.001, exwin.so 0.048)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The user, 17 December 2026: the column of the names on the left, the line
# numbers, the colours by language, the box of names while typing and the
# parameters after "(". A .c made on the host; exeditor opens it:
#   1  the tree shows somma() and punto, the text starts right of it, the
#      line numbers are there
#   2  at the end, a new line, "so": the box offers "somma"
#   3  Enter writes it, "(": the tip "int somma(int a, int b)"
#   4  "1, ": the tip is still there (the second parameter now)
#   5  a new line, "origine.": the box offers the fields x and y
#   6  a click on "conta" in the tree (punta: only left of the text, where
#      the tree is - "conta" is in the text too, on that very line 6)
#   7  exide's file editor on a .c: "terza" in the text and in the names
#   8  "ter" on a new line: the box offers "terza" too
#   9  exeditor on a .html (excodice.so 0.002, the user: "sty" gave style
#      without its syntax): "sty" in the page's text offers style with
#      "<style> selettore {...}" and an example; Tab writes <style></style>
#  10  "<p sty" Tab writes style="" and the box offers the CSS properties
#  11  "col" Tab writes "color: ", the box its values, the tip an example
# Read on the screen photos with tools/trova_testo.py. Photos and logs in
# /tmp/exos-prove/codice-<bit>/.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/codice-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
SFDISK=$(command -v sfdisk || echo /usr/sbin/sfdisk)
DEBUGFS=$(command -v debugfs || echo /usr/sbin/debugfs)
IMG="$D/hd.img"
OFF="$IMG?offset=1048576"
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=codice$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=128M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
# the three machines below run at the same time, each on its own snapshot of
# the disk: $1 = the part's name, then qemu_drive's commands
macchina() {
    local n="$1"; shift
    export EXOS_ISTANZA="codice$BIT$n" EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide,snapshot=on"
    rm -f "/tmp/exos/serial$EXOS_ISTANZA.txt"
    timeout 500 python3 tools/qemu_drive.py "$@" > "$D/$n.log" 2>&1
    tr -d '\r' < "/tmp/exos/serial$EXOS_ISTANZA.txt" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale-$n.txt"
}

qemu-img create -f raw "$IMG" 32M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=63488, type=83, bootable\n' \
    | "$SFDISK" "$IMG" > /dev/null 2>&1
timeout 300 python3 tools/qemu_drive.py "mkfs -t ext2 -L prova hd0p1@4" "si@40" > "$D/0.log" 2>&1
cat > "$D/prova.c" <<'C'
#include <stdio.h>
struct punto {
    int x;
    int y;
};
static int conta = 0;
struct punto origine;
int somma(int a, int b)
{
    return a + b;
}
int main(void)
{
    conta = somma(1, 2);
    return 0;
}
C
printf 'f 300 200 Prova\n' > "$D/finestra.dis"
printf '<html>\n<body>\n<p>Ciao</p>\n</body>\n</html>\n' > "$D/pagina.html"
{ echo "int a1;"; echo "int b2;"; echo "int terza;"; echo "int somma(int a, int b)"; echo "{"
  echo "    return a + b;"; echo "}"; } > "$D/uno.c"
for c in "mkdir p" "write $D/prova.c p/prova.c" "mkdir pr" "mkdir pr/src" \
         "write $D/finestra.dis pr/src/finestra.dis" "write $D/uno.c pr/src/uno.c" \
         "write $D/pagina.html p/pagina.html"; do
    "$DEBUGFS" -w -R "$c" "$OFF" > /dev/null 2>&1
done
# CODICE_NUOVI=DIR: exwin.so, excodice.so and exeditor from DIR onto /disk/lib,
# loaded through LD_LIBRARY_PATH - the new programs on a CD made before them
EDITORE=/exwin/bin/exeditor; IDE=/exwin/bin/exide; AMBIENTE="echo"
if [ -n "${CODICE_NUOVI:-}" ]; then
    "$DEBUGFS" -w -R "mkdir lib" "$OFF" > /dev/null 2>&1
    for f in exwin.so excodice.so exeditor exide; do
        "$DEBUGFS" -w -R "write $CODICE_NUOVI/$f lib/$f" "$OFF" > /dev/null 2>&1
        "$DEBUGFS" -w -R "sif lib/$f mode 0100755" "$OFF" > /dev/null 2>&1
    done
    EDITORE=/disk/lib/exeditor; IDE=/disk/lib/exide; AMBIENTE="export LD_LIBRARY_PATH=/disk/lib"
fi

macchina 1 "mount hd0p1 /disk@6" "exwin@14" "key:alt-f1@2" \
    "$AMBIENTE@1" "$EDITORE /disk/p/prova.c &@10" "key:alt-f5@4" \
    "foto:$D/1-aperto.ppm@1" \
    $(for i in $(seq 1 20); do echo "key:down@0"; done) "key:end@1" "key:ret@1" "so@n3" \
    "foto:$D/2-box.ppm@1" \
    "key:ret@1" "(@n2" \
    "foto:$D/3-tip.ppm@1" \
    "1, @n2" \
    "foto:$D/4-tip2.ppm@1" \
    "key:esc@1" "key:end@1" "key:ret@1" "origine.@n3" \
    "foto:$D/5-campi.ppm@1" "key:esc@1" \
    "punta:conta|0,0,0,0,90,160,470@1" "mon:mouse_button 1@1" "mon:mouse_button 0@3" \
    "foto:$D/6-albero.ppm@1" "key:alt-f1@2" &
# exide's file editor (as tools/prova_exide_righe.sh opens it)
macchina 2 "mount hd0p1 /disk@6" "exwin@14" "key:alt-f1@2" \
    "$AMBIENTE@1" "$IDE /disk/pr &@12" "key:alt-f5@4" "key:f10@2" "key:right@1" "key:right@1" \
    "key:down@1" "key:down@1" "key:down@1" "key:down@1" "key:ret@4" "key:ret@4" \
    "key:ctrl-o@4" $(for i in $(seq 1 40); do echo "key:backspace@0"; done) \
    "/disk/pr/src/uno.c@5" \
    "foto:$D/7-exide.ppm@1" \
    $(for i in $(seq 1 10); do echo "key:down@0"; done) "key:end@1" "key:ret@1" "ter@n3" \
    "foto:$D/8-exide-box.ppm@1" "key:esc@1" "key:alt-f1@2" &
# exeditor on an HTML page: the tags, style="" and the CSS
macchina 3 "mount hd0p1 /disk@6" "exwin@14" "key:alt-f1@2" \
    "$AMBIENTE@1" "$EDITORE /disk/p/pagina.html &@10" "key:alt-f5@4" \
    "key:down@1" "key:down@1" "key:end@1" "key:ret@1" "sty@n3" \
    "foto:$D/9-sty.ppm@1" "key:tab@2" \
    "foto:$D/9b-style.ppm@1" "key:end@1" "key:ret@1" "<p sty@n3" "key:tab@3" \
    "foto:$D/10-proprieta.ppm@1" "col@n3" "key:tab@3" \
    "foto:$D/11-valori.ppm@1" "key:esc@1" "key:alt-f1@2" &
wait
cat "$D"/seriale-[123].txt > "$D/seriale.txt"
echo "=== exeditor, il codice ($BIT bit) ==="
python3 -I - "$D" "$PWD/tools" <<'PY'
import sys
d, tools = sys.argv[1], sys.argv[2]
sys.path.insert(0, tools)
import trova_testo
def dove(foto, testo):
    try: w, h, px = trova_testo.leggi_ppm(d + "/" + foto)
    except OSError: return []
    # only the window's text and tree: the whole screen is slow to search
    return trova_testo.trova(w, h, px, testo, tutti=True, zona=(0, 90, 700, 500))
esito = 0
def giudica(vero, testo):
    global esito
    print("  [%s]  %s" % ("OK" if vero else "NO", testo))
    if not vero: esito = 1
f = "1-aperto.ppm"
s = dove(f, "somma()")
p = dove(f, "punto")
t = dove(f, "return")           # the text, coloured
giudica(bool(s), "l'albero mostra somma()")
giudica(bool(s) and bool(t) and s[0][0] < min(x for x, y in t), "il testo comincia a destra dell'albero")
uno = dove(f, "1")
inc = dove(f, "include")
giudica(bool(inc) and any(abs(y - inc[0][1]) <= 1 and x < inc[0][0] for x, y in uno),
        "il numero 1 a sinistra della riga 1")
giudica(len(dove("2-box.ppm", "somma")) > len(dove(f, "somma")) - 0, "il riquadro propone somma")
# the parameter being written is bold on a tint, which trova_testo does not
# read: what is read around it tells which one it is
a = dove("3-tip.ppm", "int somma(")
b = dove("3-tip.ppm", ", int b)")
giudica(any((x + 15 * 8, y) in b for x, y in a),
        "dopo ( il suggerimento int somma(int a, int b), int a evidenziato")
a = dove("4-tip2.ppm", "int somma(int a,")
giudica(bool(a) and not dove("4-tip2.ppm", ", int b)"), "dopo 1, il suggerimento resta, int b evidenziato")
giudica(bool(dove("5-campi.ppm", "x")) and bool(dove("5-campi.ppm", "y")) and
        len(dove("5-campi.ppm", "y")) > len(dove("4-tip2.ppm", "y")),
        "dopo origine. il riquadro propone i campi x e y")
giudica(bool(dove("6-albero.ppm", "riga 6/")), "un clic su conta nell'albero: riga 6")
def ovunque(foto, testo):
    try: w, h, px = trova_testo.leggi_ppm(d + "/" + foto)
    except OSError: return []
    return trova_testo.trova(w, h, px, testo, tutti=True)
t7 = ovunque("7-exide.ppm", "terza")
t8 = ovunque("8-exide-box.ppm", "terza")
giudica(len(t7) >= 2, "exide: terza nel testo e nell'elenco dei nomi (%d)" % len(t7))
giudica(len(t8) > len(t7), "exide: dopo ter il riquadro propone terza (%d)" % len(t8))
giudica(bool(ovunque("9-sty.ppm", "selettore")) and bool(ovunque("9-sty.ppm", "es. <style>")),
        "html: sty propone style con la sintassi e un esempio")
# the caret's block stands on the '<' of </style> and on the closing '"':
# what is around it is read
giudica(bool(ovunque("9b-style.ppm", "<style>")) and bool(ovunque("9b-style.ppm", "/style>")),
        "html: Tab scrive <style></style>")
# style, = and " have three colours, and trova_testo reads a run of one:
# by their places, 8 pixels a character
st, ug, vi = ovunque("10-proprieta.ppm", "style"), ovunque("10-proprieta.ppm", "="), ovunque("10-proprieta.ppm", '"')
giudica(bool(ovunque("10-proprieta.ppm", "align-content")) and
        any((x + 40, y) in ug and (x + 48, y) in vi for x, y in st),
        "html: <p sty + Tab scrive style=\"\" e propone le proprieta' CSS")
giudica(bool(ovunque("11-valori.ppm", "color:")) and bool(ovunque("11-valori.ppm", "black")) and
        bool(ovunque("11-valori.ppm", "es. color: #336699;")),
        "css: col + Tab scrive color: e propone i valori con un esempio")
print("=== %s (foto in %s) ===" % ("TUTTO A POSTO" if esito == 0 else "QUALCOSA NON VA", d))
sys.exit(esito)
PY
r=$?
grep -aq "PANIC\|\[FAULT\]" "$D/seriale.txt" && { echo "  [NO]  PANIC o FAULT in $D/seriale.txt"; r=1; }
exit $r
