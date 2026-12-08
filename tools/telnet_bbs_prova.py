#!/usr/bin/env python3
# =============================================================================
# tools/telnet_bbs_prova.py - the other end for /bin/telnet 0.002 (voce 167)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     python3 tools/telnet_bbs_prova.py CARTELLA
#
# NOT a server to keep running: four fake services on localhost for the time
# of tools/prova_telnet_client.sh, which reads CARTELLA/risultati.txt.
#
#   24231  a BBS: CP437 box art, iCE colours, ESC[255;255H ESC[6n (the size
#         check of Synchronet and Mystic), ESC[c, three TTYPE rounds, NAWS,
#         a name read with CR NUL, the AYT from the client's menu
#   24232  a Unix server in UTF-8: "Caffe'" with an e-grave, box lines in
#         UTF-8 and in DEC graphics (ESC(0), TTYPE once; it closes itself
#   24233  no telnet at all (a MUD, a mail server): an echo of lines; the
#         client must not send IACs of its own, and must double a 255
#   24992  TLS (self-signed: CARTELLA/cert.pem): "TLS OK", resumption noted
#   24234  ZMODEM with BINARY both ways: lrzsz's real sz (CARTELLA/sz, see
#          tools/prova_telnet_client.sh) sends CARTELLA/zm/* through a
#          telnet layer - IAC doubled out, commands taken out of what comes in
#   24235  the same without BINARY: NVT, CR goes as CR NUL as a telnetd does
#   24236  slow (20 KB/s), a big file: the client stops it with Ctrl+X
#   24237  upload, BINARY: lrzsz's real rz (CARTELLA/rz) receives into
#          CARTELLA/su-ZUB; the client asks which files
#   24238  upload without BINARY (NVT): the client has them from -invia
#   24239  a Unix shell: "rz" on a line starts rz, as the menu's "invia"
#          sends it (and as sz does)
#   24240  XMODEM-1K to the client (sx -k), BINARY: the menu's "xscarica"
#   24241  YMODEM batch to the client (sb), NVT
#   24242  YMODEM-G to the client (sb answers 'G'), BINARY
#   24243  XMODEM from the client (rx -c, CRC), BINARY: "xinvia 1k"
#   24244  YMODEM from the client (rb), NVT: a CR NUL from the client is a CR,
#          as a telnetd takes it
# =============================================================================
import os, socket, ssl, subprocess, sys, threading, time

IAC, DONT, DO, WONT, WILL, SB, SE, AYT = 255, 254, 253, 252, 251, 250, 240, 246
ECHO, SGA, TTYPE, NAWS, BINARY = 1, 3, 24, 31, 0

CART = sys.argv[1]
RIS = os.path.join(CART, "risultati.txt")
LOCK = threading.Lock()


def nota(riga):
    with LOCK:
        with open(RIS, "a") as f:
            f.write(riga + "\n")
    print(riga, flush=True)


class Telnet:
    """Reads the client: data apart, commands and subnegotiations noted."""

    def __init__(self, s):
        self.s = s
        self.dati = b""
        self.cmd = []          # (verb, option)
        self.sb = []           # bytes of each SB
        self.ayt = 0
        self.stato = 0
        self.buf = b""
        self.nvt = False       # CR NUL in is CR (not BINARY)
        self.cr = False

    def leggi(self, t=0.5):
        self.s.settimeout(t)
        try:
            d = self.s.recv(4096)
        except (socket.timeout, ssl.SSLError):
            return True
        except OSError:
            return False
        if not d:
            return False
        for c in d:
            if self.stato == 0:
                if c == IAC:
                    self.stato = 1
                elif self.nvt and self.cr and c == 0:
                    self.cr = False
                else:
                    self.dati += bytes([c])
                    self.cr = c == 13
            elif self.stato == 1:
                if c == IAC:
                    self.dati += b"\xff"
                    self.stato = 0
                elif c in (WILL, WONT, DO, DONT):
                    self.verbo = c
                    self.stato = 2
                elif c == SB:
                    self.buf = b""
                    self.stato = 3
                else:
                    if c == AYT:
                        self.ayt += 1
                    self.cmd.append((c, None))
                    self.stato = 0
            elif self.stato == 2:
                self.cmd.append((self.verbo, c))
                self.stato = 0
            elif self.stato == 3:
                if c == IAC:
                    self.stato = 4
                else:
                    self.buf += bytes([c])
            elif self.stato == 4:
                if c == SE:
                    self.sb.append(self.buf)
                    self.stato = 0
                else:
                    self.buf += bytes([c])
                    self.stato = 3
        return True

    def aspetta(self, cond, t=10.0):
        fine = time.time() + t
        while time.time() < fine:
            if cond():
                return True
            if not self.leggi(0.3):
                return cond()
        return cond()

    def manda(self, b):
        self.s.sendall(b)


