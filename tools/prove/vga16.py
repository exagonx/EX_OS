#!/usr/bin/env python3
"""tools/prove/vga16.py iso 32|64 dir [font8x16.c] - run by tools/prova_vga16.sh

The console in 640x480, 16 colours, by registers (voce 184 step E). Two boots
of the CD at once: Stage 2 told "vga", and Stage 2 told a resolution no card
has. In each the logo is up in 640x480, Esc brings the text, and the text on
the screen, read back with the kernel's own font, must be what the serial port
got: a scroll cut in two by another program leaves pieces of old rows there.
"""
import os, re, socket, struct, subprocess, sys, threading, time
from PIL import Image

iso, arch, dove, font = sys.argv[1:5]
QEMU = 'qemu-system-x86_64' if arch == '64' else 'qemu-system-i386'

cfg = []

def cd(nome, modo):
    b = bytearray(open(iso, 'rb').read())
    i, n = -1, 0
    while (i := b.find(b'SVGAMODE', i + 1)) >= 0:
        if b[i + 8] <= 5 and b[i + 27:i + 35] == b'RAMDISCO':
            b[i + 8] = modo
            b[i + 21:i + 25] = struct.pack('<HH', 1234, 777)
            n += 1
    if modo == 5:           # kernel.cfg says the same, and the kernel must agree
        b = b.replace(b'# svga      = 800x600', b'svga        = vga    ')
    if n == 0: sys.exit("nel CD non c'e' SVGAMODE")
    if modo == 5: cfg.append(b'svga        = vga    ' in b and b'svga        = vga' or b'')
    f = '%s/%s.iso' % (dove, nome)
    open(f, 'wb').write(b)
    return f

def lettere():
    s = open(font, encoding='latin-1').read()
    s = re.sub(r'/\*.*?\*/', '', s[s.index('font8x16['):], flags=re.S)
    v = [int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]{2})\b', s[s.index('{'):])][:4096]
    g = {}
    for c in range(32, 127): g.setdefault(tuple(v[c * 16:c * 16 + 16]), chr(c))
    return g

def righe(f, g):
    im = Image.open(f).convert('L'); w, h = im.size; p = im.load(); o = []
    for y in range(0, h - 15, 16):
        o.append(''.join(g.get(tuple(sum((p[x + b, y + r] > 40) << (7 - b) for b in range(8))
                                     for r in range(16)), '?') for x in range(0, w - 7, 8)).rstrip())
    return o, w // 8

def blu(d):
    try: im = Image.open(d + '/logo.ppm').convert('RGB'); im.load()
    except Exception: return 0
    c = im.getcolors(1 << 20)
    return im.size == (640, 480) and 4 < len(c) <= 16 and sum(n for n, z in c if z[2] > 150) > 3000

def prova(nome, modo, g, esiti):
    d = '%s/%s' % (dove, nome); os.makedirs(d, exist_ok=True)
    ser, mon = d + '/ser', d + '/mon'
    for f in (ser, d + '/logo.ppm'):
        if os.path.exists(f): os.unlink(f)
    p = subprocess.Popen([QEMU, '-m', '512', '-smp', '2' if modo == 5 else '1', '-boot', 'd', '-display', 'none', '-cdrom', cd(nome, modo),
                          '-serial', 'file:' + ser, '-monitor', 'unix:%s,server,nowait' % mon])
    ok = lambda c, t: esiti.append((bool(c), '%s: %s' % (nome, t)))
    try:
        time.sleep(1.5); m = socket.socket(socket.AF_UNIX); m.connect(mon); m.settimeout(.05)
        def k(c, t):
            m.sendall((c + '\n').encode()); time.sleep(t)
            try: m.recv(65536)
            except OSError: pass
        t0, fine, foto = time.time(), 0, 0
        while time.time() - t0 < 80:
            x = open(ser, errors='replace').read() if os.path.exists(ser) else ''
            if 'LOGO: acceso' in x and 'LOGO: tolto' not in x:
                if foto < 12 and not blu(d):     # the picture is still being drawn: again
                    k('screendump %s/logo.ppm' % d, .3); foto += 1
                    continue
                k('sendkey esc', .3)
            elif 'LOGO: tolto' in x:
                fine = fine or time.time()
                if time.time() - fine > 9: break
            time.sleep(.3)
        k('screendump %s/testo.ppm' % d, 1)
        x = re.sub(r'\x1b\[[0-9;?]*[A-Za-z]', '', open(ser, errors='replace').read()).replace('\r', '')
        ok('640x480 a 16 colori, per registri' in x, 'il kernel ha messo il modo')
        ok(blu(d), 'il logo, in non piu\' di 16 colori')
        # a line being written this very moment is not a leftover: leftovers are
        # still there, the same, in every picture of the next seconds
        storte = None
        for _ in range(4):
            x = re.sub(r'\x1b\[[0-9;?]*[A-Za-z]', '', open(ser, errors='replace').read()).replace('\r', '')
            R, col = righe(d + '/testo.ppm', g)
            S = {l[i:i + col].rstrip() for l in x.split('\n') for i in range(0, max(1, len(l)), col)}
            s = [r for r in R if r.strip('_ ?') and r not in S]
            storte = s if storte is None else [r for r in storte if r in s]
            if not storte: break
            k('screendump %s/testo.ppm' % d, 1)
        ok(col == 80 and len([r for r in R if r]) > 15 and not storte,
           'il testo dello schermo e\' quello della seriale' + ''.join('\n        | ' + r for r in storte[:4]))
        if modo == 5: ok('svga=' not in x and b'svga        = vga' in cfg[0], 'kernel.cfg svga = vga, e il kernel e\' d\'accordo')
        if modo == 5: ok('SMP: 2 processori' in x, 'due processori al lavoro')     # both draw, one screen
        ok('PANIC' not in x, 'nessun panic')
    except Exception as e:
        ok(0, 'errore: %r' % e)
    finally:
        p.terminate(); p.wait()
        os.unlink('%s/%s.iso' % (dove, nome))

g, esiti = lettere(), []
fili = [threading.Thread(target=prova, args=(n, m, g, esiti)) for n, m in (('vga', 5), ('manca', 4))]
for f in fili: f.start()
for f in fili: f.join()
for c, t in sorted(esiti, key=lambda e: e[1]): print('  [%s] %s' % ('OK' if c else 'NO', t))
print('%d su %d' % (sum(c for c, _ in esiti), len(esiti)))
sys.exit(0 if len(esiti) == 10 and all(c for c, _ in esiti) else 1)
