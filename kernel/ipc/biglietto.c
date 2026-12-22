/* =============================================================================
 * kernel/ipc/biglietto.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * The tickets of sockets sent with SCM_RIGHTS: see kernel/include/biglietto.h
 * ============================================================================= */
#include "biglietto.h"
#include "kmalloc.h"
#include "pmm.h"
#include "sched.h"
#include "syscall.h"

enum { B_FATTO, B_VIAGGIO, B_ARRIVATO };

typedef struct Biglietto {
    struct Biglietto *dopo;
    uint32_t          id, stato, gruppo, uid, n;
    uint8_t           dati[];
} Biglietto;

static Biglietto *g_bigl;
static uint32_t   g_bigl_id;

static void copia(void *a, const void *da, uint32_t n)
{
    uint8_t *x = a; const uint8_t *y = da;

    while (n--) *x++ = *y++;
}

static int gruppo_vivo(uint32_t g)
{
    Process *p = proc_get_by_pid(g);

    return p != NULL && p->state != PROC_UNUSED && p->state != PROC_ZOMBIE;
}

/* The link that points to ticket `id`, or NULL. Interrupts off. */
static Biglietto **posto_di(uint32_t id)
{
    Biglietto **p;

    for (p = &g_bigl; *p != NULL; p = &(*p)->dopo)
        if ((*p)->id == id) return p;
    return NULL;
}

/* Made or received by a program that is no more: nobody will use it. */
static void morti_via(void)
{
    Biglietto **p, *b, *lista = NULL;

    interrupts_disable();
    for (p = &g_bigl; (b = *p) != NULL; ) {
        if (b->stato != B_VIAGGIO && !gruppo_vivo(b->gruppo)) {
            *p = b->dopo;
            b->dopo = lista;
            lista = b;
        } else p = &b->dopo;
    }
    interrupts_enable();
    while ((b = lista) != NULL) { lista = b->dopo; kfree(b); }
}

int32_t bigl_crea(const void *dati, uint32_t n)
{
    Process   *io = proc_get_current();
    Biglietto *b, *q;
    uint32_t   miei = 0, tetto;

    if (io == NULL) return ERR(ESRCH);
    if (n < sizeof(uint32_t) || n > BIGLIETTO_DATI_MAX) return ERR(EINVAL);
    morti_via();
    b = (Biglietto *)kmalloc(sizeof(Biglietto) + n);
    if (b == NULL) return ERR(ENOMEM);
    copia(b->dati, dati, n);
    b->stato  = B_FATTO;
    b->gruppo = io->tgid;
    b->uid    = io->uid;
    b->n      = n;

    /* the ceiling of the descriptors on the way (UnixAllegato), by uid */
    tetto = pmm_get_total_pages() / 32u;
    if (tetto < 64u) tetto = 64u;
    if (tetto > io->fdt->limite) tetto = io->fdt->limite;

    interrupts_disable();
    for (q = g_bigl; q != NULL; q = q->dopo) if (q->uid == b->uid) miei++;
    if (b->uid != 0 && miei >= tetto) {
        interrupts_enable();
        kfree(b);
        return ERR(ETOOMANYREFS);
    }
    do {
        g_bigl_id = (g_bigl_id + 1u) & ~BIGLIETTO_BIT;
    } while (g_bigl_id == 0 || posto_di(g_bigl_id) != NULL);
    b->id = g_bigl_id;
    copia(b->dati, &b->id, sizeof(b->id));
    b->dopo = g_bigl;
    g_bigl  = b;
    miei = b->id;
    interrupts_enable();
    return (int32_t)miei;
}

int32_t bigl_leggi(uint32_t id, void *buf, uint32_t max)
{
    Process    *io = proc_get_current();
    Biglietto **p;
    void       *t = NULL;
    uint32_t    n;

    /* ! ASIDE FIRST: another thread may give the ticket back meanwhile, and
     * the program's page may have to be brought in */
    if (max > BIGLIETTO_DATI_MAX) max = BIGLIETTO_DATI_MAX;
    if (max && (t = kmalloc(max)) == NULL) return ERR(ENOMEM);
    interrupts_disable();
    p = posto_di(id);
    if (io == NULL || p == NULL || (*p)->stato != B_ARRIVATO || (*p)->gruppo != io->tgid) {
        interrupts_enable();
        if (t) kfree(t);
        return ERR(EBADF);
    }
    n = (*p)->n;
    if (n <= max) copia(t, (*p)->dati, n);
    interrupts_enable();
    if (n <= max) copia(buf, t, n);
    if (t) kfree(t);
    return (int32_t)n;
}

int32_t bigl_stato(uint32_t id)
{
    Biglietto **p;
    int32_t     r = ERR(ESRCH);

    morti_via();
    interrupts_disable();
    p = posto_di(id);
    if (p != NULL) r = (*p)->stato == B_ARRIVATO ? (int32_t)(*p)->gruppo : 0;
    interrupts_enable();
    return r;
}

/* off the list if it is in `stato` (and, asked by a program, its own) */
static int32_t togli(uint32_t id, int mio)
{
    Process    *io = proc_get_current();
    Biglietto **p, *b;

    interrupts_disable();
    p = posto_di(id);
    b = p ? *p : NULL;
    if (b != NULL && mio && (io == NULL || b->stato == B_VIAGGIO || b->gruppo != io->tgid)) b = NULL;
    if (b != NULL) *p = b->dopo;
    interrupts_enable();
    if (b == NULL) return ERR(ESRCH);
    kfree(b);
    return 0;
}

int32_t bigl_via(uint32_t id)  { return togli(id, 1); }
void    bigl_perso(uint32_t id) { (void)togli(id, 0); }

int bigl_parte(uint32_t id)
{
    Process    *io = proc_get_current();
    Biglietto **p;
    int         si = 0;

    interrupts_disable();
    p = posto_di(id);
    if (io != NULL && p != NULL && (*p)->stato == B_FATTO && (*p)->gruppo == io->tgid) {
        (*p)->stato = B_VIAGGIO;
        si = 1;
    }
    interrupts_enable();
    return si;
}

void bigl_arriva(uint32_t id)
{
    Process    *io = proc_get_current();
    Biglietto **p;

    interrupts_disable();
    p = posto_di(id);
    if (io != NULL && p != NULL) {
        (*p)->stato  = B_ARRIVATO;
        (*p)->gruppo = io->tgid;
    }
    interrupts_enable();
}
