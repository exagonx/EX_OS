/* =============================================================================
 * lib/include/ftw.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * <ftw.h> (voce 160): ftw and nftw walk a tree, POSIX's values. No ceiling
 * on the depth (the path grows), fd_max is accepted and not needed.
 * lib/libc_glib.c.
 * ============================================================================= */
#ifndef EXOS_FTW_H
#define EXOS_FTW_H

#include <sys/stat.h>

#define FTW_F     0     /* a file */
#define FTW_D     1     /* a folder, before what it holds */
#define FTW_DNR   2     /* a folder that cannot be read */
#define FTW_NS    3     /* stat failed */
#define FTW_SL    4     /* a symbolic link (with FTW_PHYS) */
#define FTW_DP    5     /* a folder, after what it holds (FTW_DEPTH) */
#define FTW_SLN   6     /* a link to nothing */

#define FTW_PHYS  1     /* lstat: links are not followed */
#define FTW_MOUNT 2     /* stay on one volume */
#define FTW_CHDIR 4     /* fn sees each object from its own folder */
#define FTW_DEPTH 8     /* the folder after its contents */

struct FTW {
    int base;           /* where the last name starts in the path */
    int level;          /* 0 for the starting point */
};

#ifdef __cplusplus
extern "C" {
#endif
int ftw(const char *percorso, int (*fn)(const char *, const struct stat *, int), int fd_max);
int nftw(const char *percorso, int (*fn)(const char *, const struct stat *, int, struct FTW *),
         int fd_max, int flag);
#ifdef __cplusplus
}
#endif

#endif /* EXOS_FTW_H */
