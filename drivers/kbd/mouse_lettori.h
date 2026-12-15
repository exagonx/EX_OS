/* =============================================================================
 * drivers/kbd/mouse_lettori.h - every program that reads the mouse gets it all
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ! ONE READER PER PROGRAM, AS LINUX'S /dev/input/mice (voce 173, 14 December
 * 2026). Until now a mouse driver kept ONE sum of the motion and ONE waiting
 * pid ("the last one wins"): two programs reading the mouse took the motion
 * from each other - with the desktop and gpm both on, the pointer and the
 * console's mouse would each move by half. Now each pid that asks has its own
 * sum, emptied only by its own reads, and its own wait; a motion is added to
 * all of them. The rule "a sum, not an event per motion" (kbd_proto.h) holds
 * per reader.
 *
 * Header-only: kbd.drv (PS/2), mouseser.drv, uhci, ohci and xhci include it,
 * the five drivers that answer MOUSE_MSG_LEGGI. The driver fills what is the
 * device's (buttons, present, modifiers) with ml_base; the table grows with
 * the readers (no ceiling) and drops a reader whose process is gone - found
 * by a failed send, or by kill(pid, 0) when a new reader comes.
 * ============================================================================= */
#ifndef EXOS_MOUSE_LETTORI_H
#define EXOS_MOUSE_LETTORI_H

#include "libc.h"
#include "kbd_proto.h"

typedef struct {
    unsigned int pid;
    int          dx, dy, dz;        /* summed since this reader's last read */
    unsigned int persi;
    unsigned int novita;            /* something changed since its last read */
    unsigned int attende;           /* it asked with attendi = 1 */
} MlLettore;

/* not every driver uses every helper */
#define ML_FN static __attribute__((unused))

static MlLettore   *g_ml       = 0;
static unsigned int g_ml_n     = 0;
static unsigned int g_ml_posti = 0;

/* the driver's half of a MouseStato: buttons, present, modifiers */
static void ml_base(MouseStato *s);

ML_FN void ml_togli(unsigned int i)
{
    g_ml[i] = g_ml[g_ml_n - 1];
    g_ml_n--;
}

ML_FN MlLettore *ml_di(unsigned int pid)
{
    unsigned int i;

    for (i = 0; i < g_ml_n; i++)
        if (g_ml[i].pid == pid) return &g_ml[i];

    /* a new reader: first the ones whose process ended */
    for (i = 0; i < g_ml_n; )
        if (kill((int)g_ml[i].pid, 0) < 0 && errno == ESRCH) ml_togli(i);
        else i++;
    if (g_ml_n == g_ml_posti) {
        unsigned int nuovi = g_ml_posti ? g_ml_posti * 2 : 4;
        MlLettore   *t = (MlLettore *)realloc(g_ml, nuovi * sizeof(MlLettore));

        if (!t) return 0;
        g_ml = t;
        g_ml_posti = nuovi;
    }
    memset(&g_ml[g_ml_n], 0, sizeof(MlLettore));
    g_ml[g_ml_n].pid = pid;
    return &g_ml[g_ml_n++];
}

/* a motion (and the wheel) for everybody */
ML_FN void ml_muovi(int dx, int dy, int dz)
{
    unsigned int i;

    for (i = 0; i < g_ml_n; i++) {
        g_ml[i].dx += dx; g_ml[i].dy += dy; g_ml[i].dz += dz;
        g_ml[i].novita = 1;
    }
}

/* the buttons changed, or the device came or went */
ML_FN void ml_cambiato(void)
{
    unsigned int i;

    for (i = 0; i < g_ml_n; i++) g_ml[i].novita = 1;
}

ML_FN void ml_perso(void)
{
    unsigned int i;

    for (i = 0; i < g_ml_n; i++) g_ml[i].persi++;
}

/* Hands reader L its state and empties ITS sum - only if the send worked
 * (kbd_proto.h: a sum thrown away before it arrived is a pointer that stops).
 * A send to a process that is gone drops the reader. */
ML_FN void ml_rispondi(MlLettore *L)
{
    MouseStato s;

    memset(&s, 0, sizeof(s));
    ml_base(&s);
    s.dx = L->dx; s.dy = L->dy; s.dz = L->dz; s.persi = L->persi;
    L->attende = 0;
    if (ipc_send(L->pid, MOUSE_MSG_STATO, &s, sizeof(s)) < 0) {
        if (kill((int)L->pid, 0) < 0 && errno == ESRCH) ml_togli((unsigned int)(L - g_ml));
        return;
    }
    L->dx = 0; L->dy = 0; L->dz = 0; L->persi = 0; L->novita = 0;
}

/* MOUSE_MSG_LEGGI from pid: at once (attendi 0, news, or no device), or later */
ML_FN void ml_leggi(unsigned int pid, unsigned int attendi, int presente)
{
    MlLettore *L = ml_di(pid);

    if (!L) {                           /* no memory: an empty answer, never a hang */
        MouseStato s;

        memset(&s, 0, sizeof(s));
        ml_base(&s);
        ipc_send(pid, MOUSE_MSG_STATO, &s, sizeof(s));
        return;
    }
    if (!attendi || L->novita || !presente) ml_rispondi(L);
    else L->attende = 1;
}

/* every waiting reader with news gets it */
ML_FN void ml_servi(void)
{
    unsigned int i;

    for (i = 0; i < g_ml_n; ) {
        unsigned int n = g_ml_n;

        if (g_ml[i].attende && g_ml[i].novita) ml_rispondi(&g_ml[i]);
        if (g_ml_n == n) i++;           /* dropped: the last one took its place */
    }
}

#endif
