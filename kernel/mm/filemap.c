/* =============================================================================
 * kernel/mm/filemap.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * A FILE MAPPED MAP_SHARED FOR WRITING IS THE SAME MEMORY IN EVERY PROCESS
 * (kernel 0.388, D20a, the user: "A come su linux")
 *
 * Until 0.387 the kernel said ENODEV and the libc made each process a copy
 * written back at msync and munmap: two programs on one SQLite database in
 * WAL mode did not see each other's -shm (Exbird's NS_ERROR_STORAGE_BUSY),
 * and the shared libc had not even the copy. Now a file mapped that way has
 * ONE object here, keyed by the file alone (VFS identity: filecache.c's key
 * has size and mtime, and every write made a new entry), with one frame per
 * page: every mapping maps those frames (PG_CONDIVISA, never copied), and
 * read() and write() go through them (fm_dopo_lettura, fm_dopo_scrittura),
 * so the file and its mappings never disagree.
 *
 * ! DIRTY = MAPPED FOR WRITING. A write through a mapping does not trap, so
 * a page is written back while somebody may still write it: it stays dirty
 * until nobody maps it (count 1). msync, munmap, the last mapper, exit and
 * sync() write the dirty pages back; never past the end of the file (a
 * mapping does not grow it, as on Linux).
 *
 * ! THE OBJECT LIVES WHILE IT HAS MAPPERS (zones) OR USERS (a call sleeping
 * on the disk); the last writes everything back and frees it.
 *
 * ! NO CEILING (the user's rule): the list doubles, the vectors grow with the
 * file.
 *
 * Locking as filecache.c: the list and the vectors change with interrupts
 * off; the disk is read and written with them on.
 * ============================================================================= */

#include "kernel.h"
#include "vfs.h"
#include "pmm.h"
#include "paging.h"
#include "kmalloc.h"
#include "syscall.h"     /* EIO, ENOMEM */
#include "sched.h"       /* g_ticks, 100 a second */
#include "filemap.h"

typedef struct FmFile {
    uint32_t  ident;
    int       h;            /* held open (vfs_dup) to read and write back */
    uint32_t  n;            /* places in f and sporca */
    paddr_t  *f;            /* frame per page, 0 = not read yet */
    uint8_t  *sporca;
    int       mappe;        /* zones that map it */
    int       usi;          /* calls working on it right now */
} FmFile;

static struct FmFile *fm_di(int h);
static FmFile  **g_fm;
static uint32_t  g_fm_n, g_fm_posti;

static uintptr_t fm_chiudi(void)
{
    uintptr_t fl;

    __asm__ volatile ("pushf; pop %0" : "=r"(fl));
    __asm__ volatile ("cli");
    return fl;
}

static void fm_riapri(uintptr_t fl)
{
    if (fl & (1u << 9)) __asm__ volatile ("sti");
}

static FmFile *fm_cerca(uint32_t ident)
{
    uint32_t i;

    for (i = 0; i < g_fm_n; i++) if (g_fm[i]->ident == ident) return g_fm[i];
    return NULL;
}

/* f and sporca long enough for page idx (interrupts on: kmalloc) */
static int fm_cresci(FmFile *o, uint32_t idx)
{
    while (idx >= o->n) {
        uint32_t  n = o->n ? o->n * 2u : 16u, i;
        paddr_t  *f;
        uint8_t  *s;
        uintptr_t fl;

        while (n <= idx) n *= 2u;
        f = (paddr_t *)kmalloc(n * sizeof(paddr_t));
        s = (uint8_t *)kmalloc(n);
        if (f == NULL || s == NULL) { if (f) kfree(f); if (s) kfree(s); return -1; }
        fl = fm_chiudi();
        if (idx < o->n) { fm_riapri(fl); kfree(f); kfree(s); return 0; }
        for (i = 0; i < n; i++) { f[i] = i < o->n ? o->f[i] : 0; s[i] = i < o->n ? o->sporca[i] : 0; }
        {
            paddr_t *vf = o->f;
            uint8_t *vs = o->sporca;

            o->f = f; o->sporca = s; o->n = n;
            fm_riapri(fl);
            if (vf) kfree(vf);
            if (vs) kfree(vs);
        }
    }
    return 0;
}

