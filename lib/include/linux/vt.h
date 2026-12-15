/* =============================================================================
 * <linux/vt.h> - the Linux virtual terminals, as EX-OS answers them
 * (kernel 0.389, voce 173)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Linux's numbers: a console of EX-OS is tty1, tty2... (as /proc's tty_nr).
 * VT_GETSTATE, VT_ACTIVATE, VT_WAITACTIVE are answered on a console; the
 * rest (VT_SETMODE's process switching, VT_OPENQRY) answers ENOSYS.
 * ============================================================================= */
#ifndef EXOS_LINUX_VT_H
#define EXOS_LINUX_VT_H

#define MIN_NR_CONSOLES 1
#define MAX_NR_CONSOLES 63

#define VT_OPENQRY      0x5600
#define VT_GETMODE      0x5601
#define VT_SETMODE      0x5602
#define VT_GETSTATE     0x5603
#define VT_SENDSIG      0x5604
#define VT_RELDISP      0x5605
#define VT_ACTIVATE     0x5606
#define VT_WAITACTIVE   0x5607
#define VT_DISALLOCATE  0x5608

#define VT_AUTO         0x00
#define VT_PROCESS      0x01
#define VT_ACKACQ       0x02

struct vt_mode {
    char  mode;
    char  waitv;
    short relsig;
    short acqsig;
    short frsig;
};

struct vt_stat {
    unsigned short v_active;    /* the console in front, from 1 */
    unsigned short v_signal;
    unsigned short v_state;     /* bit N: console N exists */
};

#endif /* EXOS_LINUX_VT_H */
