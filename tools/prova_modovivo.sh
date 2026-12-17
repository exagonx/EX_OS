#!/bin/bash
# =============================================================================
# tools/prova_modovivo.sh [32|64] - the screen's mode changes while the
# desktop runs (voce 184 step B: kernel 0.392, wserver 0.032, exwin.so 0.047,
# pm 0.040, bga.drv 0.002 -servizio)
#
#     bash tools/prova_modovivo.sh 32      (dist/exos.iso)
#     bash tools/prova_modovivo.sh 64      (dist/exos64.iso)
#     bash tools/prova_modovivo.sh 32 vmsvga|svga   the same through
#              vmsvga.drv 0.003 (-vga vmware) or svga.drv 0.008 (the BIOS)
#
# From the CD in QEMU (-vga std: the Bochs interface, as VirtualBox VGA), as
# root, at 800x600:
#   1. bga.drv -servizio in the background, then ExWin;
#   2. Avvio > Impostazioni..., the row 1024x768, Prova...: the screen is
#      1024x768 at once (QEMU's photo), the window asks "Tieni questo modo",
#      the taskbar's Avvio sits at the new bottom;
#   3. Torna a prima: 800x600 again;
#   4. 1024x768 and Applica: 1024x768, and /boot/avvio.sh has
#      "bga.drv -avvio 1024x768" and "bga.drv -servizio &";
#   5. on the serial wserver says the new screen; no [FAULT], no panic.
# Photographs as PNG in /tmp/exos-prove/modovivo-<bit>.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
RADICE=$(pwd)
BIT=32; [ "${1:-}" = 64 ] && BIT=64
DRV=${2:-bga}
case $DRV in
    vmsvga) VGA=vmware; PRIMA="vmsvga.drv -modo 800x600@8" ;;
    svga)   VGA=std;    PRIMA="svga.drv -servizio &@6" ;;
    *)      VGA=std;    PRIMA="bga.drv -servizio &@3" ;;
esac
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/modovivo-$DRV-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=modovivo$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
export EXOS_QEMU_EXTRA="$KVM $CPU -vga $VGA"
SER=/tmp/exos/serialmodovivo$BIT.txt; rm -f "$SER"
F=/tmp/exos/modovivo$BIT
rm -f "$F"-*.ppm

clic() { echo "mon:mouse_button 1;mouse_button 0@${1:-3}"; }
A=("keymap us@3"
   "$PRIMA" "echo SERVIZIO; ps | grep -a $DRV; echo FINE-SERVIZIO@3"
   "exwin@14" "key:alt-f5@3" "foto:$F-0.ppm@1"
   "punta:Avvio@1" "$(clic 3)"
   "punta:Impostazioni...@1" "$(clic 5)"
   "punta:1024x768   16 milioni@1" "$(clic 2)"
   "punta:Prova...@1" "$(clic 6)" "foto:$F-1.ppm@1"
   "punta:Torna a prima@1" "$(clic 6)" "foto:$F-2.ppm@1"
   "punta:1024x768   16 milioni@1" "$(clic 2)"
   "punta:Applica|0,0,0,0,60,800,600@1" "$(clic 8)" "foto:$F-3.ppm@1"
   "key:alt-f1@3"
   "echo AVVIO; grep -a $DRV /boot/avvio.sh; echo FINE-AVVIO@3")
timeout 900 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

echo "=== Il modo dello schermo con la scrivania accesa ($DRV, $BIT bit) ==="
python3 -I - "$D" "$F" "$RADICE/tools" <<'PY'
import re, sys
D, F, attrezzi = sys.argv[1], sys.argv[2], sys.argv[3]
sys.path.insert(0, attrezzi)
import trova_testo
s = open(D + "/seriale.txt", "rb").read().decode("latin-1")
q = open(D + "/qemu.log", "rb").read().decode("latin-1").replace("\r", "")
esito = 0
def ok(x): print("  [OK]  " + x)
def no(x):
    global esito
    print("  [NO]  " + x); esito = 1
def foto(n):
    try:
        b = open("%s-%s.ppm" % (F, n), "rb").read()
    except OSError:
        return None
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+\d+\s", b)
    return int(m.group(1)), int(m.group(2)), b[m.end():]
