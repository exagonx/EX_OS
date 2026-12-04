/* =============================================================================
 * kernel/include/unixnome.h - unix sockets with a name (0.382)
 * EX-OS - Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 * socket(AF_UNIX, SOCK_STREAM), bind, listen, accept, connect. Until 0.381
 * EX-OS had only socketpair (FD_UNIX, 0.358): a pair born connected. A
 * server that waits on a NAME - LibreOffice's osl pipe (/tmp/OSL_PIPE_*,
 * one office per user), Qt's QLocalServer, MariaDB's socket - had nothing,
 * and socket(AF_UNIX) answered EAFNOSUPPORT.
 *
 * ! A CONNECTION IS A SOCKETPAIR. connect makes the same two pipes
 * sys_socketpair makes: the caller's descriptor becomes one FD_UNIX end, the
 * other end waits in the listener's queue until accept puts it in the
 * server's table. So reads, writes, poll, SCM_RIGHTS, fork and close of a
 * connection are those of the pairs, already proved (unixprova).
 *
 * ! THE NAME IS A FILE AND AN ENTRY HERE. bind creates an empty file at the
 * path (O_CREAT|O_EXCL: EADDRINUSE when something is there, as Linux), so
 * that access(), stat() and unlink() of the path behave as programs expect;
 * the entry here is what connect finds. connect needs both: a file unlinked
 * is a name gone (ENOENT), a file left by a server that closed is
 * ECONNREFUSED - the case sal's pipe.cxx handles by unlinking and binding
 * again. Of two entries on one path (an old server whose file was unlinked,
 * then a new one) the newest wins. A name that starts with a zero byte is
 * Linux's abstract namespace: no file, only the entry.
 *
 * ! NO FIXED CEILINGS: entries and queues grow as needed (the user's rule).
 * The backlog of listen() is recorded and not enforced: a queue that grows
 * never refuses a connect.
 * ============================================================================= */
#ifndef UNIXNOME_H
#define UNIXNOME_H

#include "kernel.h"

int      unixn_crea(void);                  /* a handle, or -errno */
void     unixn_apri(int h);                 /* one more descriptor */
void     unixn_chiudi(int h);
void     unixn_chiudi_locked(int h);        /* interrupts off (process exit) */

/* `chiave` is the absolute path (or 0 + the abstract name), `dato` the
 * sockaddr's path as the program gave it, for getsockname */
int32_t  unixn_lega(int h, const char *chiave, uint32_t lchiave,
                    const char *dato, uint32_t ldato);
int32_t  unixn_ascolta(int h, int32_t coda);

/* connect: two new pipes, the far end queued. *leggi and *scrivi are the
 * caller's (the pipe it reads, the pipe it writes). */
int32_t  unixn_connetti(const char *chiave, uint32_t lchiave, int *leggi, int *scrivi);
int32_t  unixn_accetta(int h, int nonblocca, int *leggi, int *scrivi);

/* getsockname: the name given to bind (0 bytes when none) */
uint32_t unixn_nome(int h, char *out, uint32_t max);
int      unixn_ascolta_locked(int h);       /* 1 if listening */

int      unixn_pronto_locked(int h);        /* a connection waits */
int      unixn_attesa_registra_locked(int h, uint32_t pid);
void     unixn_attesa_togli_locked(int h, uint32_t pid);

#endif /* UNIXNOME_H */
