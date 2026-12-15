#!/usr/bin/env python3
# =============================================================================
# tools/irc_prova.py CARTELLA - a small scripted IRC server for
# tools/prova_irc.sh (exirc, voce 166). Not a real server: one network, one
# channel, one bot that answers the test's lines.
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#   26667  plain
#   26697  TLS (self-signed: CARTELLA/cert.pem, chiave.pem)
#
# What it does, so the test can read it back from CARTELLA/server.log
# ("C> " every line the client sent, "S> " every line sent, "# " notes):
#   CAP LS 302 offers server-time multi-prefix away-notify account-notify
#   sasl; CAP REQ is acknowledged; SASL PLAIN with utente/segreto -> 903
#   (anything else 904); 001-005 and the MOTD after CAP END, NICK and USER
#   JOIN #prova: topic with colours, names "@bot +voce", a coloured line
#   "ciao a tutti" -> bot answers "NICK: benvenuto!" and offers dcc.bin
#                     (DCC SEND from 10.0.2.2, the file CARTELLA/dcc.bin;
#                     "# DCC OK n" when the client acknowledged all n bytes)
#   "fra poco"     -> 90 s later bot says "NICK: sei dietro?" (the taskbar's
#                     blinking is photographed meanwhile)
#   PING, MODE, WHOIS, PART, QUIT answered; every message from the bot with
#   an @time= tag when server-time was acknowledged
# =============================================================================
import base64, os, socket, ssl, sys, threading, time

CART = sys.argv[1]
LOG = open(os.path.join(CART, "server.log"), "a", buffering=1, encoding="utf-8", errors="replace")
BLOCCO = threading.Lock()


def nota(t):
    with BLOCCO:
        LOG.write(t + "\n")


