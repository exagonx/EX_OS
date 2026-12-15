/* =============================================================================
 * <linux/keyboard.h> - the values of a keyboard map entry, as Linux's
 * (voce 173)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * What KDGKBENT (<linux/kd.h>) answers: K(type, value). EX-OS's kbd.drv gives
 * KT_LETTER for letters and KT_LATIN for other printable keys, with the byte
 * the console gets; KT_PAD for the keypad, KT_FN for F1-F12 and the
 * navigation keys, KT_CUR for the arrows, KT_SHIFT for the modifiers,
 * KT_CONS for Alt+Fn, KT_META with Alt; K_HOLE where the map has nothing.
 * ============================================================================= */
#ifndef EXOS_LINUX_KEYBOARD_H
#define EXOS_LINUX_KEYBOARD_H

#define NR_KEYS         256
#define MAX_NR_KEYMAPS  256
#define MAX_NR_FUNC     256

#define KG_SHIFT        0
#define KG_CTRL         2
#define KG_ALT          3
#define KG_ALTGR        1
#define KG_SHIFTL       4
#define KG_SHIFTR       5
#define KG_CTRLL        6
#define KG_CTRLR        7
#define NR_SHIFT        9

#define K(t, v)         (((t) << 8) | (v))
#define KTYP(x)         ((x) >> 8)
#define KVAL(x)         ((x) & 0xff)

#define KT_LATIN        0
#define KT_FN           1
#define KT_SPEC         2
#define KT_PAD          3
#define KT_DEAD         4
#define KT_CONS         5
#define KT_CUR          6
#define KT_SHIFT        7
#define KT_META         8
#define KT_ASCII        9
#define KT_LOCK         10
#define KT_LETTER       11
#define KT_SLOCK        12

#define K_HOLE          K(KT_SPEC, 0)
#define K_ENTER         K(KT_SPEC, 1)
#define K_CAPS          K(KT_SPEC, 7)
#define K_NUM           K(KT_SPEC, 8)
#define K_HOLD          K(KT_SPEC, 9)
#define K_NOSUCHMAP     K(KT_SPEC, 127)

#define K_P0            K(KT_PAD, 0)
#define K_P9            K(KT_PAD, 9)
#define K_PPLUS         K(KT_PAD, 10)
#define K_PMINUS        K(KT_PAD, 11)
#define K_PSTAR         K(KT_PAD, 12)
#define K_PSLASH        K(KT_PAD, 13)
#define K_PENTER        K(KT_PAD, 14)
#define K_PCOMMA        K(KT_PAD, 15)
#define K_PDOT          K(KT_PAD, 16)

#define K_DOWN          K(KT_CUR, 0)
#define K_LEFT          K(KT_CUR, 1)
#define K_RIGHT         K(KT_CUR, 2)
#define K_UP            K(KT_CUR, 3)

#define K_FIND          K(KT_FN, 20)
#define K_INSERT        K(KT_FN, 21)
#define K_REMOVE        K(KT_FN, 22)
#define K_SELECT        K(KT_FN, 23)
#define K_PGUP          K(KT_FN, 24)
#define K_PGDN          K(KT_FN, 25)

#define K_SHIFT         K(KT_SHIFT, 0)
#define K_ALTGR         K(KT_SHIFT, 1)
#define K_CTRL          K(KT_SHIFT, 2)
#define K_ALT           K(KT_SHIFT, 3)

#endif /* EXOS_LINUX_KEYBOARD_H */
