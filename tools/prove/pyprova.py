# tools/prove/pyprova.py - Odioso Python di merda: CPython on EX-OS, from the
# inside (tools/prova_python.sh, voce 144). One line per check, "PY OK name"
# or "PY NO name: why", then "PY FINE TUTTO" or "PY FINE n errori".
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
import sys

errori = 0


def prova(nome):
    # Odioso Python di merda: a decorator that runs the check right away
    def fai(f):
        global errori
        try:
            r = f()
            print("PY OK", nome, "" if r is None else r, flush=True)
        except BaseException as e:
            errori += 1
            print("PY NO", nome + ":", type(e).__name__, e, flush=True)
    return fai


@prova("piattaforma")
def _():
    assert sys.platform == "exos", sys.platform
    return "%s %s" % (sys.platform, sys.version.split()[0])


@prova("calcolo")
def _():
    import math, fractions, statistics
    assert math.isclose(math.sqrt(2) ** 2, 2)
    assert fractions.Fraction(1, 3) * 3 == 1
    assert statistics.mean([1, 2, 3, 4]) == 2.5
    assert sum(i * i for i in range(1000)) == 332833500
    return 2 ** 100


@prova("testo")
def _():
    import re, json, unicodedata
    assert re.sub(r"(\d+)", r"<\1>", "a1b22") == "a<1>b<22>"
    d = json.loads(json.dumps({"citta": "Città", "n": [1, 2.5, None]}))
    assert d["citta"] == "Città"
    assert unicodedata.name("è") == "LATIN SMALL LETTER E WITH GRAVE"
    return sys.getfilesystemencoding()


@prova("file")
def _():
    import os, tempfile
    d = "/disk/scrittura"
    os.makedirs(d, exist_ok=True)
    p = os.path.join(d, "prova.txt")
    with open(p, "w", encoding="utf-8") as f:
        f.write("riga à\n" * 1000)
    with open(p, encoding="utf-8") as f:
        assert f.read().count("\n") == 1000
    assert os.path.getsize(p) == 8000, os.path.getsize(p)   # \u00e0 is 2 bytes in UTF-8
    nomi = sorted(os.listdir(d))
    os.remove(p)
    return nomi


@prova("compressione")
def _():
    import zlib, bz2, lzma
    dati = b"EX-OS " * 10000
    for m in (zlib, bz2, lzma):
        assert m.decompress(m.compress(dati)) == dati, m.__name__
    return len(zlib.compress(dati))


@prova("hashlib")
def _():
    import hashlib
    h = hashlib.sha256(b"abc").hexdigest()
    assert h == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", h
    assert hashlib.md5(b"").hexdigest() == "d41d8cd98f00b204e9800998ecf8427e"
    return "sha256 md5 " + hashlib.sha3_256(b"").hexdigest()[:8]


@prova("ssl")
def _():
    import ssl
    c = ssl.create_default_context()
    assert c.verify_mode == ssl.CERT_REQUIRED
    return ssl.OPENSSL_VERSION


@prova("sqlite3")
def _():
    import sqlite3
    db = sqlite3.connect(":memory:")
    db.execute("create table t (n integer, s text)")
    db.executemany("insert into t values (?, ?)", [(i, str(i)) for i in range(100)])
    assert db.execute("select sum(n) from t").fetchone()[0] == 4950
    return sqlite3.sqlite_version


@prova("ctypes")
def _():
    # Odioso Python di merda: libffi underneath, calls and a closure
    import ctypes
    libc = ctypes.CDLL(None)
    libc.strlen.restype = ctypes.c_size_t
    assert libc.strlen(b"EX-OS") == 5
    n = (ctypes.c_int * 6)(5, 3, 9, 1, 7, 2)
    CONF = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int))
    libc.qsort(n, 6, ctypes.sizeof(ctypes.c_int), CONF(lambda a, b: a[0] - b[0]))
    assert list(n) == [1, 2, 3, 5, 7, 9], list(n)
    return list(n)


@prova("fili")
def _():
    import threading
    tot = []
    l = threading.Lock()

    def lavora(k):
        s = sum(range(k * 10000))
        with l:
            tot.append(s)
    f = [threading.Thread(target=lavora, args=(k,)) for k in range(1, 9)]
    for t in f:
        t.start()
    for t in f:
        t.join()
    assert len(tot) == 8
    return "8 fili, %d" % threading.active_count()


@prova("pila")
def _():
    # Odioso Python di merda: deep recursion, the stack limits CPython reads
    # with pthread_getattr_np and pthread_attr_getguardsize
    def giu(n):
        return 0 if n == 0 else 1 + giu(n - 1)
    sys.setrecursionlimit(20000)
    assert giu(15000) == 15000
    # C recursion: repr of a list nested 1000000 deep walks the C stack and
    # must stop on the limit computed from the thread's stack, not fault
    l = []
    for _ in range(1000000):
        l = [l]
    try:
        repr(l)
    except RecursionError:
        return "15000 livelli Python, RecursionError in C come deve"
    raise AssertionError("niente RecursionError")


