#!/usr/bin/env python3
# =============================================================================
# tools/exos-esegui/exos-esegui.py - run an EX-OS program from a cross build
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     exos-esegui.py <program> [arguments...]   runs it in EX-OS, exits with
#                                               its code (meson's exe_wrapper)
#     exos-esegui.py -avvia                     starts the machine and waits
#     exos-esegui.py -ferma                     stops it
#     exos-esegui.py -stato                     says whether it is on
#     exos-esegui.py -ldd <program>             its libraries, as ldd prints
#                                               them (g-ir-scanner's
#                                               --use-ldd-wrapper)
#
# ! A PROGRAM OF THE HOST RUNS ON THE HOST: gobject-introspection's meson
# sends its g-ir-compiler through the same wrapper, and with
# gi_cross_use_prebuilt_gi that one is Linux's. A script, or an ELF whose
# interpreter is not ld-exos.so, is executed here as it is.
#
# Domande D35, the user's choice 1. GIMP 3 runs gimp-console while it builds,
# gobject-introspection runs a "dumper" compiled for the target to read the
# types of a library: on Linux a cross build runs them with qemu-user, which
# knows no EX-OS. Here a QEMU with EX-OS stays on (one per architecture) with
# tools/exos-esegui/agente.c inside, connected to this service over TCP
# (slirp: the guest's 10.0.2.2 is the host's 127.0.0.1).
#
# A job: the program and every library it needs (NEEDED followed through its
# RUNPATH/RPATH with $ORIGIN, EXOS_ESEGUI_LIB, the caller's LD_LIBRARY_PATH,
# the sysroot), every file named
# by an argument, the working directory, all of it under the SAME absolute
# path with /disk/m in front (a directory named by an argument: its files,
# one level); the arguments rewritten the same way. What the
# program writes under the working directory or the directories its
# arguments name comes back to the same host path; "/disk/m/" is taken out
# of its output. A file already sent and not changed on the host since is
# not sent again (the machine keeps it).
#
# The environment in EX-OS is not the host's: PATH=/bin, HOME=/disk/casa,
# TMPDIR=/disk/tmp, LANG=C.UTF-8, LD_LIBRARY_PATH of the libraries sent, plus
#     EXOS_ESEGUI_PASSA="NAME:NAME..."   host variables passed (paths rewritten)
#     EXOS_ESEGUI_ENV="NAME=value ..."    variables given here
# Other knobs:
#     EXOS_ESEGUI_BIT=32|64      the machine (else the program's ELF class,
#                                else 64)
#     EXOS_ESEGUI_LIB=dir:dir    where libraries are looked for before the sysroot
#     EXOS_ESEGUI_COPIA=dir:dir  directories sent whole (data a program reads)
#     EXOS_ESEGUI_LIBC=dir       its ld-exos.so becomes the programs' interpreter
#                                (the libc of a build newer than the CD's)
#     EXOS_ESEGUI_TEMPO=s        how long a job may take (600)
# The state, the disk and the log are in cross_build/<machine>/exos-esegui-<bit>.
# =============================================================================
import hashlib, json, os, re, select, shutil, socket, struct, subprocess, sys, time

QUI = os.path.dirname(os.path.realpath(__file__))
R = os.path.dirname(os.path.dirname(QUI))
FUORI = os.environ.get("EXOS_FUORI") or os.path.join(os.path.expanduser("~"), "ex_os")
MACCHINA = os.environ.get("MACCHINA") or socket.gethostname().lower()


def bit_del_programma(argv):
    """32 or 64 from the ELF class of the program a job runs (byte 4)."""
    a = [x for x in argv if not x.startswith("-")][:1]
    if not a:
        return None
    p = a[0] if os.sep in a[0] else (shutil.which(a[0]) or a[0])
    try:
        with open(p, "rb") as f:
            testa = f.read(5)
    except OSError:
        return None
    if testa[:4] != b"\x7fELF":
        return None
    return {1: "32", 2: "64"}.get(testa[4])


