/* =============================================================================
 * kernel/include/sessioni.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * Process groups, sessions, the controlling terminal (listabug L11). See
 * kernel/sched/sessioni.c.
 *
 * ! WHO IS IN THE FOREGROUND OF A TERMINAL is one signed number, `fg`: a pid
 * when positive (EX-OS's own shell names one, PTY_CTL_FG), a GROUP when
 * negative (tcsetpgrp, and a pid named from outside its group), 0 nobody.
 * ============================================================================= */
#ifndef SESSIONI_H
#define SESSIONI_H

#include "kernel.h"
#include "sched.h"

/* Process.tty: 0 none, a console, the slave of a pty */
#define TTY_CONSOLE(n)  ((n) + 1u)
#define TTY_PTY(h)      (0x10000u + (uint32_t)(h))
#define TTY_E_PTY(t)    ((t) >= 0x10000u)

#define TIOCSCTTY_      0x540Eu
#define TIOCGPGRP_      0x540Fu
#define TIOCSPGRP_      0x5410u
#define TIOCNOTTY_      0x5422u
#define TIOCGSID_       0x5429u

/* what a terminal knows of its session (Pty holds one, each console too) */
typedef struct {
    uint32_t sessione;          /* its sid, 0 = nobody's */
    int32_t  fg;                /* see above */
} TtySessione;

TtySessione *pty_sessione(int h);               /* kernel/ipc/pty.c, NULL if gone */

void sessione_eredita(Process *figlio, const Process *padre);   /* fork, spawn */
void sessione_nuova(Process *p, uint32_t tty);  /* p leads one, on that terminal */
int  sessione_prende_tty(Process *p, uint32_t tty); /* open() by a leader without one */
void sessione_fine_locked(Process *p);          /* p, a leader of threads, ends */
void sessione_appendi_locked(int pty);          /* the master is gone: SIGHUP */

uint32_t gruppo_di(const Process *p);           /* pgid of the program of p */
uint32_t sessione_di(const Process *p);
uint32_t tty_di_controllo(const Process *p);
uint32_t tty_primo_piano(uint32_t tty);         /* the foreground GROUP */
int  fg_ammette(int32_t fg, const Process *p);  /* is p in that foreground? */
int32_t fg_nomina(const Process *chi, uint32_t pid);    /* PTY_CTL_FG's number */
int  fg_segnale_locked(int32_t fg, int sig);
int  gruppo_vivo(uint32_t pgid, const Process *tranne);

uint32_t gruppo_portavoce(uint32_t pgid);
void     gruppo_interrompi(uint32_t pgid);

/* a signal to every program of a group; how many. `d` may be NULL */
int  gruppo_segnale_locked(uint32_t pgid, int sig, const SegDato *d, int32_t uid);

/* TIOCGPGRP, TIOCSPGRP, TIOCGSID, TIOCSCTTY, TIOCNOTTY: 1 = not one of these */
int32_t sessione_ioctl(Process *p, uint32_t tty, int master, uint32_t req, uintptr_t arg);

int32_t sys_setpgid(InterruptFrame *frame);
int32_t sys_getpgid(InterruptFrame *frame);
int32_t sys_setsid(InterruptFrame *frame);
int32_t sys_getsid(InterruptFrame *frame);

#endif /* SESSIONI_H */