def tipi(t):
    return [x[2:].decode("ascii", "replace") for x in t.sb if x[:2] == bytes([TTYPE, 0])]


def bbs(c):
    t = Telnet(c)
    t.manda(bytes([IAC, WILL, ECHO, IAC, WILL, SGA, IAC, DO, TTYPE, IAC, DO, NAWS]))
    t.aspetta(lambda: (WILL, TTYPE) in t.cmd and any(x[:1] == bytes([NAWS]) for x in t.sb), 8)
    nota("BBS RISPOSTE %s" % " ".join("%d/%s" % x for x in t.cmd))
    naws = [x for x in t.sb if x[:1] == bytes([NAWS])]
    if naws:
        b = naws[-1]
        nota("BBS NAWS %dx%d" % (b[1] * 256 + b[2], b[3] * 256 + b[4]))
    for _ in range(4):
        n = len(tipi(t))
        t.manda(bytes([IAC, SB, TTYPE, 1, IAC, SE]))
        t.aspetta(lambda: len(tipi(t)) > n, 5)
    nota("BBS TTYPE %s" % ",".join(tipi(t)))
    t.dati = b""
    t.manda(b"\x1b[255;255H\x1b[6n")
    t.aspetta(lambda: b"R" in t.dati, 5)
    nota("BBS DSR %r" % t.dati)
    t.dati = b""
    t.manda(b"\x1b[c")
    t.aspetta(lambda: b"c" in t.dati, 5)
    nota("BBS DA %r" % t.dati)
    t.dati = b""
    # the art: a double box, a light blue ground (iCE), a 255 doubled
    t.manda(b"\x1b[2J\x1b[1;37;5;44m\xc9\xcd\xcd\xbb\x1b[0m BBS PRONTA \xff\xff\x01\r\nNome: ")
    t.aspetta(lambda: b"\r" in t.dati and len(t.dati) > t.dati.index(b"\r") + 1, 30)
    nota("BBS NOME %r" % t.dati)
    t.manda(b"\r\nCiao! Ctrl+] per il menu.\r\n")
    t.aspetta(lambda: t.ayt > 0, 40)
    nota("BBS AYT %d" % t.ayt)
    t.manda(b"\r\n[si', ci sono]\r\n")
    t.aspetta(lambda: False, 30)       # until the client closes
    nota("BBS FINE")


def unix(c):
    t = Telnet(c)
    t.manda(bytes([IAC, WILL, ECHO, IAC, WILL, SGA, IAC, DO, TTYPE, IAC, DO, NAWS]))
    t.aspetta(lambda: (WILL, TTYPE) in t.cmd, 8)
    t.manda(bytes([IAC, SB, TTYPE, 1, IAC, SE]))
    t.aspetta(lambda: len(tipi(t)) > 0, 5)
    nota("UNIX TTYPE %s" % ",".join(tipi(t)))
    t.manda("Caffè ── ".encode() + b"\x1b(0lqk\x1b(B UNIX PRONTO\r\n$ ")
    t.dati = b""
    t.aspetta(lambda: b"\r" in t.dati, 30)
    nota("UNIX RIGA %r" % t.dati)
    t.manda(b"\r\nchiudo io\r\n")
    time.sleep(1)
    nota("UNIX FINE")


def eco(c):
    t = Telnet(c)
    t.aspetta(lambda: b"\n" in t.dati, 20)
    nota("ECO COMANDI %s" % (" ".join("%d/%s" % x for x in t.cmd) or "nessuno"))
    righe = 0
    while True:
        while b"\n" in t.dati:
            r, _, t.dati = t.dati.partition(b"\n")
            nota("ECO RIGA %r" % (r + b"\n"))
            t.manda(b"ECO: " + r.rstrip(b"\r").replace(b"\xff", b"\xff\xff") + b"\r\n")
            righe += 1
        if not t.leggi(5):
            break
    nota("ECO FINE %d" % righe)


def cifrato(c, ctx):
    try:
        s = ctx.wrap_socket(c, server_side=True)
    except Exception as e:
        nota("TLS STRETTA FALLITA %s" % e)
        return
    nota("TLS VERSIONE %s %s RIPRESA %s" % (s.version(), s.cipher()[0], s.session_reused))
    t = Telnet(s)
    t.manda(bytes([IAC, WILL, ECHO, IAC, WILL, SGA]) + b"TLS OK\r\n")
    t.aspetta(lambda: False, 2)
    try:
        s.unwrap()
    except Exception:
        pass
    s.close()
    nota("TLS FINE")


