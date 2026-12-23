/* =============================================================================
 * kernel/mm/zone.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * ZONES OF FILES, LOADED AT THE FIRST TOUCH (kernel 0.371, voce 120)
 *
 * Until 0.370 only the executable's pages came when touched (pf_carica_da_file,
 * the VMAs of elf.c). A file mapped without writing was read whole at mmap
 * (omni.ja, 106 MB, at Firefox's first process), and the read-only pages of a
 * .so whole at its first mapping (condivise.c). The disk read what nobody
 * would touch, before the program could do anything.
 *
 * Now both are ZONES: pages [vstart, vend) of the space are pages of a file
 * from file_off, and a fault there takes the page from filecache.c - the same
 * frame for the whole machine - as the executable's pages do. This is the
 * "list of the zones of a process" the comment at mmap waited for (voce 16).
 *
 * ! READ-ONLY ONLY. A write to a zone page is an mprotect away, and then
 *   paging_proteggi brings the page in first and makes it copy on write.
 * ! THE LEADER OF THE GROUP KEEPS THEM (proc_spazio_capo): threads share one
 *   space, as for heap_end. They change inside a syscall of the space
 *   (mmap, munmap, SYS_SO_MAPPA under proc_spazio_prendi), at fork, exec and
 *   exit.
 * ! A FAULT SLEEPS ON THE DISK with the zone copied, the file held by a
 *   vfs_dup of its own: meanwhile another thread may munmap it. zone_gen
 *   says the list moved, and then the zone is looked for again before the
 *   frame goes in.
 * ! NO CEILING (the user's rule): a list that doubles when full.
 *
 * ! A FAULT AS ON LINUX (0.371, measured): a page already in filecache is
 *   mapped with no VFS at all (fc_c_e), and with it the neighbours the cache
 *   has (fault-around, ZONA_INTORNO). A page that is missing is read with
 *   the missing pages around it in one request (read-around, the same
 *   window): page by page, Firefox's first start compiling omni.ja took
 *   158 s against 111 for the whole file read at mmap.
 * ============================================================================= */

#include "kernel.h"
#include "sched.h"
#include "paging.h"
#include "pmm.h"
#include "kmalloc.h"
#include "vfs.h"
#include "syscall.h"     /* ENOMEM, EINVAL, EBADF */
#include "filecache.h"
#include "filemap.h"
#include "zone.h"

/* pages around a fault: 32 = 128 KB, Linux's ra_pages */
#define ZONA_INTORNO 32u

static int posto(Process *p, uint32_t piu)
{
    ProcZona *nuovo;
    uint32_t  posti, i;

    if (p->n_zone + piu <= p->zone_posti) return 0;
    posti = p->zone_posti ? p->zone_posti * 2u : 8u;
    while (posti < p->n_zone + piu) posti *= 2u;
    nuovo = (ProcZona *)kmalloc(posti * sizeof(ProcZona));
    if (nuovo == NULL) return -ENOMEM;
    for (i = 0; i < p->n_zone; i++) nuovo[i] = p->zone[i];
    if (p->zone) kfree(p->zone);
    p->zone = nuovo;
    p->zone_posti = posti;
    return 0;
}

