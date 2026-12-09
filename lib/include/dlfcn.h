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
#ifdef __cplusplus
}
#endif

#endif /* EXOS_DLFCN_H */
