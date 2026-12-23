/* =============================================================================
 * lib/include/sys/ioctl.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * <sys/ioctl.h> — facciata su libc.h, dove stanno ioctl() e, fra i socket,
 * FIONBIO e FIONREAD (@EXILLA-NSPR, 30 settembre 2026).
 * ============================================================================= */
#ifndef EXOS_SYS_IOCTL_H
#define EXOS_SYS_IOCTL_H

#include "../libc.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The terminal's requests, Linux's numbers (kernel 0.279): the kernel
 * answers them on the console and on a pty (kernel/syscall/syscall_impl.c),
 * ENOTTY elsewhere. TCGETS/TCSETS* take a struct termios (<termios.h>),
 * TIOCSWINSZ is a no-op on the console. */
#ifndef TCGETS
#define TCGETS     0x5401
#define TCSETS     0x5402
#define TCSETSW    0x5403
#define TCSETSF    0x5404
#define TCFLSH     0x540B
#endif
/* the controlling terminal and its groups (kernel 0.409, L11) */
#define TIOCSCTTY  0x540E
#define TIOCGPGRP  0x540F
#define TIOCSPGRP  0x5410
#define TIOCNOTTY  0x5422
#define TIOCGSID   0x5429
#define TIOCGWINSZ 0x5413
#define TIOCSWINSZ 0x5414
/* (kernel 0.318) on a master from /dev/ptmx: its number N (/dev/pts/N) and
 * the slave's lock - ptsname and unlockpt use them */
#define TIOCGPTN   0x80045430u
#define TIOCSPTLCK 0x40045431u
/* How Linux encodes a request (asm-generic/ioctl.h): direction 2 bits,
 * size 14, type 8, number 8 (D58, 17 December 2026: alsa-lib's sound
 * headers and every driver interface of Linux spell their requests so;
 * TIOCGPTN above is _IOR('T', 0x30, unsigned int)). */
#ifndef _IOC
#define _IOC_NRBITS     8
#define _IOC_TYPEBITS   8
#define _IOC_SIZEBITS   14
#define _IOC_DIRBITS    2
#define _IOC_NRSHIFT    0
#define _IOC_TYPESHIFT  (_IOC_NRSHIFT + _IOC_NRBITS)
#define _IOC_SIZESHIFT  (_IOC_TYPESHIFT + _IOC_TYPEBITS)
#define _IOC_DIRSHIFT   (_IOC_SIZESHIFT + _IOC_SIZEBITS)
#define _IOC_NONE       0U
#define _IOC_WRITE      1U
#define _IOC_READ       2U
#define _IOC(dir, type, nr, size) \
    (((dir) << _IOC_DIRSHIFT) | ((type) << _IOC_TYPESHIFT) | \
     ((nr) << _IOC_NRSHIFT) | ((size) << _IOC_SIZESHIFT))
#define _IO(type, nr)            _IOC(_IOC_NONE, (type), (nr), 0)
#define _IOR(type, nr, t)        _IOC(_IOC_READ, (type), (nr), sizeof(t))
#define _IOW(type, nr, t)        _IOC(_IOC_WRITE, (type), (nr), sizeof(t))
#define _IOWR(type, nr, t)       _IOC(_IOC_READ | _IOC_WRITE, (type), (nr), sizeof(t))
#define _IOC_DIR(nr)    (((nr) >> _IOC_DIRSHIFT) & ((1U << _IOC_DIRBITS) - 1))
#define _IOC_TYPE(nr)   (((nr) >> _IOC_TYPESHIFT) & ((1U << _IOC_TYPEBITS) - 1))
#define _IOC_NR(nr)     (((nr) >> _IOC_NRSHIFT) & ((1U << _IOC_NRBITS) - 1))
#define _IOC_SIZE(nr)   (((nr) >> _IOC_SIZESHIFT) & ((1U << _IOC_SIZEBITS) - 1))
#endif

struct winsize {
    unsigned short ws_row;
    unsigned short ws_col;
    unsigned short ws_xpixel;
    unsigned short ws_ypixel;
};

#ifdef __cplusplus
}
#endif

#endif /* EXOS_SYS_IOCTL_H */