void zona_togli(Process *p, uint32_t va, uint32_t pagine)
{
    uint64_t fine;
    uint32_t i;

    p = proc_spazio_capo(p);
    if (p == NULL || p->n_zone == 0 || pagine == 0) return;
    va  &= ~(uint32_t)(PAGE_SIZE - 1);
    fine = (uint64_t)va + (uint64_t)pagine * PAGE_SIZE;

ancora:
    for (i = 0; i < p->n_zone; i++) {
        ProcZona *z = &p->zone[i];

        if ((uint64_t)z->vstart >= fine || z->vend <= va) continue;
        if (z->vstart < va && (uint64_t)z->vend > fine) {
            /* across both edges: the right part becomes a zone of its own */
            ProcZona destra = *z;

            if (posto(p, 1) != 0 || vfs_dup(p->zone[i].handle) < 0) {
                /* the middle is not mapped any more: its pages to the file */
                if (p->zone[i].fm)
                    (void)fm_riscrivi(p->zone[i].fm, (p->zone[i].file_off + (va - p->zone[i].vstart)) / PAGE_SIZE,
                                      (p->zone[i].file_off + ((uint32_t)fine - p->zone[i].vstart)) / PAGE_SIZE);
                klog(LOG_WARN, "ZONE: PID %u, zona 0x%08x-0x%08x tagliata a 0x%08x "
                     "(niente memoria per il pezzo dopo 0x%08x)", p->pid,
                     z->vstart, z->vend, va, (uint32_t)fine);
                p->zone[i].vend = va;
                p->zone_gen++;
                continue;
            }
            destra.file_off += (uint32_t)fine - destra.vstart;
            destra.vstart    = (uint32_t)fine;
            if (destra.fm) fm_ancora(destra.fm);
            p->zone[i].vend  = va;
            p->zone[p->n_zone++] = destra;
            p->zone_gen++;
            if (destra.fm)
                (void)fm_riscrivi(destra.fm, (destra.file_off - ((uint32_t)fine - va)) / PAGE_SIZE,
                                  destra.file_off / PAGE_SIZE);
            goto ancora;
        }
        if (z->vstart < va) {
            struct FmFile *fm = z->fm;
            uint32_t da = (z->file_off + (va - z->vstart)) / PAGE_SIZE;
            uint32_t a  = (z->file_off + (z->vend - z->vstart)) / PAGE_SIZE;

            z->vend = va; p->zone_gen++;
            if (fm) { (void)fm_riscrivi(fm, da, a); goto ancora; }
            continue;
        }
        if ((uint64_t)z->vend > fine) {
            struct FmFile *fm = z->fm;
            uint32_t da = z->file_off / PAGE_SIZE;

            z->file_off += (uint32_t)fine - z->vstart;
            z->vstart    = (uint32_t)fine;
            p->zone_gen++;
            if (fm) { (void)fm_riscrivi(fm, da, z->file_off / PAGE_SIZE); goto ancora; }
            continue;
        }
        /* inside: it goes. vfs_close may sleep: the list is out of our hands
         * until it returns, so from the top again */
        {
            int h = z->handle;
            struct FmFile *fm = z->fm;

            *z = p->zone[--p->n_zone];
            p->zone_gen++;
            if (fm) fm_lascia(fm);      /* writes back what nobody else maps */
            vfs_close(h);
            goto ancora;
        }
    }
}

int zona_aggiungi(Process *p, uint32_t va, uint32_t pagine, int h, uint64_t off,
                  uint32_t pg_flags)
{
    ProcZona z;

    p = proc_spazio_capo(p);
    if (p == NULL || pagine == 0 || h < 0 || (va & (PAGE_SIZE - 1)) || (off & (PAGE_SIZE - 1)))
        return -EINVAL;
    if (pagine > (0xFFFFFFFFu - va) / PAGE_SIZE + 1u) return -EINVAL;
    zona_togli(p, va, pagine);
    if (posto(p, 1) != 0) return -ENOMEM;
    if (fc_chiave(h, &z.chiave) != 0) return -EBADF;
    if (vfs_dup(h) < 0) return -EBADF;
    z.vstart   = va;
    z.vend     = va + pagine * PAGE_SIZE;
    z.file_off = off;
    z.pg_flags = (pg_flags | PG_PRESENT) & ~(uint32_t)PG_WRITABLE;
    z.handle   = h;
    z.fm       = NULL;
    p->zone[p->n_zone++] = z;
    p->zone_gen++;
    return 0;
}

