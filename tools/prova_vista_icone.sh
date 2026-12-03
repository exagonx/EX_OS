#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_vista_icone.sh [32|64] - the icon view of the file manager
# (voce 145: exwin.so 0.039 ex_list_set_view, ex_file_icon; filemgr 0.019)
#
# From the CD with an ext2 disk, ExWin, the file manager in /disk/casa/tipi
# (a folder, .mp3, .png, .pdf, .txt, .zip, .c, a program with the x bit, a
# long name):
#   1. Opzioni > Icone grandi: the names are on the screen, the PDF's red
#      and the folder's amber are in the photo (the type icons);
#   2. a click on libro.pdf, Canc: "Cancello libro.pdf:"; Esc;
#      the Right arrow, Canc: "Cancello lungonome_prova_tagliata.txt:" (the next cell); Esc;
#   3. the rubber band from the empty space under "run" up over it and the
#      cell above it: "Cancello 2 voci scelte"; Esc;
#   4. Opzioni > Icone piccole: libro.pdf still on the screen;
#   5. Opzioni > Dettagli: <FILE> on the screen again;
#   6. filemgr.cfg says vista = 0; no [FAULT].
# Photographs in /tmp/exos-prove/vista-icone-<bit>.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/vista-icone-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=vistaic$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
IMG=$D/hd.img
SFDISK=$(command -v sfdisk || echo /usr/sbin/sfdisk)
qemu-img create -f raw "$IMG" 32M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=63488, type=83, bootable\n' \
    | "$SFDISK" "$IMG" > /dev/null 2>&1
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialvistaic$BIT.txt; rm -f "$SER"
# the photographs go through /tmp/exos: a path with «@» would be a wait
F=/tmp/exos/vistaic$BIT
rm -f "$F"-*.ppm

clic()  { echo "mon:mouse_button 1;mouse_button 0@${1:-3}"; }
muovi() { local v="" i; for ((i = 0; i < $3; i++)); do v="$v;mouse_move $1 $2"; done; echo "mon:${v#;}@1"; }
# ! NOT $(menu "Icone grandi"): the expansion is split on the space and the
# drive looked for "Icone" and then for "grandi@1" (3 December 2026)
OPZ=("punta:Opzioni@1" "mon:mouse_button 1;mouse_button 0@2")
T=/disk/casa/tipi
A=("keymap us@3" "mkfs -t ext2 -L prova hd0p1@4" "si@40" "mount hd0p1 /disk@6"
   "mkdir /disk/casa@2" "mkdir $T@2" "mkdir $T/sub@2" "export HOME=/disk/casa@1")
for n in brano.mp3 foto.png libro.pdf nota.txt pacco.zip prog.c run lungonome_prova_tagliata.txt; do
    A+=("echo x > $T/$n@1")
done
A+=("chmod 755 $T/run@1"
   "exwin@14" "key:alt-f5@3"
   "punta:Avvio@1" "$(clic 3)" "punta:Applicazioni|0,0,0,0,280,230,600@1" "$(clic 3)"
   "punta:File manager@1" "$(clic 6)"
   "punta:/disk/casa@1"
   "punta:tipi@1" "mon:mouse_button 1;mouse_button 0;mouse_button 1;mouse_button 0@3"
   # the double click opens tipi and the choice goes down to sub: tipi again
   "punta:tipi@1" "$(clic 3)"
   # 1. big icons
   "${OPZ[@]}" "punta:Icone grandi@1" "$(clic 3)" "vai:5,5@1" "foto:$F-1.ppm@1"
   # 2. a click, the arrow
   "punta:libro.pdf@1" "$(clic 2)" "key:delete@3" "punta:Cancello libro.pdf:@1" "key:esc@2"
   "key:right@1" "key:delete@3" "punta:Cancello lungonome_prova_tagliata.txt:@1" "key:esc@2"
   # 3. the rubber band from under "run", up over it and the cell above
   "punta:run@1" "$(muovi 0 8 6)" "mon:mouse_button 1@1" "$(muovi 0 -8 16)"
   "foto:$F-2.ppm@1" "mon:mouse_button 0@2"
   "key:delete@3" "punta:Cancello 2 voci scelte@1" "key:esc@2"
   # 4. small icons
   "${OPZ[@]}" "punta:Icone piccole@1" "$(clic 3)" "vai:5,5@1" "foto:$F-3.ppm@1" "punta:libro.pdf@1"
   # 5. details
   "${OPZ[@]}" "punta:Dettagli@1" "$(clic 3)" "punta:<FILE>@1" "foto:$F-4.ppm@1"
   "key:alt-f1@2" "cat /disk/casa/.exwin/config/filemgr.cfg@2" "echo FINE-ICONE@2")
