/* =============================================================================
 * kernel/ipc/asincrono.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Signal-driven I/O (0.394, D67): why and how in kernel/include/asincrono.h.
 *
 * Same locking as eventfd.c: the entries are read and changed under the cli,
 * the array grows with interrupts on and is swapped under the cli.
 * ============================================================================= */
#include "kernel.h"
#include "asincrono.h"
#include "sched.h"
#include "sessioni.h"
#include "kmalloc.h"
#include "syscall.h"

#define O_ASYNC_    0x2000          /* Linux's number, the libc's O_ASYNC */
#define SIGIO_      29
#define POLL_IN_    1               /* si_code, Linux's */
#define POLL_OUT_   2
#define BANDA_IN    0x0041          /* POLLIN | POLLRDNORM, as Linux's band_table */
#define BANDA_OUT   0x0304          /* POLLOUT | POLLWRNORM | POLLWRBAND */

typedef struct {
    FdTabella *t;                   /* NULL = a free entry */
    uint32_t   fd;
    int32_t    padrone;             /* F_SETOWN: pid, -pgid, 0 = nobody */
    uint32_t   uid;                 /* who set the owner: may it signal him? */
    uint32_t   console;             /* the console of the process: AS_CONSOLE */
    int        sig;                 /* F_SETSIG, 0 = SIGIO */
} Asinc;

/* AS MANY AS ARE NEEDED: the array doubles, the old one goes after the swap */
static Asinc   *volatile g_v;
static uint32_t          g_posti;
volatile uint32_t        g_asinc_usati; /* entries with t != NULL: 0 = nothing to do */

/* the entry of (t, fd), or NULL. Interrupts OFF. */
static Asinc *cerca(FdTabella *t, uint32_t fd)
{
    uint32_t i;

    for (i = 0; i < g_posti; i++)
        if (g_v[i].t == t && g_v[i].fd == fd) return &g_v[i];
    return NULL;
}

/* The entry of the descriptor, made if missing. Interrupts ON on entry; on a
 * non-NULL return they are OFF and the caller turns them on. */
static Asinc *prendi(Process *p, int fd)
{
    for (;;) {
        Asinc   *e, *nuovo, *scarto = NULL;
        uint32_t i, posti;

        interrupts_disable();
        if ((e = cerca(p->fdt, (uint32_t)fd)) != NULL) return e;
        for (i = 0; i < g_posti; i++)
            if (g_v[i].t == NULL) {
                e = &g_v[i];
                e->t = p->fdt; e->fd = (uint32_t)fd;
                e->padrone = 0; e->sig = 0;
                e->uid = p->uid; e->console = p->console;
                g_asinc_usati++;
                return e;
            }
        posti = g_posti;
        interrupts_enable();

        posti = posti ? posti * 2u : 8u;
        nuovo = (Asinc *)kmalloc(posti * sizeof(Asinc));
        if (nuovo == NULL) return NULL;
        { uint8_t *b = (uint8_t *)nuovo; for (i = 0; i < posti * sizeof(Asinc); i++) b[i] = 0; }
        interrupts_disable();
        if (posti > g_posti) {
            for (i = 0; i < g_posti; i++) nuovo[i] = g_v[i];
            scarto = g_v;               /* nobody holds the old one: all under the cli */
            g_v = nuovo; g_posti = posti;
        } else scarto = nuovo;          /* another one grew it meanwhile */
        interrupts_enable();
        if (scarto) kfree(scarto);
    }
}

static int fd_valido(Process *p, int fd)
{
    return fd >= 0 && fd < FD_N(p) && FDV(p, fd).type != FD_UNUSED;
}

int32_t asinc_padrone(Process *p, int fd, int32_t padrone)
{
    Asinc *e;

    if (!fd_valido(p, fd)) return ERR(EBADF);
    if (padrone > 0) {
        Process *q = proc_get_by_pid((uint32_t)padrone);
        if (q == NULL || q->state == PROC_ZOMBIE || q->state == PROC_UNUSED) return ERR(ESRCH);
    }
    e = prendi(p, fd);
    if (e == NULL) return ERR(ENOMEM);
    e->padrone = padrone;
    e->uid = p->uid;
    interrupts_enable();
    return 0;
}

int32_t asinc_padrone_di(Process *p, int fd)
{
    Asinc  *e;
    int32_t r;

    if (!fd_valido(p, fd)) return ERR(EBADF);
    interrupts_disable();
    e = cerca(p->fdt, (uint32_t)fd);
    r = e ? e->padrone : 0;
    interrupts_enable();
    return r;
}

int32_t asinc_segnale(Process *p, int fd, int sig)
{
    Asinc *e;

    if (!fd_valido(p, fd)) return ERR(EBADF);
    if (sig < 0 || sig >= 32) return ERR(EINVAL);
    e = prendi(p, fd);
    if (e == NULL) return ERR(ENOMEM);
    e->sig = sig;
    interrupts_enable();
    return 0;
}

