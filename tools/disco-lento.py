#!/usr/bin/env python3
# =============================================================================
# tools/disco-lento.py IMAGE SOCKET MS - a disk that takes MS milliseconds for
# every request, for QEMU: -drive file=nbd+unix:///?socket=SOCKET,format=raw
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# ! NOT QEMU'S throttling.iops-total: that is a budget per second. A guest that
# wakes up 6 ms late finds the next requests already paid for and the average
# comes out right all the same - it hides the very delay we look for
# (23 December 2026, voce 194). NBD, old handshake, one client, one request at a
# time.
# =============================================================================
import os, socket, struct, sys, time

def leggi(c, n):
    b = b''
    while len(b) < n:
        p = c.recv(n - len(b))
        if not p: raise EOFError
        b += p
    return b

img, via, ms = sys.argv[1], sys.argv[2], float(sys.argv[3]) / 1000
fd = os.open(img, os.O_RDWR)
if os.path.exists(via): os.unlink(via)
s = socket.socket(socket.AF_UNIX); s.bind(via); s.listen(1)
c, _ = s.accept()
c.sendall(b'NBDMAGIC' + struct.pack('>QQI', 0x00420281861253, os.fstat(fd).st_size, 1 | 4) + bytes(124))
try:
    while True:
        magia, tipo, h, da, n = struct.unpack('>IIQQI', leggi(c, 28))
        assert magia == 0x25609513
        fine = time.monotonic() + ms
        tipo &= 0xffff
        dati = b''
        if tipo == 0:   dati = os.pread(fd, n, da)
        elif tipo == 1: os.pwrite(fd, leggi(c, n), da)
        elif tipo == 2: break
        r = fine - time.monotonic()
        if r > 0: time.sleep(r)
        c.sendall(struct.pack('>IIQ', 0x67446698, 0, h) + dati)
except EOFError:
    pass
