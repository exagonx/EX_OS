/* =============================================================================
 * lib/include/wctype.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * <wctype.h> — classificare un carattere largo.
 *
 * Every character of Unicode, with the answers of glibc's C.UTF-8 (listabug
 * L7, 23 December 2026: lib/libc_unicode.c, tables made by
 * tools/unicode-tabelle.py). ! ABOVE 127 ONLY WHEN LC_CTYPE IS UTF-8, as on
 * Linux: setlocale(LC_ALL, "") with LANG=C.UTF-8 (the desktop sets it); in
 * "C" what is above 127 is no letter and has no other case.
 * ============================================================================= */

#ifndef EXOS_WCTYPE_H
#define EXOS_WCTYPE_H

#include "wchar.h"

/* ! extern "C": senza, dal C++ i nomi escono decorati e non si collegano
 * (la libstdc++ con wchar_t chiamava «wctype(char const*)»). */
#ifdef __cplusplus
extern "C" {
#endif

int    iswalnum(wint_t c);
int    iswalpha(wint_t c);
int    iswblank(wint_t c);
int    iswcntrl(wint_t c);
int    iswdigit(wint_t c);
int    iswgraph(wint_t c);
int    iswlower(wint_t c);
int    iswprint(wint_t c);
int    iswpunct(wint_t c);
int    iswspace(wint_t c);
int    iswupper(wint_t c);
int    iswxdigit(wint_t c);

wint_t towlower(wint_t c);
wint_t towupper(wint_t c);

/* Le classi e le trasformazioni per nome («alpha», «tolower»), come le vuole
 * <cwctype> della libstdc++ quando ha wchar_t. Un valore e'
 * l'indice della classe, 0 se il nome non e' noto. */
typedef unsigned int wctype_t;
typedef unsigned int wctrans_t;
wctype_t  wctype(const char *nome);
int       iswctype(wint_t c, wctype_t classe);
wctrans_t wctrans(const char *nome);
wint_t    towctrans(wint_t c, wctrans_t t);

#ifdef __cplusplus
}
#endif

#endif /* EXOS_WCTYPE_H */
