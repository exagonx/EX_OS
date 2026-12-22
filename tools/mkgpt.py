#!/usr/bin/env python3
# =============================================================================
# tools/mkgpt.py out.img esp.img - a disk with a GPT and one EFI partition
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Voce 192. Protective MBR, primary table at 1-33, the partition at sector 2048,
# the backup table at the end (UEFI Specification 2.10, chapter 5). No sfdisk
# or sgdisk needed on the machine that builds.
# =============================================================================
import struct
import sys
import uuid
import zlib

fuori, esp = sys.argv[1:3]
dati = open(esp, 'rb').read()
assert len(dati) % 512 == 0
n = len(dati) // 512
primo, ultimo = 2048, 2048 + n - 1
tot = (ultimo + 1 + 33 + 2047) // 2048 * 2048
mbr = bytearray(512)
mbr[446:462] = struct.pack('<B3sB3sII', 0, b'\x00\x02\x00', 0xEE, b'\xff\xff\xff', 1, tot - 1)
mbr[510:512] = b'\x55\xaa'
voce = uuid.UUID('c12a7328-f81f-11d2-ba4b-00a0c93ec93b').bytes_le + uuid.uuid4().bytes_le
voce += struct.pack('<QQQ', primo, ultimo, 0) + 'EX-OS UEFI'.encode('utf-16-le').ljust(72, b'\0')
voci = voce.ljust(128 * 128, b'\0')
disco = uuid.uuid4().bytes_le


def testata(qui, altra, tabella):
    def t(crc):
        return struct.pack('<8sIIIIQQQQ16sQIII', b'EFI PART', 0x10000, 92, crc, 0, qui, altra, 34, tot - 34,
                           disco, tabella, 128, 128, zlib.crc32(voci))
    return t(zlib.crc32(t(0))).ljust(512, b'\0')


with open(fuori, 'wb') as f:
    f.truncate(tot * 512)
    f.write(mbr + testata(1, tot - 1, 2) + voci)
    f.seek(primo * 512)
    f.write(dati)
    f.seek((tot - 33) * 512)
    f.write(voci + testata(tot - 1, 1, tot - 33))