int zona_aggiungi_scrivibile(Process *p, uint32_t va, uint32_t pagine, int h, uint64_t off,
                             uint32_t pg_flags)
{
    ProcZona z;

    p = proc_spazio_capo(p);
    if (p == NULL || pagine == 0 || h < 0 || (va & (PAGE_SIZE - 1)) || (off & (PAGE_SIZE - 1)))
        return -EINVAL;
    if (pagine > (0xFFFFFFFFu - va) / PAGE_SIZE + 1u) return -EINVAL;
    zona_togli(p, va, pagine);
    if (posto(p, 1) != 0) return -ENOMEM;
    if (fc_chiave(h, &z.chiave) != 0) return -EBADF;
    z.fm = fm_prendi(h);
    if (z.fm == NULL) return -ENOMEM;
    if (vfs_dup(h) < 0) { fm_lascia(z.fm); return -EBADF; }
    z.vstart   = va;
    z.vend     = va + pagine * PAGE_SIZE;
    z.file_off = off;
    z.pg_flags = pg_flags | PG_PRESENT | PG_WRITABLE | PG_CONDIVISA;
    z.handle   = h;
    if (posto(p, 1) != 0) { vfs_close(h); fm_lascia(z.fm); return -ENOMEM; }
    p->zone[p->n_zone++] = z;
    p->zone_gen++;
    return 0;
}

static int trova(const Process *c, uint32_t pagina, ProcZona *out);

int zona_contiene(Process *p, uint32_t va)
{
    ProcZona z;
    Process *c = proc_spazio_capo(p);

    return c != NULL && c->n_zone != 0 && trova(c, va & ~(uint32_t)(PAGE_SIZE - 1), &z);
}

/* one zone becomes two at `taglio` (inside it); the right one is new */
static int spezza(Process *p, uint32_t i, uint32_t taglio)
{
    ProcZona destra;

    if (posto(p, 1) != 0 || vfs_dup(p->zone[i].handle) < 0) return -ENOMEM;
    destra = p->zone[i];
    destra.file_off += taglio - destra.vstart;
    destra.vstart    = taglio;
    if (destra.fm) fm_ancora(destra.fm);
    p->zone[i].vend  = taglio;
    p->zone[p->n_zone++] = destra;
    p->zone_gen++;
    return 0;
}

int zona_permessi(Process *p, uint32_t va, uint32_t pagine, int leggibile, int scrivibile, int eseguibile)
{
    uint64_t fine;
    uint32_t i;

    p = proc_spazio_capo(p);
    if (p == NULL || p->n_zone == 0 || pagine == 0) return 0;
    va  &= ~(uint32_t)(PAGE_SIZE - 1);
    fine = (uint64_t)va + (uint64_t)pagine * PAGE_SIZE;
    for (i = 0; i < p->n_zone; i++) {
        ProcZona *z = &p->zone[i];
        uint32_t  f;

        if ((uint64_t)z->vstart >= fine || z->vend <= va) continue;
        if (z->vstart < va) { if (spezza(p, i, va) != 0) return -ENOMEM; continue; }
        if ((uint64_t)z->vend > fine) {
            if (spezza(p, i, (uint32_t)fine) != 0) return -ENOMEM;
            z = &p->zone[i];
        }
        f = z->pg_flags & ~(uint32_t)(PG_USER | PG_WRITABLE | PG_NOEXEC | (z->fm ? 0u : PG_COW));
        if (!eseguibile) f |= PG_NOEXEC;
        if (leggibile || scrivibile) f |= PG_USER;
        if (scrivibile) f |= z->fm ? PG_WRITABLE : PG_COW;
        z->pg_flags = f;
        p->zone_gen++;
    }
    return 0;
}

int zona_riscrivi(Process *p, uint32_t va, uint32_t pagine)
{
    uint64_t fine;
    uint32_t i, gen;
    int      err = 0;

    p = proc_spazio_capo(p);
    if (p == NULL) return -EINVAL;
    va  &= ~(uint32_t)(PAGE_SIZE - 1);
    fine = (uint64_t)va + (uint64_t)pagine * PAGE_SIZE;
ancora:
    gen = p->zone_gen;
    for (i = 0; i < p->n_zone; i++) {
        ProcZona z = p->zone[i];
        uint32_t da, a;
        int      r;

        if (!z.fm || (uint64_t)z.vstart >= fine || z.vend <= va) continue;
        da = z.vstart > va ? z.vstart : va;
        a  = (uint64_t)z.vend < fine ? z.vend : (uint32_t)fine;
        fm_ancora(z.fm);        /* alive while we sleep on the disk */
        r = fm_riscrivi(z.fm, (z.file_off + (da - z.vstart)) / PAGE_SIZE,
                        (z.file_off + (a - z.vstart) + PAGE_SIZE - 1u) / PAGE_SIZE);
        fm_lascia(z.fm);
        if (r < 0) err = r;
        if (p->zone_gen != gen) goto ancora;    /* the list moved meanwhile */
    }
    return err;
}

