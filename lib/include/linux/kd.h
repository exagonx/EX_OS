/* =============================================================================
 * <linux/kd.h> - the Linux console's keyboard and display ioctls, as EX-OS
 * answers them (kernel 0.389, kbd.drv 0.015; voce 173: FreeBASIC's MULTIKEY)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Linux's numbers and structures. Answered on a console (stdin, /dev/tty):
 * KDGKBMODE, KDSKBMODE (K_RAW, K_XLATE, K_MEDIUMRAW, K_UNICODE = K_XLATE,
 * K_OFF), KDGKBENT (the active map, values as <linux/keyboard.h> says), KDGETLED, KDGKBLED, KDGKBTYPE, KDSETMODE, KDGETMODE. The rest
 * (setting the map or the lights, fonts) answers ENOSYS.
 * ============================================================================= */
#ifndef EXOS_LINUX_KD_H
#define EXOS_LINUX_KD_H

#define KDGETLED        0x4B31
#define KDSETLED        0x4B32
#define KDGKBTYPE       0x4B33
#define KDSETMODE       0x4B3A
#define KDGETMODE       0x4B3B
#define KDGKBMODE       0x4B44
#define KDSKBMODE       0x4B45
#define KDGKBENT        0x4B46
#define KDSKBENT        0x4B47
#define KDGKBLED        0x4B64
#define KDSKBLED        0x4B65

#define KB_84           0x01
#define KB_101          0x02
#define KB_OTHER        0x03

#define KD_TEXT         0x00
#define KD_GRAPHICS     0x01

#define K_RAW           0x00
#define K_XLATE         0x01
#define K_MEDIUMRAW     0x02
#define K_UNICODE       0x03
#define K_OFF           0x04

#define LED_SCR         0x01
#define LED_NUM         0x02
#define LED_CAP         0x04

#define K_NORMTAB       0x00
#define K_SHIFTTAB      0x01
#define K_ALTTAB        0x02
#define K_ALTSHIFTTAB   0x03

struct kbentry {
    unsigned char  kb_table;
    unsigned char  kb_index;
    unsigned short kb_value;
};

#endif /* EXOS_LINUX_KD_H */
