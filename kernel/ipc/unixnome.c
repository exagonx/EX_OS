/* =============================================================================
 * kernel/ipc/unixnome.c - unix sockets with a name (0.382)
 * EX-OS - Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 * Why and how in kernel/include/unixnome.h. Built as inotify.c: handles that
 * are indexes into a directory that only grows, counted per descriptor, a
 * list of pids asleep. The tables are touched with interrupts off; the
 * filesystem and pipe_crea (which allocate and may sleep on a disk) with
 * interrupts on.
 * ============================================================================= */
#include "kernel.h"
#include "unixnome.h"
#include "pipe.h"
#include "sched.h"
#include "kmalloc.h"
#include "syscall.h"
#include "vfs.h"
#include "asincrono.h"

typedef struct {
    int leggi, scrivi;              /* the server end's pipes */
} Attesa;

typedef struct {
    int       usato;
    uint32_t  rif;                  /* descriptors open on it */
    int       legato, ascolta;
    uint32_t  eta;                  /* bind order: the newest wins */
    char     *chiave;  uint32_t lchiave;
    char     *dato;    uint32_t ldato;
    int32_t   coda_chiesta;         /* listen()'s backlog, recorded */
    Attesa   *coda;    uint32_t n, posti;
    uint32_t *attesi;  uint32_t attesi_n, attesi_posti;
} Nome;

static Nome   **volatile g_dir;
static uint32_t          g_dir_posti;
static volatile uint32_t g_n;
static uint32_t          g_eta;

static void m_copia(void *d, const void *s, uint32_t n)
{
    uint8_t *dd = (uint8_t *)d; const uint8_t *ss = (const uint8_t *)s;
    while (n--) *dd++ = *ss++;
}
static int m_uguali(const char *a, const char *b, uint32_t n)
{
    while (n--) if (*a++ != *b++) return 0;
    return 1;
}

static Nome *da_handle(int h)
{
    if (h < 0 || (uint32_t)h >= g_n) return NULL;
    if (!g_dir[h]->usato)            return NULL;
    return g_dir[h];
}

static void sveglia(Nome *x)
{
    uint32_t i;

    for (i = 0; i < x->attesi_n; i++) sched_unblock_locked(x->attesi[i]);
}

int unixn_crea(void)
{
    for (;;) {
        Nome   *nuovo, **dir = NULL, **scarto = NULL;
        uint32_t h;

        interrupts_disable();
        for (h = 0; h < g_n; h++) {
            Nome *x = g_dir[h];

            if (!x->usato) {
                x->usato = 1; x->rif = 1;
                interrupts_enable();
                return (int)h;
            }
        }
        interrupts_enable();

        nuovo = (Nome *)kmalloc(sizeof(Nome));
        if (nuovo == NULL) return ERR(ENOMEM);
        { uint8_t *b = (uint8_t *)nuovo; uint32_t i; for (i = 0; i < sizeof(Nome); i++) b[i] = 0; }
        if (g_n >= g_dir_posti) {
            uint32_t posti = g_dir_posti ? g_dir_posti * 2u : 16u;

            dir = (Nome **)kmalloc(posti * sizeof(Nome *));
            if (dir == NULL) { kfree(nuovo); return ERR(ENOMEM); }
            interrupts_disable();
            if (g_n >= g_dir_posti) {
                uint32_t i;

                for (i = 0; i < g_n; i++) dir[i] = g_dir[i];
                scarto = g_dir;
                g_dir = dir; g_dir_posti = posti;
            } else scarto = dir;
        } else interrupts_disable();
        if (g_n < g_dir_posti) { g_dir[g_n] = nuovo; g_n++; nuovo = NULL; }
        interrupts_enable();
        /* ! the old directory is NOT freed: a reader with interrupts off on
         * another processor may still hold it (as inotify.c keeps it) */
        if (scarto && scarto == dir) kfree(scarto);
        if (nuovo) kfree(nuovo);
    }
}

void unixn_apri(int h)
{
    Nome *x;

    interrupts_disable();
    if ((x = da_handle(h)) != NULL) x->rif++;
    interrupts_enable();
}

/* the last descriptor: the name goes, the queued connections close (their
 * clients read the end of data), the slot stays for the next */