class Cliente:
    def __init__(self, c, tls):
        self.c, self.tls = c, tls
        self.nick = self.user = None
        self.cap = set()
        self.cap_in_corso = False
        self.registrato = False
        self.sasl = None
        self.vivo = True
        self.scrivi_blocco = threading.Lock()

    def manda(self, riga, ora=True):
        if ora and "server-time" in self.cap and not riga.startswith("@"):
            t = time.gmtime()
            riga = "@time=%s.%03dZ %s" % (time.strftime("%Y-%m-%dT%H:%M:%S", t), int(time.time() * 1000) % 1000, riga)
        nota("S> " + riga)
        try:
            with self.scrivi_blocco:
                self.c.sendall(riga.encode("utf-8") + b"\r\n")
        except OSError:
            self.vivo = False

    def num(self, n, testo):
        self.manda(":prova.irc %s %s %s" % (n, self.nick or "*", testo))

    def benvenuto(self):
        if self.registrato or self.cap_in_corso or not self.nick or not self.user:
            return
        self.registrato = True
        self.num("001", ":Benvenuto su ProvaNet %s" % self.nick)
        self.num("002", ":Il tuo server e' prova.irc")
        self.num("004", "prova.irc prova-1.0 iow ovntmikl")
        self.num("005", "PREFIX=(ov)@+ CHANTYPES=# NETWORK=ProvaNet CHANMODES=b,k,l,imnpst NICKLEN=30 :sono supportati")
        self.num("375", ":- prova.irc Messaggio del giorno -")
        self.num("372", ":- Server di prova di exirc")
        self.num("376", ":Fine del MOTD")

    def bot(self, dove, testo):
        self.manda(":bot!bot@prova.irc PRIVMSG %s :%s" % (dove, testo))

    def dcc(self):
        dati = open(os.path.join(CART, "dcc.bin"), "rb").read()
        s = socket.socket()
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind(("0.0.0.0", 0))
        s.listen(1)
        s.settimeout(60)
        porta = s.getsockname()[1]
        self.bot(self.nick, "\x01DCC SEND dcc.bin %d %d %d\x01" % (0x0A000202, porta, len(dati)))
        nota("# DCC offerto sulla porta %d, %d byte" % (porta, len(dati)))

        def servi():
            try:
                c, _ = s.accept()
            except OSError:
                nota("# DCC nessuno si e' collegato")
                return
            c.settimeout(60)
            c.sendall(dati)
            visto = 0
            buf = b""
            try:
                while visto < len(dati):
                    b = c.recv(64)
                    if not b:
                        break
                    buf += b
                    while len(buf) >= 4:
                        visto = int.from_bytes(buf[:4], "big")
                        buf = buf[4:]
            except OSError:
                pass
            nota("# DCC OK %d" % visto if visto == len(dati) else "# DCC NO %d di %d" % (visto, len(dati)))
            c.close()
            s.close()
        threading.Thread(target=servi, daemon=True).start()

    def riga(self, r):
        nota("C> " + r)
        if r.startswith("@"):
            r = r.split(" ", 1)[1] if " " in r else ""
        parti = r.split(" :", 1)
        a = parti[0].split()
        coda = parti[1] if len(parti) > 1 else None
        if not a:
            return
        cmd = a[0].upper()
        if cmd == "CAP":
            sotto = a[1].upper() if len(a) > 1 else ""
            if sotto == "LS":
                self.cap_in_corso = True
                self.manda(":prova.irc CAP * LS :server-time multi-prefix away-notify account-notify sasl=PLAIN", False)
            elif sotto == "REQ":
                chiesti = (coda or " ".join(a[2:])).split()
                self.cap.update(chiesti)
                self.manda(":prova.irc CAP * ACK :%s" % " ".join(chiesti), False)
            elif sotto == "END":
                self.cap_in_corso = False
                self.benvenuto()
        elif cmd == "AUTHENTICATE":
            if a[1:] == ["PLAIN"]:
                self.manda("AUTHENTICATE +", False)
            else:
                try:
                    p = base64.b64decode(a[1]).split(b"\0")
                except Exception:
                    p = []
                if len(p) == 3 and p[1] == b"utente" and p[2] == b"segreto":
                    nota("# SASL OK")
                    self.manda(":prova.irc 900 %s %s!u@h utente :Sei entrato come utente" % (self.nick, self.nick), False)
                    self.manda(":prova.irc 903 %s :SASL riuscito" % self.nick, False)
                else:
                    nota("# SASL NO %r" % p)
                    self.manda(":prova.irc 904 %s :SASL fallito" % self.nick, False)
        elif cmd == "NICK":
            nuovo = a[1] if len(a) > 1 else coda
            if self.registrato:
                self.manda(":%s!u@h NICK :%s" % (self.nick, nuovo))
            self.nick = nuovo
            self.benvenuto()
        elif cmd == "USER":
            self.user = a[1]
            self.benvenuto()
        elif cmd == "PING":
            self.manda(":prova.irc PONG prova.irc :%s" % (coda or (a[1] if len(a) > 1 else "")), False)
        elif cmd == "JOIN":
            for ch in a[1].split(","):
                self.manda(":%s!u@10.0.2.15 JOIN %s" % (self.nick, ch))
                self.num("332", "%s :\x02Benvenuti\x02 nel canale di \x0304prova\x03 di exirc" % ch)
                self.num("333", "%s bot %d" % (ch, int(time.time()) - 3600))
                self.num("353", "= %s :%s @bot +voce" % (ch, self.nick))
                self.num("366", "%s :Fine dei nomi" % ch)
                self.bot(ch, "\x0303ciao\x03, sono \x02bot\x02 e questo e' un \x1fcanale\x1f di prova")
                # another user talking without naming us, as most lines of a
                # real channel (14/12, the user: "non ricevo i messaggi degli
                # altri utenti"); the second with Libera's tags
                def parla(ch=ch):
                    time.sleep(8)
                    self.manda(":anna!~anna@utente.prova PRIVMSG %s :qualcuno ha provato la versione nuova?" % ch)
                    time.sleep(2)
                    self.manda("@account=anna;msgid=AbC123xYz :anna!~anna@utente.prova PRIVMSG %s :io si', funziona bene" % ch)
                threading.Thread(target=parla, daemon=True).start()
        elif cmd == "MODE":
            if len(a) == 2 and a[1].startswith("#"):
                self.num("324", "%s +nt" % a[1])
                self.num("329", "%s %d" % (a[1], int(time.time()) - 7200))
            elif len(a) > 2 and a[1].startswith("#"):
                self.manda(":%s!u@h MODE %s" % (self.nick, " ".join(a[1:])))
        elif cmd == "WHOIS":
            n = a[-1]
            self.num("311", "%s %s prova.irc * :Un utente di prova" % (n, n))
            self.num("318", "%s :Fine del WHOIS" % n)
        elif cmd == "PRIVMSG" and len(a) > 1:
            dove, t = a[1], coda or ""
            if t == "ciao a tutti":
                self.bot(dove, "%s: benvenuto!" % self.nick)
                self.dcc()
            elif t == "fra poco":
                def dopo():
                    time.sleep(90)
                    self.bot(dove, "%s: sei dietro?" % self.nick)
                threading.Thread(target=dopo, daemon=True).start()
        elif cmd == "PART":
            self.manda(":%s!u@h PART %s :%s" % (self.nick, a[1], coda or ""))
        elif cmd == "QUIT":
            nota("# QUIT %s" % (coda or ""))
            self.manda("ERROR :Closing link (%s)" % (coda or ""), False)
            self.vivo = False

    def giro(self):
        nota("# collegato %s" % ("TLS" if self.tls else "in chiaro"))
        buf = b""
        while self.vivo:
            try:
                b = self.c.recv(4096)
            except (OSError, ssl.SSLError) as e:
                nota("# errore %s" % e)
                break
            if not b:
                break
            buf += b
            while b"\n" in buf:
                l, buf = buf.split(b"\n", 1)
                self.riga(l.rstrip(b"\r").decode("utf-8", "replace"))
        nota("# scollegato")
        try:
            self.c.close()
        except OSError:
            pass


def ascolta(porta, ctx):
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("0.0.0.0", porta))
    s.listen(5)
    while True:
        c, _ = s.accept()
        if ctx:
            try:
                c = ctx.wrap_socket(c, server_side=True)
            except (OSError, ssl.SSLError) as e:
                nota("# TLS rifiutato: %s" % e)     # the first time: the client did not trust us yet
                c.close()
                continue
        threading.Thread(target=Cliente(c, ctx is not None).giro, daemon=True).start()


ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.load_cert_chain(os.path.join(CART, "cert.pem"), os.path.join(CART, "chiave.pem"))
threading.Thread(target=ascolta, args=(26667, None), daemon=True).start()
threading.Thread(target=ascolta, args=(26697, ctx), daemon=True).start()
nota("# in ascolto")
while True:
    time.sleep(3600)