/* a user less; the last one with no mapper frees it */
static void fm_molla(FmFile *o)
{
    uintptr_t fl = fm_chiudi();
    uint32_t  i;

    if (--o->usi > 0 || o->mappe > 0) { fm_riapri(fl); return; }
    for (i = 0; i < g_fm_n; i++)
        if (g_fm[i] == o) { g_fm[i] = g_fm[--g_fm_n]; break; }
    fm_riapri(fl);
    for (i = 0; i < o->n; i++) if (o->f[i]) pmm_free_page(o->f[i]);
    if (o->f) kfree(o->f);
    if (o->sporca) kfree(o->sporca);
    vfs_close(o->h);
    kfree(o);
}

FmFile *fm_prendi(int h)
{
    VfsStat   st;
    FmFile   *o, *c;
    uintptr_t fl;

    if (h < 0 || vfs_fstat(h, &st) != 0 || st.ident == 0) return NULL;
    for (;;) {
        fl = fm_chiudi();
        c = fm_cerca(st.ident);
        if (c) { c->mappe++; fm_riapri(fl); return c; }
        if (g_fm_n < g_fm_posti) break;
        fm_riapri(fl);
        {
            uint32_t posti = g_fm_posti ? g_fm_posti * 2u : 8u, i;
            FmFile **nuovo = (FmFile **)kmalloc(posti * sizeof(FmFile *));
            FmFile **vecchio;

            if (nuovo == NULL) return NULL;
            fl = fm_chiudi();
            if (posti <= g_fm_posti) { fm_riapri(fl); kfree(nuovo); continue; }
            for (i = 0; i < g_fm_n; i++) nuovo[i] = g_fm[i];
            vecchio = g_fm; g_fm = nuovo; g_fm_posti = posti;
            fm_riapri(fl);
            if (vecchio) kfree(vecchio);
        }
    }
    fm_riapri(fl);

    o = (FmFile *)kmalloc(sizeof(FmFile));
    if (o == NULL) return NULL;
    o->ident = st.ident; o->n = 0; o->f = NULL; o->sporca = NULL; o->mappe = 1; o->usi = 0;
    if (vfs_dup(h) < 0) { kfree(o); return NULL; }
    o->h = h;
    /* (0.408) room for the first 4 GB at most: the rest when a page of it is
     * touched (fm_pagina_dentro), a big file need not be mapped whole */
    if (fm_cresci(o, st.dimensione == 0 ? 0u : st.dimensione > 0xFFFFFFFFull ? 0xFFFFFu :
                     (uint32_t)((st.dimensione - 1u) / PAGE_SIZE)) != 0) {
        vfs_close(h); kfree(o); return NULL;
    }
    fl = fm_chiudi();
    c = fm_cerca(st.ident);
    if (c == NULL && g_fm_n < g_fm_posti) { g_fm[g_fm_n++] = o; fm_riapri(fl); return o; }
    if (c) c->mappe++;
    fm_riapri(fl);
    /* somebody made it meanwhile (or the list is full again: rare, retry) */
    kfree(o->f); kfree(o->sporca); vfs_close(o->h); kfree(o);
    return c ? c : fm_prendi(h);
}

void fm_ancora(FmFile *o)
{
    uintptr_t fl = fm_chiudi();

    o->mappe++;
    fm_riapri(fl);
}

void fm_lascia(FmFile *o)
{
    uintptr_t fl = fm_chiudi();

    o->usi++;
    o->mappe--;
    fm_riapri(fl);
    if (o->mappe == 0) fm_riscrivi(o, 0, o->n);
    fm_molla(o);
}

static paddr_t fm_pagina_dentro(FmFile *o, uint32_t idx, int sporca)
{
    uintptr_t fl = fm_chiudi();
    paddr_t   fr = 0, p;
    uint8_t  *buf, *dst;
    VfsStat   st;
    uint32_t  n = 0, b;
    int       letti = 0;

    o->usi++;
    if (idx < o->n && o->f[idx] && pmm_ref_inc(o->f[idx]) == 0) {
        fr = o->f[idx];
        if (sporca) o->sporca[idx] = 1;
    }
    fm_riapri(fl);
    if (fr) { fm_molla(o); return fr; }

    __asm__ volatile ("sti");
    if (fm_cresci(o, idx) != 0 || vfs_fstat(o->h, &st) != 0) { fm_molla(o); return 0; }
    if ((uint64_t)idx * PAGE_SIZE < st.dimensione) {
        uint64_t resto = st.dimensione - (uint64_t)idx * PAGE_SIZE;
        n = resto > PAGE_SIZE ? PAGE_SIZE : (uint32_t)resto;
    }
    buf = (uint8_t *)kmalloc(PAGE_SIZE);
    if (buf == NULL) { fm_molla(o); return 0; }
    if (n) {
        letti = vfs_read_grezza(o->h, buf, n, (uint64_t)idx * PAGE_SIZE);
        if (letti < 0 || (uint32_t)letti < n) {
            klog(LOG_ERROR, "FM: pagina %u del file %08x: letti %d di %u", idx, o->ident, letti, n);
            kfree(buf); fm_molla(o); return 0;
        }
    }
    p = paging_pagina_utente();
    if (p != 0) {
        dst = (uint8_t *)paging_finestra_apri(p);
        for (b = 0; b < n; b++) dst[b] = buf[b];
        for (; b < PAGE_SIZE; b++) dst[b] = 0;
        paging_finestra_chiudi();
    }
    kfree(buf);
    if (p == 0) { fm_molla(o); return 0; }

    fl = fm_chiudi();
    if (o->f[idx] == 0) { o->f[idx] = p; p = 0; }      /* else another fault was first */
    if (pmm_ref_inc(o->f[idx]) == 0) { fr = o->f[idx]; if (sporca) o->sporca[idx] = 1; }
    fm_riapri(fl);
    if (p) pmm_free_page(p);
    fm_molla(o);
    return fr;
}

