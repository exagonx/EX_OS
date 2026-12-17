/* =============================================================================
 * drivers/accel/video_proto.h
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * The card's modes while the desktop runs (voce 184, step B)
 *
 * The user, 16 December 2026: the screen's resolution must change without a
 * reboot. Until now the mode was Stage 2's (the BIOS, at boot) or a driver's
 * own (nv50 -modo, bga -modo), and the kernel refused a change while the
 * desktop held the screen (video_cambia: EBUSY).
 *
 * ! THE DRIVER OF THE CARD OFFERS ITS MODES, wserver ASKS. The one that
 * programs the card is the .drv that owns it (mmio_map, ioport_bind are
 * drivers' rights, wserver lost them on purpose: see accel_proto.h); the one
 * that decides is the user, through the desktop. The service is registered
 * by whoever owns the card's modes: nv50, sis and vmsvga in the process that
 * serves their 2D engine (-2dservizio), bga.drv -servizio. A card without
 * one (VESA through svga.drv) has no service: the Video panel goes the old
 * way, through Stage 2 and a reboot.
 *
 * THE ORDER OF A CHANGE (wserver):
 *     1. console_grafica(3): the pause - wserver's framebuffer leaves its
 *        space, video_cambia is allowed;
 *     2. VID_MSG_MODO to the service; the driver sets the mode, calls
 *        video_cambia (the kernel's console follows) and answers VID_MSG_
 *        ESITO with the new geometry, or an error with the old mode back;
 *     3. console_grafica(4), fb_map: the new screen, the windows laid again,
 *        every client told (WIN_MSG_SCHERMO in win_proto.h).
 *
 * STOPPING THE DRIVER (step A): `<driver>.drv -ferma`, as root -
 *     1. with the desktop on, WIN_MSG_SCHERMO_MODO 0x0 to the graphics'
 *        holder: the change above, to the boot mode;
 *     2. VID_MSG_FERMA to the service: the boot mode if not already (no
 *        desktop: from a text boot too, mode 3 again), VID_MSG_ESITO, exit.
 * A service that dies without it leaves the card in its mode: the kernel
 * keeps drawing there (it cannot program a card it does not know).
 *
 * ! WHO MAY ASK: the process holding the graphics (console_grafica(5)), or
 * root. A user from telnet does not change the screen of the one sitting
 * at it. The driver reads the sender with ipc_recv_chi.
 * ============================================================================= */
#ifndef VIDEO_PROTO_H
#define VIDEO_PROTO_H

#define VID_SERVIZIO    "video"

#define VID_MSG_MODI    0x2E01u   /* VidChiediModi -> VID_MSG_MODI_R      */
#define VID_MSG_MODO    0x2E02u   /* VidModo       -> VID_MSG_ESITO       */
#define VID_MSG_FERMA   0x2E03u   /* nothing   -> VID_MSG_ESITO, then the
                                   * service ends (root only; step A)     */
#define VID_MSG_MODI_R  0x2E81u   /* VidModi                              */
#define VID_MSG_ESITO   0x2E82u   /* VidEsito                             */

/* A mode. hz 0 = whatever the card likes best for that size.
 * ! 0x0 IS THE BOOT MODE (step A, kernel 0.393): the card back to what
 * Stage 2 left, the screen given back to the kernel (video_cambia with
 * fisico 0, video_avvio says which). For the desktop only when the boot
 * was graphic (EINVAL from a text boot: the desktop cannot draw in text). */
typedef struct {
    unsigned short larghezza, altezza;
    unsigned char  bit;           /* 16, 24 or 32 */
    unsigned char  hz;
    unsigned short nativo;        /* 1 = the screen's own (EDID, the panel) */
} VidModo;

/* The list goes in pieces from `da`: an IPC message carries
 * IPC_MSG_MAX_DATA bytes, and a card that sets any size (BGA) lists the
 * common ones, not every one. */
typedef struct {
    unsigned int da;
} VidChiediModi;

#define VID_MODI_PEZZO  64u

typedef struct {
    unsigned int totale;          /* how many the card offers in all */
    unsigned int da, n;           /* this piece: modi[0..n) are da..da+n */
    unsigned int qualsiasi;       /* 1 = any WxH within max_w x max_h */
    unsigned int max_w, max_h;
    char         nome[16];        /* "nv50", "bga": who answers */
    VidModo      modi[VID_MODI_PEZZO];
} VidModi;

typedef struct {
    int          esito;           /* 0, or -errno (the old mode is back) */
    unsigned int larghezza, altezza, passo, bit;   /* the mode now */
} VidEsito;

#endif