/* ! THE LIST LEAVES THE PCB BEFORE ANYTHING SLEEPS (15/12/2026, the .253):
 * vfs_close and fm_lascia wait for the VFS lock, and init's reaper calls this
 * on a zombie. Meanwhile the parent reaped it and its PCB slot went to a new
 * process: the loop, reading p->zone again after each close, emptied the
 * NEW process's zones - grep and a fresh pm died on the first page of
 * libc.so they had not touched yet, with no word from zona_carica. Now the
 * array is taken whole first, then closed from our own hands. */
void zone_tutte_via(Process *p)
{
    ProcZona *lista;
    uint32_t  n, i;

    if (p == NULL) return;
    blocchi_via(p);             /* mlock's ranges go with the image (0.393) */
    buchi_via(p);               /* and the holes of the space (0.395) */
    lista = p->zone;
    n     = p->n_zone;
    p->zone = NULL;
    p->n_zone = 0;
    p->zone_posti = 0;
    p->zone_gen++;
    for (i = 0; i < n; i++) {
        if (lista[i].fm) fm_lascia(lista[i].fm);
        vfs_close(lista[i].handle);
    }
    if (lista) kfree(lista);
}

void zone_libera(Process *p)
{
    zone_tutte_via(p);          /* the list goes with it */
}

int zone_copia(Process *figlio, Process *padre)
{
    uint32_t i;

    padre = proc_spazio_capo(padre);
    if (figlio == NULL || padre == NULL) return 0;
    buchi_copia(figlio, padre);         /* the same space, the same holes (0.395) */
    if (padre->n_zone == 0) return 0;
    if (posto(figlio, padre->n_zone) != 0) return -ENOMEM;
    for (i = 0; i < padre->n_zone; i++) {
        if (vfs_dup(padre->zone[i].handle) < 0) continue;      /* closed: lost */
        if (padre->zone[i].fm) fm_ancora(padre->zone[i].fm);
        figlio->zone[figlio->n_zone++] = padre->zone[i];
    }
    figlio->zone_gen++;
    return 0;
}

static int trova(const Process *c, uint32_t pagina, ProcZona *out)
{
    uint32_t i;

    for (i = 0; i < c->n_zone; i++) {
        if (pagina >= c->zone[i].vstart && pagina < c->zone[i].vend) {
            *out = c->zone[i];
            return 1;
        }
    }
    return 0;
}

/* The neighbours of `pagina` in [da, a) of the zone that the cache already
 * has, mapped too: no disk, no sleep. */
static void intorno(Process *p, const ProcZona *z, uint32_t pagina, uint32_t da, uint32_t a)
{
    uint32_t q;

    for (q = da; q < a; q += PAGE_SIZE) {
        paddr_t fr;

        if (q == pagina || paging_get_physical(p->page_directory, q) != 0) continue;
        fr = fc_c_e(&z->chiave, (z->file_off + (q - z->vstart)) / PAGE_SIZE);
        if (fr == 0) continue;
        if (paging_map_page(p->page_directory, q, fr, z->pg_flags) != 0) { pmm_free_page(fr); return; }
    }
}

/* ! A PAGE WHOLLY PAST THE END OF THE FILE IS SIGBUS (0.409, listabug K7), as
 * Linux: it was a page of zeros, and a program whose file somebody had cut
 * took them for data. The last, partial page is still there with its zeros.
 * ! Asked only where the disk would be anyway: a page the cache already has
 * is mapped without a look at the VFS, and one mapped before the cut stays. */
static int oltre_la_fine(const ProcZona *z, uint32_t idx)
{
    VfsStat st;

    return vfs_fstat(z->handle, &st) == 0 && (uint64_t)idx * PAGE_SIZE >= st.dimensione;
}

