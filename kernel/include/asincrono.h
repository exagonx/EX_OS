/* =============================================================================
 * kernel/include/asincrono.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * SIGNAL-DRIVEN I/O: O_ASYNC, F_SETOWN, F_SETSIG (kernel 0.394, domande D67)
 *
 * alsa-lib's async.c and the old Unix programs ask, with fcntl, that the
 * kernel send SIGIO to a process when a descriptor becomes ready:
 *     fcntl(fd, F_SETOWN, getpid());            who gets it (-pgid: a group)
 *     fcntl(fd, F_SETSIG, SIGUSR1);             optional: another signal,
 *                                               with si_fd, si_band, si_code
 *     fcntl(fd, F_SETFL, fl | O_ASYNC);         from now on
 * Until 0.393 F_SETOWN said EINVAL and F_SETFL dropped O_ASYNC.
 *
 * ! THE SIGNAL GOES WHERE poll() IS WOKEN, AND ONLY THERE. Every object that
 * wakes the pollers (pipes and the pipes of a unix pair, a pty, the console,
 * an eventfd, a listening unix socket, inotify) also calls asinc_evento_locked
 * with what happened. With nobody using O_ASYNC that costs one comparison.
 *
 * ! OWNER AND SIGNAL ARE KEPT HERE, NOT IN FileDescriptor: they belong to a
 * handful of descriptors on the whole machine, the struct is in every table.
 * One entry per (table, number); the entries of a table go with it
 * (asinc_tabella_via) and an entry with its descriptor (asinc_dimentica, at
 * close). A copy of the descriptor (dup, fork, spawn) has the flag but no
 * entry: the owner hears once, from the original, as on Linux where the
 * copies share one open file and one owner.
 *
 * ! THE DESCRIPTORS OF ip.drv (TCP and UDP sockets) are the libc's, not the
 * kernel's: their fcntl still answers EOPNOTSUPP to F_SETOWN, so nobody
 * waits for a signal that will not come.
 * ============================================================================= */
#ifndef ASINCRONO_H
#define ASINCRONO_H

#include "sched.h"

/* what happened (asinc_evento_locked's `cosa`) */
#define AS_PIPE_DATI    1   /* h = a pipe: data or its end, for who reads it */
#define AS_PIPE_SPAZIO  2   /* h = a pipe: room, or no more readers, for who writes */
#define AS_PTY_M        3   /* h = a pty: something for the master to read */
#define AS_PTY_S        4   /* h = a pty: something for the slave to read */
#define AS_CONSOLE      5   /* h = a console: a key */
#define AS_EVENTFD      6   /* h = an eventfd: its count changed */
#define AS_UNIXN        7   /* h = a listening unix socket: a connection */
#define AS_INOTIFY      8   /* h = an inotify instance: events */

/* fcntl's F_SETOWN, F_GETOWN, F_SETSIG, F_GETSIG and the O_ASYNC of F_SETFL.
 * Interrupts ON (the table may grow). 0 or an error. */
int32_t asinc_padrone(Process *p, int fd, int32_t padrone);
int32_t asinc_padrone_di(Process *p, int fd);
int32_t asinc_segnale(Process *p, int fd, int sig);
int32_t asinc_segnale_di(Process *p, int fd);
int32_t asinc_attiva(Process *p, int fd, int si);

/* Interrupts OFF. Something became ready on the object: the owners of the
 * descriptors with O_ASYNC on it get their signal. */
void asinc_evento_locked(int cosa, uint32_t h);
/* the same with interrupts as they are (given back as found) */
void asinc_evento(int cosa, uint32_t h);

/* anybody with an owner at all? Where finding the handle costs a loop, the
 * object asks this first. */
extern volatile uint32_t g_asinc_usati;
static inline int asinc_attivi(void) { return g_asinc_usati != 0; }

/* the descriptor `fd` of table `t` was closed, or the whole table goes */
void asinc_dimentica(FdTabella *t, int fd);
void asinc_tabella_via(FdTabella *t);

#endif /* ASINCRONO_H */
