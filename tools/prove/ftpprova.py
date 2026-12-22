#!/usr/bin/env python3
# tools/prove/ftpprova.py PORT [USER PASSWORD] - vsftpd on EX-OS from Linux
# (voce 189), through QEMU's hostfwd 127.0.0.1:PORT -> 21 and the ten passive
# ports forwarded one to one. Plain FTP and FTPS (AUTH TLS):
# the greeting, a wrong password refused, the login, the user closed in
# the home, a listing, a download of the file the guest wrote, an upload, a
# directory, the same over TLS. Lines "FT OK what" / "FT NO what: why", last
# "FT FINE <errors>".
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
import ftplib
import io
import socket
import ssl
import sys
import time

PORTA = int(sys.argv[1])
UTENTE = sys.argv[2] if len(sys.argv) > 2 else "mario"
PASSWORD = sys.argv[3] if len(sys.argv) > 3 else "mario"
errori = 0


def esito(ok, cosa, perche=""):
    global errori
    if ok:
        print("FT OK", cosa, flush=True)
    else:
        errori += 1
        print("FT NO %s: %s" % (cosa, perche), flush=True)


class FtpTlsRiuso(ftplib.FTP_TLS):
    # ! THE DATA CHANNEL REUSES THE CONTROL CHANNEL'S TLS SESSION: vsftpd's
    # require_ssl_reuse=YES refuses it otherwise ("522 SSL connection failed:
    # session reuse required"), and ftplib does not pass the session by itself
    def ntransfercmd(self, cmd, rest=None):
        conn, size = ftplib.FTP.ntransfercmd(self, cmd, rest)
        if self._prot_p:
            conn = self.context.wrap_socket(conn, server_hostname=self.host,
                                            session=self.sock.session)
        return conn, size


def aspetta_porta(secondi):
    fine = time.time() + secondi
    while time.time() < fine:
        try:
            s = socket.create_connection(("127.0.0.1", PORTA), timeout=5)
            s.settimeout(10)
            r = s.recv(64)
            s.close()
            if r.startswith(b"220"):
                return r.decode(errors="replace").strip()
        except OSError:
            pass
        time.sleep(2)
    return None


def giro(f, nome, tls):
    pre = "TLS " if tls else ""
    try:
        f.login(UTENTE, PASSWORD + "sbagliata")
        esito(False, pre + "password sbagliata rifiutata", "entrato")
    except ftplib.error_perm as e:
        esito(str(e).startswith("530"), pre + "password sbagliata rifiutata", str(e))
    if tls:
        f.close()
        f = FtpTlsRiuso(context=f.context)
        f.connect("127.0.0.1", PORTA, timeout=30)
        f.auth()
    try:
        r = f.login(UTENTE, PASSWORD)
        esito(r.startswith("230"), pre + "login di " + UTENTE, r)
    except ftplib.all_errors as e:
        esito(False, pre + "login di " + UTENTE, str(e))
        return
    if tls:
        f.prot_p()
        c = f.sock.getpeercert(binary_form=True)
        esito(bool(c), "TLS: %s, certificato di %d byte" % (f.sock.version(), len(c or b"")))
    f.cwd("..")
    esito(f.pwd() == "/", pre + "chiuso nella sua cartella (cwd .. resta in /)", f.pwd())
    try:
        nomi = f.nlst()
        esito("da_exos.txt" in nomi, pre + "elenco: da_exos.txt c'e'", " ".join(nomi))
        righe = []
        f.retrlines("LIST", righe.append)
        esito(any("da_exos.txt" in r for r in righe), pre + "LIST", " | ".join(righe))
        b = io.BytesIO()
        f.retrbinary("RETR da_exos.txt", b.write)
        esito(b.getvalue() == b"scritto da EX-OS\n", pre + "RETR da_exos.txt", repr(b.getvalue()))
        dati = (("dal host %s\n" % pre).encode()) * 20000      # ~200 KB, more than one window
        nome_su = "dal_host_tls.txt" if tls else "dal_host.txt"
        f.storbinary("STOR " + nome_su, io.BytesIO(dati))
        esito(f.size(nome_su) == len(dati), pre + "STOR %s (%d byte, SIZE uguale)" % (nome_su, len(dati)),
              str(f.size(nome_su)))
        b = io.BytesIO()
        f.retrbinary("RETR " + nome_su, b.write)
        esito(b.getvalue() == dati, pre + "e riletto uguale", "%d byte" % len(b.getvalue()))
        d = "cartella_tls" if tls else "cartella"
        f.mkd(d)
        f.cwd(d)
        esito(f.pwd() == "/" + d, pre + "MKD e CWD " + d, f.pwd())
        f.cwd("/")
    except ftplib.all_errors as e:
        esito(False, pre + "trasferimenti", str(e))
    try:
        f.quit()
    except ftplib.all_errors:
        f.close()


saluto = aspetta_porta(int(sys.argv[4]) if len(sys.argv) > 4 else 900)
esito(saluto is not None, "il server saluta: %s" % saluto, "nessun 220")
if saluto:
    f = ftplib.FTP()
    f.connect("127.0.0.1", PORTA, timeout=30)
    giro(f, "ftp", False)
    ctx = ssl.create_default_context()
    ctx.check_hostname = False
    ctx.verify_mode = ssl.CERT_NONE           # self-signed, made by -install
    f = FtpTlsRiuso(context=ctx)
    f.connect("127.0.0.1", PORTA, timeout=30)
    try:
        r = f.auth()
        esito(r.startswith("234"), "AUTH TLS", r)
        giro(f, "ftps", True)
    except ftplib.all_errors as e:
        esito(False, "AUTH TLS", str(e))
print("FT FINE", errori, flush=True)
sys.exit(1 if errori else 0)