int zona_carica(Process *p, uint32_t va)
{
    Process *c = proc_spazio_capo(p);
    uint32_t pagina = va & ~(uint32_t)(PAGE_SIZE - 1), gen, idx, da, a, mezzo;
    ProcZona z, z2;
    paddr_t  fr;
    int      letto = 0, dell_oggetto = 0;

    if (p == NULL || c == NULL || p->page_directory == NULL || c->n_zone == 0) return 0;
    if (!trova(c, pagina, &z)) return 0;
    if (paging_get_physical(p->page_directory, pagina) != 0) return 1;

    /* the window: ZONA_INTORNO pages around the fault, inside the zone */
    mezzo = (ZONA_INTORNO / 2u) * PAGE_SIZE;
    da = pagina - z.vstart > mezzo ? pagina - mezzo : z.vstart;
    a  = z.vend - pagina > ZONA_INTORNO * PAGE_SIZE - (pagina - da) ?
         da + ZONA_INTORNO * PAGE_SIZE : z.vend;

    gen = c->zone_gen;
    idx = (z.file_off + (pagina - z.vstart)) / PAGE_SIZE;
    if (z.fm && oltre_la_fine(&z, idx)) return 2;
    if (z.fm) {
        /* MAP_SHARED for writing: the object's frame, never a copy */
        fm_ancora(z.fm);
        fr = fm_pagina(z.fm, idx);
        fm_lascia(z.fm);
        letto = 1;
    } else {
        /* a file somebody maps for writing: its object's frame (0.388) */
        fr = fm_pagina_lettura(z.handle, idx, &dell_oggetto);
        if (dell_oggetto) letto = 1;
        else fr = fc_c_e(&z.chiave, idx);
    }
    if (fr == 0 && !z.fm && !dell_oggetto) {
        if (vfs_dup(z.handle) < 0) {
            /* ! the zone holds a reference of its own: somebody closed it
             * once too often (the .253, 15/12/2026: grep and pm died here
             * without a word) */
            klog(LOG_ERROR, "ZONE: PID %u, pagina 0x%08x: il file della zona (handle %d) "
                 "e' chiuso", p->pid, pagina, z.handle);
            return 0;
        }
        if (oltre_la_fine(&z, idx)) { vfs_close(z.handle); return 2; }
        fr = fc_leggi(&z.chiave, z.handle, idx,
                      (z.file_off + (da - z.vstart)) / PAGE_SIZE,
                      (z.file_off + (a - z.vstart)) / PAGE_SIZE);
        if (fr == 0) fr = fc_pagina_privata(z.handle, idx);     /* the last piece, past the end */
        vfs_close(z.handle);
        letto = 1;
    }
    if (fr == 0) {
        klog(LOG_ERROR, "ZONE: PID %u, pagina 0x%08x del file (pagina %u): niente frame",
             p->pid, pagina, idx);
        return 0;
    }

    /* the list moved while we read: still the same zone page? */
    if (letto && c->zone_gen != gen &&
        (!trova(c, pagina, &z2) || z2.handle != z.handle || z2.fm != z.fm ||
         z2.file_off + (pagina - z2.vstart) != (uint64_t)idx * PAGE_SIZE)) {
        pmm_free_page(fr);
        return 1;               /* the fault comes again, and decides */
    }
    if (paging_get_physical(p->page_directory, pagina) != 0) {
        pmm_free_page(fr);      /* another thread mapped it meanwhile */
        return 1;
    }
    if (paging_map_page(p->page_directory, pagina, fr, z.pg_flags) != 0) {
        pmm_free_page(fr);
        klog(LOG_ERROR, "ZONE: PID %u, mapping fallito per 0x%08x", p->pid, pagina);
        return 0;
    }
    if (c->zone_gen == gen && !z.fm && !dell_oggetto) intorno(p, &z, pagina, da, a);
    return 1;
}

