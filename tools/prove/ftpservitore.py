#!/usr/bin/env python3
# tools/prove/ftpservitore.py PORT FOLDER LOG - a small passive FTP server
# for a client inside QEMU (voce 189, FileZilla): the guest reaches the host
# as 10.0.2.2, so PASV answers with that address. One user, "prova" with
# password "prova", FOLDER as its root, read only plus STOR. Every command
# received goes to LOG as "C <command>" (PASS as "C PASS ***"), every reply
# as "R <code>", so the test sees what the client did. Ends on SIGTERM.
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
import os
import socket
import socketserver
import sys
import threading
import time

PORTA, RADICE, LOG = int(sys.argv[1]), os.path.realpath(sys.argv[2]), sys.argv[3]
VISTO_DA_DENTRO = "10,0,2,2"
blocco = threading.Lock()


def scrivi_log(riga):
    with blocco, open(LOG, "a") as f:
        f.write(riga + "\n")


def elenco_mlsd(p):
    righe = []
    for n in sorted(os.listdir(p)):
        st = os.stat(os.path.join(p, n))
        tipo = "dir" if os.path.isdir(os.path.join(p, n)) else "file"
        quando = time.strftime("%Y%m%d%H%M%S", time.gmtime(st.st_mtime))
        righe.append("type=%s;size=%d;modify=%s;perm=r; %s" % (tipo, st.st_size, quando, n))
    return righe


def elenco_list(p):
    righe = []
    for n in sorted(os.listdir(p)):
        st = os.stat(os.path.join(p, n))
        d = os.path.isdir(os.path.join(p, n))
        quando = time.strftime("%b %d %H:%M", time.localtime(st.st_mtime))
        righe.append("%s 1 prova prova %12d %s %s" % ("drwxr-xr-x" if d else "-rw-r--r--", st.st_size, quando, n))
    return righe


class Sessione(socketserver.StreamRequestHandler):
    def risposta(self, codice, testo):
        self.wfile.write(("%d %s\r\n" % (codice, testo)).encode())
        scrivi_log("R %d %s" % (codice, testo))

    def percorso(self, arg):
        q = os.path.normpath(os.path.join(self.cwd, arg or "."))
        if not q.startswith("/"):
            q = "/" + q
        return q, os.path.join(RADICE, q.lstrip("/"))

    def dati(self):
        if not self.ascolto:
            return None
        self.ascolto.settimeout(20)
        try:
            c, _ = self.ascolto.accept()
        except OSError:
            c = None
        self.ascolto.close()
        self.ascolto = None
        return c

    def handle(self):
        self.cwd, self.utente, self.dentro, self.ascolto = "/", "", False, None
        self.risposta(220, "ftpservitore pronto")
        while True:
            riga = self.rfile.readline()
            if not riga:
                break
            riga = riga.decode("utf-8", "replace").rstrip("\r\n")
            cmd, _, arg = riga.partition(" ")
            cmd = cmd.upper()
            scrivi_log("C " + ("PASS ***" if cmd == "PASS" else riga))
            if cmd == "USER":
                self.utente = arg
                self.risposta(331, "la password")
            elif cmd == "PASS":
                self.dentro = self.utente == "prova" and arg == "prova"
                self.risposta(230 if self.dentro else 530, "dentro" if self.dentro else "no")
            elif cmd in ("AUTH",):
                self.risposta(502, "niente TLS qui")
            elif not self.dentro and cmd not in ("QUIT", "FEAT", "SYST", "OPTS", "CLNT"):
                self.risposta(530, "prima il login")
            elif cmd == "SYST":
                self.risposta(215, "UNIX Type: L8")
            elif cmd == "FEAT":
                self.wfile.write(b"211-Features:\r\n MLSD\r\n UTF8\r\n EPSV\r\n SIZE\r\n211 End\r\n")
                scrivi_log("R 211 FEAT")
            elif cmd in ("OPTS", "CLNT", "NOOP", "TYPE", "MODE", "STRU"):
                self.risposta(200, "va bene")
            elif cmd in ("PWD", "XPWD"):
                self.risposta(257, '"%s" e\' la cartella' % self.cwd)
            elif cmd in ("CWD", "CDUP"):
                v, r = self.percorso(".." if cmd == "CDUP" else arg)
                if os.path.isdir(r):
                    self.cwd = v
                    self.risposta(250, "ora in " + v)
                else:
                    self.risposta(550, "non c'e'")
            elif cmd in ("PASV", "EPSV"):
                if self.ascolto:
                    self.ascolto.close()
                self.ascolto = socket.socket()
                self.ascolto.bind(("0.0.0.0", 0))
                self.ascolto.listen(1)
                p = self.ascolto.getsockname()[1]
                if cmd == "PASV":
                    self.risposta(227, "Entering Passive Mode (%s,%d,%d)" % (VISTO_DA_DENTRO, p >> 8, p & 255))
                else:
                    self.risposta(229, "Entering Extended Passive Mode (|||%d|)" % p)
            elif cmd in ("MLSD", "LIST", "NLST"):
                _, r = self.percorso(arg if arg and not arg.startswith("-") else ".")
                if not os.path.isdir(r):
                    self.risposta(550, "non c'e'")
                    continue
                self.risposta(150, "ecco")
                c = self.dati()
                if not c:
                    self.risposta(425, "nessuna connessione dati")
                    continue
                righe = elenco_mlsd(r) if cmd == "MLSD" else (sorted(os.listdir(r)) if cmd == "NLST" else elenco_list(r))
                c.sendall(("".join(x + "\r\n" for x in righe)).encode())
                c.close()
                self.risposta(226, "fatto (%d)" % len(righe))
            elif cmd == "SIZE":
                _, r = self.percorso(arg)
                if os.path.isfile(r):
                    self.risposta(213, str(os.path.getsize(r)))
                else:
                    self.risposta(550, "non c'e'")
            elif cmd == "RETR":
                _, r = self.percorso(arg)
                if not os.path.isfile(r):
                    self.risposta(550, "non c'e'")
                    continue
                self.risposta(150, "ecco")
                c = self.dati()
                if not c:
                    self.risposta(425, "nessuna connessione dati")
                    continue
                with open(r, "rb") as f:
                    c.sendall(f.read())
                c.close()
                self.risposta(226, "fatto")
            elif cmd == "STOR":
                _, r = self.percorso(arg)
                self.risposta(150, "manda")
                c = self.dati()
                if not c:
                    self.risposta(425, "nessuna connessione dati")
                    continue
                with open(r, "wb") as f:
                    while True:
                        b = c.recv(65536)
                        if not b:
                            break
                        f.write(b)
                c.close()
                self.risposta(226, "ricevuto %d" % os.path.getsize(r))
            elif cmd == "QUIT":
                self.risposta(221, "ciao")
                break
            else:
                self.risposta(502, "non lo so fare")


class Servitore(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True


open(LOG, "w").close()
Servitore(("0.0.0.0", PORTA), Sessione).serve_forever()
