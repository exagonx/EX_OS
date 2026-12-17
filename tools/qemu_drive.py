#!/usr/bin/env python3
"""Pilota EX-OS in QEMU: manda comandi via monitor 'sendkey' e raccoglie
lo stato hardware. Vedi HANDOFF.md - sezione strumentazione di debug."""

import os
import socket
import subprocess
import sys
import time

IMG = os.environ.get("EXOS_IMG", "dist/floppy.img")

# EXOS_ISTANZA distingue piu' macchine avviate insieme. Serve a provare la
# rete: con una sola macchina si puo' vedere solo la meta' del lavoro dello
# stack — quella in cui siamo noi a chiedere. Rispondere a un ARP o a un
# ping in arrivo richiede qualcuno che li mandi, e lo slirp di QEMU non lo
# fa mai. Due EX-OS su una rete a socket se li mandano a vicenda.
ISTANZA = os.environ.get("EXOS_ISTANZA", "")
MON = "/tmp/exos/mon%s.sock" % ISTANZA
SER = "/tmp/exos/serial%s.txt" % ISTANZA

KEYMAP = {
    " ": "spc",
    "\n": "ret",
    "\b": "backspace",
    "\x1b": "esc",
    "/": "slash",
    ".": "dot",
    "-": "minus",
    "_": "shift-minus",
    ",": "comma",
    ";": "semicolon",
    ":": "shift-semicolon",
    "=": "equal",
    "'": "apostrophe",
    # Caratteri jolly: servono per provare /bin/delete. '*' ha un tasto
    # proprio sul tastierino (kp_multiply); '?' e' shift+slash.
    "*": "kp_multiply",
    "?": "shift-slash",
    # '&' serve a lanciare in background, cioe' a provare qualunque
    # servizio: senza, un driver che gira come server non si puo'
    # nemmeno avviare da qui.
    "&": "shift-7",
    # I tasti di movimento: servono a provare la cronologia della shell.
    "\x01": "up",
    "\x02": "down",
    "\x03": "left",
    "\x04": "right",
    # Il resto della punteggiatura ASCII. Manca ancora qualcosa? Si
    # aggiunge QUI: un carattere non mappato fa cadere questo script con
    # un'eccezione a meta' prova, e la prova sembra fallita quando invece
    # non e' mai partita. E' successo con '~', cercando l'alias 8.3 di un
    # nome lungo — il sistema rispondeva benissimo, era il pilota a non
    # saper digitare.
    "`": "grave_accent",
    "~": "shift-grave_accent",
    "!": "shift-1",
    "@": "shift-2",
    "#": "shift-3",
    "$": "shift-4",
    "%": "shift-5",
    "^": "shift-6",
    "(": "shift-9",
    ")": "shift-0",
    "+": "shift-equal",
    "[": "bracket_left",
    "]": "bracket_right",
    "{": "shift-bracket_left",
    "}": "shift-bracket_right",
    "\\": "backslash",
    "|": "shift-backslash",
    "<": "shift-comma",
    ">": "shift-dot",
    '"': "shift-apostrophe",
}


def keyname(ch):
    if ch in KEYMAP:
        return KEYMAP[ch]
    if ch.isdigit():
        return ch
    if "a" <= ch <= "z":
        return ch
    if "A" <= ch <= "Z":
        return "shift-" + ch.lower()
    raise ValueError("carattere non mappato: %r" % ch)


