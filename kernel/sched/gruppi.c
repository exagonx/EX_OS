/* =============================================================================
 * kernel/sched/gruppi.c - supplementary groups (kernel 0.404, voce 189)
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * setgroups() said yes and did a whole lot of nothing until 0.402. The list
 * is one sorted block with a count of who holds it, as Linux's group_info:
 * threads, fork and spawn take a reference, setgroups makes a new block and
 * never writes in an old one. Nearly every process has none (NULL).
 * ============================================================================= */
#include "kernel.h"
#include "sched.h"
#include "syscall.h"
#include "utente.h"
#include "kmalloc.h"
#include "gruppi.h"

typedef struct Gruppi {
    uint32_t conta, n;
    uint32_t id[];
} Gruppi;

static void lascia(Gruppi *g)
{
    if (g != NULL && __sync_sub_and_fetch(&g->conta, 1u) == 0) kfree(g);
}

/* shell sort: up to 65536 numbers, no recursion, no second buffer */
static void ordina(uint32_t *v, uint32_t n)
{
    uint32_t passo, i, j, x;

    for (passo = 1; passo < n / 3u; passo = passo * 3u + 1u) { }
    for (; passo > 0; passo /= 3u)
        for (i = passo; i < n; i++) {
            x = v[i];
            for (j = i; j >= passo && v[j - passo] > x; j -= passo) v[j] = v[j - passo];
            v[j] = x;
        }
}

int gruppi_dentro(const Process *p, uint32_t gid)
{
    const Gruppi *g = p->gruppi;
    uint32_t      a = 0, z;

    if (p->gid == gid) return 1;
    if (g == NULL) return 0;
    for (z = g->n; a < z; ) {
        uint32_t m = a + (z - a) / 2u;

        if (g->id[m] == gid) return 1;
        if (g->id[m] < gid) a = m + 1u; else z = m;
    }
    return 0;
}

void gruppi_eredita(Process *figlio, const Process *padre)
{
    figlio->gruppi = padre->gruppi;
    if (figlio->gruppi) __sync_add_and_fetch(&figlio->gruppi->conta, 1u);
}

void gruppi_libera(Process *p)
{
    Gruppi *g = p->gruppi;

    p->gruppi = NULL;
    lascia(g);
}

int gruppi_n(const Process *p, uint32_t i, uint32_t *gid)
{
    if (p->gruppi == NULL || i >= p->gruppi->n) return 0;
    *gid = p->gruppi->id[i];
    return 1;
}

int32_t gruppi_imposta(const uint32_t *utente, uint32_t n)
{
    Process *self = proc_get_current();
    Gruppi  *g = NULL;
    uint32_t i;

    if (self == NULL)   return ERR(ESRCH);
    if (self->uid != 0) return ERR(EPERM);
    if (n > GRUPPI_MAX) return ERR(EINVAL);
    if (n > 0) {
        g = (Gruppi *)kmalloc(sizeof(Gruppi) + n * sizeof(uint32_t));
        if (g == NULL) return ERR(ENOMEM);
        if (copia_da_utente(g->id, utente, (uintptr_t)n * sizeof(uint32_t)) != 0) {
            kfree(g);
            return ERR(EFAULT);
        }
        g->n = n;
        g->conta = 1;               /* mine, until everybody has theirs */
        ordina(g->id, n);
    }
    /* the whole program, as setuid (0.279) */
    interrupts_disable();
    for (i = 0; i < g_proc_posti; i++) {
        Process *q = PROC_POSTO(i);
        Gruppi  *v;

        if (q->state == PROC_UNUSED || q->tgid != self->tgid) continue;
        v = q->gruppi;
        q->gruppi = g;
        if (g) __sync_add_and_fetch(&g->conta, 1u);
        lascia(v);
    }
    interrupts_enable();
    lascia(g);
    return 0;
}

int32_t gruppi_leggi(uint32_t *utente, uint32_t posti)
{
    Process *self = proc_get_current();
    Gruppi  *g;
    int32_t  r;

    if (self == NULL) return ERR(ESRCH);
    if ((int32_t)posti < 0) return ERR(EINVAL);
    g = self->gruppi;
    if (g == NULL) return 0;
    r = (int32_t)g->n;
    if (posti == 0) return r;
    if (posti < g->n) return ERR(EINVAL);
    /* ! HELD WHILE COPYING: the copy may fault and sleep, and another thread
     * may call setgroups meanwhile */
    __sync_add_and_fetch(&g->conta, 1u);
    if (copia_a_utente(utente, g->id, (uintptr_t)g->n * sizeof(uint32_t)) != 0) r = ERR(EFAULT);
    lascia(g);
    return r;
}
