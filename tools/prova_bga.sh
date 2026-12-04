#!/bin/bash
# =============================================================================
# tools/prova_bga.sh [32|64] - bga.drv, the Bochs/BGA display (voce 155)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# From the CD in QEMU (standard VGA, 1234:1111: the same interface as
# VirtualBox VGA, 80ee:beef):
#   1. -stato finds the card, the interface 0xB0Cx and the maximum;
#   2. -modo 1280x800: the screen (QEMU's photo) is 1280x800 and the
#      kernel's console says it;
#   3. -modo 1366x768 refused (width not a multiple of 8), 1368x768 taken;
#   4. -modo 9992x9992 refused (over the maximum or the video memory), the
#      mode stays;
#   5. -modi lists modes; no [FAULT].
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
BIT=32; [ "${1:-}" = 64 ] && BIT=64
if [ $BIT = 64 ]; then
    CD=dist/exos64.iso; export EXOS_QEMU=qemu-system-x86_64
else
    CD=dist/exos.iso; unset EXOS_QEMU
fi
[ -f "$CD" ] || { echo "manca $CD" >&2; exit 1; }
D=/tmp/exos-prove/bga-$BIT
rm -rf "$D"; mkdir -p "$D" /tmp/exos
KVM=""; [ -w /dev/kvm ] && KVM="-enable-kvm"
export EXOS_ISTANZA=bga$BIT EXOS_NO_FLOPPY=1 EXOS_CDROM="$PWD/$CD" EXOS_RAM=512M
export EXOS_QEMU_EXTRA="$KVM -vga std"
SER=/tmp/exos/serialbga$BIT.txt; rm -f "$SER"
timeout 300 python3 tools/qemu_drive.py "keymap us@3" \
    'echo BGA-STATO; bga.drv -stato@4' \
    'echo BGA-1280; bga.drv -modo 1280x800@4' "foto:$D/a.ppm" \
    'echo BGA-DOPO; bga.drv -stato@3' \
    'echo BGA-1366; bga.drv -modo 1366x768@3' \
    'echo BGA-1368; bga.drv -modo 1368x768@4' "foto:$D/b.ppm" \
    'echo BGA-TROPPO; bga.drv -modo 9992x9992@3' "foto:$D/c.ppm" \
    'echo BGA-MODI; bga.drv -modi@3' "echo BGA-FINE@2" > "$D/qemu.log" 2>&1
tr -d '\r' < "$SER" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' > "$D/seriale.txt"

echo "=== bga.drv, l'interfaccia Bochs ($BIT bit) ==="
python3 -I - "$D" <<'PY'
import re, sys, os
D = sys.argv[1]
s = open(D + "/seriale.txt", "rb").read().decode("latin-1")
q = open(D + "/qemu.log", "rb").read().decode("latin-1")
t = s + "\n" + q
esito = 0
def ok(x): print("  [OK]  " + x)
def no(x):
    global esito
    print("  [NO]  " + x); esito = 1
def dopo(segno, n=500):
    i = s.rfind(segno + "\n")
    return s[i + len(segno) + 1:i + n] if i >= 0 else ""
def misura(f):
    try:
        b = open(f, "rb").read(64).split(b"\n")
        w, h = b[1].split()
        return int(w), int(h)
    except Exception:
        return None
m = re.search(r"interfaccia Bochs (0x[0-9a-fA-F]+)[^\n]*\n(?:[^\n]*\n)*?Massimo: (\d+x\d+)", dopo("BGA-STATO"))
ok("-stato: interfaccia %s, massimo %s" % (m.group(1), m.group(2))) if m else no("-stato: %r" % dopo("BGA-STATO")[:200])
ok("foto a 1280x800") if misura(D + "/a.ppm") == (1280, 800) else no("foto dopo -modo 1280x800: %s" % (misura(D + "/a.ppm"),))
d = dopo("BGA-DOPO")
ok("-stato dopo: modo e console a 1280x800") if "Modo: 1280x800 a 32 bit" in d and "1280x800 a 32 bit, framebuffer" in d \
    else no("-stato dopo: %r" % d[:300])
ok("1366x768 rifiutato: %s" % [l for l in dopo("BGA-1366", 200).split("\n") if "multiplo" in l][0][5:]) if "multiplo di 8" in dopo("BGA-1366", 200) \
    else no("1366x768: %r" % dopo("BGA-1366", 200))
ok("foto a 1368x768") if misura(D + "/b.ppm") == (1368, 768) else no("foto dopo 1368x768: %s" % (misura(D + "/b.ppm"),))
r = dopo("BGA-TROPPO", 200)
ok("9992x9992 rifiutato (%s), il modo resta" % ("massimo" if "oltre il massimo" in r else "memoria")) \
    if ("oltre il massimo" in r or "memoria video" in r) and misura(D + "/c.ppm") == (1368, 768) \
    else no("9992x9992: %r, foto %s" % (dopo("BGA-TROPPO", 200), misura(D + "/c.ppm")))
ok("-modi: %d modi" % len(re.findall(r"^  \d+x\d+$", dopo("BGA-MODI", 900), re.M))) \
    if re.search(r"^  1920x1080$", dopo("BGA-MODI", 900), re.M) else no("-modi: %r" % dopo("BGA-MODI", 300))
ok("nessun [FAULT]") if "[FAULT]" not in t else no("[FAULT]")
sys.exit(esito)
PY
