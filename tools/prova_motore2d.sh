#!/bin/bash
# =============================================================================
# tools/prova_motore2d.sh [32|64] - the 2D service comes and goes while the
# desktop runs (voce 184 step C, wserver 0.033)
#
#     bash tools/prova_motore2d.sh 32      (dist/exos.iso)
#     bash tools/prova_motore2d.sh 64      (dist/exos64.iso)
#
# From the CD in QEMU with -vga vmware (vmsvga.drv: a card that shows only
# what it is told, so a desktop that loses its service stops being shown):
#   1. the SVGA mode (it starts the service), ExWin: wserver
#      finds the service;
#   2. back at the console, kill stops the service: within 2 s wserver
#      says it draws by itself;
#   3. the service again: wserver takes it (a new pid) and the card is told
#      to show the whole screen - the desktop's photo has the taskbar;
#   4. no [FAULT].
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
RADICE=$(pwd)
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; CPU="-cpu qemu64"; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; CPU=""; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/motore2d-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=motore2d$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM="${EXOS_RAM:-1024M}"
export EXOS_QEMU_EXTRA="$KVM $CPU -vga vmware"
SER=/tmp/exos/serialmotore2d$BIT.txt; rm -f "$SER"
F=/tmp/exos/motore2d$BIT
rm -f "$F"-*.ppm

# "@n": the text goes without Enter (qemu_drive.py)
# ! THE SERVICE IS NOT THE SHELL'S JOB: -modo spawns it detached (it must
# outlive -modo), so Ctrl+C never reaches it; its pid is read from wserver's
# line on the serial (qemu_drive's prendi:) and given to kill
A=("keymap us@3"
   "vmsvga.drv -modo 800x600@5"
   "exwin@14" "prendi:SRV=motore 2D 'accel2d' \(PID (\d+)\)@10"
   "key:alt-f5@3" "foto:$F-1.ppm@1"
   "key:alt-f1@3" "echo FERMO@2" "kill {SRV}@5"
   "echo DI-NUOVO@2" "vmsvga.drv -servizio &@5"
   "key:alt-f5@4" "foto:$F-2.ppm@1"
   "key:alt-f1@3" "echo FINE@2")
timeout 600 python3 tools/qemu_drive.py "${A[@]}" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

echo "=== Il motore 2D che va e viene ($BIT bit) ==="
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
trovati = re.findall(r"wserver: motore 2D 'accel2d' \(PID (\d+)\)", s)
via = s.find("non c'e' piu': disegno da me")
if trovati: ok("all'avvio wserver usa il servizio (PID %s)" % trovati[0])
else: no("wserver non ha trovato il servizio all'avvio")
if via >= 0: ok("servizio fermato: wserver disegna da se'")
else: no("wserver non si e' accorto che il servizio e' sparito")
if len(trovati) >= 2 and trovati[1] != trovati[0] and s.find("motore 2D 'accel2d' (PID %s)" % trovati[1]) > via >= 0:
    ok("servizio di nuovo: wserver lo riprende (PID %s)" % trovati[1])
else: no("wserver non ha ripreso il servizio nuovo (%s)" % trovati)
if s.count("mostra solo cio' che le si") >= 2: ok("alla scheda di nuovo i rettangoli da mostrare")
else: no("la scheda non e' stata richiamata a mostrare")
for n, cosa in ((1, "con il servizio"), (2, "col servizio ripreso")):
    try:
        b = open("%s-%d.ppm" % (F, n), "rb").read()
        m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+\d+\s", b)
        w, h = int(m.group(1)), int(m.group(2))
        if trova_testo.trova(w, h, b[m.end():], "Avvio"): ok(cosa + ": la scrivania si vede")
        else: no(cosa + ": la barra con Avvio non si vede")
    except Exception as e:
        no(cosa + ": manca la fotografia (%s)" % e)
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
