#!/bin/bash
# =============================================================================
# tools/prova_vmsvga.sh [32|64] - vmsvga.drv, VMware SVGA II (voce 155)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# From the CD in QEMU with -vga vmware (15ad:0405, the device VirtualBox
# calls VMSVGA):
#   1. -stato: the interface version 2, the capabilities, the FIFO;
#   2. -modo 1280x800: QEMU's screen is 1280x800, the service is on and the
#      FIFO is empty (the host read every UPDATE);
#   3. -2dprova: RECT_FILL and RECT_COPY through the accel2d service, read
#      back from the framebuffer;
#   4. the desktop: wserver says it sends the rectangles; at Alt+F1 it gives
#      the screen back and the service refreshes it all again, the FIFO
#      still drained;
#   5. no [FAULT].
# ! QEMU's screendump reads the framebuffer memory, not what the host has
# been told to show: the photos prove the mode, the FIFO proves the UPDATEs.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/vmsvga-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=vmw$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM -vga vmware"
SER=/tmp/exos/serialvmw$BIT.txt; rm -f "$SER"
timeout 400 python3 tools/qemu_drive.py "keymap us@3" \
    'echo VMW-STATO; vmsvga.drv -stato@4' \
    'echo VMW-MODO; vmsvga.drv -modo 1280x800@5' "foto:$D/a.ppm" \
    'echo VMW-DOPO; vmsvga.drv -stato@4' \
    'echo VMW-2D; vmsvga.drv -2dprova@5' \
    'echo VMW-SCRIVANIA@1' "exwin@25" "foto:$D/b.ppm" "key:alt-f1@3" \
    'echo VMW-F1; vmsvga.drv -stato@4' 'echo VMW-FINE@2' > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

echo "=== vmsvga.drv, la SVGA II ($BIT bit) ==="
python3 -I - "$D" <<'PY'
import re, sys
D = sys.argv[1]
s = open(D + "/seriale.txt", "rb").read().decode("latin-1")
esito = 0
def ok(x): print("  [OK]  " + x)
def no(x):
    global esito
    print("  [NO]  " + x); esito = 1
def dopo(segno, n=700):
    i = s.rfind(segno + "\n")
    return s[i + len(segno) + 1:i + n] if i >= 0 else ""
def misura(f):
    try:
        b = open(f, "rb").read(64).split(b"\n")
        w, h = b[1].split()
        return int(w), int(h)
    except Exception:
        return None
st = dopo("VMW-STATO")
m = re.search(r"Capacita': (0x[0-9a-f]+) -([^\n]*)", st)
ok("-stato: SVGA II, capacita' %s (%s)" % (m.group(1), m.group(2).strip())) if "SVGA II" in st and m else no("-stato: %r" % st[:300])
ok("foto a 1280x800") if misura(D + "/a.ppm") == (1280, 800) else no("foto dopo -modo 1280x800: %s" % (misura(D + "/a.ppm"),))
d = dopo("VMW-DOPO")
ok("-stato dopo: modo 1280x800") if "Modo: 1280x800 a 32 bit" in d else no("-stato dopo: %r" % d[:300])
ok("la FIFO e' vuota: l'host legge gli UPDATE") if "vuota: l'host ha letto tutto" in d else no("FIFO: %r" % re.findall(r"FIFO:[^\n]*", d))
ok("servizio accel2d acceso") if "Servizio accel2d: acceso" in d else no("servizio spento")
ok("la console del kernel a 1280x800") if "Console del kernel: 1280x800" in d else no("console: %r" % re.findall(r"Console[^\n]*", d))
p = dopo("VMW-2D")
ok("-2dprova: " + "; ".join(l for l in p.split("\n") if "pixel sbagliati" in l or "servite" in l)) if "2dprova: a posto" in p else no("-2dprova: %r" % p[:400])
ok("wserver manda i rettangoli alla scheda") if "le mando i rettangoli" in s else no("wserver non dice di mandare i rettangoli")
f = dopo("VMW-F1")
ok("dopo la scrivania la FIFO e' ancora vuota") if "vuota: l'host ha letto tutto" in f else no("FIFO dopo la scrivania: %r" % re.findall(r"FIFO:[^\n]*", f))
m = re.search(r"(\d+) rettangoli dalla scrivania", f)
ok("%s rettangoli mostrati dalla scrivania" % m.group(1)) if m and int(m.group(1)) > 0 else no("rettangoli dalla scrivania: %r" % re.findall(r"Servizio[^\n]*", f))
ok("ad Alt+F1 la scrivania lascia lo schermo al servizio") if "rinfresca tutto" in f else no("Alt+F1: %r" % re.findall(r"Servizio[^\n]*", f))
ok("foto della scrivania a 1280x800") if misura(D + "/b.ppm") == (1280, 800) else no("foto scrivania: %s" % (misura(D + "/b.ppm"),))
ok("nessun [FAULT]") if "[FAULT]" not in s else no("[FAULT]")
sys.exit(esito)
PY
