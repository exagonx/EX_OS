#!/usr/bin/env python3
# =============================================================================
# tools/unicode-tabelle.py - the Unicode tables of the libc (listabug L7)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     tools/unicode-tabelle.py [VERSION [DIRECTORY]]
#
# Writes lib/libc_unicode_tabelle.h: what iswalpha and its family, towupper,
# towlower and wcwidth know of every character. The data are the Unicode
# Character Database's (https://www.unicode.org/Public/VERSION/ucd/, Unicode
# License v3), taken from DIRECTORY or downloaded there (default:
# $EXOS_FUORI/sorgenti-terzi/ucd-VERSION). A new Unicode: run it with the new
# number, then tools/prova_testo.sh.
#
# ! THE DEFINITIONS ARE GLIBC'S (its localedata/unicode-gen), so a program
# gets the answers it gets on Linux: digits that are not ASCII's are letters,
# punctuation is all that is visible and neither letter nor digit, the
# no-break spaces are not spaces.
#
# The table has three levels, 16 characters to a block: U_ALTO[c >> 9],
# U_MEDIO[that * 32 + (c >> 4 & 31)], U_BASSO[that * 16 + (c & 15)] is the
# line of U_TIPI with the classes, the columns and the distance of the other
# case.
# =============================================================================
import os, subprocess, sys

VER = sys.argv[1] if len(sys.argv) > 1 else '18.0.0'
FUORI = os.environ.get('EXOS_FUORI') or os.path.expanduser('~/ex_os')
D = sys.argv[2] if len(sys.argv) > 2 else FUORI + '/sorgenti-terzi/ucd-' + VER
QUI = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
USCITA = os.environ.get('USCITA') or QUI + '/lib/libc_unicode_tabelle.h'
N = 0x110000

os.makedirs(D, exist_ok=True)
for f in ('UnicodeData', 'DerivedCoreProperties', 'EastAsianWidth'):
    p = '%s/%s.txt' % (D, f)
    if not os.path.exists(p):
        subprocess.run(['curl', '-sSfL', '-o', p + '.parte',
                        'https://www.unicode.org/Public/%s/ucd/%s.txt' % (VER, f)], check=True)
        os.rename(p + '.parte', p)

def proprieta(f, quali):
    s = set()
    for l in open('%s/%s.txt' % (D, f), encoding='utf-8'):
        a = [x.strip() for x in l.split('#')[0].split(';')]
        if len(a) > 1 and a[1] in quali:
            e = a[0].split('..')
            s.update(range(int(e[0], 16), int(e[-1], 16) + 1))
    return s

cat, su, giu, controllo, fisso = {}, {}, {}, set(), set()
for l in open(D + '/UnicodeData.txt', encoding='utf-8'):
    c = l.split(';')
    n = int(c[0], 16)
    if c[1].endswith(', First>'):
        da = n
        continue
    for x in range(da, n + 1) if c[1].endswith(', Last>') else (n,):
        cat[x] = c[2]
    if c[1] == '<control>': controllo.add(n)
    if '<noBreak>' in c[5]: fisso.add(n)
    if c[12]: su[n] = int(c[12], 16)
    if c[13]: giu[n] = int(c[13], 16)

alfa   = proprieta('DerivedCoreProperties', {'Alphabetic'})
piccole = proprieta('DerivedCoreProperties', {'Lowercase'})
grandi = proprieta('DerivedCoreProperties', {'Uppercase'})
larghi = proprieta('EastAsianWidth', {'W', 'F'}) | set(range(0x3248, 0x3250))
invisibili = proprieta('DerivedCoreProperties', {'Default_Ignorable_Code_Point'})

ALPHA, UPPER, LOWER, PUNCT, SPACE, CNTRL, PRINT, GRAPH, BLANK = (1 << i for i in range(9))