int fm_riscrivi(FmFile *o, uint32_t da, uint32_t a)
{
    VfsStat   st;
    uint8_t  *buf, *src;
    uint32_t  i, len, b;
    uintptr_t fl;
    int       err = 0;

    fl = fm_chiudi();
    o->usi++;
    fm_riapri(fl);
    if (vfs_fstat(o->h, &st) != 0) { fm_molla(o); return -EIO; }
    buf = (uint8_t *)kmalloc(PAGE_SIZE);
    if (buf == NULL) { fm_molla(o); return -ENOMEM; }

    for (i = da; i < a; i++) {
        paddr_t fr = 0;
        int     r;

        fl = fm_chiudi();
        if (i < o->n && o->f[i] && o->sporca[i] && pmm_ref_inc(o->f[i]) == 0) fr = o->f[i];
        fm_riapri(fl);
        if (fr == 0) continue;
        if ((uint64_t)i * PAGE_SIZE < st.dimensione) {
            uint64_t resto = st.dimensione - (uint64_t)i * PAGE_SIZE;

            len = resto > PAGE_SIZE ? PAGE_SIZE : (uint32_t)resto;
            src = (uint8_t *)paging_finestra_apri(fr);
            for (b = 0; b < len; b++) buf[b] = src[b];
            paging_finestra_chiudi();
            r = vfs_write_grezza(o->h, buf, len, (uint64_t)i * PAGE_SIZE);
            if (r < 0 || (uint32_t)r < len) {
                klog(LOG_ERROR, "FM: pagina %u del file %08x non riscritta (%d)", i, o->ident, r);
                err = -EIO;
                pmm_free_page(fr);
                continue;
            }
        }
        /* clean only when nobody maps it: the cache's reference and ours */
        fl = fm_chiudi();
        if (pmm_ref_count(fr) <= 2u) o->sporca[i] = 0;
        fm_riapri(fl);
        pmm_free_page(fr);
    }
    kfree(buf);
    fm_molla(o);
    return err;
}

void fm_riscrivi_di(int h)
{
    FmFile *o;

    if (g_fm_n == 0 || (o = fm_di(h)) == NULL) return;
    (void)fm_riscrivi(o, 0, o->n);
    fm_molla(o);
}

void fm_riscrivi_tutti(void)
{
    uint32_t  i = 0;
    uintptr_t fl;

    for (;;) {
        FmFile *o;

        fl = fm_chiudi();
        if (i >= g_fm_n) { fm_riapri(fl); return; }
        o = g_fm[i++];
        o->usi++;
        fm_riapri(fl);
        (void)fm_riscrivi(o, 0, o->n);
        fm_molla(o);
    }
}

/* ! EVERY 30 s, AS LINUX'S dirty_expire: the kernel has no thread of its
 * own, so the end of somebody's system call does it (syscall.c, the same
 * safe point where an interrupted process syncs the disks). A program that
 * only writes its mapping and never msyncs loses at most 30 s in a crash. */
#define FM_OGNI (30u * 100u)
static uint32_t g_fm_ultimo;
static int      g_fm_in_corso;

void fm_periodica(void)
{
    uintptr_t fl;

    if (g_fm_n == 0 || (uint32_t)(g_ticks - g_fm_ultimo) < FM_OGNI) return;
    fl = fm_chiudi();
    if (g_fm_in_corso || (uint32_t)(g_ticks - g_fm_ultimo) < FM_OGNI) { fm_riapri(fl); return; }
    g_fm_in_corso = 1;
    g_fm_ultimo   = g_ticks;
    __asm__ volatile ("sti");       /* the disk waits on its interrupts */
    fm_riscrivi_tutti();
    g_fm_in_corso = 0;
    if (!(fl & (1u << 9))) __asm__ volatile ("cli");
}

