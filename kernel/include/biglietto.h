/* =============================================================================
 * kernel/include/biglietto.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * TICKETS: a TCP or UDP socket sent with SCM_RIGHTS (kernel 0.397, voce 189)
 *
 * A socket of ip.drv is two things the kernel does not hold: the connection,
 * which ip.drv keeps for its owners (process groups), and its state in the
 * libc. fork can hand both over because the parent knows the child; sendmsg
 * does not know who will receive, nor when. vsftpd's privileged process
 * opens the data connection and sends it to the one that serves the user:
 * EOPNOTSUPP, "500 OOPS: sendmsg".
 *
 * A ticket stands in for the receiver nobody knows yet:
 *   1. the sender's libc makes one, with the socket's state inside (CREA),
 *      and tells ip.drv that the ticket is one more owner (IP_MSG_EREDITA,
 *      pid = BIGLIETTO_BIT | id);
 *   2. it goes in sendmsg's array in place of the descriptor, and the kernel
 *      carries it with the bytes, as any other descriptor;
 *   3. in the receiver it becomes a number; its libc reads the state (LEGGI)
 *      and asks ip.drv to put its own group in the ticket's place
 *      (IP_EREDITA_RITIRA), then gives the ticket back (VIA).
 * ip.drv believes the KERNEL, not the asker: STATO says who received it.
 *
 * ! A TICKET NEVER OUTLIVES WHAT IT TRAVELS WITH: the message thrown away,
 * the sender dead before sending, the receiver dead before claiming, and it
 * is gone; ip.drv then sees a dead owner and closes, as for a process.
 * ============================================================================= */
#ifndef BIGLIETTO_H
#define BIGLIETTO_H

#include "kernel.h"

#define BIGLIETTO_BIT      0x80000000u  /* in sendmsg's array and in ip.drv */

/* SYS_BIGLIETTO's operations (ebx) */
#define BIGLIETTO_CREA     0    /* ecx = state, edx = bytes -> id (1..) */
#define BIGLIETTO_LEGGI    1    /* ecx = fd, edx = buffer, esi = its size ->
                                 * the state's size (copied if it fits); the
                                 * first uint32_t is the ticket's id */
#define BIGLIETTO_STATO    2    /* ecx = id -> 0 not received yet, the group
                                 * that received it, or -ESRCH: gone */
#define BIGLIETTO_VIA      3    /* ecx = id, by who made or received it */
#define BIGLIETTO_DATI_MAX 131072u

int32_t  bigl_crea(const void *dati, uint32_t n);
int32_t  bigl_leggi(uint32_t id, void *buf, uint32_t max);
int32_t  bigl_stato(uint32_t id);
int32_t  bigl_via(uint32_t id);
/* for sendmsg/recvmsg: made by this group and not sent yet? then it travels;
 * received by this group; thrown away with its message */
int      bigl_parte(uint32_t id);
void     bigl_arriva(uint32_t id);
void     bigl_perso(uint32_t id);

#endif
