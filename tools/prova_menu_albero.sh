#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
[ -n "${EXOS_FUORI:-}" ] || { EXOS_FUORI=$(getent passwd "${SUDO_USER:-$(id -un)}" | cut -d: -f6); EXOS_FUORI="${EXOS_FUORI:-$HOME}/ex_os"; }; export EXOS_FUORI
# =============================================================================
# tools/prova_menu_albero.sh - the Start menu as a tree (voce 140, pm 0.034,
# exwin.so 0.036 ex_appmenu_*)
#
#     tools/prova_menu_albero.sh [32|64]
#
# A menu.cfg on an ext2 disk next to the CD, given to pm with EXWIN_MENU:
# Internet with Posta inside (Terminale), an empty group, Calctor with
# <autostart=6>, a hidden Orologio with <autostart>. Then:
#   1  the two programs start by themselves, Orologio first (the log);
#   2  the menu from the keys: Internet opens beside it, Posta beside that,
#      Enter on Terminale starts it (photos of the three levels);
#   3  Impostazioni > Sistema > "Applicazioni del menu...": Calctor chosen in
#      the tree, renamed Calcolatrice, ticked "Nascosto", Salva;
#   4  the file read back on the host: Calcolatrice among the hidden ones
#      with its autostart, the rest as it was.
# The manager window is 640x440 in the middle (80,80): the texts are looked
# for inside it, Calctor's own window is on the screen too.
# Photos in /tmp/exos-prove/menu-albero-<bit>/.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
D=/tmp/exos-prove/menu-albero-$BIT
rm -rf "$D"; mkdir -p "$D/disco" /tmp/exos
SBIN=/usr/sbin
if [ $BIT = 64 ]; then
    CD="$PWD/dist/exos64.iso"; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD="$PWD/dist/exos.iso"; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
cat > "$D/disco/menu.cfg" <<'EOF'
# a test menu (tools/prova_menu_albero.sh)
<mainmenu>
  <submenu=Internet>
    <submenu=Posta>
      <program>
        <programname=Terminale>
        <programpath=/exwin/bin/term>
        <programicon=/exwin/icon/baseapp/term_64.ico>
      </program>
    </submenu>
    <program><programname=EXBrowser><programpath=/exwin/bin/exbrowser></program>
  </submenu>
  <submenu=Vuoto></submenu>
  <program>
    <programname=Calctor>
    <programpath=/exwin/bin/calctor>
    <programicon=/exwin/icon/baseapp/calctor_64.ico>
    <autostart=6>
  </program>
</mainmenu>
<hiddenprogram>
  <program><programname=Orologio><programpath=/exwin/bin/orologio><autostart></program>
</hiddenprogram>
EOF
IMG="$D/hd.img"
fakeroot sh -c "chown -R 0:0 '$D/disco'; $SBIN/mke2fs -q -F -t ext2 -b 1024 -m 0 -L menu -d '$D/disco' '$D/p1.img' 8192" \
    > "$D/mke2fs.log" 2>&1 || { cat "$D/mke2fs.log"; exit 1; }
qemu-img create -f raw "$IMG" 10M > /dev/null
printf 'label: dos\nunit: sectors\n\nstart=2048, size=16384, type=83\n' | $SBIN/sfdisk "$IMG" > /dev/null 2>&1
dd if="$D/p1.img" of="$IMG" bs=512 seek=2048 conv=notrunc status=none
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=menualbero$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM $CPU -drive file=$IMG,format=raw,if=ide"
SER=/tmp/exos/serialmenualbero$BIT.txt; rm -f "$SER"
CLIC="mon:mouse_button 1; mouse_button 0"
timeout 900 python3 tools/qemu_drive.py "mount hd0p1 /a@5" "export EXWIN_MENU=/a/menu.cfg@1" \
    "exwin@15" "key:alt-f5@10" "foto:$D/1-avviati.ppm@1" \
    "key:ctrl-esc@2" "foto:$D/2-menu.ppm@1" \
    "key:ret@2" "foto:$D/3-internet.ppm@1" \
    "key:ret@2" "foto:$D/4-posta.ppm@1" \
    "key:ret@4" "foto:$D/5-terminale.ppm@1" \
    "key:ctrl-esc@2" "punta:Impostazioni...@1" "$CLIC@3" "punta:Sistema@1" "$CLIC@2" \
    "punta:Applicazioni del menu...@1" "$CLIC@3" "foto:$D/6-gestione.ppm@1" \
    "punta:Calctor|0,0,0,80,80,380,520@1" "$CLIC@2" "punta:Calctor|0,0,0,380,80,720,140@1" "$CLIC@1" \
    "key:end@1" "key:backspace,backspace,backspace,backspace,backspace,backspace,backspace@1" \
    "Calcolatrice@n1" "foto:$D/7-rinominato.ppm@1" \
    "punta:Nascosto|0,0,0,380,260,720,340@1" "$CLIC@2" "foto:$D/8-nascosto.ppm@1" \
    "punta:Salva|0,0,0,380,460,720,520@1" "$CLIC@3" "foto:$D/9-salvato.ppm@1" \
    "key:alt-f1@2" "cat /a/menu.cfg@2" "umount /a@5" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"
dd if="$IMG" of="$D/p1-dopo.img" bs=512 skip=2048 count=16384 status=none
$SBIN/debugfs -R "cat /menu.cfg" "$D/p1-dopo.img" > "$D/menu-dopo.cfg" 2>/dev/null
grep -a "PUNTA:" "$D/qemu.log" | sed 's/^/    /'
echo "=== menu ad albero ($BIT bit) ==="
python3 -I - "$D" <<'PY'
import sys, re, os
from PIL import Image
d = sys.argv[1]
ser = open(os.path.join(d, "seriale.txt"), errors="replace").read()
avvii = []
for a in re.findall(r"pm: avvio automatico: (\S+)", ser):   # the serial log and the console
    if avvii[-1:] != [a]: avvii.append(a)
print("    avvii: %s" % avvii)
esito = 0
def giudica(vero, testo):
    global esito
    print("  [%s]  %s" % ("OK" if vero else "NO", testo))
    if not vero: esito = 1
giudica(avvii[:2] == ["/exwin/bin/orologio", "/exwin/bin/calctor"],
        "partono da soli, nell'ordine: Orologio (nascosto, subito), Calctor (dopo 6 s)")
giudica("il menu non si legge" not in ser, "menu.cfg letto senza errori")
m = open(os.path.join(d, "menu-dopo.cfg"), errors="replace").read() if os.path.exists(os.path.join(d, "menu-dopo.cfg")) else ""
sez = m.split("\n<hiddenprogram>\n")   # the header comment names it too
menu, nasc = sez[0], (sez[1] if len(sez) > 1 else "")
giudica("<programname=Calcolatrice>" in nasc and "<autostart=6>" in nasc and "Calctor" not in m,
        "salvato: Calctor rinominato Calcolatrice e nascosto, l'avvio dopo 6 s rimasto")
giudica("Orologio" in nasc and "<submenu=Posta>" in menu and "<submenu=Vuoto>" in menu and "EXBrowser" in menu,
        "salvato: Orologio, Posta ed EXBrowser dentro Internet, il gruppo vuoto rimasti")
for n in sorted(os.listdir(d)):
    if n.endswith(".ppm"):
        Image.open(os.path.join(d, n)).save(os.path.join(d, n[:-4] + ".png"))
print("=== %s (foto in %s) ===" % ("TUTTO A POSTO" if esito == 0 else "QUALCOSA NON VA", d))
sys.exit(esito)
PY
