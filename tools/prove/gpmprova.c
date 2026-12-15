/* =============================================================================
 * tools/prove/gpmprova.c - the console's mouse through gpm (voce 173)
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     gpmprova        (on a text console, with bin/gpm running)
 *
 * As FreeBASIC does: dlopen("libgpm.so.2"), Gpm_Open, Gpm_GetEvent, gpm_fd.
 * Says "GP PRONTO", then for up to 60 s collects what QEMU's mouse does: a
 * motion to the right (MOVE, dx > 0), the left button down and up, the wheel.
 * "GP BENE"/"GP MALE" lines, then "GP FINE TUTTO" or "GP FINE MALE n".
 * ============================================================================= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>
#include <poll.h>
#include <time.h>
#include "gpm.h"

static int g_male;

static void dice(int ok, const char *cosa)
{
    printf("GP %s %s\n", ok ? "BENE" : "MALE", cosa);
    fflush(stdout);
    if (!ok) g_male++;
}

int main(void)
{
    void        *h = dlopen("libgpm.so.2", RTLD_NOW);
    int        (*apri)(Gpm_Connect *, int);
    int        (*chiudi)(void);
    int        (*evento)(Gpm_Event *);
    int         *fd;
    Gpm_Connect  c;
    int          mosso = 0, giu = 0, su = 0, rotella = 0, x0 = -1, x1 = -1;
    time_t       fine;

    dice(h != NULL, "dlopen libgpm.so.2");
    if (!h) { printf("GP FINE MALE %d (%s)\n", g_male, dlerror()); return 1; }
    apri   = (int (*)(Gpm_Connect *, int))dlsym(h, "Gpm_Open");
    chiudi = (int (*)(void))dlsym(h, "Gpm_Close");
    evento = (int (*)(Gpm_Event *))dlsym(h, "Gpm_GetEvent");
    fd     = (int *)dlsym(h, "gpm_fd");
    dice(apri && chiudi && evento && fd, "i quattro simboli di FreeBASIC");
    if (!apri || !chiudi || !evento || !fd) { printf("GP FINE MALE %d\n", g_male); return 1; }

    c.eventMask = (unsigned short)~0; c.defaultMask = (unsigned short)~GPM_HARD;
    c.minMod = 0; c.maxMod = (unsigned short)~0;
    dice(apri(&c, 0) >= 0 && *fd >= 0, "Gpm_Open sulla console");
    if (*fd < 0) { printf("GP FINE MALE %d\n", g_male); return 1; }

    printf("GP PRONTO\n"); fflush(stdout);
    fine = time(NULL) + 60;
    while (time(NULL) < fine && !(mosso && giu && su && rotella)) {
        struct pollfd p = { *fd, POLLIN, 0 };
        Gpm_Event     e;

        if (poll(&p, 1, 1000) <= 0) continue;
        if (evento(&e) <= 0) break;
        printf("GP EVENTO tipo %d bottoni %d x %d y %d dx %d dy %d wdy %d vc %d\n",
               (int)e.type, e.buttons, e.x, e.y, e.dx, e.dy, e.wdy, e.vc);
        fflush(stdout);
        if ((e.type & GPM_MOVE) && e.dx > 0) { mosso = 1; if (x0 < 0) x0 = e.x - e.dx; x1 = e.x; }
        if ((e.type & GPM_DOWN) && (e.buttons & GPM_B_LEFT)) giu = 1;
        if ((e.type & GPM_UP) && (e.buttons & GPM_B_LEFT) && giu) su = 1;
        if (e.wdy != 0) rotella = 1;
    }
    dice(mosso && x1 > x0, "il movimento a destra in celle");
    dice(giu, "il tasto sinistro giu'");
    dice(su, "il tasto sinistro su");
    dice(rotella, "la rotella");
    dice(chiudi() == 0 && *fd < 0, "Gpm_Close");
    printf("GP FINE %s %d\n", g_male ? "MALE" : "TUTTO", g_male);
    return g_male;
}
