/* =============================================================================
 * <gpm.h> - the console mouse's client interface, gpm 1.20.7's ABI
 * (voce 173: FreeBASIC's GETMOUSE on the console loads libgpm.so.2)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The structures and values are gpm's, field by field: a program built for
 * Linux's libgpm.so.2 reads the same bytes here. wdx/wdy are at the END of
 * Gpm_Event, as in every libgpm.so.2 (FreeBASIC checks it at compile time).
 * ============================================================================= */
#ifndef EXOS_GPM_H
#define EXOS_GPM_H

#ifdef __cplusplus
extern "C" {
#endif

#define GPM_NODE_DIR    "/dev"
#define GPM_NODE_CTL    "/dev/gpmctl"

#define GPM_B_DOWN      32
#define GPM_B_UP        16
#define GPM_B_FOURTH    8
#define GPM_B_LEFT      4
#define GPM_B_MIDDLE    2
#define GPM_B_RIGHT     1
#define GPM_B_NONE      0

enum Gpm_Etype {
    GPM_MOVE   = 1,
    GPM_DRAG   = 2,
    GPM_DOWN   = 4,
    GPM_UP     = 8,
    GPM_SINGLE = 16,
    GPM_DOUBLE = 32,
    GPM_TRIPLE = 64,
    GPM_MFLAG  = 128,
    GPM_HARD   = 256,
    GPM_ENTER  = 512,
    GPM_LEAVE  = 1024
};

#define GPM_BARE_EVENTS(type)   ((type) & (0x0f | GPM_ENTER | GPM_LEAVE))

enum Gpm_Margin { GPM_TOP = 1, GPM_BOT = 2, GPM_LFT = 4, GPM_RGT = 8 };

typedef struct Gpm_Event {
    unsigned char   buttons, modifiers;
    unsigned short  vc;
    short           dx, dy, x, y;
    enum Gpm_Etype  type;
    int             clicks;
    enum Gpm_Margin margin;
    short           wdx, wdy;
} Gpm_Event;

typedef struct Gpm_Connect {
    unsigned short eventMask, defaultMask;
    unsigned short minMod, maxMod;
    int            pid;
    int            vc;
} Gpm_Connect;

typedef int Gpm_Handler(Gpm_Event *event, void *clientdata);

extern int          gpm_flag;
extern int          gpm_fd;
extern int          gpm_hflag;
extern int          gpm_morekeys;
extern int          gpm_zerobased;
extern int          gpm_visiblepointer;
extern int          gpm_mx, gpm_my;
extern Gpm_Handler *gpm_handler;
extern void        *gpm_data;

int  Gpm_Open(Gpm_Connect *conn, int flag);
int  Gpm_Close(void);
int  Gpm_GetEvent(Gpm_Event *event);
int  Gpm_Getc(void *f);
int  Gpm_Repeat(int millisec);

#ifdef __cplusplus
}
#endif

#endif /* EXOS_GPM_H */