# the variable wins; else the program says it (g-ir-scanner's dumper of a
# 32-bit build is a 32-bit ELF); else 64
BIT = os.environ.get("EXOS_ESEGUI_BIT") or bit_del_programma(sys.argv[1:]) or "64"
if BIT not in ("32", "64"):
    sys.exit("exos-esegui: EXOS_ESEGUI_BIT=%s, 32 oppure 64" % BIT)
if BIT == "64":
    T, CROSS, CD = "x86_64-exos", "exos-cross64", "dist/exos64.iso"
else:
    T, CROSS, CD = "i386-exos", "exos-cross", "dist/exos.iso"
CROSS = os.path.join(FUORI, "cross_build", MACCHINA, CROSS)
SYSROOT_LIB = os.path.join(CROSS, T, "lib")
READELF = os.path.join(CROSS, "bin", T + "-readelf")
STATO = os.path.join(FUORI, "cross_build", MACCHINA, "exos-esegui-" + BIT)
SOCK = os.path.join(STATO, "esegui.sock")
REGISTRO = os.path.join(STATO, "registro.txt")
PREF = "/disk/m"
TEMPO = int(os.environ.get("EXOS_ESEGUI_TEMPO", "600"))

# absolute host paths inside an argument: stop at the separators that
# options use (--x=/a/b,/c/d:/e)
PERCORSO = re.compile(r"(?<![\w.~-])(/(?:home|tmp|mnt|media|srv|opt|var)/[^\s,:;=\"']*)")


def scrivi_log(*cose):
    with open(REGISTRO, "a") as f:
        f.write(time.strftime("%H:%M:%S ") + " ".join(str(c) for c in cose) + "\n")


# --- records (agente.c says the format) -----------------------------------------
def manda(s, tipo, dati=b""):
    if isinstance(dati, str):
        dati = dati.encode("utf-8", "surrogateescape")
    s.sendall(b"%s %d\n" % (tipo.encode(), len(dati)) + dati)


def leggi_esatti(s, n):
    b = bytearray()
    while len(b) < n:
        r = s.recv(min(1 << 20, n - len(b)))
        if not r:
            raise EOFError("connessione chiusa")
        b += r
    return bytes(b)


def ricevi(s):
    testa = bytearray()
    while not testa.endswith(b"\n"):
        r = s.recv(1)
        if not r:
            raise EOFError("connessione chiusa")
        testa += r
        if len(testa) > 32:
            raise ValueError("record guasto")
    tipo, n = testa[:-1].decode().split(" ")
    return tipo, leggi_esatti(s, int(n))


# --- the machine -------------------------------------------------------------------
def gcc():
    return os.path.join(CROSS, "bin", T + "-gcc")