timeout 1200 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

echo "=== vista a icone del file manager ($BIT bit) ==="
python3 -I - "$D" "$F" <<'PY'
import re, sys
D, F = sys.argv[1:3]
s = open(D + "/seriale.txt", "rb").read().decode("latin-1")
q = open(D + "/qemu.log", "rb").read().decode("latin-1")
esito = 0
def ok(t): print("  [OK]  " + t)
def no(t):
    global esito
    print("  [NO]  " + t); esito = 1
def trovato(n):
    return [l for l in q.split("\n") if l.startswith("PUNTA: %r" % n) and " in (" in l]
def conta(p, f):
    try:
        b = open(p, "rb").read()
    except OSError:
        return -1
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", b)
    w, h = int(m.group(1)), int(m.group(2))
    d = b[m.end():]
    # only the list of files (right of the tree, under the headers): the
    # close box of the title bar is red too
    return sum(1 for y in range(95, min(h, 460)) for x in range(226, min(w, 738))
               if f(*d[(y * w + x) * 3:(y * w + x) * 3 + 3]))
rosso = lambda r, g, b: r > 170 and g < 80 and b < 80           # the PDF's band
ambra = lambda r, g, b: r > 220 and 150 < g < 225 and b < 140   # the folder's crystal
r1, a1 = conta(F + "-1.ppm", rosso), conta(F + "-1.ppm", ambra)
r4 = conta(F + "-4.ppm", rosso)
print("  pixel: icone grandi rosso %d ambra %d; dettagli rosso %d" % (r1, a1, r4))
ok("icone grandi: il PDF e la cartella hanno la loro icona") if r1 > 100 and a1 > 300 and r4 < r1 // 3 \
    else no("icone grandi: rosso %d, ambra %d" % (r1, a1))
ok("un clic su libro.pdf la sceglie") if trovato("Cancello libro.pdf:") else no("clic su libro.pdf")
ok("la freccia destra passa alla cella dopo (lungonome..., in ordine di nome)") if trovato("Cancello lungonome_prova_tagliata.txt:") \
    else no("freccia destra")
ok("il rettangolo dal vuoto prende due celle") if trovato("Cancello 2 voci scelte") \
    else no("rettangolo: %r" % [l for l in q.split("\n") if "Cancello" in l][-1:])
t = [l for l in q.split("\n") if l.startswith("PUNTA: 'libro.pdf'") and " in (" in l]
ok("icone piccole: libro.pdf c'e'") if len(t) >= 2 else no("icone piccole: %r" % t)
ok("dettagli: le colonne di nuovo") if trovato("<FILE>") else no("dettagli: <FILE> non c'e'")
ok("filemgr.cfg: vista = 0") if "vista = 0" in q else no("filemgr.cfg senza vista = 0")
ok("nessun [FAULT]") if "[FAULT]" not in s else no("un [FAULT] sulla seriale")
sys.exit(esito)
PY
E=$?
for p in "$F"-*.ppm; do
    [ -f "$p" ] && python3 tools/ppm2png.py "$p" "$D/$(basename "${p%.ppm}").png" > /dev/null 2>&1
done
echo "  fotografie: $D"
[ $E = 0 ] && echo "=== TUTTO A POSTO ($BIT bit) ===" || echo "=== QUALCOSA NON VA ($BIT bit) ==="
exit $E