void unixn_chiudi_locked(int h)
{
    Nome    *x = da_handle(h);
    uint32_t i;

    if (x == NULL) return;
    if (x->rif > 0) x->rif--;
    if (x->rif > 0) return;
    for (i = 0; i < x->n; i++) {
        pipe_chiudi_lettore_locked(x->coda[i].leggi);
        pipe_chiudi_scrittore_locked(x->coda[i].scrivi);
    }
    x->n = 0;
    sveglia(x);
    x->attesi_n = 0;
    if (x->chiave) kfree(x->chiave);
    if (x->dato)   kfree(x->dato);
    x->chiave = x->dato = NULL;
    x->lchiave = x->ldato = 0;
    x->legato = x->ascolta = 0;
    x->usato = 0;               /* coda and attesi stay allocated for the next */
}

void unixn_chiudi(int h)
{
    interrupts_disable();
    unixn_chiudi_locked(h);
    interrupts_enable();
}

/* the newest entry on that name, bound and still open; NULL if none */
static Nome *cerca_locked(const char *chiave, uint32_t lchiave)
{
    Nome    *meglio = NULL;
    uint32_t i;

    for (i = 0; i < g_n; i++) {
        Nome *x = g_dir[i];

        if (!x->usato || !x->legato || x->lchiave != lchiave) continue;
        if (!m_uguali(x->chiave, chiave, lchiave)) continue;
        if (meglio == NULL || (int32_t)(x->eta - meglio->eta) > 0) meglio = x;
    }
    return meglio;
}

int32_t unixn_lega(int h, const char *chiave, uint32_t lchiave,
                   const char *dato, uint32_t ldato)
{
    char *k, *d;
    Nome *x;
    int   astratto = lchiave > 0 && chiave[0] == '\0';

    if (lchiave == 0) return ERR(EINVAL);
    k = (char *)kmalloc(lchiave + 1u);
    d = (char *)kmalloc(ldato + 1u);
    if (k == NULL || d == NULL) { if (k) kfree(k); if (d) kfree(d); return ERR(ENOMEM); }
    m_copia(k, chiave, lchiave); k[lchiave] = 0;
    m_copia(d, dato, ldato);     d[ldato] = 0;

    interrupts_disable();
    x = da_handle(h);
    if (x == NULL || x->legato) {
        interrupts_enable();
        kfree(k); kfree(d);
        return x == NULL ? ERR(EBADF) : ERR(EINVAL);
    }
    if (astratto && cerca_locked(k, lchiave)) {
        interrupts_enable();
        kfree(k); kfree(d);
        return ERR(EADDRINUSE);
    }
    interrupts_enable();

    /* the file: something already at that path is EADDRINUSE (Linux).
     * ! WITH THE SOCKET TYPE (0.384), srwxr-xr-x as Linux with umask 022:
     * as a plain file, LibreOffice never took an orphan single-instance
     * socket for one (it clears only what stat() calls S_IFSOCK), bind()
     * said EADDRINUSE, and after a power-off ExOffice ended with 1 at every
     * start. FAT and the like hold no types: a plain file there, as before. */
    if (!astratto) {
        int f = vfs_mknod(k, 0xC000u | 0755u);

        if (f == ERR(EPERM)) {
            f = vfs_open(k, O_CREAT | O_EXCL | O_WRONLY);
            if (f >= 0) { vfs_close(f); f = 0; }
        }
        if (f < 0) {
            kfree(k); kfree(d);
            return f == ERR(EEXIST) ? ERR(EADDRINUSE) : f;
        }
    }

    interrupts_disable();
    x = da_handle(h);
    if (x == NULL || x->legato) {           /* closed or bound meanwhile */
        interrupts_enable();
        if (!astratto) vfs_unlink(k);
        kfree(k); kfree(d);
        return x == NULL ? ERR(EBADF) : ERR(EINVAL);
    }
    x->chiave = k; x->lchiave = lchiave;
    x->dato   = d; x->ldato   = ldato;
    x->eta    = ++g_eta;
    x->legato = 1;
    interrupts_enable();
    return 0;
}

int32_t unixn_ascolta(int h, int32_t coda)
{
    Nome *x;

    interrupts_disable();
    x = da_handle(h);
    if (x == NULL) { interrupts_enable(); return ERR(EBADF); }
    if (!x->legato) { interrupts_enable(); return ERR(EINVAL); }   /* Linux autobinds; nobody here wants it */
    x->ascolta = 1;
    x->coda_chiesta = coda;
    interrupts_enable();
    return 0;
}

