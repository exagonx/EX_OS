#!/usr/bin/env python3
# =============================================================================
# tools/prova_caricatore.py [SECONDS [PARALLEL]] name=image:kernel.bin[:kvm] ...
# - is the kernel in RAM the one in the file? (voce 189, the boot panic)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Until 22 December 2026 stage2's copy above 1 MB let an interrupt in while ES
# was a big-real-mode segment: the rest of the piece landed 128 bytes too far.
# One boot in seven from the disk, one in a hundred from the CD, and nearly
# all of them looked fine, the rotten code never ran. Watching for panics is
# useless: this boots over and over, stops at the kernel's PASSO 6, and
# compares every 512 bytes of RAM from 1 MB with the file.
#
# image: a disk (raw) or a .iso (32 bit). kernel.bin: from the same image
# (mcopy -i boot.img ::/KERNEL.BIN, debugfs dump /boot/kernel.bin). Several
# images take turns, so that they see the same load on the host.
# Exit 0 when no boot was damaged. A rare fault wants time: from the CD give
# it 300 s or more.
# =============================================================================
import itertools
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time

arg = sys.argv[1:]
sec = float(arg.pop(0)) if arg and "=" not in arg[0] else 60
par = int(arg.pop(0)) if arg and "=" not in arg[0] else 2
if not arg:
    sys.exit("usage: prova_caricatore.py [SECONDS [PARALLEL]] name=image:kernel.bin[:kvm] ...")
prove = []
for a in arg:
    nome, resto = a.split("=", 1)
    p = resto.split(":")
    prove.append((nome, p[0], open(p[1], "rb").read(), "kvm" in p[2:]))
D = tempfile.mkdtemp(prefix="caricatore-")
fine = time.time() + sec
conti = {p[0]: [0, 0, 0] for p in prove}
righe = []
lk = threading.Lock()
giro = itertools.cycle(prove)


def avvia(w, prova):
    nome, img, kernel, kvm = prova
    ser, mon, ram = ("%s/%d.%s" % (D, w, e) for e in ("ser", "mon", "ram"))
    for f in (ser, mon, ram):
        if os.path.exists(f):
            os.unlink(f)
    n = min(len(kernel) & ~0xFFF, 0x90000)
    cd = img.endswith(".iso")
    c = ["qemu-system-i386", "-m", "64M", "-boot", "d" if cd else "c", "-display", "none",
         "-serial", "file:" + ser, "-monitor", "unix:%s,server,nowait" % mon, "-no-reboot", "-nic", "none"]
    c += ["-cdrom", img] if cd else ["-drive", "file=%s,format=raw,if=ide,snapshot=on" % img]
    if kvm:
        c.append("-enable-kvm")
    q = subprocess.Popen(c, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    r = b""
    t0 = time.time()
    while time.time() - t0 < 30:
        time.sleep(0.05)
        try:
            s = open(ser, "rb").read()
        except OSError:
            continue
        if b"PASSO 6" in s or b"PANIC" in s:
            with socket.socket(socket.AF_UNIX) as m:
                m.connect(mon)
                m.sendall(b'stop\npmemsave 0x100000 %d "%s"\n' % (n, ram.encode()))
                for _ in range(100):
                    time.sleep(0.05)
                    if os.path.exists(ram) and os.path.getsize(ram) == n:
                        break
                time.sleep(0.1)
                if os.path.exists(ram):
                    r = open(ram, "rb").read()
            break
    q.kill()
    q.wait()
    if len(r) != n:
        esito = 2
    else:
        g = [i for i in range(n // 512) if r[i * 512:i * 512 + 512] != kernel[i * 512:i * 512 + 512]]
        esito = 1 if g else 0
        if g:
            # the signature of the old fault: the first damaged sector + 128
            o = g[0] * 512
            tipo = "shifted by 128" if r[o + 128:o + 512] == kernel[o:o + 384] else "something else"
            with lk:
                righe.append("%s: %d sectors from %d, %s" % (nome, len(g), g[0], tipo))
    with lk:
        conti[nome][esito] += 1


def lavora(w):
    while time.time() < fine:
        with lk:
            p = next(giro)
        avvia(w, p)


fili = [threading.Thread(target=lavora, args=(w,)) for w in range(par)]
for f in fili:
    f.start()
for f in fili:
    f.join()
shutil.rmtree(D, ignore_errors=True)
for r in righe:
    print("  " + r)
guasti = 0
for nome, (a, b, c) in conti.items():
    print("%s: %d boots, %d damaged%s" % (nome, a + b, b, ", %d never got to the kernel" % c if c else ""))
    guasti += b + (0 if a else 1)
sys.exit(1 if guasti else 0)
