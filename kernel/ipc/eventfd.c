/* =============================================================================
 * kernel/ipc/eventfd.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * eventfd (0.386): why and how in kernel/include/eventfd.h.
 *
 * Same locking as inotify.c: everything under the cli, user memory touched
 * with interrupts on (8 bytes, copied before or after).
 * ============================================================================= */
#include "kernel.h"
#include "eventfd.h"
#include "sched.h"
#include "kmalloc.h"
#include "syscall.h"
#include "asincrono.h"

#define CONTO_MAX 0xFFFFFFFFFFFFFFFEull

typedef struct {
    int       usato, semaforo;
    uint32_t  rif;                  /* descriptors open on it */
    uint64_t  conto;
    uint32_t *attesi;               /* pids asleep in read, write or poll */
    uint32_t  attesi_n, attesi_posti;
} Evfd;

/* AS MANY AS ARE NEEDED, as in inotify.c: never freed, the handle is an index */
static Evfd    **volatile g_dir;
static uint32_t          g_dir_posti;
static volatile uint32_t g_n;

static Evfd *da_handle(int h)
{
    if (h < 0 || (uint32_t)h >= g_n) return NULL;
    if (!g_dir[h]->usato)            return NULL;
    return g_dir[h];
}

/* readers and writers wait on the same list: each change wakes all, they look again */
static void sveglia(Evfd *x)
{
    uint32_t i;

    for (i = 0; i < x->attesi_n; i++) sched_unblock_locked(x->attesi[i]);
}

int eventfd_crea(uint32_t iniziale, int semaforo)
{
    for (;;) {
        Evfd    *nuovo, **dir = NULL, **scarto = NULL;
        uint32_t h;

        interrupts_disable();
        for (h = 0; h < g_n; h++) {
            Evfd *x = g_dir[h];

            if (!x->usato) {
                x->usato = 1; x->rif = 1; x->conto = iniziale; x->semaforo = semaforo;
                x->attesi_n = 0;
                interrupts_enable();
                return (int)h;
            }
        }
        interrupts_enable();

        nuovo = (Evfd *)kmalloc(sizeof(Evfd));
        if (nuovo == NULL) return ERR(ENOMEM);
        { uint8_t *b = (uint8_t *)nuovo; uint32_t i; for (i = 0; i < sizeof(Evfd); i++) b[i] = 0; }
        if (g_n >= g_dir_posti) {
            uint32_t posti = g_dir_posti ? g_dir_posti * 2u : 16u;

            dir = (Evfd **)kmalloc(posti * sizeof(Evfd *));
            if (dir == NULL) { kfree(nuovo); return ERR(ENOMEM); }
            interrupts_disable();
            if (g_n >= g_dir_posti) {
                uint32_t i;

                for (i = 0; i < g_n; i++) dir[i] = g_dir[i];
                scarto = g_dir;         /* nobody holds the old one: all under the cli */
                g_dir = dir; g_dir_posti = posti;
            } else scarto = dir;
        } else interrupts_disable();
        if (g_n < g_dir_posti) { g_dir[g_n] = nuovo; g_n++; nuovo = NULL; }
        interrupts_enable();
        if (scarto) kfree(scarto);
        if (nuovo)  kfree(nuovo);
    }
}

void eventfd_apri(int h)
{
    Evfd *x;

    interrupts_disable();
    if ((x = da_handle(h)) != NULL) x->rif++;
    interrupts_enable();
}

/* the last descriptor: the slot stays for the next (attesi too) */
void eventfd_chiudi_locked(int h)
{
    Evfd *x = da_handle(h);

    if (x == NULL) return;
    if (x->rif > 0) x->rif--;
    if (x->rif > 0) return;
    x->conto = 0; x->attesi_n = 0;
    x->usato = 0;
}

void eventfd_chiudi(int h)
{
    interrupts_disable();
    eventfd_chiudi_locked(h);
    interrupts_enable();
}

int eventfd_pronto_locked(int h)
{
    Evfd *x = da_handle(h);

    return x != NULL && x->conto != 0;
}

