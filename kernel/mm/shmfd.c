/* =============================================================================
 * kernel/mm/shmfd.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Memory that is a descriptor (FD_SHM). Why, and how it lives and dies, in
 * kernel/include/shmfd.h.
 * ============================================================================= */
#include "kernel.h"
#include "shmfd.h"
#include "sched.h"
#include "pmm.h"
#include "paging.h"
#include "kmalloc.h"
#include "syscall.h"

void *memset(void *dst, int c, uint32_t n);

typedef struct {
    int       usato;
    uint32_t  rif;          /* descriptors open on it */
    uint32_t  byte;         /* what ftruncate said */
    uint32_t  pagine;       /* pages held (byte rounded up) */
    uint32_t  posti;        /* room in fisico */
    uint32_t  sigilli;      /* F_SEAL_* (0.396) */
    paddr_t  *fisico;
} ShmFd;

/* AS MANY AS ARE NEEDED, like the pipes: an object is kmalloc'd when every
 * one is in use and reused afterwards, never freed, so the handle stays an
 * index and a pointer read under the lock stays memory. The directory
 * doubles; the old one is left in place. */
static ShmFd   **volatile g_dir;
static uint32_t          g_dir_posti;
static volatile uint32_t g_n;

static ShmFd *da_handle(int h)
{
    if (h < 0 || (uint32_t)h >= g_n) return NULL;
    if (!g_dir[h]->usato)            return NULL;
    return g_dir[h];
}

int shmfd_crea(uint32_t sigilli)
{
    for (;;) {
        ShmFd   *nuovo;
        ShmFd  **dir = NULL, **scarto = NULL;
        uint32_t h;

        interrupts_disable();
        for (h = 0; h < g_n; h++) {
            ShmFd *s = g_dir[h];

            if (!s->usato) {
                s->usato  = 1;
                s->rif    = 1;
                s->byte   = 0;
                s->pagine = 0;
                s->sigilli = sigilli & F_SEAL_TUTTI;
                interrupts_enable();
                return (int)h;
            }
        }
        interrupts_enable();

        nuovo = (ShmFd *)kmalloc(sizeof(ShmFd));
        if (nuovo == NULL) return ERR(ENOMEM);
        memset(nuovo, 0, sizeof(ShmFd));
        if (g_n >= g_dir_posti) {
            uint32_t posti = g_dir_posti ? g_dir_posti * 2u : 64u;

            dir = (ShmFd **)kmalloc(posti * sizeof(ShmFd *));
            if (dir == NULL) { kfree(nuovo); return ERR(ENOMEM); }
            interrupts_disable();
            if (g_n >= g_dir_posti) {
                uint32_t i;

                for (i = 0; i < g_n; i++) dir[i] = g_dir[i];
                g_dir       = dir;
                g_dir_posti = posti;
            } else {
                scarto = dir;           /* somebody else grew it */
            }
        } else {
            interrupts_disable();
        }
        if (g_n < g_dir_posti) {
            g_dir[g_n] = nuovo;
            g_n++;
            nuovo = NULL;
        }
        interrupts_enable();
        if (scarto) kfree(scarto);
        if (nuovo)  kfree(nuovo);
    }
}

void shmfd_apri(int h)
{
    ShmFd *s;

    interrupts_disable();
    s = da_handle(h);
    if (s) s->rif++;
    interrupts_enable();
}

/* The last descriptor: the object's own reference to each page goes. A page
 * still mapped somewhere lives on with that mapping's reference. */
void shmfd_chiudi_locked(int h)
{
    ShmFd   *s = da_handle(h);
    uint32_t i;

    if (s == NULL) return;
    if (s->rif > 0) s->rif--;
    if (s->rif > 0) return;
    for (i = 0; i < s->pagine; i++) pmm_free_page(s->fisico[i]);
    s->pagine = 0;
    s->byte   = 0;
    s->usato  = 0;
    /* `fisico` stays, empty: the next object made in this slot reuses it */
}

void shmfd_chiudi(int h)
{
    interrupts_disable();
    shmfd_chiudi_locked(h);
    interrupts_enable();
}

uint32_t shmfd_byte(int h)
{
    ShmFd   *s;
    uint32_t b;

    interrupts_disable();
    s = da_handle(h);
    b = s ? s->byte : 0;
    interrupts_enable();
    return b;
}

