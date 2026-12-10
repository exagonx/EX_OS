/* =============================================================================
 * lib/include/sys/mman.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * <sys/mman.h> — mmap, munmap, mprotect and the PROT_/MAP_ flags
 *
 * A thin facade over libc.h, like the other standard headers: see
 * lib/include/errno.h for why there is one list and not two.
 * ============================================================================= */

#ifndef EXOS_SYS_MMAN_H
#define EXOS_SYS_MMAN_H

#include "../libc.h"

/* madvise: MADV_DONTNEED and MADV_FREE give the pages back as on Linux
 * (kernel 0.388: private anonymous ones read zeros at the next touch); the
 * rest is a hint. posix_madvise never discards anything (POSIX). */
#define MADV_NORMAL      0
#define MADV_RANDOM      1
#define MADV_SEQUENTIAL  2
#define MADV_WILLNEED    3
#define MADV_DONTNEED    4
#define MADV_FREE        8
#define POSIX_MADV_NORMAL     MADV_NORMAL
#define POSIX_MADV_RANDOM     MADV_RANDOM
#define POSIX_MADV_SEQUENTIAL MADV_SEQUENTIAL
#define POSIX_MADV_WILLNEED   MADV_WILLNEED
#define POSIX_MADV_DONTNEED   MADV_DONTNEED

/* SHM_ANON, il nome di FreeBSD per una memoria condivisa SENZA nome: con
 * shm_open(SHM_ANON, ...) EX-OS da' una zona PRIVATA del processo — memoria
 * anonima, nessuna zona del kernel, condivisa solo fra i descrittori e le
 * mappe di chi l'ha aperta. E' cio' che serve a un programma a processo unico
 * che usa la memoria condivisa come Gecko (@EXILLA-GECKO, 2 ottobre 2026):
 * le zone del kernel sono 24 in tutto il sistema, e sono delle finestre. */
#define SHM_ANON  ((char *)1)

#ifdef __cplusplus
extern "C" {
#endif
int madvise(void *addr, size_t lung, int consiglio);
int posix_madvise(void *addr, size_t lung, int consiglio);
int mincore(void *addr, size_t lung, unsigned char *vec);   /* kernel 0.388 */

/* msync: the dirty pages of a MAP_SHARED writable mapping back to the file
 * (kernel 0.388; before, the libc's copy). */
#define MS_ASYNC        1
#define MS_INVALIDATE   2
#define MS_SYNC         4
int msync(void *addr, size_t lung, int flag);
#ifdef __cplusplus
}
#endif

#endif /* EXOS_SYS_MMAN_H */
