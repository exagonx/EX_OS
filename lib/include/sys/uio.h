/* =============================================================================
 * lib/include/sys/uio.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * <sys/uio.h> — facciata su libc.h, sezione «I SOCKET BSD» (@SOCKET-BSD, 29
 * settembre 2026). Tutto sta la', in un posto solo; cosa c'e' e cosa no e'
 * scritto in testa a quella sezione.
 * ============================================================================= */
#ifndef EXOS_SYS_UIO_H
#define EXOS_SYS_UIO_H

#include "../libc.h"
#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif
/* (kernel 0.409) at a position, without moving the file's */
ssize_t preadv(int fd, const struct iovec *v, int n, off_t pos) EXOS_LFS(preadv);
ssize_t pwritev(int fd, const struct iovec *v, int n, off_t pos) EXOS_LFS(pwritev);
ssize_t preadv64(int fd, const struct iovec *v, int n, off64_t pos);
ssize_t pwritev64(int fd, const struct iovec *v, int n, off64_t pos);
#ifdef __cplusplus
}
#endif

#endif /* EXOS_SYS_UIO_H */
