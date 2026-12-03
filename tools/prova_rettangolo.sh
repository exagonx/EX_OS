#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_rettangolo.sh [32|64] - choosing rows with the rubber band in
# the file manager (voce 129, exwin.so 0.038 ex_list_set_rubber_column,
# filemgr 0.019)
#
#     tools/prova_rettangolo.sh        32 bit (dist/exos.iso)
#     tools/prova_rettangolo.sh 64     64 bit (dist/exos64.iso)
#
# From the CD with an ext2 disk on /disk, ExWin, the file manager in
# /disk/casa/quadrati with a1 ... a6. The count chosen is read from the dialog of
# the Canc key ("Cancello N voci scelte"), then Annulla:
#   1. pressed on the empty space under a6, dragged up over a6 a5 a4: 3;
#   2. pressed on the Data column of a1, dragged down over a1 a2 a3: 3;
#   3. a click on the Data column of a2, no movement: a2 alone
#      ("Cancello a2:");
#   4. (voce 127, exwin.so ex_list_set_drop_target) a4 dragged by its name
#      over Documents in the tree: that row lights up (colour read from the
#      photographs), let go, Annulla.
# Photographs in /tmp/exos-prove/rettangolo-<bit>.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/rettangolo-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=rett$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
IMG=$D/hd.img
SFDISK=$(command -v sfdisk || echo /usr/sbin/sfdisk)
qemu-img create -f raw "$IMG" 32M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=63488, type=83, bootable\n' \
    | "$SFDISK" "$IMG" > /dev/null 2>&1
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialrett$BIT.txt; rm -f "$SER"

clic()  { echo "mon:mouse_button 1;mouse_button 0@${1:-3}"; }
# relative moves in small steps (QEMU loses the big ones): $1 dx, $2 dy each step, $3 steps
muovi() { local v="" i; for ((i = 0; i < $3; i++)); do v="$v;mouse_move $1 $2"; done; echo "mon:${v#;}@1"; }
CANC=("key:delete@3")
A=("keymap us@3" "mkfs -t ext2 -L prova hd0p1@4" "si@40" "mount hd0p1 /disk@6"
   "mkdir /disk/casa@2" "mkdir /disk/casa/quadrati@2" "export HOME=/disk/casa@1")
for i in 1 2 3 4 5 6; do A+=("echo $i > /disk/casa/quadrati/a$i@1"); done
A+=("exwin@14" "key:alt-f5@3"
   "punta:Avvio@1" "$(clic 3)" "punta:Applicazioni|0,0,0,0,280,230,600@1" "$(clic 3)"
   "punta:File manager@1" "$(clic 6)"
   "punta:/disk/casa@1"
   "punta:quadrati@1" "mon:mouse_button 1;mouse_button 0;mouse_button 1;mouse_button 0@3"
   "foto:$D/1-cartella.ppm@1"
   # 1. from the empty space under a6, up over three rows
   "punta:a6@1" "$(muovi 0 4 10)" "mon:mouse_button 1@1" "$(muovi 0 -4 18)"
   "foto:$D/2-rettangolo-su.ppm@1" "mon:mouse_button 0@2"
   "${CANC[@]}" "foto:$D/3-canc-1.ppm@1" "punta:Cancello 3 voci scelte@1" "key:esc@2"
   # 2. from the Data column of a1, down over three rows
   "punta:a1@1" "$(muovi 4 0 85)" "mon:mouse_button 1@1" "$(muovi 3 4 9)"
   "foto:$D/4-rettangolo-giu.ppm@1" "mon:mouse_button 0@2"
   "${CANC[@]}" "foto:$D/5-canc-2.ppm@1" "punta:Cancello 3 voci scelte@1" "key:esc@2"
   # 3. a click on the Data column of a2
   "punta:a2@1" "$(muovi 4 0 85)" "$(clic 2)"
   "${CANC[@]}" "foto:$D/6-canc-3.ppm@1" "punta:Cancello a2:@1" "key:esc@2"
   # 4. (voce 127) a4 dragged by its name over Documents in the tree: lit
   "punta:Documents@1" "foto:$D/7-prima.ppm@1"
   "punta:a4@1" "mon:mouse_button 1@1" "$(muovi -4 0 6)"
   "puntaf:Documents@1" "foto:$D/8-sopra.ppm@3"
   # (D12) still on the closed Documents for 3 s: it opens by itself
   # (no mouse_move: the tablet takes it as absolute, the drag left for 0,0)
   "foto:$D/8b-aperta.ppm@1" "punta:- Documents@1"
   "mon:mouse_button 0@2"
   "foto:$D/9-lasciato.ppm@1" "punta:Annulla@1" "$(clic 2)"
   "key:alt-f1@2" "echo FINE-RETT@2")