def prepara_disco(dove):
    if os.path.exists(dove):
        return
    d = os.path.join(STATO, "contenuto")
    shutil.rmtree(d, ignore_errors=True)
    for x in ("m", "casa", "tmp"):
        os.makedirs(os.path.join(d, x))
    subprocess.run([gcc(), "-O2", "-o", os.path.join(d, "agente"), os.path.join(QUI, "agente.c")], check=True)
    # 4 GB, sparse: a build sends its libraries and gets its files back here
    with open(dove, "wb") as f:
        f.truncate((4096 + 1) * 1024 * 1024)
    subprocess.run(["/sbin/sfdisk", dove], input=b"label: dos\nunit: sectors\n\nstart=2048, type=83, bootable\n",
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
    subprocess.run(["/sbin/mke2fs", "-q", "-F", "-t", "ext2", "-b", "4096", "-L", "esegui",
                    "-E", "offset=1048576", "-d", d, dove, "4G"], check=True)
    shutil.rmtree(d)


def servizio():
    """The daemon: the machine, the agent, the jobs one by one."""
    os.makedirs(STATO, exist_ok=True)
    disco = os.path.join(STATO, "disco.img")
    try:
        os.remove(disco)            # a fresh disk each start: no stale files
    except FileNotFoundError:
        pass
    prepara_disco(disco)
    ascolto = socket.socket()
    ascolto.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    ascolto.bind(("127.0.0.1", 0))
    ascolto.listen(1)
    porta = ascolto.getsockname()[1]
    env = dict(os.environ)
    kvm = "-enable-kvm" if os.access("/dev/kvm", os.W_OK) else ""
    env.update(EXOS_ISTANZA="esegui" + BIT, EXOS_NO_FLOPPY="1", EXOS_CDROM=os.path.join(R, CD),
               EXOS_RAM=os.environ.get("EXOS_ESEGUI_RAM", "2048M"),
               EXOS_QEMU_EXTRA="%s %s -drive file=%s,format=raw,if=ide -netdev user,id=n1 -device e1000,netdev=n1"
               % (kvm, "-cpu qemu64" if BIT == "64" else "-cpu pentium3", disco))
    if BIT == "64":
        env["EXOS_QEMU"] = "qemu-system-x86_64"
    else:
        env.pop("EXOS_QEMU", None)
    q = subprocess.Popen([sys.executable, os.path.join(R, "tools", "qemu_drive.py"),
                          "mount hd0p1 /disk@5", "echo attendo la rete@20",
                          "/disk/agente 10.0.2.2 %d &@3" % porta, "echo agente-avviato@31536000"],
                         cwd=R, env=env, stdout=open(os.path.join(STATO, "qemu.log"), "w"),
                         stderr=subprocess.STDOUT, start_new_session=True)
    with open(os.path.join(STATO, "pid"), "w") as f:
        f.write("%d %d\n" % (os.getpid(), q.pid))
    with open(os.path.join(STATO, "cd.firma"), "w") as f:
        f.write(firma_cd())
    ascolto.settimeout(240)
    try:
        agente, _ = ascolto.accept()
    except socket.timeout:
        scrivi_log("l'agente non si e' collegato in 240 s: vedi qemu.log e /tmp/exos/serialesegui%s.txt" % BIT)
        os.killpg(q.pid, 15)
        return
    agente.settimeout(None)
    tipo, ciao = ricevi(agente)
    scrivi_log("agente collegato:", ciao.decode())
    clienti = socket.socket(socket.AF_UNIX)
    try:
        os.remove(SOCK)
    except FileNotFoundError:
        pass
    clienti.bind(SOCK)
    clienti.listen(64)
    inviati = {}
    try:
        while True:
            c, _ = clienti.accept()
            with c:
                try:
                    richiesta = json.loads(c.makefile("rb").readline())
                except ValueError:
                    continue
                if richiesta.get("ferma"):
                    manda(c, "X", "0")
                    break
                if richiesta.get("stato"):
                    manda(c, "O", "acceso: %s, %d file sulla macchina\n" % (ciao.decode(), len(inviati)))
                    manda(c, "X", "0")
                    continue
                try:
                    lavoro(agente, c, richiesta, inviati)
                except (EOFError, OSError, ValueError) as e:
                    scrivi_log("lavoro fallito:", e)
                    try:
                        manda(c, "R", "exos-esegui: %s\n" % e)
                        manda(c, "X", "125")
                    except OSError:
                        pass
                    if isinstance(e, EOFError):
                        break
    finally:
        try:
            os.remove(SOCK)
        except FileNotFoundError:
            pass
        try:
            os.killpg(q.pid, 15)
        except ProcessLookupError:
            pass
        scrivi_log("fermato")


# --- a job ---------------------------------------------------------------------------
def dinamico(f):
    """NEEDED, RUNPATH/RPATH, interpreter of an ELF."""
    d = subprocess.run([READELF, "-d", "-l", f], capture_output=True, text=True).stdout
    servono = re.findall(r"\(NEEDED\).*\[(.*)\]", d)
    cerca = []
    for x in re.findall(r"\((?:RUNPATH|RPATH)\).*\[(.*)\]", d):
        cerca += [p.replace("$ORIGIN", os.path.dirname(os.path.abspath(f))).replace("${ORIGIN}", os.path.dirname(os.path.abspath(f)))
                  for p in x.split(":") if p]
    return servono, cerca


def librerie(prog, env_host=None):
    # the client's LD_LIBRARY_PATH too: g-ir-scanner points it at the build
    # directory holding the libraries it has just made
    # (the sh wrappers move it to EXOS_ESEGUI_LDLP: the host's python3 must
    # not load EX-OS libraries)
    e = env_host or os.environ
    extra = [p for p in (e.get("EXOS_ESEGUI_LIB", "") + ":" + e.get("EXOS_ESEGUI_LDLP", "") + ":" +
                         e.get("LD_LIBRARY_PATH", "")).split(":") if p]
    trovate, viste, da_fare = [], set(), [prog]
    while da_fare:
        f = da_fare.pop()
        servono, cerca = dinamico(f)
        for n in servono:
            if n in viste or n in ("libc.so", "ld-exos.so"):
                continue
            viste.add(n)
            for d in cerca + extra + [SYSROOT_LIB]:
                p = os.path.join(d, n)
                if os.path.exists(p):
                    trovate.append((d, n, os.path.realpath(p)))
                    da_fare.append(p)
                    break
            else:
                raise ValueError("%s: non trovo %s" % (os.path.basename(f), n))
    return trovate


def nome_libc(libc):
    """/disk/l + 8 hex digits of the libc's sha256: the same length as
    /lib/ld-exos.so. ! ONE NAME PER LIBC (9 December 2026): every libc went
    to /disk/ldexos.so, rewritten in place, and a machine on since the
    morning answered "undefined symbol" for the functions of the newer one
    (dlinfo, malloc_trim)."""
    h = hashlib.sha256(open(os.path.join(libc, "ld-exos.so"), "rb").read()).hexdigest()
    return "/disk/l" + h[:8]


def interprete_nuovo(dati, guest="/disk/ldexos.so"):
    """PT_INTERP /lib/ld-exos.so -> guest (same length)."""
    b = bytearray(dati)
    vecchio, nuovo = b"/lib/ld-exos.so\0", guest.encode() + b"\0"
    assert len(nuovo) == len(vecchio)
    if b[:4] != b"\x7fELF":
        return dati
    if b[4] == 2:
        phoff, = struct.unpack_from("<Q", b, 32); phentsize, phnum = struct.unpack_from("<HH", b, 54)
    else:
        phoff, = struct.unpack_from("<I", b, 28); phentsize, phnum = struct.unpack_from("<HH", b, 42)
    for i in range(phnum):
        o = phoff + i * phentsize
        if struct.unpack_from("<I", b, o)[0] != 3:
            continue
        off = struct.unpack_from("<Q" if b[4] == 2 else "<I", b, o + (8 if b[4] == 2 else 4))[0]
        if b[off:off + len(vecchio)] == vecchio:
            b[off:off + len(nuovo)] = nuovo
        return bytes(b)
    return dati


def lavoro(agente, cliente, rq, inviati):
    cwd, argv, env_host = rq["cwd"], rq["argv"], rq["env"]
    prog = argv[0] if os.path.isabs(argv[0]) else os.path.abspath(os.path.join(cwd, argv[0]))
    if not os.path.isfile(prog):
        raise ValueError("%s non c'e'" % prog)
    libc = os.environ.get("EXOS_ESEGUI_LIBC") or env_host.get("EXOS_ESEGUI_LIBC")
    cartelle_d, guarda = set(), set()

    def g(p):
        return PREF + p

    def invia(p, guest=None, trasforma=None, modo=None):
        st = os.stat(p)
        chiave = guest or g(p)
        firma = (st.st_size, st.st_mtime_ns)
        if inviati.get(chiave) == firma:
            return
        dati = open(p, "rb").read()
        if trasforma:
            dati = trasforma(dati)
        m = "%o" % ((modo if modo is not None else st.st_mode) & 0o7777)
        manda(agente, "F", chiave.encode() + b"\0" + m.encode() + b"\0" + dati)
        inviati[chiave] = firma

    def riscrivi(testo):
        def un(mo):
            p = mo.group(1)
            if os.path.isfile(p):
                invia(p)
                guarda.add(g(os.path.dirname(p)))
            elif os.path.isdir(p):
                # a directory it reads from (--includedir): its files, one
                # level, each sent only when it changed
                cartelle_d.add(g(p)); guarda.add(g(p))
                for n in sorted(os.listdir(p)):
                    f = os.path.join(p, n)
                    if os.path.isfile(f) and os.path.getsize(f) < (64 << 20):
                        invia(f)
            elif os.path.isdir(os.path.dirname(p)):
                cartelle_d.add(g(os.path.dirname(p))); guarda.add(g(os.path.dirname(p)))
            return g(p)
        return PERCORSO.sub(un, testo)

    if libc:
        ldg = nome_libc(libc)
        invia(os.path.join(libc, "ld-exos.so"), guest=ldg, modo=0o755)
    for d in [p for p in (os.environ.get("EXOS_ESEGUI_COPIA", "") + ":" + env_host.get("EXOS_ESEGUI_COPIA", "")).split(":") if p]:
        for radice, _, nomi in os.walk(d):
            for n in nomi:
                invia(os.path.join(radice, n))
    invia(prog, trasforma=(lambda d: interprete_nuovo(d, ldg)) if libc else None)
    dirs_lib = []
    for d, n, vero in librerie(prog, env_host):
        invia(vero, guest=g(os.path.join(d, n)))
        if g(d) not in dirs_lib:
            dirs_lib.append(g(d))
    def argomento(a):
        # a relative path to a file under the working directory: the file
        # goes, the argument stays (the working directory is mirrored)
        if a and not a.startswith("-") and not os.path.isabs(a):
            p = os.path.normpath(os.path.join(cwd, a))
            if os.path.isfile(p):
                invia(p)
                return a
        return riscrivi(a)

    args = [g(prog)] + [argomento(a) for a in argv[1:]]
    env = {"PATH": "/bin", "HOME": "/disk/casa", "TMPDIR": "/disk/tmp", "LANG": "C.UTF-8",
           "LD_LIBRARY_PATH": ":".join(dirs_lib)}
    for n in [x for x in (os.environ.get("EXOS_ESEGUI_PASSA", "") + ":" + env_host.get("EXOS_ESEGUI_PASSA", "")).split(":") if x]:
        if n in env_host:
            env[n] = riscrivi(env_host[n])
    for kv in (os.environ.get("EXOS_ESEGUI_ENV", "") + " " + env_host.get("EXOS_ESEGUI_ENV", "")).split():
        k, _, v = kv.partition("=")
        env[k] = riscrivi(v)
    cartelle_d.add(g(cwd)); guarda.add(g(cwd))
    for d in sorted(cartelle_d):
        manda(agente, "D", d)
    manda(agente, "C", g(cwd))
    for a in args:
        manda(agente, "A", a)
    for k, v in env.items():
        manda(agente, "E", "%s=%s" % (k, v))
    # a directory inside another one is looked into once, with it
    for d in sorted(guarda):
        if not any(d != e and d.startswith(e + "/") for e in guarda):
            manda(agente, "S", d)
    manda(agente, "G")
    scrivi_log("lavoro:", " ".join(argv))
    agente.settimeout(TEMPO)
    codice = None
    while True:
        tipo, dati = ricevi(agente)
        if tipo in ("O", "R"):
            manda(cliente, tipo, dati.replace(PREF.encode() + b"/", b"/"))
        elif tipo == "F":
            p, _, contenuto = dati.partition(b"\0")
            p = p.decode("utf-8", "surrogateescape")
            if not p.startswith(PREF + "/"):
                continue
            vero = p[len(PREF):]
            os.makedirs(os.path.dirname(vero), exist_ok=True)
            with open(vero, "wb") as f:
                f.write(contenuto)
            st = os.stat(vero)
            inviati[p] = (st.st_size, st.st_mtime_ns)
            scrivi_log("  scritto:", vero, len(contenuto))
        elif tipo == "X":
            codice = dati.decode()
        elif tipo == "Z":
            break
    agente.settimeout(None)
    manda(cliente, "X", codice or "125")
    scrivi_log("  codice", codice)


# --- the client ---------------------------------------------------------------------
def collegati():
    c = socket.socket(socket.AF_UNIX)
    c.connect(SOCK)
    return c


def acceso():
    try:
        collegati().close()
        return True
    except OSError:
        return False


def firma_cd():
    try:
        st = os.stat(os.path.join(R, CD))
        return "%d %d" % (st.st_size, st.st_mtime_ns)
    except OSError:
        return ""


def cd_cambiato():
    """! A MACHINE ON AN OLD CD HAS THE OLD SYSTEM (10 December 2026): left on
    from the evening before, it answered "__exos_waitpid_u: undefined symbol"
    to GLib's introspection, built on the libc of that night - the CD under
    it was older than the libc. So the CD's stamp is kept at boot, and a new
    CD restarts the machine."""
    try:
        return open(os.path.join(STATO, "cd.firma")).read() != firma_cd()
    except OSError:
        return False


def avvia():
    if acceso() and not cd_cambiato():
        return
    os.makedirs(STATO, exist_ok=True)
    # ! ONE STARTS IT: ninja -j4 sends several jobs at once while the machine
    # is off, and each started its own service on the same disk. The lock
    # is held until the machine answers; the others then find it on.
    import fcntl
    chiave = open(os.path.join(STATO, "avvio.lock"), "w")
    fcntl.flock(chiave, fcntl.LOCK_EX)
    try:
        if acceso() and cd_cambiato():
            print("exos-esegui: %s e' cambiato, riavvio la macchina a %s bit" % (CD, BIT), file=sys.stderr)
            chiedi({"ferma": True})
            fine = time.time() + 120
            while acceso() and time.time() < fine:
                time.sleep(1)
        if not acceso():
            avvia_davvero()
    finally:
        fcntl.flock(chiave, fcntl.LOCK_UN)
        chiave.close()


def avvia_davvero():
    if os.fork() == 0:
        os.setsid()
        if os.fork() == 0:
            fd = os.open(os.path.join(STATO, "servizio.log"), os.O_WRONLY | os.O_CREAT | os.O_APPEND, 0o644)
            os.dup2(fd, 1); os.dup2(fd, 2)
            try:
                servizio()
            except Exception as e:  # noqa: BLE001 - the daemon logs and dies
                scrivi_log("servizio caduto:", repr(e))
            os._exit(0)
        os._exit(0)
    fine = time.time() + 300
    while time.time() < fine:
        if acceso():
            return
        time.sleep(1)
    sys.exit("exos-esegui: la macchina non e' partita in 300 s (%s)" % REGISTRO)


def chiedi(richiesta):
    c = collegati()
    c.sendall((json.dumps(richiesta) + "\n").encode())
    codice = 125
    try:
        while True:
            tipo, dati = ricevi(c)
            if tipo == "O":
                sys.stdout.buffer.write(dati); sys.stdout.flush()
            elif tipo == "R":
                sys.stderr.buffer.write(dati); sys.stderr.flush()
            elif tipo == "X":
                codice = int(dati)
                break
    except EOFError:
        sys.stderr.write("exos-esegui: il servizio si e' chiuso\n")
    return codice


def del_host(p):
    """True for a script or an ELF that is not EX-OS's (another interpreter)."""
    try:
        with open(p, "rb") as f:
            testa = f.read(4)
    except OSError:
        return False
    if testa[:2] == b"#!":
        return True
    if testa != b"\x7fELF":
        return False
    d = subprocess.run([READELF, "-l", p], capture_output=True, text=True).stdout
    m = re.search(r"Requesting program interpreter: ([^\]]+)\]", d)
    return bool(m) and "ld-exos" not in m.group(1)


def ldd(prog):
    for d, n, vero in librerie(os.path.abspath(prog)):
        print("\t%s => %s (0x0000000000000000)" % (n, os.path.join(d, n)))
    return 0


def main():
    a = sys.argv[1:]
    if not a:
        sys.exit(__doc__ or "uso: exos-esegui.py <programma> [argomenti]")
    if a[0] == "-avvia":
        avvia(); print("exos-esegui: macchina a %s bit accesa" % BIT); return 0
    if a[0] == "-ferma":
        if acceso():
            chiedi({"ferma": True})
        return 0
    if a[0] == "-stato":
        if not acceso():
            print("exos-esegui: spenta"); return 1
        return chiedi({"stato": True})
    if a[0] == "-ldd":
        return ldd(a[1])
    prog = a[0] if os.sep in a[0] else (shutil.which(a[0]) or a[0])
    if del_host(prog):
        os.execv(prog, [prog] + a[1:])
    avvia()
    return chiedi({"cwd": os.getcwd(), "argv": a, "env": dict(os.environ)})


if __name__ == "__main__":
    sys.exit(main())