/* ! THE PAGES ARE TAKEN WITH INTERRUPTS ON, and put in with them off: if
 * another thread changed the size meanwhile, everything taken goes back and
 * we look again. Two ftruncate on one object at once are rare; a page lost
 * or counted twice would not be. */
int32_t shmfd_misura(int h, uint32_t byte)
{
    uint32_t vuole = (uint32_t)(ALIGN_UP((uint64_t)byte, PAGE_SIZE) / PAGE_SIZE);

    for (;;) {
        ShmFd    *s;
        uint32_t  ha, posti, i, servono;
        paddr_t  *lista = NULL, *vecchia = NULL;

        interrupts_disable();
        s = da_handle(h);
        if (s == NULL) { interrupts_enable(); return ERR(EBADF); }
        if ((byte < s->byte && (s->sigilli & F_SEAL_SHRINK)) ||
            (byte > s->byte && (s->sigilli & F_SEAL_GROW))) {
            interrupts_enable();
            return ERR(EPERM);
        }
        ha = s->pagine;
        posti = s->posti;
        if (vuole <= ha) {              /* smaller, or the same */
            for (i = vuole; i < ha; i++) pmm_free_page(s->fisico[i]);
            s->pagine = vuole;
            s->byte   = byte;
            interrupts_enable();
            return 0;
        }
        interrupts_enable();

        servono = vuole - ha;
        if (vuole > posti) {
            uint32_t n = posti * 2u > vuole ? posti * 2u : vuole;

            lista = (paddr_t *)kmalloc(n * sizeof(paddr_t));
            if (lista == NULL) return ERR(ENOMEM);
            posti = n;
        }
        {
            paddr_t *nuove = (paddr_t *)kmalloc(servono * sizeof(paddr_t));

            if (nuove == NULL) { if (lista) kfree(lista); return ERR(ENOMEM); }
            for (i = 0; i < servono; i++) {
                nuove[i] = pmm_alloc_page_utente();
                if (nuove[i] == 0) {
                    while (i-- > 0) pmm_free_page(nuove[i]);
                    kfree(nuove);
                    if (lista) kfree(lista);
                    klog(LOG_WARN, "SHMFD: niente RAM per %u pagine", servono);
                    return ERR(ENOMEM);
                }
                paging_azzera_fisica(nuove[i]);
            }

            interrupts_disable();
            s = da_handle(h);
            if (s == NULL || s->pagine != ha) {     /* changed: again */
                interrupts_enable();
                for (i = 0; i < servono; i++) pmm_free_page(nuove[i]);
                kfree(nuove);
                if (lista) kfree(lista);
                if (s == NULL) return ERR(EBADF);
                continue;
            }
            if (lista) {
                for (i = 0; i < ha; i++) lista[i] = s->fisico[i];
                vecchia   = s->fisico;
                s->fisico = lista;
                s->posti  = posti;
            }
            for (i = 0; i < servono; i++) s->fisico[ha + i] = nuove[i];
            s->pagine = vuole;
            s->byte   = byte;
            interrupts_enable();
            kfree(nuove);
            if (vecchia) kfree(vecchia);
            return 0;
        }
    }
}

int32_t shmfd_mappa(int h, Process *proc, uint32_t vaddr, uint32_t pagine,
                    uint32_t da, uint32_t pg_flags)
{
    ShmFd   *s;
    paddr_t *t;
    uint32_t i;

    if (pagine == 0) return ERR(EINVAL);
    t = (paddr_t *)kmalloc(pagine * sizeof(paddr_t));
    if (t == NULL) return ERR(ENOMEM);

    /* the references first, under the lock: a shrink in another thread
     * cannot give these pages back while we map them */
    interrupts_disable();
    s = da_handle(h);
    if (s == NULL || da > s->pagine || pagine > s->pagine - da) {
        interrupts_enable();
        kfree(t);
        return s ? ERR(EINVAL) : ERR(EBADF);
    }
    /* sealed against writing: a writable mapping is refused (0.396) */
    if ((pg_flags & PG_WRITABLE) && !(pg_flags & PG_CONDIVISA_RO) &&
        (s->sigilli & (F_SEAL_WRITE | F_SEAL_FUTURE_WRITE))) {
        interrupts_enable();
        kfree(t);
        return ERR(EPERM);
    }
    for (i = 0; i < pagine; i++) {
        t[i] = s->fisico[da + i];
        pmm_ref_inc(t[i]);
    }
    interrupts_enable();

    for (i = 0; i < pagine; i++) {
        if (paging_map_page(proc->page_directory, vaddr + i * PAGE_SIZE, t[i],
                            pg_flags | PG_CONDIVISA) != 0) {
            uint32_t j;

            for (j = 0; j < i; j++)
                paging_unmap_page(proc->page_directory, vaddr + j * PAGE_SIZE);
            for (j = 0; j < pagine; j++) pmm_free_page(t[j]);
            kfree(t);
            return ERR(ENOMEM);
        }
    }
    kfree(t);
    return 0;
}

