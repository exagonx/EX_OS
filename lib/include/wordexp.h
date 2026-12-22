/* =============================================================================
 * lib/include/wordexp.h
 * EX-OS -- Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * <wordexp.h> -- a string expanded as the shell expands words (22 December
 * 2026, FileZilla). The code is in lib/libc_wordexp.c, static libc and
 * ld-exos.so. The numbers are glibc's.
 * ! KEEP IDENTICAL to the copy in lib/libc_wordexp.c.
 * ============================================================================= */
#ifndef EXOS_WORDEXP_H
#define EXOS_WORDEXP_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    size_t we_wordc;    /* how many words */
    char **we_wordv;    /* the words, after we_offs NULLs, ending with NULL */
    size_t we_offs;     /* NULLs to leave first (WRDE_DOOFFS) */
} wordexp_t;

#define WRDE_DOOFFS     (1 << 0)
#define WRDE_APPEND     (1 << 1)
#define WRDE_NOCMD      (1 << 2)    /* $( ) and ` ` refused: WRDE_CMDSUB */
#define WRDE_REUSE      (1 << 3)
#define WRDE_SHOWERR    (1 << 4)    /* the commands' stderr is kept */
#define WRDE_UNDEF      (1 << 5)    /* an unset name is WRDE_BADVAL */

#define WRDE_NOSPACE    1
#define WRDE_BADCHAR    2
#define WRDE_BADVAL     3
#define WRDE_CMDSUB     4
#define WRDE_SYNTAX     5

int  wordexp(const char *parole, wordexp_t *p, int flags);
void wordfree(wordexp_t *p);

#ifdef __cplusplus
}
#endif

#endif /* EXOS_WORDEXP_H */
