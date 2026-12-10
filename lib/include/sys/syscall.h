/* =============================================================================
 * lib/include/sys/syscall.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * <sys/syscall.h> — la chiamata di sistema per numero, alla Linux (@EXILLA-JS).
 *
 * (D45, 9 December 2026) THE NUMBERS ARE LINUX'S OF THE ARCHITECTURE - i386
 * at 32 bit, x86_64 at 64 (they differ: gettid is 224 and 186) - copied from
 * the kernel's headers by tools/linux-syscall-nr.py into exos_linux_nr.h.
 * syscall() answers every name defined there (lib/libc_linux.c): futex,
 * getrandom, memfd_create, the files, the sockets... A name not defined is
 * not answered (ENOSYS, as a Linux built without it), so `#ifdef SYS_x`
 * tells the truth. ! THE STRUCTURES ARE EX-OS'S, as <sys/stat.h> and
 * <time.h> define them: what a program compiled here passes. EX-OS's own
 * calls have other numbers (kernel/include/syscall.h) and other doors.
 * ============================================================================= */
#ifndef EXOS_SYS_SYSCALL_H
#define EXOS_SYS_SYSCALL_H

#include "../libc.h"
#include "../exos_linux_nr.h"

#ifdef __cplusplus
extern "C" {
#endif
long syscall(long numero, ...);
#ifdef __cplusplus
}
#endif

#endif /* EXOS_SYS_SYSCALL_H */