/* =============================================================================
 * read() and write() on the object (D45, 10 December 2026): Linux's memfd is a
 * tmpfs file - read, write that grows it, lseek, pread. OpenJDK and Chromium
 * write their memfds; until today only ftruncate + mmap worked here.
 * ! THROUGH A BOUNCE PAGE: the window keeps interrupts off (paging.c's rule
 * 1), and the program's buffer may fault in. So user <-> bounce with them
 * on, bounce <-> frame with them off and the frame read from the object in
 * the same breath (a shrink cannot free it under us). Bytes copied, 0 at
 * the end, or -errno.
 * ============================================================================= */
static void copia_byte(uint8_t *a, const uint8_t *da, uint32_t n)
{
    while (n--) *a++ = *da++;
}

int32_t shmfd_copia(int h, uint32_t pos, void *buf, uint32_t n, int scrivi)
{
    uint8_t  *rimbalzo, *u = (uint8_t *)buf;
    uint32_t  fatti = 0;

    if (n == 0) return 0;
    if (scrivi) {
        uint32_t fine = pos + n;

        if (shmfd_sigilli(h) & (F_SEAL_WRITE | F_SEAL_FUTURE_WRITE)) return ERR(EPERM);

        if (fine < pos) return ERR(EFBIG);
        if (fine > shmfd_byte(h)) {
            int32_t r = shmfd_misura(h, fine);

            if (r < 0) return r;
        }
    } else {
        uint32_t b = shmfd_byte(h);

        if (pos >= b) return 0;
        if (n > b - pos) n = b - pos;
    }
    rimbalzo = (uint8_t *)kmalloc(PAGE_SIZE);
    if (rimbalzo == NULL) return ERR(ENOMEM);

    while (fatti < n) {
        uint32_t p   = pos + fatti;
        uint32_t off = p & (PAGE_SIZE - 1u);
        uint32_t q   = PAGE_SIZE - off;
        ShmFd   *s;
        void    *v;

        if (q > n - fatti) q = n - fatti;
        if (scrivi) copia_byte(rimbalzo, u + fatti, q);
        interrupts_disable();
        s = da_handle(h);
        if (s == NULL || p / PAGE_SIZE >= s->pagine || (!scrivi && p >= s->byte)) {
            interrupts_enable();        /* shrunk meanwhile: stop here */
            break;
        }
        v = paging_finestra_apri(s->fisico[p / PAGE_SIZE] + off);
        if (scrivi) copia_byte((uint8_t *)v, rimbalzo, q);
        else        copia_byte(rimbalzo, (const uint8_t *)v, q);
        paging_finestra_chiudi();
        interrupts_enable();
        if (!scrivi) copia_byte(u + fatti, rimbalzo, q);
        fatti += q;
    }
    kfree(rimbalzo);
    return (int32_t)fatti;
}

/* =============================================================================
 * SEALS (0.396, voce 178: libfilezilla seals its buffer pool with
 * F_SEAL_SHRINK, so nobody can cut it under the mappings).
 *
 * ! F_SEAL_WRITE AND THE MAPPINGS ALREADY THERE. Linux refuses it (EBUSY)
 * while the object is mapped writable. Here no list of mappings is kept -
 * munmap and fork do not go through this file, and fork copies shared
 * mappings without asking - so the live page tables are looked at instead:
 * every space (spazio_tieni_da), its shared writable runs
 * (paging_tratti_utente), and each page's frame against the object's own.
 * The seal goes on FIRST, under the lock: from then on no writable mapping
 * and no write gets through, so what the walk does not see cannot appear
 * behind it; if it finds one, the seal comes off again.
 * ============================================================================= */