void zone_racconta(Process *p, uint32_t va)
{
    Process *c = proc_spazio_capo(p);
    uint32_t i, sotto = 0, sopra = 0xFFFFFFFFu, is = 0xFFFFFFFFu, ia = 0xFFFFFFFFu;

    if (c == NULL) return;
    klog(LOG_ERROR, "PF:   zone di file: %u (gen %u)", c->n_zone, c->zone_gen);
    for (i = 0; i < c->n_zone; i++) {
        const ProcZona *z = &c->zone[i];

        if (va >= z->vstart && va < z->vend) {
            klog(LOG_ERROR, "PF:   zona 0x%08x..0x%08x file pagina %u handle %d rif %d%s   <-- QUI",
                 z->vstart, z->vend, (uint32_t)(z->file_off / PAGE_SIZE), z->handle, vfs_rif(z->handle),
                 z->fm ? " condivisa" : "");
            return;
        }
        if (z->vend <= va && z->vend > sotto) { sotto = z->vend; is = i; }
        if (z->vstart > va && z->vstart < sopra) { sopra = z->vstart; ia = i; }
    }
    /* none holds it: the two around it say what is missing */
    for (i = 0; i < 2; i++) {
        uint32_t k = i ? ia : is;

        if (k == 0xFFFFFFFFu) continue;
        klog(LOG_ERROR, "PF:   nessuna zona qui; %s: 0x%08x..0x%08x file pagina %u handle %d rif %d",
             i ? "dopo" : "prima", c->zone[k].vstart, c->zone[k].vend, (uint32_t)(c->zone[k].file_off / PAGE_SIZE),
             c->zone[k].handle, vfs_rif(c->zone[k].handle));
    }
}

int blocchi_dentro(const Process *capo, uint32_t va);   /* below */
void blocchi_via(Process *capo);

/* =============================================================================
 * PAGES THAT NEVER GO TO THE SWAP - mlock's ranges (0.393, voce 181 step 1)
 *
 * On the leader of the space: pairs [from, to) of page addresses, sorted and
 * apart (touching ranges are joined), blocchi_pagine the pages they hold.
 * Read by paging_vittima with interrupts off: a new list is filled first and
 * put in place by one store, the old one freed after, so the reader sees one
 * list or the other, whole.
 * ============================================================================= */
static void blocchi_conta(Process *c)
{
    uint32_t i, n = 0;

    for (i = 0; i < c->blocchi_n; i++) n += (c->blocchi[2 * i + 1] - c->blocchi[2 * i]) / PAGE_SIZE;
    c->blocchi_pagine = n;
}

/* the list rebuilt with [da, a) added (aggiungi) or taken away */
static int blocchi_rifai(Process *c, uint32_t da, uint32_t a, int aggiungi)
{
    uint32_t *nuova, *vecchia = c->blocchi, i, n = 0, posti = c->blocchi_n + 2;
    int       messo = !aggiungi;

    nuova = (uint32_t *)kmalloc(posti * 2 * sizeof(uint32_t));
    if (nuova == NULL) return -ENOMEM;
    for (i = 0; i < c->blocchi_n; i++) {
        uint32_t x = vecchia[2 * i], y = vecchia[2 * i + 1];

        if (aggiungi) {
            if (y < da) { nuova[2 * n] = x; nuova[2 * n + 1] = y; n++; continue; }
            if (x > a) {
                if (!messo) { nuova[2 * n] = da; nuova[2 * n + 1] = a; n++; messo = 1; }
                nuova[2 * n] = x; nuova[2 * n + 1] = y; n++;
                continue;
            }
            if (x < da) da = x;                 /* touching or overlapping: one */
            if (y > a)  a  = y;
        } else {
            if (y <= da || x >= a) { nuova[2 * n] = x; nuova[2 * n + 1] = y; n++; continue; }
            if (x < da) { nuova[2 * n] = x;  nuova[2 * n + 1] = da; n++; }
            if (y > a)  { nuova[2 * n] = a;  nuova[2 * n + 1] = y;  n++; }
        }
    }
    if (!messo) { nuova[2 * n] = da; nuova[2 * n + 1] = a; n++; }
    {
        uint32_t fl = read_eflags();

        interrupts_disable();
        c->blocchi = nuova;
        c->blocchi_n = n;
        c->blocchi_posti = posti;
        blocchi_conta(c);
        if (fl & 0x200u) interrupts_enable();
    }
    if (vecchia) kfree(vecchia);
    return 0;
}

