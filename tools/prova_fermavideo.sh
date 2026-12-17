#!/bin/bash
# =============================================================================
# tools/prova_fermavideo.sh [32|64] - the card's driver stopped without a
# reboot (voce 184 step A: kernel 0.393, wserver 0.034, bga.drv 0.003)
#
#     bash tools/prova_fermavideo.sh 32      (dist/exos.iso)
#     bash tools/prova_fermavideo.sh 64      (dist/exos64.iso)
#     bash tools/prova_fermavideo.sh 32 vmsvga   vmsvga.drv on -vga vmware
#     bash tools/prova_fermavideo.sh 32 svga [cirrus]   svga.drv: the video
#              BIOS in x86emu (step D); QEMU's -vga std, or cirrus
#
# From the CD in QEMU with -vga std (the boot's VBE mode is 800x600):
#   1. at the console: bga.drv -modo 1024x768, the service, bga.drv -ferma -
#      the screen is 800x600 again, the kernel says it got it back, a second
#      -ferma finds no service;
#   2. with the desktop: 1024x768 and the service before exwin, then
#      bga.drv -ferma from the console - the desktop at 800x600, the taskbar
#      at the bottom, the desktop's colour to the edges, the drives at the
#      right; the service gone;
#   3. no [FAULT], no panic.
# Photographs as PNG in /tmp/exos-prove/fermavideo-<bit>.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
RADICE=$(pwd)
BIT=32; [ "${1:-}" = 64 ] && BIT=64
DRV=${2:-bga}; VGA=${3:-std}
# bga -modo works alone (the service then takes the ports); svga's -modo
# asks its service, which must be first
if [ $DRV = vmsvga ]; then
    # -modo starts its own service (0.003 serves "video" too)
    VGA=vmware
    PRIMA=("vmsvga.drv -modo 1024x768@8")
elif [ $DRV = svga ]; then
    PRIMA=("svga.drv -servizio &@4" "svga.drv -modo 1024x768@8")
else
    PRIMA=("bga.drv -modo 1024x768@4" "bga.drv -servizio &@3")
fi
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/fermavideo-$DRV-$VGA-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=fermavideo$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
export EXOS_QEMU_EXTRA="$KVM $CPU -vga $VGA"
SER=/tmp/exos/serialfermavideo$BIT.txt; rm -f "$SER"
F=/tmp/exos/fermavideo$BIT
rm -f "$F"-*.ppm

A=("keymap us@3"
   "${PRIMA[@]}" "foto:$F-0.ppm@1"
   "$DRV.drv -ferma@8" "foto:$F-1.ppm@1"
   "echo DI-NUOVO; $DRV.drv -ferma; echo FINE-DI-NUOVO@4"
   "${PRIMA[@]}"
   "exwin@14" "key:alt-f5@3" "foto:$F-2.ppm@1"
   "key:alt-f1@3" "$DRV.drv -ferma@12"
   "key:alt-f5@4" "foto:$F-3.ppm@1"
   "key:alt-f1@3" "echo ULTIMO; $DRV.drv -ferma; echo FINE-ULTIMO@4"
   # the kernel's INFO lines after boot are in dmesg only, not on the serial
   "echo DMESG; dmesg | grep -a rende; echo FINE-DMESG@4")
timeout 900 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

echo "=== Il driver video fermato senza riavviare ($DRV, -vga $VGA, $BIT bit) ==="
python3 -I - "$D" "$F" "$RADICE/tools" <<'PY'
import re, sys
D, F, attrezzi = sys.argv[1], sys.argv[2], sys.argv[3]
sys.path.insert(0, attrezzi)
import trova_testo
s = open(D + "/seriale.txt", "rb").read().decode("latin-1")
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
    if f is None or fs is None: return
    o = (300 * fs[0] + 300) * 3
    blu = fs[2][o:o + 3]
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
def tra(a, b):
    i = s.find(a + "\n")
    j = s.find(b, i + 1) if i >= 0 else -1
    return s[i:j] if j > i else ""
misura(0, 1024, 768, "-modo alla console")
misura(1, 800, 600, "-ferma alla console")
n = tra("DMESG", "FINE-DMESG").count("rende lo schermo al modo d'avvio")
if n >= 2: ok("il kernel riprende lo schermo (%d volte)" % n)
else: no("il kernel non dice di aver ripreso lo schermo due volte (%d)" % n)
if s.count("servizio fermato, lo schermo e' tornato a 800x600") >= 2: ok("-ferma dice 800x600 tutte e due le volte")
else: no("-ferma non dice di essere tornato a 800x600")
if "non e' acceso" in tra("DI-NUOVO", "FINE-DI-NUOVO"): ok("un secondo -ferma: il servizio non c'e' piu'")
else: no("dopo -ferma il servizio c'e' ancora: %r" % tra("DI-NUOVO", "FINE-DI-NUOVO"))
fs = misura(2, 1024, 768, "la scrivania a 1024x768")
f3 = misura(3, 800, 600, "-ferma con la scrivania: 800x600")
avvio_in_fondo(f3, "dopo -ferma")
scrivania_piena(f3, "dopo -ferma")
if "non e' acceso" in tra("ULTIMO", "FINE-ULTIMO"): ok("con la scrivania: il servizio e' fermato")
else: no("con la scrivania il servizio c'e' ancora: %r" % tra("ULTIMO", "FINE-ULTIMO"))
if re.search(r"wserver: .*800x600", s[s.find("exwin"):]): ok("wserver dice lo schermo nuovo")
else: no("wserver non dice 800x600 sulla seriale")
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