int32_t asinc_segnale_di(Process *p, int fd)
{
    Asinc  *e;
    int32_t r;

    if (!fd_valido(p, fd)) return ERR(EBADF);
    interrupts_disable();
    e = cerca(p->fdt, (uint32_t)fd);
    r = e ? e->sig : 0;
    interrupts_enable();
    return r;
}

/* the O_ASYNC bit of F_SETFL: the entry is made now, so that the event, with
 * interrupts off, never has to allocate */
int32_t asinc_attiva(Process *p, int fd, int si)
{
    Asinc *e;

    if (!fd_valido(p, fd)) return ERR(EBADF);
    if (!si) {
        FDV(p, fd).flags &= ~(uint32_t)O_ASYNC_;
        return 0;
    }
    e = prendi(p, fd);
    if (e == NULL) return ERR(ENOMEM);
    FDV(p, fd).flags |= O_ASYNC_;
    interrupts_enable();
    return 0;
}

void asinc_dimentica(FdTabella *t, int fd)
{
    Asinc    *e;
    uintptr_t fl = read_eflags();

    interrupts_disable();
    if (g_asinc_usati && (e = cerca(t, (uint32_t)fd)) != NULL) { e->t = NULL; g_asinc_usati--; }
    if (fl & (1u << 9)) interrupts_enable();
}

void asinc_tabella_via(FdTabella *t)
{
    uint32_t  i;
    uintptr_t fl = read_eflags();

    interrupts_disable();
    for (i = 0; g_asinc_usati && i < g_posti; i++)
        if (g_v[i].t == t) { g_v[i].t = NULL; g_asinc_usati--; }
    if (fl & (1u << 9)) interrupts_enable();
}

/* does descriptor d answer to this event? */
static int riguarda(const FileDescriptor *d, const Asinc *e, int cosa, uint32_t h, int *codice)
{
    *codice = POLL_IN_;
    switch (cosa) {
    case AS_PIPE_DATI:
        return (d->type == FD_PIPE_R || d->type == FD_UNIX) && d->inode == h;
    case AS_PIPE_SPAZIO:
        *codice = POLL_OUT_;
        return (d->type == FD_PIPE_W && d->inode == h) || (d->type == FD_UNIX && d->inode2 == h);
    case AS_PTY_M:   return d->type == FD_PTY_M && d->inode == h;
    case AS_PTY_S:   return d->type == FD_PTY_S && d->inode == h;
    case AS_CONSOLE: return (d->type == FD_STDIN || d->type == FD_TTY) && e->console == h;
    case AS_EVENTFD: return d->type == FD_EVENTFD && d->inode == h;
    case AS_UNIXN:   return d->type == FD_UNIX_PRESA && d->inode == h;
    case AS_INOTIFY: return d->type == FD_INOTIFY && d->inode == h;
    }
    return 0;
}

void asinc_evento_locked(int cosa, uint32_t h)
{
    uint32_t i;

    if (g_asinc_usati == 0) return;                   /* the usual case: one comparison */
    for (i = 0; i < g_posti; i++) {
        Asinc          *e = &g_v[i];
        FileDescriptor *d;
        Process        *q;
        SegDato         dato;
        int             codice;

        if (e->t == NULL || e->padrone == 0) continue;
        if (e->t->ind == NULL || e->fd >= e->t->n_blocchi * FD_BLOCCO) continue;
        d = &e->t->ind->blocco[e->fd / FD_BLOCCO][e->fd % FD_BLOCCO];
        if (!(d->flags & O_ASYNC_) || !riguarda(d, e, cosa, h, &codice)) continue;
        q = e->padrone > 0 ? proc_get_by_pid((uint32_t)e->padrone) : NULL;
        if (e->padrone > 0 && (q == NULL || q->state == PROC_ZOMBIE || q->state == PROC_UNUSED)) continue;
        /* as kill: root, or the same user */
        if (q != NULL && e->uid != 0 && e->uid != q->uid) continue;
        __builtin_memset(&dato, 0, sizeof(dato));
        dato.codice = codice;
        /* si_band and si_fd where Linux's _sigpoll has them (segnali.c's
         * info_scrivi): at 32 bit the pid and uid places, at 64 the band is
         * the 8 bytes of the pid and uid, the fd the first word of the value */
        dato.pid = codice == POLL_OUT_ ? BANDA_OUT : BANDA_IN;
#if defined(__x86_64__)
        dato.valore = e->fd;
#else
        dato.uid = e->fd;
#endif
        if (q != NULL) segnali_manda_con_locked(q, e->sig ? e->sig : SIGIO_, &dato);
        else gruppo_segnale_locked((uint32_t)-e->padrone, e->sig ? e->sig : SIGIO_, &dato, (int32_t)e->uid);
    }
}

void asinc_evento(int cosa, uint32_t h)
{
    uintptr_t fl;

    if (g_asinc_usati == 0) return;
    fl = read_eflags();
    interrupts_disable();
    asinc_evento_locked(cosa, h);
    if (fl & (1u << 9)) interrupts_enable();
}