int blocchi_aggiungi(Process *capo, uint32_t da, uint32_t a)
{
    if (capo == NULL || a <= da) return 0;
    return blocchi_rifai(capo, da, a, 1);
}

void blocchi_togli(Process *capo, uint32_t da, uint32_t a)
{
    if (capo == NULL || a <= da || capo->blocchi_n == 0) return;
    (void)blocchi_rifai(capo, da, a, 0);    /* no room: they stay, harmless */
}

void blocchi_via(Process *capo)
{
    uint32_t *l;
    uint32_t  fl;

    if (capo == NULL) return;
    fl = read_eflags();
    interrupts_disable();
    l = capo->blocchi;
    capo->blocchi = NULL;
    capo->blocchi_n = capo->blocchi_posti = capo->blocchi_pagine = 0;
    capo->blocca_tutto = 0;
    if (fl & 0x200u) interrupts_enable();
    if (l) kfree(l);
}

int blocchi_dentro(const Process *capo, uint32_t va)
{
    uint32_t lo = 0, hi;

    if (capo == NULL) return 0;
    if (capo->blocca_tutto) return 1;
    hi = capo->blocchi_n;
    while (lo < hi) {                           /* sorted: halve */
        uint32_t m = (lo + hi) / 2;

        if (va < capo->blocchi[2 * m]) hi = m;
        else if (va >= capo->blocchi[2 * m + 1]) lo = m + 1;
        else return 1;
    }
    return 0;
}

/* =============================================================================
 * THE HOLES OF THE SPACE (kernel 0.395, D64 point 2)
 *
 * Until 0.394 mmap without an address always took heap_end and went up, and
 * munmap gave back the space only at the top (heap_end came down): a block
 * unmapped in the middle stayed a hole for ever. A program that maps and
 * unmaps blocks of different sizes (a malloc with big blocks on mmap, GCC's
 * collector, a JIT) climbed to heap_max with most of its space empty, and
 * then mmap said ENOMEM.
 *
 * Pairs [from, to) of page addresses, sorted and apart (touching holes are
 * one), on the leader of the space; only mmap, munmap and the calls under
 * con_lo_spazio change them, with the space taken. A list that doubles
 * when full (no ceiling); when it cannot grow a hole is simply forgotten -
 * space lost as before 0.395, never a hole that is not one. Nobody reads it
 * with interrupts off, unlike mlock's.
 * ============================================================================= */
static int buchi_posto(Process *c, uint32_t piu)
{
    uint32_t *nuova, posti, i;

    if (c->buchi_n + piu <= c->buchi_posti) return 0;
    posti = c->buchi_posti ? c->buchi_posti * 2u : 16u;
    while (posti < c->buchi_n + piu) posti *= 2u;
    nuova = (uint32_t *)kmalloc(posti * 2u * sizeof(uint32_t));
    if (nuova == NULL) return -ENOMEM;
    for (i = 0; i < 2u * c->buchi_n; i++) nuova[i] = c->buchi[i];
    if (c->buchi) kfree(c->buchi);
    c->buchi = nuova;
    c->buchi_posti = posti;
    return 0;
}

/* pairs [i, n) moved to start at j */
static void buchi_sposta(Process *c, uint32_t i, uint32_t j)
{
    uint32_t k, n = c->buchi_n - i;

    if (j > i) for (k = n; k-- > 0;) { c->buchi[2 * (j + k)] = c->buchi[2 * (i + k)]; c->buchi[2 * (j + k) + 1] = c->buchi[2 * (i + k) + 1]; }
    else       for (k = 0; k < n; k++) { c->buchi[2 * (j + k)] = c->buchi[2 * (i + k)]; c->buchi[2 * (j + k) + 1] = c->buchi[2 * (i + k) + 1]; }
}