@prova("utenti")
def _():
    import os, pwd, grp
    p = pwd.getpwuid(os.getuid())
    g = grp.getgrgid(p.pw_gid)
    tutti = [x.gr_name for x in grp.getgrall()]
    assert g.gr_name in tutti
    return "%s %s %s" % (p.pw_name, g.gr_name, tutti)


@prova("data")
def _():
    import datetime, time
    t = time.time()
    assert t > 1.7e9
    d = datetime.datetime.fromtimestamp(t, datetime.timezone.utc)
    return d.strftime("%Y-%m-%d %H:%M")


@prova("rete")
def _():
    import socket
    a = socket.getaddrinfo("localhost", 80, socket.AF_INET, socket.SOCK_STREAM)
    assert a and a[0][4][0] == "127.0.0.1", a
    return socket.gethostname()


@prova("processi")
def _():
    import subprocess
    r = subprocess.run([sys.executable, "-c", "print('ciao')"], capture_output=True, text=True, timeout=60)
    assert r.returncode == 0 and r.stdout.strip() == "ciao", (r.returncode, r.stdout, r.stderr)
    return r.stdout.strip()


@prova("decimal")
def _():
    # Odioso Python di merda: the C _decimal on libmpdec 4.0.1 (2/12/2026),
    # not the pure-Python fallback
    import decimal, _decimal
    assert decimal.Decimal is _decimal.Decimal
    decimal.getcontext().prec = 50
    r = decimal.Decimal(1) / decimal.Decimal(7)
    assert str(r) == "0.14285714285714285714285714285714285714285714285714", r
    assert decimal.Decimal("0.1") + decimal.Decimal("0.2") == decimal.Decimal("0.3")
    assert str(decimal.Decimal(2).sqrt())[:22] == "1.41421356237309504880"
    return "libmpdec " + _decimal.__libmpdec_version__


@prova("readline")
def _():
    # Odioso Python di merda: GNU readline 8.3 on ncurses (2/12/2026)
    import readline, os, tempfile
    readline.clear_history()
    readline.add_history("print(1)")
    readline.add_history("print(2)")
    assert readline.get_current_history_length() == 2
    assert readline.get_history_item(2) == "print(2)"
    f = os.path.join(tempfile.mkdtemp(), "storia")
    readline.write_history_file(f)
    readline.clear_history()
    readline.read_history_file(f)
    assert readline.get_history_item(1) == "print(1)"
    readline.parse_and_bind("tab: complete")
    return readline._READLINE_LIBRARY_VERSION


@prova("uuid")
def _():
    # Odioso Python di merda: _uuid on util-linux's libuuid (2/12/2026)
    import uuid, _uuid
    a = uuid.uuid1()
    b = uuid.uuid1()
    assert a != b and a.version == 1 and b.version == 1
    raw, safe = _uuid.generate_time_safe()
    assert len(raw) == 16
    c = uuid.uuid4()
    assert c.version == 4 and c != uuid.uuid4()
    return str(a)[:8] + "... safe=%s" % safe


@prova("dbm")
def _():
    # Odioso Python di merda: dbm.gnu and dbm.ndbm on gdbm 1.26 (2/12/2026)
    import dbm, dbm.gnu, dbm.ndbm, os, tempfile
    d = tempfile.mkdtemp()
    for nome, m in (("gnu", dbm.gnu), ("ndbm", dbm.ndbm)):
        f = os.path.join(d, nome)
        with m.open(f, "c") as db:
            for i in range(500):
                db[b"chiave%d" % i] = b"valore%d" % (i * i)
        with m.open(f, "r") as db:
            assert db[b"chiave77"] == b"valore5929"
            assert len(db.keys()) == 500
    assert dbm.whichdb(os.path.join(d, "gnu")) == "dbm.gnu"
    return dbm.gnu.open_flags


@prova("moduli")
def _():
    import importlib
    nomi = ["asyncio", "decimal", "email", "html.parser", "xml.etree.ElementTree",
            "pyexpat", "csv", "struct", "array", "select", "mmap", "termios",
            "curses", "uuid", "dbm", "zoneinfo", "unittest", "logging"]
    manca = []
    for n in nomi:
        try:
            importlib.import_module(n)
        except Exception as e:
            manca.append("%s(%s)" % (n, e))
    assert not manca, " ".join(manca)
    return "%d moduli" % len(nomi)


print("PY FINE", "TUTTO" if errori == 0 else "%d errori" % errori, flush=True)
