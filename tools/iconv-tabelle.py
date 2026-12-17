#!/usr/bin/env python3
# =============================================================================
# tools/iconv-tabelle.py - the single-byte code pages of iconv
#
# Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
# SPDX-License-Identifier: GPL-2.0-or-later
#
#     python3 tools/iconv-tabelle.py > lib/libc_iconv_tabelle.h
#
# The upper halves (0x80-0xFF) of the ISO-8859 parts, the Windows-125x code
# pages, KOI8-R/U and the DOS pages 850 and 866, from Python's own codecs
# (made from the Unicode Consortium's mapping files): typed by hand, one
# wrong number in 3,000 would never be seen (voce 180 H). A byte the code
# page leaves out is 0. ISO-8859-1, ISO-8859-15, Windows-1252 and CP437 stay
# in lib/libc_iconv.c, written before.
# =============================================================================
import codecs

# (Python's codec, the names iconv_open takes: upper case, no '-' or '_')
PAGINE = [
    ("iso8859_2",  "ISO88592 LATIN2 L2"),
    ("iso8859_3",  "ISO88593 LATIN3 L3"),
    ("iso8859_4",  "ISO88594 LATIN4 L4"),
    ("iso8859_5",  "ISO88595 CYRILLIC"),
    ("iso8859_6",  "ISO88596 ARABIC"),
    ("iso8859_7",  "ISO88597 GREEK"),
    ("iso8859_8",  "ISO88598 HEBREW"),
    ("iso8859_9",  "ISO88599 LATIN5 L5"),
    ("iso8859_10", "ISO885910 LATIN6 L6"),
    ("iso8859_11", "ISO885911 TIS620"),
    ("iso8859_13", "ISO885913 LATIN7 L7"),
    ("iso8859_14", "ISO885914 LATIN8 L8"),
    ("iso8859_16", "ISO885916 LATIN10 L10"),
    ("cp1250",     "WINDOWS1250 CP1250"),
    ("cp1251",     "WINDOWS1251 CP1251"),
    ("cp1253",     "WINDOWS1253 CP1253"),
    ("cp1254",     "WINDOWS1254 CP1254"),
    ("cp1255",     "WINDOWS1255 CP1255"),
    ("cp1256",     "WINDOWS1256 CP1256"),
    ("cp1257",     "WINDOWS1257 CP1257"),
    ("cp1258",     "WINDOWS1258 CP1258"),
    ("koi8_r",     "KOI8R"),
    ("koi8_u",     "KOI8U"),
    ("cp850",      "CP850 IBM850"),
    ("cp866",      "CP866 IBM866"),
]

print("/* lib/libc_iconv_tabelle.h - written by tools/iconv-tabelle.py, do not edit.")
print(" * The upper halves (0x80-0xFF) of iconv's single-byte code pages, from")
print(" * Python %s's codecs; 0 = a byte the code page leaves out. */" % ".".join(map(str, __import__("sys").version_info[:3])))
print("typedef struct { const char *nomi; unsigned short alto[128]; } IcPagina;")
print("static const IcPagina ic_pagine[] = {")
for cod, nomi in PAGINE:
    v = []
    for b in range(0x80, 0x100):
        try:
            u = bytes([b]).decode(cod)
            v.append(ord(u) if len(u) == 1 else 0)
        except UnicodeDecodeError:
            v.append(0)
    # the low half must be ASCII, as the decoder assumes
    for b in range(0x80):
        assert bytes([b]).decode(cod) == chr(b), (cod, b)
    print('    { " %s ", {' % nomi)
    for i in range(0, 128, 8):
        print("        " + ", ".join("0x%04X" % x for x in v[i:i + 8]) + ",")
    print("    } },")
print("};")
