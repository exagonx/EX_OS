/* =============================================================================
 * kernel/include/zone.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Zones of files mapped without writing, loaded at the first touch (kernel
 * 0.371, voce 120). See kernel/mm/zone.c.
 * ============================================================================= */
#ifndef ZONE_H
#define ZONE_H

#include "kernel.h"
#include "filecache.h"

struct Process;

typedef struct ProcZona {
    uint32_t vstart, vend;      /* pages [vstart, vend) of the space */
    uint64_t file_off;          /* the file's offset at vstart, page aligned */
    uint32_t pg_flags;          /* PG_PRESENT | PG_USER, never PG_WRITABLE */
    int      handle;            /* the file, held open (vfs_dup) */
    FcChiave chiave;            /* its key in filecache.c, read at mmap */
    struct FmFile *fm;          /* MAP_SHARED for writing: mm/filemap.c (0.388), else NULL */
} ProcZona;

/* `pagine` pages at `va`, from offset `off` of the file open on `h` (kept with
 * a vfs_dup of its own). 0, or -ENOMEM. Any zone already there is replaced. */
int  zona_aggiungi(struct Process *p, uint32_t va, uint32_t pagine, int h,
                   uint64_t off, uint32_t pg_flags);
/* The same for MAP_SHARED with writing (0.388, D20a): its pages are the
 * file's object's (mm/filemap.c), mapped writable and shared. */
int  zona_aggiungi_scrivibile(struct Process *p, uint32_t va, uint32_t pagine, int h,
                              uint64_t off, uint32_t pg_flags);
/* msync: the dirty pages of the writable zones over [va, va + pagine pages)
 * back to their files. 0 or a negative error. */
int  zona_riscrivi(struct Process *p, uint32_t va, uint32_t pagine);
/* 1 if va is inside one of p's file zones (madvise: such a page comes back
 * from its file, not as zeros). */
int  zona_contiene(struct Process *p, uint32_t va);
/* mprotect: the zones over [va, +pagine) take the new permissions for the
 * pages they still have to give (split at the edges). writable: a private
 * zone becomes copy-on-write, a shared one writable. 0 or -ENOMEM. */
int  zona_permessi(struct Process *p, uint32_t va, uint32_t pagine, int leggibile, int scrivibile, int eseguibile);

/* The zones over [va, va + pagine pages) go, those across the edges are cut. */
void zona_togli(struct Process *p, uint32_t va, uint32_t pagine);

/* All of them (exec, exit); zone_libera also frees the list (the PCB goes). */
void zone_tutte_via(struct Process *p);
void zone_libera(struct Process *p);

/* mlock's ranges on the space's leader (0.393, voce 181; sched.h). Pages
 * already page-aligned; aggiungi -ENOMEM without room for the list.
 * blocchi_dentro: 1 if va may never be swapped (one of the ranges, or
 * mlockall) - paging_vittima asks it with the leader in hand. */
int      blocchi_aggiungi(struct Process *capo, uint32_t da, uint32_t a);
void     blocchi_togli(struct Process *capo, uint32_t da, uint32_t a);
void     blocchi_via(struct Process *capo);
int      blocchi_dentro(const struct Process *capo, uint32_t va);

/* the holes munmap leaves below heap_end (0.395, D64 point 2) */
int      buchi_aggiungi(struct Process *capo, uint32_t da, uint32_t a);
void     buchi_togli(struct Process *capo, uint32_t da, uint32_t a);
uint32_t buchi_cerca(const struct Process *capo, uint32_t pagine);
uint32_t buchi_cima(struct Process *capo, uint32_t confine);
void     buchi_sotto(struct Process *capo, uint32_t confine);
void     buchi_via(struct Process *capo);
void     buchi_copia(struct Process *figlio, const struct Process *padre);

/* fork: the child gets the parent's zones, files included. 0 or -ENOMEM. */
int  zone_copia(struct Process *figlio, struct Process *padre);

/* The page at `va` if it is in a zone of `p`'s group: 1 mapped now (or
 * already there), 0 not a zone page or no frame. Sleeps on the disk. */
int  zona_carica(struct Process *p, uint32_t va);

/* For a fault's obituary: how many zones the group has, the one holding va
 * (or its neighbours) and whether its file is still open (15/12/2026). */
void zone_racconta(struct Process *p, uint32_t va);

#endif /* ZONE_H */