def misura(n, w, h, cosa):
    f = foto(n)
    if f is None: no(cosa + ": manca la fotografia"); return None
    if (f[0], f[1]) == (w, h): ok("%s: %ux%u" % (cosa, w, h))
    else: no("%s: lo schermo e' %ux%u, non %ux%u" % (cosa, f[0], f[1], w, h))
    return f
def scrivania_piena(f, cosa):
    # the desktop's colour reaches the new edges, the drives sit at the right
    if f is None or f0 is None: return
    o = (300 * f0[0] + 300) * 3
    blu = f0[2][o:o + 3]
    w, h = f[0], f[1]
    o = ((h - 60) * w + (w - 40)) * 3
    if f[2][o:o + 3] == blu: ok(cosa + ": lo sfondo arriva al bordo nuovo")
    else: no(cosa + ": in basso a destra non c'e' lo sfondo (%r invece di %r)" % (f[2][o:o + 3], blu))
    t = trova_testo.trova(w, h, f[2], "rdboot", tutti=True)
    if any(x > w - 120 for x, y in t): ok(cosa + ": le icone dei dischi sul bordo destro")
    else: no(cosa + ": le icone dei dischi non sono sul bordo destro (%s)" % t)
def avvio_in_fondo(f, cosa):
    if f is None: return
    t = trova_testo.trova(f[0], f[1], f[2], "Avvio", tutti=True)
    if any(y > f[1] - 24 for x, y in t): ok(cosa + ": la barra con Avvio sta in fondo")
    else: no(cosa + ": Avvio non e' in fondo allo schermo (%s)" % t)
f0 = misura(0, 800, 600, "la scrivania all'inizio")
f1 = misura(1, 1024, 768, "Prova... 1024x768")
if f1:
    if trova_testo.trova(f1[0], f1[1], f1[2], "Tieni questo modo"): ok("la finestra chiede di tenerlo")
    else: no("la finestra 'Tieni questo modo' non si vede")
    avvio_in_fondo(f1, "1024x768")
    scrivania_piena(f1, "1024x768")
f2 = misura(2, 800, 600, "Torna a prima")
avvio_in_fondo(f2, "800x600 di nuovo")
scrivania_piena(f2, "800x600 di nuovo")
f3 = misura(3, 1024, 768, "Applica 1024x768")
avvio_in_fondo(f3, "dopo Applica")
scrivania_piena(f3, "dopo Applica")
a = q[q.rfind("AVVIO\n"):]
a = a[:a.find("FINE-AVVIO")] if "FINE-AVVIO" in a else a
if "bga.drv -avvio 1024x768" in a and "bga.drv -servizio &" in a:
    ok("/boot/avvio.sh: bga.drv -avvio 1024x768 e -servizio")
elif "non riesco a scrivere /boot/avvio.sh (errno 30)" in s:
    # ! FROM THE CD /boot IS READ-ONLY (EROFS), as for svga.drv: the panel
    # says the mode lasts until power off; the line is written on a disk
    ok("Applica dal CD: /boot e' in sola lettura, bga.drv lo dice (errno 30)")
    if f3 and trova_testo.trova(f3[0], f3[1], f3[2], "fino allo"): ok("il pannello dice che vale fino allo spegnimento")
    elif f3: no("il pannello non dice che il modo non e' stato scritto")
elif f3 and trova_testo.trova(f3[0], f3[1], f3[2], "fino allo"):
    # vmsvga, svga: their own words for EROFS; the panel says it the same
    ok("Applica dal CD: il pannello dice che vale fino allo spegnimento")
else:
    no("/boot/avvio.sh non ha le righe del driver: %r" % a[:300])
if re.search(r"wserver: schermo 1024x768 a 32 bit \(era 800x600\)", s): ok("wserver lo dice sulla seriale")
else: no("wserver non dice il cambio sulla seriale")
if "[FAULT]" in s or "PANIC" in s.upper(): no("un [FAULT] o un panic sulla seriale")
else: ok("nessun [FAULT]")
sys.exit(esito)
PY
E=$?
for p in "$F"-*.ppm; do
    [ -f "$p" ] || continue
    python3 tools/ppm2png.py "$p" "$D/$(basename "${p%.ppm}").png" > /dev/null 2>&1 && rm -f "$p"
done
echo "  fotografie e registri: $D"
exit $E