int buchi_aggiungi(Process *c, uint32_t da, uint32_t a)
{
    uint32_t i = 0, j;

    if (c == NULL || a <= da) return 0;
    while (i < c->buchi_n && c->buchi[2 * i + 1] < da) i++;       /* the first that may touch */
    for (j = i; j < c->buchi_n && c->buchi[2 * j] <= a; j++) {    /* touching or overlapping: one */
        if (c->buchi[2 * j] < da)     da = c->buchi[2 * j];
        if (c->buchi[2 * j + 1] > a)  a  = c->buchi[2 * j + 1];
    }
    if (j == i) {                                                  /* a new pair at i */
        if (buchi_posto(c, 1) != 0) return -ENOMEM;
        buchi_sposta(c, i, i + 1);
        c->buchi_n++;
    } else if (j > i + 1) {                                        /* j - i pairs become one */
        buchi_sposta(c, j, i + 1);
        c->buchi_n -= j - i - 1;
    }
    c->buchi[2 * i] = da;
    c->buchi[2 * i + 1] = a;
    return 0;
}

void buchi_togli(Process *c, uint32_t da, uint32_t a)
{
    uint32_t i = 0;

    if (c == NULL || a <= da) return;
    while (i < c->buchi_n) {
        uint32_t x = c->buchi[2 * i], y = c->buchi[2 * i + 1];

        if (y <= da || x >= a) { i++; continue; }
        if (x < da && y > a) {                  /* in the middle: two holes */
            if (buchi_posto(c, 1) == 0) {
                buchi_sposta(c, i + 1, i + 2);
                c->buchi_n++;
                c->buchi[2 * (i + 1)] = a;
                c->buchi[2 * (i + 1) + 1] = y;
            }                                   /* no room: the right one is forgotten */
            c->buchi[2 * i + 1] = da;
            return;
        }
        if (x < da)      { c->buchi[2 * i + 1] = da; i++; }
        else if (y > a)  { c->buchi[2 * i] = a; i++; }
        else             { buchi_sposta(c, i + 1, i); c->buchi_n--; }
    }
}

/* the first hole of `pagine` pages or more: its start, 0 = none */
uint32_t buchi_cerca(const Process *c, uint32_t pagine)
{
    uint32_t i;

    if (c == NULL || pagine == 0) return 0;
    for (i = 0; i < c->buchi_n; i++)
        if ((c->buchi[2 * i + 1] - c->buchi[2 * i]) / PAGE_SIZE >= pagine) return c->buchi[2 * i];
    return 0;
}

/* heap_end comes down to `confine`: the holes just under it come down with
 * it, the new heap_end is returned */
uint32_t buchi_cima(Process *c, uint32_t confine)
{
    if (c == NULL) return confine;
    buchi_sotto(c, confine);
    while (c->buchi_n && c->buchi[2 * (c->buchi_n - 1) + 1] == confine)
        confine = c->buchi[2 * (--c->buchi_n)];
    return confine;
}

/* nothing at or above `confine` (heap_end) is a hole */
void buchi_sotto(Process *c, uint32_t confine)
{
    if (c == NULL) return;
    while (c->buchi_n && c->buchi[2 * (c->buchi_n - 1)] >= confine) c->buchi_n--;
    if (c->buchi_n && c->buchi[2 * (c->buchi_n - 1) + 1] > confine)
        c->buchi[2 * (c->buchi_n - 1) + 1] = confine;
}

void buchi_via(Process *c)
{
    uint32_t *l;

    if (c == NULL) return;
    l = c->buchi;
    c->buchi = NULL;
    c->buchi_n = c->buchi_posti = 0;
    if (l) kfree(l);
}

/* fork: the child's space is a copy, its holes are the same */
void buchi_copia(Process *figlio, const Process *padre)
{
    uint32_t i;

    if (figlio == NULL || padre == NULL || padre->buchi_n == 0) return;
    buchi_via(figlio);
    if (buchi_posto(figlio, padre->buchi_n) != 0) return;     /* none: space lost, nothing wrong */
    for (i = 0; i < 2u * padre->buchi_n; i++) figlio->buchi[i] = padre->buchi[i];
    figlio->buchi_n = padre->buchi_n;
}
