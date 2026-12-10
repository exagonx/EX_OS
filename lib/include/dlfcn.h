/* =============================================================================
 * lib/include/dlfcn.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * <dlfcn.h> — dlopen, dlsym, dlclose, dlerror on EX-OS libraries
 *
 * A thin facade over libc.h, like the other standard headers: see
 * lib/include/errno.h for why there is one list and not two.
 * ============================================================================= */

#ifndef EXOS_DLFCN_H
#define EXOS_DLFCN_H

#include "libc.h"

#ifdef __cplusplus
extern "C" {
#endif
/* D29: EX-OS's objects have no symbol versions, so any version matches */
void *dlvsym(void *h, const char *nome, const char *versione);

/* dlinfo (D29): glibc's requests and numbers. One namespace: LMID is 0 */
typedef long Lmid_t;
#define LM_ID_BASE          0
#define LM_ID_NEWLM         (-1)
#define RTLD_DI_LMID        1
#define RTLD_DI_LINKMAP     2
#define RTLD_DI_CONFIGADDR  3       /* refused, as glibc */
#define RTLD_DI_SERINFO     4
#define RTLD_DI_SERINFOSIZE 5
#define RTLD_DI_ORIGIN      6
#define RTLD_DI_PROFILENAME 7       /* refused */
#define RTLD_DI_PROFILEOUT  8       /* refused */
#define RTLD_DI_TLS_MODID   9
#define RTLD_DI_TLS_DATA    10
#define RTLD_DI_PHDR        11      /* returns the count, the headers in *arg */
#define RTLD_DI_MAX         11

/* ! lib/libc.c has a copy (DlSerPath, DlSerInfo): keep identical */
typedef struct {
    char        *dls_name;
    unsigned int dls_flags;         /* LA_SER_* of <link.h> */
} Dl_serpath;

typedef struct {
    size_t       dls_size;          /* bytes for the whole answer */
    unsigned int dls_cnt;
    Dl_serpath   dls_serpath[1];
} Dl_serinfo;

int dlinfo(void *h, int richiesta, void *arg);
#ifdef __cplusplus
}
#endif

#endif /* EXOS_DLFCN_H */
