#!/bin/bash
# the build's trees are in <home of the user>/ex_os (tools/fuori.sh)
# =============================================================================
# tools/prova_floppy_serie.sh - the set of 1,44 MB floppies (D46), in QEMU
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Boots copies of dist/floppy-1.img, -2... (make floppy-serie) on a 1,44 MB
# drive: when Stage 2 asks for the next disk, first a WRONG one (disk 1
# again: refused), then the right one through QEMU's monitor (change
# floppy0) and Enter, as a person; at the shell the base system must be
# there (/rdboot/bin/sh), the kernel must have read KERNEL.CFG from the last
# disk (the PATH with /rdboot) and the logo. Then dist/floppy.img, the 2,88
# image, must boot by itself as before.
# =============================================================================
cd "$(dirname "$0")/.." || exit 1
D=/tmp/exos-prove/floppy-serie
rm -rf "$D"; mkdir -p "$D"
ls dist/floppy-[0-9].img > /dev/null 2>&1 || { echo "manca dist/floppy-1.img: prima make floppy-serie" >&2; exit 1; }
cp dist/floppy-[0-9].img "$D/"
N=$(ls "$D"/floppy-[0-9].img | wc -l)
python3 - "$D" "$N" <<'PY'
import os, socket, subprocess, sys, time
d, n = sys.argv[1], int(sys.argv[2])
ser, mon = d + "/seriale.txt", d + "/mon.sock"
q = subprocess.Popen(["qemu-system-i386", "-m", "256M", "-display", "none",
    "-drive", "file=%s/floppy-1.img,format=raw,if=floppy" % d, "-boot", "a",
    "-serial", "file:" + ser, "-monitor", "unix:%s,server,nowait" % mon, "-nic", "none"],
    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
def leggi():
    try: return open(ser, "rb").read().decode("latin-1")
    except FileNotFoundError: return ""
def aspetta(t, s, dopo=0):
    fine = time.time() + s
    while time.time() < fine:
        k = leggi().find(t, dopo)
        if k >= 0: return k + len(t)
        time.sleep(0.3)
    return -1
time.sleep(1)
m = socket.socket(socket.AF_UNIX); m.connect(mon); m.settimeout(1)
def mc(c):
    m.sendall((c + "\n").encode()); time.sleep(0.5)
    try: m.recv(65536)
    except Exception: pass
def scrivi(t):
    for ch in t:
        mc("sendkey " + {" ": "spc", "/": "slash", "-": "minus", "|": "shift-backslash", ".": "dot", "$": "shift-4", "=": "equal", "_": "shift-minus"}.get(ch, ch))
    mc("sendkey ret")
dopo = 0; esito = 0
for k in range(2, n + 1):
    p = aspetta("Inserisci il dischetto %d di %d" % (k, n), 60, dopo)
    if p < 0: print("  [NO] la richiesta del dischetto %d non e' arrivata" % k); esito = 1; break
    if k == 2:      # the wrong disk first: disk 1 again (the drive still has it)
        mc("sendkey ret")
        p2 = aspetta("Non e' il dischetto giusto", 20, p)
        print("  [%s] un dischetto sbagliato e' rifiutato" % ("OK" if p2 >= 0 else "NO"))
        if p2 < 0: esito = 1
        p = aspetta("Inserisci il dischetto %d di %d" % (k, n), 20, p2 if p2 >= 0 else p)
    mc("change floppy0 %s/floppy-%d.img raw" % (d, k))
    mc("sendkey ret")
    print("  [OK] chiesto il dischetto %d di %d, inserito" % (k, n))
    dopo = p
if esito == 0:
    p = aspetta("Sistema di base in RAM.", 60, dopo)
    print("  [%s] il sistema di base intero in RAM" % ("OK" if p >= 0 else "NO"))
    if p < 0: esito = 1
    p = aspetta("ex-os", 90, max(p, 0))
    print("  [%s] la shell" % ("OK" if p >= 0 else "NO"))
    if p >= 0:
        time.sleep(3)
        mc("sendkey esc")
        scrivi("ls /rdboot/bin/sh"); time.sleep(2)
        scrivi("ls /boot"); time.sleep(3)
        tutto = leggi()
        t = tutto[p:].replace("\r", "")      # p counts the raw bytes
        ok1 = "shell     = /rdboot/bin/sh" in tutto     # the kernel's log of KERNEL.CFG
        k = t.find("ls /rdboot/bin/sh")
        ok2 = k >= 0 and "  sh\n" in t[k:k + 300]
        ok3 = "LOGO.EXL" in t
        print("  [%s] KERNEL.CFG letto dall'ultimo dischetto (PATH con /rdboot)" % ("OK" if ok1 else "NO"))
        print("  [%s] /rdboot/bin/sh c'e'" % ("OK" if ok2 else "NO"))
        print("  [%s] /boot dell'ultimo dischetto ha il logo" % ("OK" if ok3 else "NO"))
        if not (ok1 and ok2 and ok3): esito = 1
    else: esito = 1
q.kill()
sys.exit(esito)
PY
r1=$?
echo "  -- dist/floppy.img (2,88 MB) da solo:"
cp dist/floppy.img "$D/f288.img"
timeout 120 qemu-system-i386 -m 256M -display none -drive file=$D/f288.img,format=raw,if=floppy -boot a \
    -serial file:$D/seriale288.txt -nic none > /dev/null 2>&1 &
QP=$!
r2=1
for i in $(seq 1 90); do
    sleep 1
    grep -aq "ex-os" $D/seriale288.txt 2>/dev/null && { r2=0; break; }
done
kill $QP 2>/dev/null
grep -aq "Inserisci il dischetto" $D/seriale288.txt && r2=1
[ $r2 = 0 ] && echo "  [OK] il 2,88 parte senza chiedere dischetti fino alla shell" || echo "  [NO] il 2,88 non arriva alla shell ($D/seriale288.txt)"
[ $r1 = 0 ] && [ $r2 = 0 ] && echo "=== A POSTO ===" || echo "=== NON A POSTO ==="
[ $r1 = 0 ] && [ $r2 = 0 ]
