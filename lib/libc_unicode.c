/* =============================================================================
 * lib/libc_unicode.c - letters, spaces, capitals and columns of every
 * character (listabug L7 and L20, 23 December 2026)
 * EX-OS -- Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Included by lib/libc.c. The tables: lib/libc_unicode_tabelle.h, made by
 * tools/unicode-tabelle.py with glibc's definitions.
 *
 * ! ABOVE 127 THE CLASSES ANSWER ONLY WITH LC_CTYPE IN UTF-8, as on Linux:
 * in "C" a program reads bytes, and 0xE8 of a file that is really UTF-8 is
 * half a letter, not a letter. The desktop sets LANG=C.UTF-8.
 * wcwidth answers in "C" too: whoever draws has the characters in hand.
 * ============================================================================= */
#include "libc_unicode_tabelle.h"

static unsigned int u_tipo(unsigned int c)
{
    if (c > 0x10FFFFu) c = 0x10FFFFu;           /* nobody lives there */
    return U_BASSO[U_MEDIO[U_ALTO[c >> 9] * 32u + ((c >> 4) & 31u)] * 16u + (c & 15u)];
}

static int u_classe(wint_t c, unsigned int quali)
{
    unsigned int u = (unsigned int)c;

    if (u >= 128u && !mb_utf8()) return 0;
    return (U_TIPI[u_tipo(u)].classi & quali) != 0;
}

int iswdigit(wint_t c)  { return (unsigned int)c - '0' < 10u; }
int iswxdigit(wint_t c) { return (unsigned int)c - '0' < 10u || ((unsigned int)c | 32u) - 'a' < 6u; }
int iswalpha(wint_t c)  { return u_classe(c, U_ALPHA); }
int iswalnum(wint_t c)  { return iswdigit(c) || u_classe(c, U_ALPHA); }
int iswblank(wint_t c)  { return u_classe(c, U_BLANK); }
int iswcntrl(wint_t c)  { return u_classe(c, U_CNTRL); }
int iswgraph(wint_t c)  { return u_classe(c, U_GRAPH); }
int iswlower(wint_t c)  { return u_classe(c, U_LOWER); }
int iswprint(wint_t c)  { return u_classe(c, U_PRINT); }
int iswpunct(wint_t c)  { return u_classe(c, U_PUNCT); }
int iswspace(wint_t c)  { return u_classe(c, U_SPACE); }
int iswupper(wint_t c)  { return u_classe(c, U_UPPER); }

wint_t towlower(wint_t c)
{
    unsigned int u = (unsigned int)c;

    if (u >= 128u && !mb_utf8()) return c;
    return (wint_t)(u + (unsigned int)U_TIPI[u_tipo(u)].giu);
}

wint_t towupper(wint_t c)
{
    unsigned int u = (unsigned int)c;

    if (u >= 128u && !mb_utf8()) return c;
    return (wint_t)(u + (unsigned int)U_TIPI[u_tipo(u)].su);
}

/* Columns on a terminal: 0 the marks that sit on the letter before, 2 the
 * wide East Asian ones and the emoji, -1 what is not printed or not assigned */
int wcwidth(wchar_t c)
{
    return U_TIPI[u_tipo((unsigned int)c)].colonne;
}