class Monitor:
    def __init__(self, path):
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        for _ in range(100):
            try:
                self.sock.connect(path)
                break
            except (FileNotFoundError, ConnectionRefusedError):
                time.sleep(0.1)
        else:
            raise RuntimeError("monitor non raggiungibile: " + path)
        self.sock.settimeout(2.0)
        self.drain()

    def drain(self):
        out = b""
        try:
            while True:
                chunk = self.sock.recv(65536)
                if not chunk:
                    break
                out += chunk
        except socket.timeout:
            pass
        return out.decode("utf-8", "replace")

    def cmd(self, line, settle=0.3):
        self.sock.sendall((line + "\n").encode())
        time.sleep(settle)
        return self.drain()

    def rapidi(self, righe, passo=0.10):
        """Piu' comandi al monitor uno dietro l'altro, VELOCI DAVVERO.

        ! NON SI DRENA FRA UNO E L'ALTRO, ed e' tutto il punto. drain()
        legge finche' il socket non va in timeout, e il timeout e' DUE
        SECONDI: ogni cmd() costa percio' due secondi buoni, qualunque
        `settle` gli si dia. Per un movimento non importa; per un DOPPIO
        CLIC e' fatale — le due pressioni arrivano alla macchina a quattro
        secondi l'una dall'altra, e nessuna soglia sensata le riconoscera'
        mai come un doppio clic. Costato un pomeriggio: dai pixel si vedeva
        solo «il doppio clic non funziona», e la colpa era di questo
        attrezzo, non del sistema provato.
        """
        for r in righe:
            self.sock.sendall((r + "\n").encode())
            time.sleep(passo)
        self.drain()

    def tasti(self, nomi):
        """Manda TASTI FISICI per nome QEMU, senza passare dalla KEYMAP.

        ! SERVE A PROVARE LE DISPOSIZIONI, e non si puo' fare altrimenti.
        typeline() traduce un CARATTERE nel tasto che lo produce su una
        tastiera americana: e' esattamente il presupposto che una prova
        sulle disposizioni deve mettere in discussione. Qui si nomina il
        tasto fisico — `semicolon`, `altgr-bracket_left` — e si guarda
        quale carattere ne esce, che e' la domanda vera.
        """
        for n in nomi:
            self.sock.sendall(("sendkey %s\n" % n).encode())
            time.sleep(0.08)
        time.sleep(0.05)
        self.drain()

    def typeline(self, text, invio=True):
        """Manda 'text' carattere per carattere, poi Invio.

        ! `invio=False` serve a provare la MODIFICA della riga: frecce,
        Home, Backspace. Senza, ogni gruppo di tasti finisce con un Invio
        che manda in esecuzione la riga a meta', e le frecce del gruppo
        successivo agiscono su una riga vuota — cioe' non si prova niente.
        """
        for ch in text:
            self.sock.sendall(("sendkey %s\n" % keyname(ch)).encode())
            time.sleep(0.05)
        if invio:
            self.sock.sendall(b"sendkey ret\n")
        time.sleep(0.05)
        self.drain()


def foto_attesa(mon, percorso):
    """A screendump, read back once QEMU has finished writing it."""
    if os.path.exists(percorso):
        os.unlink(percorso)
    mon.cmd("screendump " + percorso, settle=0.8)
    for _ in range(50):
        if os.path.exists(percorso) and os.path.getsize(percorso) > 100:
            n = os.path.getsize(percorso)
            time.sleep(0.2)
            if os.path.getsize(percorso) == n:
                break
        time.sleep(0.1)
    import trova_testo
    return trova_testo.leggi_ppm(percorso)


