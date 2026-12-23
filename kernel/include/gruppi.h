/* kernel/include/gruppi.h - supplementary groups (kernel/sched/gruppi.c)
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef GRUPPI_H
#define GRUPPI_H
#include "kernel.h"

struct Process;
#define GRUPPI_MAX   65536u          /* Linux's NGROUPS_MAX */

/* is `gid` one of p's groups: the effective one or a supplementary one? */
int     gruppi_dentro (const struct Process *p, uint32_t gid);
void    gruppi_eredita(struct Process *figlio, const struct Process *padre);
void    gruppi_libera (struct Process *p);
int32_t gruppi_imposta(const uint32_t *utente, uint32_t n);
int32_t gruppi_leggi  (uint32_t *utente, uint32_t posti);
/* the i-th, for /proc: 0 when there is no such one */
int     gruppi_n      (const struct Process *p, uint32_t i, uint32_t *gid);
#endif
