/* =============================================================================
 * lib/include/err.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * <err.h> — warn, warnx, err, errx e le forme v*: il messaggio col nome del programma.
 * Facciata sottile su libc.h, come gli altri header con i nomi standard.
 * ============================================================================= */

#ifndef EXOS_ERR_H
#define EXOS_ERR_H

#include "libc.h"

/* third-party code (EXOS_SOLO_POSIX) sees them here only, as on glibc */
#ifndef EXOS_ERR_DICHIARATI
#define EXOS_ERR_DICHIARATI
void    warn(const char *fmt, ...);
void    warnx(const char *fmt, ...);
void    err(int code, const char *fmt, ...) __attribute__((noreturn));
void    errx(int code, const char *fmt, ...) __attribute__((noreturn));
void    vwarn(const char *fmt, __builtin_va_list ap);
void    vwarnx(const char *fmt, __builtin_va_list ap);
void    verr(int code, const char *fmt, __builtin_va_list ap) __attribute__((noreturn));
void    verrx(int code, const char *fmt, __builtin_va_list ap) __attribute__((noreturn));
#endif

#endif /* EXOS_ERR_H */