def passi(dx, dy):
    """mouse_move commands from (0,0) to (dx,dy) in steps of ten: QEMU's
    relative moves lose the big ones (see prova_ridimensiona.sh). Diagonal
    while it can, then straight."""
    d = min(dx, dy) // 10
    v = ["mouse_move 10 10"] * d
    rx, ry = dx - d * 10, dy - d * 10
    v += ["mouse_move 10 0"] * (rx // 10)
    v += ["mouse_move 0 10"] * (ry // 10)
    v.append("mouse_move %d %d" % (rx % 10, ry % 10))
    return v


# the last correction trusted and applied: QEMU's shortfall of this run
ULTIMA_CORREZIONE = None


def vai(mon, tx, ty, a=None, foglio=False):
    """The pointer to (tx, ty) on the screen, and checked.

    ! WHERE THE POINTER REALLY IS IS LOOKED AT, not trusted: from the corner,
    QEMU leaves it ten pixels short in x and in y (seen in every run on 30
    October 2026: prova_tasto_destro.sh aimed at 75,155 and hit 63,145). A
    photo with the pointer in the corner (`a`, taken here if not given) and
    one after the move show its tip near the target, and a small move puts
    it right. Returns the correction, or None if the tip was not seen."""
    foto = "/tmp/exos/punta%s.ppm" % ISTANZA
    if a is None:
        mon.rapidi(["mouse_move -600 -600"] * 5, passo=0.05)
        time.sleep(0.5)
        w, h, a = foto_attesa(mon, foto)
    mon.rapidi(passi(tx, ty), passo=0.03)
    time.sleep(0.5)
    w, h, b = foto_attesa(mon, foto)
    # ! A ROW THAT LIGHTS UNDER THE POINTER (pm 0.037, voce 153: the Start
    # menu's row follows the mouse; a hovered button too) changes a whole band
    # around the tip: its top edge was taken for the tip and the "correction"
    # moved the pointer a row away (prova_logo B, 3 December 2026: Esci
    # clicked Registro di sistema at 32 bits, Avvio missed at 64). A first
    # changed run wider than 20 pixels is such a band: then the pointer is
    # moved 3 pixels and the two photos compared - the band stays lit, only
    # the pointer moves. `spinto` remembers the 3 for the correction.
    prima = a
    spinto = 0
    def primo():
        for yy in range(max(0, ty - 30), min(h, ty + 30)):
            for xx in range(max(0, tx - 30), min(w, tx + 30)):
                o = (yy * w + xx) * 3
                if prima[o:o + 3] != b[o:o + 3]:
                    return xx, yy
        return None, None
    punta_x, punta_y = primo()
    if punta_x is None:
        return None
    lungo = punta_x
    o = (punta_y * w + lungo) * 3
    while lungo + 1 < w and prima[o + 3:o + 6] != b[o + 3:o + 6]:
        lungo += 1
        o += 3
    if lungo - punta_x + 1 > 20:
        mon.rapidi(["mouse_move 3 3"], passo=0.05)
        time.sleep(0.5)
        w, h, prima = foto_attesa(mon, foto)
        prima, b = b, prima         # the diff is the same either way round
        spinto = 3
        punta_x, punta_y = primo()
        if punta_x is None:
            mon.rapidi(["mouse_move -3 -3"], passo=0.05)
            return None
    a = prima
    # ! THE POINTER HAS SHAPES (wserver 0.022, voce 139): the first changed
    # pixel is the tip of the arrow and of the hand - the hot spot is one row
    # below, in the middle of that first run - but over a text control it is
    # the top serif of the text beam, whose hot spot is in its middle, 11
    # rows lower (tools/cursori/png2c.py). The width is measured over the
    # first three changed rows: the beam's top edge dips in the middle, so its
    # first row is only the left serif's tip. 10 pixels or more is the beam
    # (13), less the hand (8) or the arrow (5).
    fine = punta_x
    o = (punta_y * w + fine) * 3
    while fine + 1 < w and a[o + 3:o + 6] != b[o + 3:o + 6]:
        fine += 1
        o += 3
    sx, dx_ = punta_x, punta_x
    for yy in range(punta_y, min(h, punta_y + 3)):
        for xx in range(max(0, punta_x - 2), min(w, punta_x + 17)):
            o = (yy * w + xx) * 3
            if a[o:o + 3] != b[o:o + 3]:
                sx, dx_ = min(sx, xx), max(dx_, xx)
    if dx_ - sx + 1 >= 10:
        punta_x, punta_y = (sx + dx_) // 2, punta_y + 11
    else:
        punta_x, punta_y = (punta_x + fine) // 2, punta_y + 1
    # ! ONLY A SMALL CORRECTION: a first changed pixel far away is something
    # else that changed (a control lit up under the pointer), not the tip.
    # ! QEMU's SHORTFALL IS THE SAME IN x AND y, and at 32 bits it is 20 or 30
    # (ExPackage's Procedi missed by 20 on 20 November 2026): that one is
    # trusted up to 40, anything else only up to 15. Give or take 2 (30
    # November 2026: (19,18) in the Terminal at 32 bits was left uncorrected).
    global ULTIMA_CORREZIONE
    ddx, ddy = tx - punta_x, ty - punta_y
    if (ddx, ddy) != (0, 0) and ((abs(ddx) <= 15 and abs(ddy) <= 15) or
                                 (0 < ddx <= 40 and 0 < ddy <= 40 and abs(ddx - ddy) <= 2)):
        mon.rapidi(["mouse_move %d %d" % (ddx - spinto, ddy - spinto)], passo=0.05)
        ULTIMA_CORREZIONE = (ddx, ddy)
    elif spinto:
        mon.rapidi(["mouse_move -3 -3"], passo=0.05)
    elif foglio and ULTIMA_CORREZIONE:
        # ! WHILE ROWS ARE DRAGGED the sheet beside the pointer changes too,
        # and its pixels come first: the shortfall of this run is used
        # (puntaf:, 3 December 2026 - the D12 step of prova_rettangolo)
        mon.rapidi(["mouse_move %d %d" % ULTIMA_CORREZIONE], passo=0.05)
        return ULTIMA_CORREZIONE
    return (tx - punta_x, ty - punta_y)


def punta(mon, testo, dx=0, dy=0, n=0, zona=None, foglio=False):
    """`punta:<text>[|dx,dy[,n[,x0,y0,x1,y1]]]`: the pointer on the middle of
    a string drawn on the screen (the n-th from the top, 0 = the first, only
    inside the box x0,y0-x1,y1 if given), plus dx, dy.

    ! BY NAME, NOT BY POSITION (30 October 2026): the desktop and the file
    manager's tree got new entries, and the tests that clicked at fixed rows
    clicked the wrong thing. tools/trova_testo.py reads the glyphs.
    """
    import trova_testo
    foto = "/tmp/exos/punta%s.ppm" % ISTANZA
    mon.rapidi(["mouse_move -600 -600"] * 5, passo=0.05)
    time.sleep(0.5)
    w, h, a = foto_attesa(mon, foto)
    dove = trova_testo.trova(w, h, a, testo, tutti=n > 0, zona=zona)
    if len(dove) <= n:
        os.replace(foto, "/tmp/exos/punta%s-manca.ppm" % ISTANZA)
        print("PUNTA: %r non c'e' sullo schermo (vedi /tmp/exos/punta%s-manca.ppm)"
              % (testo, ISTANZA))
        return False
    x, y = dove[n]
    tx = max(0, min(w - 1, x + len(testo) * 8 // 2 + dx))
    ty = max(0, min(h - 1, y + 8 + dy))
    c = vai(mon, tx, ty, a, foglio)
    print("PUNTA: %r in (%d,%d), puntatore in (%d,%d), %s"
          % (testo, x, y, tx, ty, "corretto di (%d,%d)" % c if c else "non lo vedo"))
    return True


def main():
    os.makedirs("/tmp/exos", exist_ok=True)
    for p in (MON, SER):
        if os.path.exists(p):
            os.remove(p)

    # EXOS_NO_FLOPPY=1 avvia SENZA floppy: serve a provare un sistema
    # installato su disco, dove il floppy non deve esserci affatto —
    # lasciarlo attaccato proverebbe una cosa diversa da quella voluta.
    senza_floppy = os.environ.get("EXOS_NO_FLOPPY")
    supporto = ([] if senza_floppy
                else ["-drive", "file=%s,format=raw,if=floppy" % IMG])

    # EXOS_CDROM=<iso> avvia DAL CD (El Torito, emulazione floppy). Serve da
    # quando il CD di EX-OS e' avviabile: senza, l'unico modo di provarlo
    # era uno script a parte, e uno script a parte non ha la mappa dei
    # tasti — le maiuscole vanno mandate come "shift-x" e chi lo rifa' a
    # mano se ne dimentica, con il risultato che "-L" arriva come "-".
    cdrom = os.environ.get("EXOS_CDROM")

    # EXOS_NET_SOCKET="listen:PORTA" oppure "connect:PORTA" mette la scheda
    # su una LAN virtuale condivisa con un'altra istanza di QEMU, senza NAT
    # e senza gateway: due macchine e un cavo, che e' esattamente cio' che
    # serve per provare le risposte.
    peer = os.environ.get("EXOS_NET_SOCKET")
    rete = []
    if peer:
        modo, _, porta = peer.partition(":")
        # ! IL MAC VA DATO DIVERSO A OGNI ISTANZA. QEMU ne assegna uno
        # predefinito uguale per tutti, e due host con lo stesso indirizzo
        # sulla stessa LAN fanno passare un test ARP che non prova niente:
        # qualunque risposta sembra quella giusta. EXOS_MAC lo distingue.
        mac = os.environ.get("EXOS_MAC")
        # EXOS_NIC chooses the card (8 November 2026): e1000 for the TCP
        # tests (tools/prova-invio), whose 16 KB ne2k ring would be the limit
        dev = os.environ.get("EXOS_NIC", "ne2k_pci") + ",netdev=n0" + (",mac=" + mac if mac else "")
        rete = ["-netdev", "socket,id=n0,%s=:%s" % (
                    "listen" if modo == "listen" else "connect", porta),
                "-device", dev]

    qemu = subprocess.Popen([
        # EXOS_QEMU sceglie l'emulatore: per EX-OS a 64 bit serve
        # qemu-system-x86_64 (@EXOS-64). Di serie quello di sempre.
        os.environ.get("EXOS_QEMU", "qemu-system-i386"),
    ] + supporto + [
        # EXOS_RAM: 32 MB bastano a tutto il sistema, ma non a caricare cc1
        # — che da solo pesa 40 MB. Il caricamento ELF e' a richiesta,
        # quindi non serve che ci stia tutto insieme, ma serve spazio per
        # le pagine che tocca davvero mentre lavora.
        "-m", os.environ.get("EXOS_RAM", "32M"),
        "-boot", "d" if cdrom else ("c" if senza_floppy else "a"),
        "-display", "none",
        "-serial", "file:%s" % SER,
        "-monitor", "unix:%s,server,nowait" % MON,
        # (0.340) the CMOS clock in local time, as on a real PC: EX-OS
        # turns it into UTC with its zone. An -rtc in EXOS_QEMU_EXTRA wins.
        "-rtc", "base=localtime",
    ] + ([] if os.environ.get("EXOS_RIAVVIO") else ["-no-reboot"]) + rete + (["-cdrom", cdrom] if cdrom else [])
      + (os.environ.get("EXOS_QEMU_EXTRA", "").split() if os.environ.get("EXOS_QEMU_EXTRA") else []), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    try:
        mon = Monitor(MON)

        # Attendi che la shell sia arrivata al prompt: il marker e' la riga
        # di dump dello scheduler stampata subito dopo sched_start.
        # Due marker alternativi: "sblocco IRQ0" e' un klog INFO e sparisce
        # con verboseboot=0, quindi si accetta anche il prompt della shell,
        # che c'e' in entrambe le modalita'.
        marca = os.environ.get("EXOS_MARCA", "")
        deadline = time.time() + 90
        # ! THE BOOT LOGO (kernel 0.378, voce 150): with logo = 1 the CD
        # starts the desktop and an installed disk the graphical login, and
        # the tests type into a shell. Esc while the logo is up is "this time
        # in text", as a person would press it; kbd.drv eats it. EXOS_LOGO=1
        # leaves the logo alone (tools/prova_logo.sh).
        esc = os.environ.get("EXOS_LOGO", "") != "1"
        while time.time() < deadline:
            if os.path.exists(SER):
                with open(SER, "r", errors="replace") as fh:
                    txt = fh.read()
                if esc and "LOGO: acceso" in txt and "LOGO: tolto" not in txt:
                    # ! UNTIL IT GOES, marker or not: kbd.drv may not be
                    # there yet when the first Esc arrives
                    # ! EVERY 0.3 s, NOT THROUGH tasti(): its drain waits the
                    # monitor's 2 s timeout, one Esc every 2.5 s, and on the
                    # CD sh decides about 2 s after kbd.drv is up - the Esc
                    # came late, the desktop started and the commands typed
                    # by the test went nowhere (prova_spazio_dischi, 3
                    # December 2026). The answers are drained after the loop.
                    try:
                        mon.sock.sendall(b"sendkey esc\n")
                    except Exception:
                        pass
                    time.sleep(0.3)
                    continue
                # ! IL MARCATORE SI PUO' SCEGLIERE, e serve davvero: un
                # sistema INSTALLATO non arriva al prompt della shell, si
                # ferma su «nome utente:» finche' non si e' creato il primo
                # utente. Con i soli marcatori d'avvio questa funzione
                # rinuncia dopo novanta secondi e non manda MAI i comandi —
                # e il sintomo e' «la macchina non risponde», che non
                # somiglia a «sto aspettando la riga sbagliata».
                #
                #     EXOS_MARCA="nome utente:" python3 tools/qemu_drive.py ...
                if marca:
                    if marca in txt:
                        break
                elif "sblocco IRQ0" in txt or "ex-os" in txt:
                    break
            time.sleep(0.5)
        else:
            print("TIMEOUT: la shell non ha raggiunto il prompt")
            return 1
        if esc:
            mon.drain()

        time.sleep(1.0)
        mark = os.path.getsize(SER)
        dove = mark     # aspetta: looks for its text after here

        # Sintassi argomenti: "comando" oppure "comando@attesa_secondi"
        # (attesa 0 = type-ahead: manda il comando successivo senza
        # aspettare che il precedente finisca).
        # Sintassi: "comando@secondi". Una 'n' davanti ai secondi
        # ("cmd@n2") manda i tasti SENZA Invio — vedi typeline().
        presi = {}      # prendi: NAME -> text, put in later as {NAME}
        for arg in sys.argv[1:] or ["help"]:
            for k, v in presi.items():
                arg = arg.replace("{" + k + "}", v)
            cmd, _, delay = arg.partition("@")
            invio = not delay.startswith("n")
            if not invio:
                delay = delay[1:]
            # «cmd@~secondi»: aspetta che la shell torni al prompt, al piu'
            # quei secondi (1 ottobre 2026, Exilla). Un programma che puo'
            # metterci un quarto d'ora o cadere in due secondi — Firefox —
            # con l'attesa fissa costava sempre il quarto d'ora.
            al_prompt = delay.startswith("~")
            if al_prompt:
                delay = delay[1:]
            wait = float(delay) if delay else 4.0
            print("--- invio %r (attesa %.1fs%s)"
                  % (cmd, wait, "" if invio else ", senza Invio"))
            # `foto:/percorso.ppm` non manda niente alla macchina: chiede a
            # QEMU un'istantanea dello schermo. Serve alle prove sul video,
            # dove cio' che conta non e' il testo sulla seriale ma la
            # RISOLUZIONE — 720x400 in modo testo, 320x200 in modo 13h — e
            # quella e' scritta nell'intestazione del PPM. E' un numero,
            # non un'impressione.
            # `mon:<comando>` manda un comando al monitor di QEMU invece che
            # alla shell. Serve a INIETTARE input dall'esterno — `mouse_move
            # 10 5`, `mouse_button 1` — cioe' a provare un driver di input
            # con numeri decisi qui e verificabili la' dentro.
            # ! PIU' COMANDI IN UN `mon:` SOLO, separati da «;», e servono
            # davvero: un DOPPIO CLIC e' due pressioni entro qualche decimo
            # di secondo, e un `mon:` per conto suo ne costa PIU' DI DUE —
            # non per il `settle`, ma perche' drain() aspetta il timeout del
            # socket. Dentro un argomento solo si passa da rapidi(), che
            # scrive e basta: un decimo di secondo l'uno, che e' quanto
            # separa davvero due clic di una mano.
            # `monr:` e' come `mon:` con piu' comandi, ma uno ogni 10 ms: e'
            # un mouse MOSSO IN FRETTA, cento pacchetti al secondo, come una
            # mano vera. Serve a provare chi riceve i movimenti piu' veloce
            # di quanto riesca a disegnarli (Pennello, 28 settembre 2026).
            prima = 0
            if cmd.startswith("monr:"):
                mon.rapidi([z.strip() for z in cmd[5:].split(";")], passo=0.01)
            elif cmd.startswith("mon:"):
                pezzi = [z.strip() for z in cmd[4:].split(";")]
                if len(pezzi) == 1:
                    mon.cmd(pezzi[0], settle=0.25)
                else:
                    mon.rapidi(pezzi)
            # `regs:/percorso` accoda a quel file i registri della CPU (info
            # registers): ripetuto, e' un campionatore povero di chi sta
            # girando — l'EIP e il CR3 dicono quale programma e dove.
            # `mona:/percorso=comando` manda un comando al monitor e ACCODA la
            # risposta a quel file: `mona:/tmp/x.txt=info cpus`. E' il modo di
            # chiedere a QEMU che cosa vede lui (i processori, i registri di
            # tutti), invece di credere a cio' che il sistema dice di se'.
            elif cmd.startswith("mona:"):
                dove, _, comando = cmd[5:].partition("=")
                with open(dove, "a") as fh:
                    fh.write(mon.cmd(comando, settle=0.3) + "\n====\n")
            elif cmd.startswith("regs:"):
                with open(cmd[5:], "a") as fh:
                    fh.write(mon.cmd("info registers", settle=0.05) + "\n====\n")
            elif cmd.startswith("foto:"):
                mon.cmd("screendump " + cmd[5:], settle=0.8)
            # `raffica:/percorso|n|passo`: n screendumps one every `passo`
            # seconds (/percorso000.ppm, 001, ...), without draining the
            # monitor in between (drain() costs its 2 s timeout): what is on
            # the screen for a moment - the white flashes of voce 95 - is
            # caught only by many pictures close together.
            elif cmd.startswith("raffica:"):
                # ! NOT `dove`: that is where aspetta: has got to
                radice, n, passo = (cmd[8:].split("|") + ["100", "0.2"])[:3]
                for i in range(int(n)):
                    mon.sock.sendall(("screendump %s%03d.ppm\n" % (radice, i)).encode())
                    time.sleep(float(passo))
                time.sleep(1.0)
                mon.drain()
            # `punta:<testo>[|dx,dy[,n[,x0,y0,x1,y1]]]`: il puntatore sopra una scritta
            # dello schermo, cercata nei pixel (vedi punta()).
            # `puntaf:` the same while rows are dragged (see vai(), foglio)
            elif cmd.startswith("punta:") or cmd.startswith("puntaf:"):
                f = cmd.startswith("puntaf:")
                testo, _, opz = cmd[7 if f else 6:].partition("|")
                v = [int(z) for z in opz.split(",")] if opz else []
                v += [0] * (3 - len(v))
                punta(mon, testo, v[0], v[1], v[2],
                      tuple(v[3:7]) if len(v) >= 7 else None, f)
            # `vai:x,y`: il puntatore in (x,y), controllato e corretto (vai()).
            elif cmd.startswith("vai:"):
                x, y = (int(z) for z in cmd[4:].split(","))
                c = vai(mon, x, y)
                print("VAI: (%d,%d), %s" % (x, y, "corretto di (%d,%d)" % c if c else "non lo vedo"))
            elif cmd.startswith("key:"):
                mon.tasti(cmd[4:].split(","))
            # `aspetta:TESTO@secondi` sends nothing: it waits until TESTO
            # shows on the serial after the last text it found, at most those
            # seconds (1/12/2026, mkhd.sh: the installer's copy got longer
            # than the fixed 90 s and the passwords were typed into it).
            elif cmd.startswith("prendi:"):
                # `prendi:NAME=regex@s` (16 December 2026, voce 184): the
                # regex's first group, the first match on the serial after
                # the last aspetta:/prendi:, waited for up to s seconds;
                # later arguments get it where they say {NAME} - a pid the
                # machine chose, which no script can know in advance
                import re
                nome, _, rx = cmd[7:].partition("=")
                fine = time.time() + wait
                m = None
                while time.time() < fine and m is None:
                    with open(SER, "rb") as fh:
                        fh.seek(dove)
                        m = re.search(rx.encode(), fh.read())
                    if m is None: time.sleep(0.5)
                if m is not None:
                    presi[nome] = m.group(1).decode("latin-1")
                    dove += m.end()
                print("    %s = %r" % (nome, presi.get(nome, "NON TROVATO")))
                continue
            elif cmd.startswith("aspetta:"):
                testo = cmd[8:].encode()
                fine = time.time() + wait
                trovato = False
                while time.time() < fine:
                    with open(SER, "rb") as fh:
                        fh.seek(dove)
                        k = fh.read().find(testo)
                    if k >= 0:
                        dove += k + len(testo)
                        trovato = True
                        break
                    time.sleep(0.5)
                print("    %s %r" % ("trovato" if trovato else "NON TROVATO", cmd[8:]))
                time.sleep(0.5)
                continue
            else:
                with open(SER, "r", errors="replace") as fh:
                    prima = fh.read().count("ex-os")
                mon.typeline(cmd, invio)
            if al_prompt:
                fine = time.time() + wait
                time.sleep(1.0)
                while time.time() < fine:
                    with open(SER, "r", errors="replace") as fh:
                        if fh.read().count("ex-os") > prima:
                            break
                    time.sleep(1.0)
                time.sleep(1.0)
            else:
                time.sleep(wait)

        print("=== info pic ===")
        print(mon.cmd("info pic", settle=0.6))
        print("=== info registers ===")
        print(mon.cmd("info registers", settle=0.6))

        # EXOS_ATTESA_FINALE tiene viva la macchina dopo l'ultimo comando:
        # serve all'istanza che fa da CONTROPARTE, che deve restare accesa
        # mentre l'altra la interroga.
        finale = float(os.environ.get("EXOS_ATTESA_FINALE", "0"))
        if finale > 0:
            time.sleep(finale)

        with open(SER, "r", errors="replace") as fh:
            fh.seek(mark)
            print("=== seriale dal prompt in poi ===")
            print(fh.read())
    finally:
        qemu.kill()
        qemu.wait()
    return 0


if __name__ == "__main__":
    sys.exit(main())