/* the object of handle h with one user more, or NULL (no object: the usual case) */
static FmFile *fm_di(int h)
{
    VfsStat   st;
    FmFile   *o;
    uintptr_t fl;

    if (g_fm_n == 0 || vfs_fstat(h, &st) != 0 || st.ident == 0) return NULL;
    fl = fm_chiudi();
    o = fm_cerca(st.ident);
    if (o) o->usi++;
    fm_riapri(fl);
    return o;
}

/* ! THROUGH A BOUNCE BUFFER: buf may be a program's memory, and touching it
 * may fault while the window is open (the fault would use the window). */
static void fm_copia(FmFile *o, uint8_t *buf, uint32_t n, uint64_t off, int verso_file)
{
    uint8_t *t = (uint8_t *)kmalloc(PAGE_SIZE), *w;
    uint32_t fatto = 0;

    if (t == NULL) return;
    while (fatto < n) {
        uint64_t  pos = off + fatto;
        uint32_t  i = (uint32_t)(pos / PAGE_SIZE), dentro = (uint32_t)(pos % PAGE_SIZE);
        uint32_t  k = PAGE_SIZE - dentro, b;
        paddr_t   fr = 0;
        uintptr_t fl;

        if (k > n - fatto) k = n - fatto;
        fl = fm_chiudi();
        if (i < o->n && o->f[i] && pmm_ref_inc(o->f[i]) == 0) fr = o->f[i];
        fm_riapri(fl);
        if (fr) {
            if (verso_file) {
                for (b = 0; b < k; b++) t[b] = buf[fatto + b];
                w = (uint8_t *)paging_finestra_apri(fr);
                for (b = 0; b < k; b++) w[dentro + b] = t[b];
                paging_finestra_chiudi();
            } else {
                w = (uint8_t *)paging_finestra_apri(fr);
                for (b = 0; b < k; b++) t[b] = w[dentro + b];
                paging_finestra_chiudi();
                for (b = 0; b < k; b++) buf[fatto + b] = t[b];
            }
            pmm_free_page(fr);
        }
        fatto += k;
    }
    kfree(t);
}

void fm_dopo_lettura(int h, void *buf, uint32_t n, uint64_t off)
{
    FmFile *o;

    if (g_fm_n == 0 || n == 0 || (o = fm_di(h)) == NULL) return;
    fm_copia(o, (uint8_t *)buf, n, off, 0);
    fm_molla(o);
}

void fm_dopo_scrittura(int h, const void *buf, uint32_t n, uint64_t off)
{
    FmFile *o;

    if (g_fm_n == 0 || n == 0 || (o = fm_di(h)) == NULL) return;
    fm_copia(o, (uint8_t *)buf, n, off, 1);
    fm_molla(o);
}

/* the caller's interrupt flag back as it was (the disk wants them on) */
paddr_t fm_pagina(FmFile *o, uint32_t idx)
{
    uintptr_t fl;
    paddr_t   fr;

    __asm__ volatile ("pushf; pop %0" : "=r"(fl));
    fr = fm_pagina_dentro(o, idx, 1);
    if (fl & (1u << 9)) __asm__ volatile ("sti"); else __asm__ volatile ("cli");
    return fr;
}

/* ! A READ-ONLY MAPPING OF A FILE SOMEBODY MAPS FOR WRITING SEES HIS WRITES:
 * it maps the object's frames. Pages a read-only mapping took from
 * filecache.c BEFORE the object was made stay as they were read (two caches,
 * where Linux has one): the case is a reader that maps first and a writer
 * that maps after, and SQLite's -shm is mapped for writing by everybody. */
paddr_t fm_pagina_lettura(int h, uint32_t idx, int *c_e)
{
    uintptr_t fl;
    FmFile   *o;
    paddr_t   fr;

    *c_e = 0;
    if (g_fm_n == 0 || (o = fm_di(h)) == NULL) return 0;
    *c_e = 1;
    __asm__ volatile ("pushf; pop %0" : "=r"(fl));
    fr = fm_pagina_dentro(o, idx, 0);
    if (fl & (1u << 9)) __asm__ volatile ("sti"); else __asm__ volatile ("cli");
    fm_molla(o);
    return fr;
}
