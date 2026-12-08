/* =============================================================================
 * kernel/include/eventfd.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * eventfd (kernel 0.386, voce 160: GLib wakes its main loops and its
 * GCancellable with it, GTK3, GTK4 and GIMP sit on GLib; OpenJDK's nio too).
 *
 * An FD_EVENTFD is a 64-bit counter of kernel/ipc/eventfd.c, Linux's way:
 * write(8 bytes) adds, read(8 bytes) takes the whole count and leaves 0, or
 * with EFD_SEMAPHORE takes 1. read on 0 waits (EAGAIN with O_NONBLOCK);
 * write that would pass 0xfffffffffffffffe waits for a read. poll: POLLIN
 * when the count is not 0, POLLOUT while one more 1 fits.
 *
 * Counted per descriptor like FD_INOTIFY: fork, spawn, dup and SCM_RIGHTS
 * share the same counter.
 * ============================================================================= */
#ifndef EVENTFD_H
#define EVENTFD_H

#include "kernel.h"

#define EFD_SEMAPHORE 1u            /* Linux's numbers */

int      eventfd_crea(uint32_t iniziale, int semaforo);    /* a handle, or -errno */
void     eventfd_apri(int h);
void     eventfd_chiudi(int h);
void     eventfd_chiudi_locked(int h);                     /* interrupts off */

/* ubuf verified by the caller */
int32_t  eventfd_leggi(int h, void *ubuf, uint32_t n, int nonblocca);
int32_t  eventfd_scrivi(int h, const void *ubuf, uint32_t n, int nonblocca);

/* poll, interrupts off */
int      eventfd_pronto_locked(int h);                     /* POLLIN */
int      eventfd_spazio_locked(int h);                     /* POLLOUT */
int      eventfd_attesa_registra_locked(int h, uint32_t pid);
void     eventfd_attesa_togli_locked(int h, uint32_t pid);

#endif /* EVENTFD_H */