def zmodem(c, binario, lento=False, file=None):
    t = Telnet(c)
    if binario:
        t.manda(bytes([IAC, WILL, ECHO, IAC, WILL, SGA, IAC, WILL, BINARY, IAC, DO, BINARY]))
        t.aspetta(lambda: (DO, BINARY) in t.cmd and (WILL, BINARY) in t.cmd, 8)
    else:
        t.manda(bytes([IAC, WILL, ECHO, IAC, WILL, SGA]))
        t.aspetta(lambda: (DO, ECHO) in t.cmd, 8)
    nome = "ZMB" if binario else "ZMN"
    if lento:
        nome = "ZML"
    nota("%s RISPOSTE %s" % (nome, " ".join("%d/%s" % x for x in t.cmd)))
    t.manda(b"\r\nScarico i file...\r\n")
    zm = os.path.join(CART, "zm")
    elenco = file or sorted(os.path.join(zm, f) for f in os.listdir(zm) if not f.startswith("big"))
    sz = subprocess.Popen([os.path.join(CART, "sz"), "-b"] + elenco, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    # client -> sz: the telnet layer takes its commands away
    def dentro():
        while True:
            if not t.leggi(0.5):
                break
            if t.dati:
                d, t.dati = t.dati, b""
                try:
                    sz.stdin.write(d); sz.stdin.flush()
                except Exception:
                    break
        try:
            sz.stdin.close()
        except Exception:
            pass
    threading.Thread(target=dentro, daemon=True).start()
    fuori = 0
    while True:
        d = os.read(sz.stdout.fileno(), 4096 if not lento else 1024)
        if not d:
            break
        d = d.replace(b"\xff", b"\xff\xff")
        if not binario:
            d = d.replace(b"\r", b"\r\x00")       # NVT: a bare CR is CR NUL
        try:
            c.sendall(d)
        except OSError:
            break
        fuori += len(d)
        if lento:
            time.sleep(0.05)
    sz.wait()
    nota("%s SZ ESCE %d BYTE %d" % (nome, sz.returncode, fuori))
    try:
        c.sendall(b"\r\nFATTO %s\r\n" % nome.encode())
        time.sleep(2)
    except OSError:
        pass


def su(c, binario, nome, shell=False):
    t = Telnet(c)
    if binario:
        t.manda(bytes([IAC, WILL, ECHO, IAC, WILL, SGA, IAC, WILL, BINARY, IAC, DO, BINARY]))
        t.aspetta(lambda: (DO, BINARY) in t.cmd and (WILL, BINARY) in t.cmd, 8)
    else:
        t.manda(bytes([IAC, WILL, ECHO, IAC, WILL, SGA]))
        t.aspetta(lambda: (DO, ECHO) in t.cmd, 8)
    nota("%s RISPOSTE %s" % (nome, " ".join("%d/%s" % x for x in t.cmd)))
    resto = b""
    if shell:
        t.dati = b""
        t.manda(b"\r\n$ ")
        t.aspetta(lambda: b"rz\r" in t.dati, 60)
        k = t.dati.find(b"rz\r")
        nota("%s RIGA %r" % (nome, t.dati[:k + 3]))
        if k < 0:
            return
        resto = t.dati[k + 3:]
        t.dati = b""
    else:
        t.manda(b"\r\nCarica i file...\r\n")
    dove = os.path.join(CART, "su-" + nome)
    os.makedirs(dove, exist_ok=True)
    rz = subprocess.Popen([os.path.join(CART, "rz"), "-b"], cwd=dove, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    if resto:
        rz.stdin.write(resto); rz.stdin.flush()

    def dentro():
        while True:
            if not t.leggi(0.5):
                break
            if t.dati:
                d, t.dati = t.dati, b""
                try:
                    rz.stdin.write(d); rz.stdin.flush()
                except Exception:
                    break
        try:
            rz.stdin.close()
        except Exception:
            pass
    threading.Thread(target=dentro, daemon=True).start()
    while True:
        d = os.read(rz.stdout.fileno(), 4096)
        if not d:
            break
        d = d.replace(b"\xff", b"\xff\xff")
        if not binario:
            d = d.replace(b"\r", b"\r\x00")
        try:
            c.sendall(d)
        except OSError:
            break
    rz.wait()
    nota("%s RZ ESCE %d" % (nome, rz.returncode))
    try:
        c.sendall(b"\r\nFATTO %s\r\n" % nome.encode())
        time.sleep(2)
    except OSError:
        pass


def ponte(c, binario, nome, argv, cwd=None):
    """An lrzsz program on the line: the BBS's side of XMODEM and YMODEM."""
    t = Telnet(c)
    if binario:
        t.manda(bytes([IAC, WILL, ECHO, IAC, WILL, SGA, IAC, WILL, BINARY, IAC, DO, BINARY]))
        t.aspetta(lambda: (DO, BINARY) in t.cmd and (WILL, BINARY) in t.cmd, 8)
    else:
        t.nvt = True
        t.manda(bytes([IAC, WILL, ECHO, IAC, WILL, SGA]))
        t.aspetta(lambda: (DO, ECHO) in t.cmd, 8)
    nota("%s RISPOSTE %s" % (nome, " ".join("%d/%s" % x for x in t.cmd)))
    t.manda(b"\r\nComincia il trasferimento %s\r\n" % nome.encode())
    t.dati = b""
    if cwd:
        os.makedirs(cwd, exist_ok=True)
    pr = subprocess.Popen([os.path.join(CART, argv[0])] + argv[1:], cwd=cwd, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)

    def dentro():
        while True:
            if not t.leggi(0.5):
                break
            if t.dati:
                d, t.dati = t.dati, b""
                try:
                    pr.stdin.write(d); pr.stdin.flush()
                except Exception:
                    break
        try:
            pr.stdin.close()
        except Exception:
            pass
    threading.Thread(target=dentro, daemon=True).start()
    while True:
        d = os.read(pr.stdout.fileno(), 4096)
        if not d:
            break
        d = d.replace(b"\xff", b"\xff\xff")
        if not binario:
            d = d.replace(b"\r", b"\r\x00")
        try:
            c.sendall(d)
        except OSError:
            break
    pr.wait()
    nota("%s ESCE %d" % (nome, pr.returncode))
    try:
        time.sleep(1)
        c.sendall(b"\r\nFATTO %s\r\n" % nome.encode())
        time.sleep(2)
    except OSError:
        pass


def servi(porta, fun, ctx=None):
    l = socket.socket()
    l.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        l.bind(("0.0.0.0", porta))
    except OSError as e:
        nota("PORTA %d OCCUPATA %s" % (porta, e))
        os._exit(1)
    l.listen(4)
    while True:
        c, a = l.accept()
        nota("CONNESSO %d da %s" % (porta, a[0]))
        args = (c, ctx) if ctx else (c,)
        threading.Thread(target=lambda: (fun(*args), c.close()), daemon=True).start()


ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.load_cert_chain(os.path.join(CART, "cert.pem"), os.path.join(CART, "chiave.pem"))
for p in list(range(24231, 24245)) + [24992]:   # all free, or nothing at all
    try:
        z = socket.socket(); z.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); z.bind(("0.0.0.0", p)); z.close()
    except OSError as e:
        nota("PORTA %d OCCUPATA %s" % (p, e))
        sys.exit(1)
BIG = [os.path.join(CART, "zm", "big.bin")]
for p, f, x in ((24231, bbs, None), (24232, unix, None), (24233, eco, None), (24992, cifrato, ctx),
                (24234, lambda c: zmodem(c, True), None), (24235, lambda c: zmodem(c, False), None),
                (24236, lambda c: zmodem(c, True, True, BIG), None),
                (24237, lambda c: su(c, True, "ZUB"), None), (24238, lambda c: su(c, False, "ZUN"), None),
                (24239, lambda c: su(c, True, "ZUS", True), None),
                (24240, lambda c: ponte(c, True, "XDB", ["sx", "-k", os.path.join(CART, "zm", "nasty.bin")]), None),
                (24241, lambda c: ponte(c, False, "YDN", ["sb"] + [os.path.join(CART, "zm", f) for f in ("grande.bin", "nasty.bin", "testo.txt")]), None),
                (24242, lambda c: ponte(c, True, "YGB", ["sb", os.path.join(CART, "zm", "grande.bin"), os.path.join(CART, "zm", "testo.txt")]), None),
                (24243, lambda c: ponte(c, True, "XUB", ["rx", "-c", "x.bin"], os.path.join(CART, "su-XUB")), None),
                (24244, lambda c: ponte(c, False, "YUN", ["rb"], os.path.join(CART, "su-YUN")), None)):
    threading.Thread(target=servi, args=(p, f, x), daemon=True).start()
nota("PRONTO")
while True:
    time.sleep(60)
