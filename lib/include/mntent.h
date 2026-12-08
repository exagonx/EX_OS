/* =============================================================================
 * lib/include/mntent.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * <mntent.h> (voce 160): /proc/mounts (the volumes the kernel has mounted)
 * and /etc/fstab, read and written a line at a time, as glibc. GIO's unix
 * mounts need it. lib/libc_glib.c.
 * ============================================================================= */
#ifndef EXOS_MNTENT_H
#define EXOS_MNTENT_H

#include <stdio.h>

#define MOUNTED      "/proc/mounts"
#define _PATH_MOUNTED "/proc/mounts"
#define MNTTAB       "/etc/fstab"
#define _PATH_MNTTAB "/etc/fstab"

#define MNTTYPE_IGNORE "ignore"
#define MNTTYPE_SWAP   "swap"
#define MNTOPT_DEFAULTS "defaults"
#define MNTOPT_RO      "ro"
#define MNTOPT_RW      "rw"
#define MNTOPT_NOAUTO  "noauto"

struct mntent {
    char *mnt_fsname;   /* the device, or "none" */
    char *mnt_dir;      /* where it is mounted */
    char *mnt_type;     /* ext4, vfat, iso9660, proc */
    char *mnt_opts;     /* "rw", "ro", comma list */
    int   mnt_freq;
    int   mnt_passno;
};

#ifdef __cplusplus
extern "C" {
#endif
FILE          *setmntent(const char *file, const char *modo);
struct mntent *getmntent(FILE *f);
struct mntent *getmntent_r(FILE *f, struct mntent *m, char *buf, int dim);
int            addmntent(FILE *f, const struct mntent *m);
int            endmntent(FILE *f);
char          *hasmntopt(const struct mntent *m, const char *opt);
#ifdef __cplusplus
}
#endif

#endif /* EXOS_MNTENT_H */
