/* =============================================================================
 * kernel/include/filemap.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * The pages of a file mapped MAP_SHARED for writing, one copy for the whole
 * machine (kernel 0.388, D20a). See kernel/mm/filemap.c.
 * ============================================================================= */
#ifndef FILEMAP_H
#define FILEMAP_H

#include "kernel.h"

struct FmFile;

/* The object of the file open on VFS handle `h`, one mapper more (created at
 * the first). NULL: a file with no identity, or no memory. */
struct FmFile *fm_prendi(int h);

/* One mapper more on an object already held (fork, a zone cut in two). */
void     fm_ancora(struct FmFile *o);

/* One mapper less. The last one writes the dirty pages back and frees it
 * (the frames live on in whoever still maps them). May sleep. */
void     fm_lascia(struct FmFile *o);

/* The frame of page `idx` (count + 1 for the caller), read from the file the
 * first time (zeros past its end), marked dirty: it is mapped writable.
 * 0 = no RAM, or a read error. May sleep. */
paddr_t  fm_pagina(struct FmFile *o, uint32_t idx);

/* A read-only mapping's fault (mm/zone.c): when the file of handle h has an
 * object, its frame of page idx, not dirtied (*c_e = 1); no object: 0 and
 * *c_e = 0, and the filecache's frame is as good. May sleep. */
paddr_t  fm_pagina_lettura(int h, uint32_t idx, int *c_e);

/* The dirty pages in [da, a) back to the file, never past its end. 0 or a
 * negative error. May sleep. */
int      fm_riscrivi(struct FmFile *o, uint32_t da, uint32_t a);

/* The dirty pages of the file of handle h (lseek SEEK_DATA: a page written
 * through a mapping is data, even while its block is still a hole). */
void     fm_riscrivi_di(int h);

/* Every object's dirty pages (sync, the periodic writeback). */
void     fm_riscrivi_tutti(void);

/* At the end of a system call (syscall.c): every 30 s, if any file is
 * mapped that way, fm_riscrivi_tutti. One test while none is. */
void     fm_periodica(void);

/* read() and write() see the mapped pages (vfs_read, vfs_write): after a
 * read the bytes of pages an object holds replace the disk's, after a write
 * the written bytes go into them too. Nothing at all while no object exists. */
void     fm_dopo_lettura(int h, void *buf, uint32_t n, uint64_t off);
void     fm_dopo_scrittura(int h, const void *buf, uint32_t n, uint64_t off);

#endif /* FILEMAP_H */
