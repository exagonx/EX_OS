/* =============================================================================
 * lib/include/sys/prctl.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * <sys/prctl.h> (voce 160): the thread's name, PR_SET_NAME and PR_GET_NAME
 * (16 bytes with the 0). Linux's other options are its kernel's: EINVAL.
 * lib/libc_glib.c.
 * ============================================================================= */
#ifndef EXOS_SYS_PRCTL_H
#define EXOS_SYS_PRCTL_H

#define PR_SET_NAME 15
#define PR_GET_NAME 16
/* (D42) seccomp: kernel/syscall/seccomp.c, through SYS_SECCOMP */
#define PR_GET_SECCOMP       21
#define PR_SET_SECCOMP       22
#define PR_SET_NO_NEW_PRIVS  38
#define PR_GET_NO_NEW_PRIVS  39

#ifdef __cplusplus
extern "C" {
#endif
int prctl(int opzione, ...);
#ifdef __cplusplus
}
#endif

#endif /* EXOS_SYS_PRCTL_H */