int eventfd_spazio_locked(int h)
{
    Evfd *x = da_handle(h);

    return x != NULL && x->conto < CONTO_MAX;
}

int eventfd_attesa_registra_locked(int h, uint32_t pid)
{
    Evfd    *x = da_handle(h);
    uint32_t i;

    if (x == NULL) return 0;
    for (i = 0; i < x->attesi_n; i++) if (x->attesi[i] == pid) return 1;
    if (x->attesi_n >= x->attesi_posti) {
        uint32_t  posti = x->attesi_posti ? x->attesi_posti * 2u : 4u;
        uint32_t *a     = (uint32_t *)kmalloc(posti * sizeof(uint32_t));

        if (a == NULL) return 0;
        for (i = 0; i < x->attesi_n; i++) a[i] = x->attesi[i];
        if (x->attesi) kfree(x->attesi);
        x->attesi = a; x->attesi_posti = posti;
    }
    x->attesi[x->attesi_n++] = pid;
    return 1;
}

void eventfd_attesa_togli_locked(int h, uint32_t pid)
{
    Evfd    *x = da_handle(h);
    uint32_t i;

    if (x == NULL) return;
    for (i = 0; i < x->attesi_n; i++)
        if (x->attesi[i] == pid) { x->attesi[i] = x->attesi[--x->attesi_n]; return; }
}

/* asleep until something changes; 0, or -EINTR */
static int32_t aspetta(int h, Process *self)
{
    if (!eventfd_attesa_registra_locked(h, self->pid)) self->block_until = g_ticks + 2u;
    else self->block_until = 0;
    sched_block(PROC_BLOCKED);
    interrupts_disable();
    eventfd_attesa_togli_locked(h, self->pid);
    self->block_until = 0;
    interrupts_enable();
    return proc_da_interrompere() ? ERR(EINTR) : 0;
}

int32_t eventfd_leggi(int h, void *ubuf, uint32_t n, int nonblocca)
{
    Process *self = proc_get_current();

    if (n < 8u) return ERR(EINVAL);
    for (;;) {
        Evfd    *x;
        uint64_t v;
        int32_t  r;

        interrupts_disable();
        if ((x = da_handle(h)) == NULL) { interrupts_enable(); return ERR(EBADF); }
        if (x->conto != 0) {
            v = x->semaforo ? 1u : x->conto;
            x->conto -= v;
            sveglia(x);                 /* a writer waiting for room */
            asinc_evento_locked(AS_EVENTFD, (uint32_t)h);
            interrupts_enable();
            {
                uint8_t *d = (uint8_t *)ubuf; const uint8_t *s = (const uint8_t *)&v; int i;
                for (i = 0; i < 8; i++) d[i] = s[i];
            }
            return 8;
        }
        if (nonblocca) { interrupts_enable(); return ERR(EAGAIN); }
        if ((r = aspetta(h, self)) < 0) return r;
    }
}

int32_t eventfd_scrivi(int h, const void *ubuf, uint32_t n, int nonblocca)
{
    Process *self = proc_get_current();
    uint64_t v;

    if (n < 8u) return ERR(EINVAL);
    {
        uint8_t *d = (uint8_t *)&v; const uint8_t *s = (const uint8_t *)ubuf; int i;
        for (i = 0; i < 8; i++) d[i] = s[i];
    }
    if (v == 0xFFFFFFFFFFFFFFFFull) return ERR(EINVAL);
    for (;;) {
        Evfd   *x;
        int32_t r;

        interrupts_disable();
        if ((x = da_handle(h)) == NULL) { interrupts_enable(); return ERR(EBADF); }
        if (v <= CONTO_MAX - x->conto) {
            x->conto += v;
            if (v) { sveglia(x); asinc_evento_locked(AS_EVENTFD, (uint32_t)h); }
            interrupts_enable();
            return 8;
        }
        if (nonblocca) { interrupts_enable(); return ERR(EAGAIN); }
        if ((r = aspetta(h, self)) < 0) return r;
    }
}
