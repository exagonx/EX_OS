/* kernel/include/utente.h - the program's memory (kernel/syscall/utente.c)
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef UTENTE_H
#define UTENTE_H
#include "kernel.h"
uintptr_t utente_ripara(uintptr_t ip);              /* for page_fault_handler */
/* SMAP (193.4): the program's pages opened for this thread, and put back as
 * they were. Nothing without SMAP. */
uintptr_t utente_apri(void);
void      utente_chiudi(uintptr_t prima);
int       utente_intervallo(uintptr_t a, uintptr_t n);
uintptr_t utente_fin_dove(const void *p, uintptr_t n, int scrivi);
int       copia_da_utente(void *d, const void *u, uintptr_t n);   /* 0, -EFAULT */
int       copia_a_utente(void *u, const void *s, uintptr_t n);    /* 0, -EFAULT */
int       stringa_da_utente(char *d, const char *u, uint32_t max);
/* read() and write(): the biggest count, as Linux; a size_t of 64 bits cut
 * to 32 turned 0x100000001 into 1 (voce 179 C) */
#define UT_CONTO_MAX   0x7ffff000u
#define UT_CONTO(x)    ((uintptr_t)(x) > UT_CONTO_MAX ? UT_CONTO_MAX : (uint32_t)(x))
#endif