def tipo(c):
    k = cat.get(c)
    if k is None or k == 'Cs':                 # nobody, or half a surrogate pair
        return (0, -1, 0, 0)
    u, l = su.get(c, c), giu.get(c, c)
    lettera = c in alfa or (k == 'Nd' and not 0x30 <= c <= 0x39)
    spazio = c in (9, 10, 11, 12, 13) or (k in ('Zs', 'Zl', 'Zp') and c not in fisso)
    ctrl = c in controllo or k in ('Zl', 'Zp')
    f = 0
    if lettera: f |= ALPHA
    if l != c or (lettera and c in grandi): f |= UPPER
    if u != c or c == 0xDF or (lettera and c in piccole): f |= LOWER
    if spazio: f |= SPACE
    if c == 9 or (spazio and k == 'Zs'): f |= BLANK
    if ctrl: f |= CNTRL
    else: f |= PRINT
    if c not in controllo and not spazio:
        f |= GRAPH
        if not lettera and not 0x30 <= c <= 0x39: f |= PUNCT
    if c == 0: w = 0
    elif ctrl: w = -1
    elif c == 0xAD: w = 1
    elif k in ('Mn', 'Me') or (c in invisibili and c != 0x115F) or 0x1160 <= c <= 0x11FF or 0xD7B0 <= c <= 0xD7FB: w = 0
    else: w = 2 if c in larghi else 1
    return (f, w, l - c, u - c)

tipi, seq = {}, bytearray(N)
for c in range(N):
    seq[c] = tipi.setdefault(tipo(c), len(tipi))        # over 256 kinds: ValueError, a second byte
blocchi, uno = {}, []
for i in range(0, N, 16):
    uno.append(blocchi.setdefault(bytes(seq[i:i + 16]), len(blocchi)))
gruppi, alto = {}, []
for i in range(0, len(uno), 32):
    alto.append(gruppi.setdefault(tuple(uno[i:i + 32]), len(gruppi)))
if len(gruppi) > 255 or len(blocchi) > 65535: sys.exit('the levels do not fit any more')

def scrivi(f, v, w):
    for i in range(0, len(v), w): f.write('    ' + ','.join(str(x) for x in v[i:i + w]) + ',\n')

with open(USCITA, 'w', encoding='ascii') as f:
    f.write('''/* =============================================================================
 * lib/libc_unicode_tabelle.h - MADE BY tools/unicode-tabelle.py, not by hand
 *
 * From the Unicode Character Database %s. Copyright (c) 1991-2026 Unicode,
 * Inc., Unicode License v3 (https://www.unicode.org/license.txt).
 * SPDX-License-Identifier: GPL-2.0-or-later AND Unicode-3.0
 * ============================================================================= */
#define U_VERSIONE "%s"
#define U_ALPHA %d
#define U_UPPER %d
#define U_LOWER %d
#define U_PUNCT %d
#define U_SPACE %d
#define U_CNTRL %d
#define U_PRINT %d
#define U_GRAPH %d
#define U_BLANK %d
static const struct { unsigned short classi; signed char colonne; int giu, su; } U_TIPI[%d] = {
''' % (VER, VER, ALPHA, UPPER, LOWER, PUNCT, SPACE, CNTRL, PRINT, GRAPH, BLANK, len(tipi)))
    scrivi(f, ['{%d,%d,%d,%d}' % t for t in tipi], 6)
    f.write('};\nstatic const unsigned char U_ALTO[%d] = {\n' % len(alto)); scrivi(f, alto, 36)
    f.write('};\nstatic const unsigned short U_MEDIO[%d] = {\n' % (len(gruppi) * 32)); scrivi(f, [x for g in gruppi for x in g], 24)
    f.write('};\nstatic const unsigned char U_BASSO[%d] = {\n' % (len(blocchi) * 16)); scrivi(f, [x for b in blocchi for x in b], 32)
    f.write('};\n')
print('%s: Unicode %s, %d kinds, %d bytes' % (USCITA, VER, len(tipi),
      len(tipi) * 12 + len(alto) + len(gruppi) * 64 + len(blocchi) * 16))
