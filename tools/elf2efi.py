#!/usr/bin/env python3
# =============================================================================
# tools/elf2efi.py in.elf out.efi - the PE32+ a UEFI firmware loads (voce 192)
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# From a static ELF linked with bootloader/uefi/uefi.ld: .text (read, execute)
# and .data (read, write), page aligned, plus a .reloc with one empty block,
# which some firmwares want before they accept to move an image. The code must
# hold no absolute address: any R_X86_64_64/32 left by `ld -q` stops it here.
# =============================================================================
import struct
import sys

E = open(sys.argv[1], 'rb').read()
assert E[:5] == b'\x7fELF\x02', 'not a 64-bit ELF'
ingresso, _, shoff = struct.unpack_from('<QQQ', E, 24)
shes, shn, shstr = struct.unpack_from('<HHH', E, 58)
sez = [struct.unpack_from('<IIQQQQIIQQ', E, shoff + i * shes) for i in range(shn)]
nomi = sez[shstr][4]
nome = lambda s: E[nomi + s[0]:E.index(b'\0', nomi + s[0])].decode()
pezzi = {}
for s in sez:
    if s[1] == 4 and not nome(s).startswith('.rela.debug'):         # SHT_RELA
        for o in range(s[4], s[4] + s[5], 24):
            tipo = struct.unpack_from('<Q', E, o + 8)[0] & 0xffffffff
            if tipo in (1, 8, 10, 11):
                sys.exit('elf2efi: absolute address at 0x%x (%s): the PE could not be moved'
                         % (struct.unpack_from('<Q', E, o)[0], nome(s)))
    if nome(s) in ('.text', '.data'):
        dati = E[s[4]:s[4] + s[5]] if s[1] != 8 else b''
        pezzi[nome(s)] = (s[3], s[5], dati)
su = lambda n, a: (n + a - 1) // a * a
A, F = 4096, 512
fine = su(pezzi['.data'][0] + pezzi['.data'][1], A)
rel = struct.pack('<IIHH', 0, 12, 0, 0)
tab = [('.text', *pezzi['.text'], 0x60000020), ('.data', *pezzi['.data'], 0xC0000040), ('.reloc', fine, len(rel), rel, 0x42000040)]
testa = su(0x40 + 4 + 20 + 240 + 40 * len(tab), F)
corpo, righe, dove = b'', b'', testa
for n, va, vs, d, c in tab:
    d += b'\0' * (su(len(d), F) - len(d))
    righe += struct.pack('<8sIIIIIIHHI', n.encode(), vs, va, len(d), dove, 0, 0, 0, 0, c)
    corpo += d; dove += len(d)
t, dd = tab[0], tab[1]
opz = struct.pack('<HBBIIIII', 0x20B, 14, 0, su(t[2], F), su(dd[2], F), 0, ingresso, t[1])
opz += struct.pack('<QIIHHHHHHIIIIHHQQQQII', 0, A, F, 0, 0, 0, 0, 2, 0, 0, su(fine + len(rel), A), testa, 0,
                   10, 0x0160, 0x10000, 0x10000, 0, 0, 0, 16)       # subsystem 10 = EFI application; NX, moves
opz += b'\0' * 40 + struct.pack('<II', fine, len(rel)) + b'\0' * 80
coff = struct.pack('<HHIIIHH', 0x8664, len(tab), 0, 0, 0, len(opz), 0x0022)
assert len(opz) == 240
pe = b'MZ' + b'\0' * 58 + struct.pack('<I', 0x40) + b'PE\0\0' + coff + opz + righe
open(sys.argv[2], 'wb').write(pe + b'\0' * (testa - len(pe)) + corpo)
