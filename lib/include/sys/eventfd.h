/* =============================================================================
 * lib/include/sys/eventfd.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * <sys/eventfd.h> (kernel 0.386, voce 160), Linux's values: GLib wakes its
 * main loops with it. The descriptor is the kernel's: write adds 8 bytes'
 * worth to a 64-bit counter, read takes it all (EFD_SEMAPHORE: 1) and waits
 * on 0, poll says POLLIN when the counter is not 0. lib/libc_glib.c.
 * ============================================================================= */
#ifndef EXOS_SYS_EVENTFD_H
#define EXOS_SYS_EVENTFD_H

#include <stdint.h>

#define EFD_SEMAPHORE 1
#define EFD_NONBLOCK  0x800
#define EFD_CLOEXEC   0x80000

typedef uint64_t eventfd_t;

#ifdef __cplusplus
extern "C" {
#endif
int eventfd(unsigned int iniziale, int flag);
int eventfd_read(int fd, eventfd_t *valore);
int eventfd_write(int fd, eventfd_t valore);
#ifdef __cplusplus
}
#endif

#endif /* EXOS_SYS_EVENTFD_H */