timeout 1200 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
# the colour of the Documents row in the tree, before and while a4 is over it
python3 -I - "$D" > "$D/luce.txt" <<'PY'
import sys
d = sys.argv[1]
def colonna(f, x):
    b = open(f, "rb").read()
    parti = b.split(b"\n", 3)
    w, h = map(int, parti[1].split())
    dati = parti[3]
    return [tuple(dati[(y * w + x) * 3:(y * w + x) * 3 + 3]) for y in range(h)]
# the tree's left edge, x = 12: rows white before, light (not white, not the
# dark blue of a choice) while the rows travel over them
a, b = colonna(d + "/7-prima.ppm", 12), colonna(d + "/8-sopra.ppm", 12)
accese = [y for y in range(60, 430) if a[y] == (255, 255, 255) and b[y] != a[y] and sum(b[y]) > 400]
print("accese", len(accese), b[accese[0]] if accese else "-")
PY
for p in "$D"/*.ppm; do
    [ -f "$p" ] && python3 tools/ppm2png.py "$p" "${p%.ppm}.png" > /dev/null 2>&1 && rm -f "$p"
done

echo "=== selezione col rettangolo ($BIT bit) ==="
python3 -I - "$D/seriale.txt" "$D/qemu.log" "$D/luce.txt" <<'PY'
import sys
s = open(sys.argv[1], "rb").read().decode("latin-1")
q = open(sys.argv[2], "rb").read().decode("latin-1")
esito = 0
def ok(t): print("  [OK]  " + t)
def no(t):
    global esito
    print("  [NO]  " + t); esito = 1
def trovato(n):
    return [l for l in q.split("\n") if l.startswith("PUNTA: %r" % n)]
t = trovato("Cancello 3 voci scelte")
ok("dal vuoto in su: 3 righe scelte") if len(t) >= 1 and " in (" in t[0] else no("dal vuoto in su: %r" % t[:1])
ok("dalla colonna Data in giu': 3 righe scelte") if len(t) >= 2 and " in (" in t[1] else no("dalla colonna Data: %r" % t[1:2])
t = trovato("Cancello a2:")
ok("un clic sulla Data senza muovere: a2 sola") if t and " in (" in t[0] else no("clic sulla Data: %r" % t[:1])
l = open(sys.argv[3]).read().split()
n = int(l[1]) if len(l) > 1 and l[1].isdigit() else 0
# one row is 16 pixels, of which 15 or 16 are lit
ok("trascinando sull'albero la cartella sotto il puntatore si accende (%d pixel)" % n) if 12 <= n <= 20 \
    else no("l'albero non si accende come una riga: %r" % l)
t = [l for l in q.split("\n") if l.startswith("PUNTA: '- Documents'")]
ok("fermo un secondo sulla cartella chiusa: si apre da sola") if t and " in (" in t[0] \
    else no("Documents non si apre da sola: %r" % t[:1])
ok("nessun [FAULT]") if "[FAULT]" not in s else no("un [FAULT] sulla seriale")
sys.exit(esito)
PY
E=$?
echo "  fotografie: $D"
[ $E = 0 ] && echo "=== TUTTO A POSTO ($BIT bit) ===" || echo "=== QUALCOSA NON VA ($BIT bit) ==="
exit $E