int32_t unixn_connetti(const char *chiave, uint32_t lchiave, int *leggi, int *scrivi)
{
    int      astratto = lchiave > 0 && chiave[0] == '\0';
    int      ab, ba;
    Nome    *x;

    if (lchiave == 0) return ERR(EINVAL);
    /* the file first, as Linux walks the path: gone is ENOENT, and connecting
     * wants write permission on it */
    if (!astratto) {
        VfsStat st;
        int32_t r = vfs_stat_utente(chiave, &st);

        if (r != 0) return r;
        if ((r = vfs_puo(chiave, 2)) != 0) return r;
    }

    ab = pipe_crea();                       /* client -> server */
    if (ab < 0) return (int32_t)ab;
    ba = pipe_crea();                       /* server -> client */
    if (ba < 0) {
        pipe_chiudi_lettore(ab);
        pipe_chiudi_scrittore(ab);
        return (int32_t)ba;
    }

    for (;;) {
        Attesa *nuova = NULL;

        interrupts_disable();
        x = cerca_locked(chiave, lchiave);
        if (x == NULL || !x->ascolta) {
            interrupts_enable();
            pipe_chiudi_lettore(ab); pipe_chiudi_scrittore(ab);
            pipe_chiudi_lettore(ba); pipe_chiudi_scrittore(ba);
            return ERR(ECONNREFUSED);
        }
        if (x->n < x->posti) {
            x->coda[x->n].leggi  = ab;
            x->coda[x->n].scrivi = ba;
            x->n++;
            sveglia(x);
            if (asinc_attivi()) {               /* SIGIO (0.394): its handle */
                uint32_t k;
                for (k = 0; k < g_n; k++) if (g_dir[k] == x) asinc_evento_locked(AS_UNIXN, k);
            }
            interrupts_enable();
            *leggi  = ba;
            *scrivi = ab;
            return 0;
        }
        {
            uint32_t posti = x->posti ? x->posti * 2u : 4u;

            interrupts_enable();
            nuova = (Attesa *)kmalloc(posti * sizeof(Attesa));
            if (nuova == NULL) {
                pipe_chiudi_lettore(ab); pipe_chiudi_scrittore(ab);
                pipe_chiudi_lettore(ba); pipe_chiudi_scrittore(ba);
                return ERR(ENOMEM);
            }
            interrupts_disable();
            x = cerca_locked(chiave, lchiave);
            if (x != NULL && x->posti < posti) {
                uint32_t i;
                Attesa  *vecchia = x->coda;

                for (i = 0; i < x->n; i++) nuova[i] = x->coda[i];
                x->coda = nuova; x->posti = posti;
                nuova = vecchia;
            }
            interrupts_enable();
            if (nuova) kfree(nuova);
        }
    }
}

int32_t unixn_accetta(int h, int nonblocca, int *leggi, int *scrivi)
{
    Process *self = proc_get_current();

    for (;;) {
        Nome *x;

        interrupts_disable();
        x = da_handle(h);
        if (x == NULL) { interrupts_enable(); return ERR(EBADF); }
        if (!x->ascolta) { interrupts_enable(); return ERR(EINVAL); }
        if (x->n > 0) {
            uint32_t i;

            *leggi  = x->coda[0].leggi;
            *scrivi = x->coda[0].scrivi;
            for (i = 1; i < x->n; i++) x->coda[i - 1] = x->coda[i];
            x->n--;
            interrupts_enable();
            return 0;
        }
        if (nonblocca) { interrupts_enable(); return ERR(EAGAIN); }
        if (!unixn_attesa_registra_locked(h, self->pid)) self->block_until = g_ticks + 2u;
        else self->block_until = 0;
        sched_block(PROC_BLOCKED);
        interrupts_disable();
        unixn_attesa_togli_locked(h, self->pid);
        self->block_until = 0;
        interrupts_enable();
        if (proc_da_interrompere()) return ERR(EINTR);
    }
}

uint32_t unixn_nome(int h, char *out, uint32_t max)
{
    Nome    *x;
    uint32_t n = 0;

    interrupts_disable();
    if ((x = da_handle(h)) != NULL && x->legato) {
        n = x->ldato < max ? x->ldato : max;
        m_copia(out, x->dato, n);
    }
    interrupts_enable();
    return n;
}

int unixn_ascolta_locked(int h)
{
    Nome *x = da_handle(h);

    return x != NULL && x->ascolta;
}

int unixn_pronto_locked(int h)
{
    Nome *x = da_handle(h);

    return x != NULL && x->n > 0;
}

int unixn_attesa_registra_locked(int h, uint32_t pid)
{
    Nome    *x = da_handle(h);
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

void unixn_attesa_togli_locked(int h, uint32_t pid)
{
    Nome    *x = da_handle(h);
    uint32_t i;

    if (x == NULL) return;
    for (i = 0; i < x->attesi_n; i++)
        if (x->attesi[i] == pid) { x->attesi[i] = x->attesi[--x->attesi_n]; return; }
}