uint32_t shmfd_sigilli(int h)
{
    ShmFd   *s;
    uint32_t v;

    interrupts_disable();
    s = da_handle(h);
    v = s ? s->sigilli : 0;
    interrupts_enable();
    return v;
}

/* shell sort: no recursion, the list can be thousands of frames */
static void ordina_fisici(paddr_t *v, uint32_t n)
{
    uint32_t passo, i, j;

    for (passo = n / 2; passo > 0; passo /= 2)
        for (i = passo; i < n; i++) {
            paddr_t x = v[i];
            for (j = i; j >= passo && v[j - passo] > x; j -= passo) v[j] = v[j - passo];
            v[j] = x;
        }
}

static int tra_i_fisici(const paddr_t *v, uint32_t n, paddr_t f)
{
    uint32_t a = 0, b = n;

    while (a < b) {
        uint32_t m = a + (b - a) / 2;
        if (v[m] == f) return 1;
        if (v[m] < f) a = m + 1; else b = m;
    }
    return 0;
}

/* 1 if some space maps one of v[0..n) writable, 0 if none, -ENOMEM */
static int32_t mappato_scrivibile(const paddr_t *v, uint32_t n)
{
    PagTratto *tr = NULL;
    uint32_t   posti = 0, i = 0;
    PDE       *pd;
    int32_t    trovato = 0;

    while (!trovato && (pd = spazio_tieni_da(&i)) != NULL) {
        uint32_t k, quanti;

        for (;;) {
            quanti = paging_tratti_utente(pd, tr, posti);
            if (quanti <= posti) break;
            if (tr) kfree(tr);
            posti = quanti + 16u;
            tr = (PagTratto *)kmalloc(posti * sizeof(PagTratto));
            if (tr == NULL) { spazio_lascia(pd); return ERR(ENOMEM); }
        }
        for (k = 0; k < quanti && !trovato; k++) {
            vaddr_t va;

            if ((tr[k].tipo & (PAG_TRATTO_W | PAG_TRATTO_S)) != (PAG_TRATTO_W | PAG_TRATTO_S)) continue;
            for (va = tr[k].da; va < tr[k].a && !trovato; va += PAGE_SIZE) {
                uintptr_t pte = paging_pte_leggi(pd, va);

                if (!(pte & PG_PRESENT) || !(pte & PG_WRITABLE) || (pte & PG_CONDIVISA_RO)) continue;
                if (tra_i_fisici(v, n, paging_get_physical(pd, va) & ~(paddr_t)(PAGE_SIZE - 1)))
                    trovato = 1;
            }
        }
        spazio_lascia(pd);
    }
    if (tr) kfree(tr);
    return trovato;
}

int32_t shmfd_sigilla(int h, uint32_t nuovi)
{
    ShmFd    *s;
    paddr_t  *v = NULL;
    uint32_t  n = 0, prima;
    int32_t   r;

    if (nuovi & ~F_SEAL_TUTTI) return ERR(EINVAL);
    for (;;) {
        interrupts_disable();
        s = da_handle(h);
        if (s == NULL) { interrupts_enable(); if (v) kfree(v); return ERR(EBADF); }
        if (s->sigilli & F_SEAL_SEAL) { interrupts_enable(); if (v) kfree(v); return ERR(EPERM); }
        if (!(nuovi & F_SEAL_WRITE) || (s->sigilli & F_SEAL_WRITE) || s->pagine == 0) {
            s->sigilli |= nuovi;
            interrupts_enable();
            if (v) kfree(v);
            return 0;
        }
        if (v && n == s->pagine) break;          /* room for the frames: copy them */
        n = s->pagine;
        interrupts_enable();
        if (v) kfree(v);
        v = (paddr_t *)kmalloc(n * sizeof(paddr_t));
        if (v == NULL) return ERR(ENOMEM);
    }
    /* still under the lock, n == s->pagine: the seal on, the frames copied */
    prima = s->sigilli;
    s->sigilli |= nuovi;
    {
        uint32_t i;
        for (i = 0; i < n; i++) v[i] = s->fisico[i];
    }
    interrupts_enable();

    ordina_fisici(v, n);
    r = mappato_scrivibile(v, n);
    kfree(v);
    if (r == 0) return 0;
    interrupts_disable();
    s = da_handle(h);
    if (s) s->sigilli = prima | (s->sigilli & ~(prima | nuovi));
    interrupts_enable();
    return r < 0 ? r : ERR(EBUSY);
}
