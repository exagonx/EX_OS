/* =============================================================================
 * kernel/sched/sessioni.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * PROCESS GROUPS, SESSIONS, THE CONTROLLING TERMINAL (listabug L11)
 *
 * Until now the libc made them up: getpgid() of a process that does not exist
 * gave its number back, setsid() worked for ever, kill(-group) said ESRCH and
 * tcsetpgrp() said yes and did bugger all. Ctrl+C stopped ONE process, the
 * one the shell had named: `make` died and its compilers went on.
 *
 * pgid, sid and tty live on the leader of the threads: they are the
 * program's. fork and spawn copy them, exec keeps them. A session belongs to
 * at most one terminal and a terminal to at most one session.
 *
 * ! NO STOPPED STATE: SIGTSTP, SIGTTIN and SIGTTOU stop nobody, EX-OS has no
 * such state, so a group in the background that reads or writes its terminal
 * is not stopped either.
 *
 * Locking as in segnali.c: the process table is looked at with interrupts off.
 * ============================================================================= */

#include "kernel.h"
#include "sched.h"
#include "syscall.h"
#include "sessioni.h"
#include "vga.h"            /* VGA_N_CONSOLE */
#include "pty.h"

#define SIGHUP_     1
#define SIGCONT_    18

static TtySessione g_console_ses[VGA_N_CONSOLE];    /* fg unused: sched.c has it */

static uintptr_t chiudi(void)
{
    uintptr_t fl = read_eflags();

    interrupts_disable();
    return fl;
}
static void riapri(uintptr_t fl) { if (fl & (1u << 9)) interrupts_enable(); }

/* the program's own entry, for any of its threads */
static Process *capo(const Process *p)
{
    if (p != NULL && p->tgid != 0 && p->tgid != p->pid) {
        Process *c = proc_get_by_pid(p->tgid);

        if (c != NULL) return c;
    }
    return (Process *)(uintptr_t)p;
}

static int programma(const Process *p)      /* a live program, not a thread */
{
    return p->state != PROC_UNUSED && p->state != PROC_ZOMBIE && p->tgid == p->pid;
}

uint32_t gruppo_di(const Process *p)        { p = capo(p); return p ? p->pgid : 0; }
uint32_t sessione_di(const Process *p)      { p = capo(p); return p ? p->sid : 0; }
uint32_t tty_di_controllo(const Process *p) { p = capo(p); return p ? p->tty : 0; }

static uint32_t *tty_sessione(uint32_t tty)
{
    if (TTY_E_PTY(tty)) {
        TtySessione *t = pty_sessione((int)(tty - 0x10000u));

        return t ? &t->sessione : NULL;
    }
    return tty >= 1u && tty <= VGA_N_CONSOLE ? &g_console_ses[tty - 1u].sessione : NULL;
}

static int32_t tty_fg(uint32_t tty)
{
    if (TTY_E_PTY(tty)) {
        TtySessione *t = pty_sessione((int)(tty - 0x10000u));

        return t ? t->fg : 0;
    }
    return sched_console_fg(tty - 1u);
}

static void tty_metti_fg(uint32_t tty, int32_t fg)
{
    if (TTY_E_PTY(tty)) {
        TtySessione *t = pty_sessione((int)(tty - 0x10000u));

        if (t) t->fg = fg;
    } else {
        sched_set_console_fg(tty - 1u, fg);         /* who reads the keyboard */
        sched_set_console_ctrlc(tty - 1u, fg);      /* who Ctrl+C stops */
    }
}

/* --- being born ----------------------------------------------------------- */

void sessione_eredita(Process *figlio, const Process *padre)
{
    const Process *c = capo(padre);

    if (c == NULL) return;
    figlio->pgid = c->pgid;
    figlio->sid  = c->sid;
    figlio->tty  = c->tty;
}

void sessione_nuova(Process *p, uint32_t tty)
{
    uintptr_t fl = chiudi();
    uint32_t *s  = tty ? tty_sessione(tty) : NULL;

    p->pgid = p->sid = p->pid;
    p->tty  = 0;
    if (s != NULL && *s == 0) { *s = p->sid; p->tty = tty; }
    riapri(fl);
}

/* ! AS LINUX: the first terminal a session leader opens is its own, if it is
 * nobody else's (O_NOCTTY says no). 1 = taken. */
int sessione_prende_tty(Process *p, uint32_t tty)
{
    uintptr_t fl = chiudi();
    Process  *c  = capo(p);
    uint32_t *s  = tty_sessione(tty);
    int       r  = 0;

    if (c != NULL && s != NULL && c->sid == c->pid && c->tty == 0 && *s == 0) {
        *s = c->sid;
        c->tty = tty;
        r = 1;
    }
    riapri(fl);
    return r;
}

/* --- the groups ----------------------------------------------------------- */

static Process *gruppo_uno(uint32_t pgid, uint32_t sid)
{
    uint32_t i;

    for (i = 0; i < g_proc_posti; i++) {
        Process *p = PROC_POSTO(i);

        /* a zombie not yet reaped still holds its group, as POSIX says */
        if (p->state == PROC_UNUSED || p->tgid != p->pid) continue;
        if (p->pgid == pgid && (sid == 0 || p->sid == sid)) return p;
    }
    return NULL;
}

int gruppo_vivo(uint32_t pgid, const Process *tranne)
{
    uint32_t i;

    for (i = 0; i < g_proc_posti; i++)
        if (PROC_POSTO(i) != tranne && programma(PROC_POSTO(i)) && PROC_POSTO(i)->pgid == pgid) return 1;
    return 0;
}

int gruppo_segnale_locked(uint32_t pgid, int sig, const SegDato *d, int32_t uid)
{
    uint32_t i;
    int      n = 0;

    if (pgid == 0) return 0;
    for (i = 0; i < g_proc_posti; i++) {
        Process *p = PROC_POSTO(i);

        if (!programma(p) || p->pgid != pgid || p->pid <= 1 || p->nel_kernel) continue;
        if (uid > 0 && (uint32_t)uid != p->uid) continue;
        segnali_manda_con_locked(p, sig, d);
        n++;
    }
    return n;
}

/* --- the foreground ------------------------------------------------------- */

/* The shell names a pid: if that program is in a group of its own it is the
 * whole group; in the caller's group (a shell of before, a script) it is
 * that one alone, or Ctrl+C would take the shell too. */
int32_t fg_nomina(const Process *chi, uint32_t pid)
{
    Process *q = pid ? proc_get_by_pid(pid) : NULL;

    if (q == NULL) return 0;
    if (gruppo_di(q) != 0 && gruppo_di(q) != gruppo_di(chi)) return -(int32_t)gruppo_di(q);
    return (int32_t)pid;
}

int fg_ammette(int32_t fg, const Process *p)
{
    Process *q;

    if (fg == 0) return 1;
    if (fg < 0)  return gruppo_di(p) == (uint32_t)-fg;
    if (p->pid == (uint32_t)fg || p->tgid == (uint32_t)fg) return 1;
    /* what a program in the foreground starts is there too, '&' aside */
    q = proc_get_by_pid((uint32_t)fg);
    return q != NULL && !p->sottofondo && gruppo_di(q) == gruppo_di(p);
}

int fg_segnale_locked(int32_t fg, int sig)
{
    Process *p;

    if (fg < 0) return gruppo_segnale_locked((uint32_t)-fg, sig, NULL, -1);
    p = fg ? proc_get_by_pid((uint32_t)fg) : NULL;
    if (p == NULL || p->state == PROC_ZOMBIE || p->state == PROC_UNUSED) return 0;
    segnali_manda_con_locked(p, sig, NULL);
    return 1;
}

/* One live program of the group, its leader if it is there. */
uint32_t gruppo_portavoce(uint32_t pgid)
{
    Process *p = proc_get_by_pid(pgid);
    uint32_t i;

    if (p != NULL && programma(p) && p->pgid == pgid) return pgid;
    for (i = 0; i < g_proc_posti; i++)
        if (programma(PROC_POSTO(i)) && PROC_POSTO(i)->pgid == pgid) return PROC_POSTO(i)->pid;
    return pgid;
}

/* The end of all of it, handlers or not: the user said yes to the question. */
void gruppo_interrompi(uint32_t pgid)
{
    uintptr_t fl = chiudi();
    uint32_t  i;

    for (i = 0; i < g_proc_posti; i++) {
        Process *p = PROC_POSTO(i);

        if (programma(p) && p->pgid == pgid && p->pid > 1 && !p->nel_kernel)
            proc_interrompi_locked(p->pid);
    }
    riapri(fl);
}

uint32_t tty_primo_piano(uint32_t tty)
{
    int32_t   fg = tty_fg(tty);
    uint32_t *s;
    Process  *q;

    if (fg < 0) return (uint32_t)-fg;
    if (fg > 0 && (q = proc_get_by_pid((uint32_t)fg)) != NULL) return gruppo_di(q);
    s = tty_sessione(tty);
    return s ? *s : 0;              /* nobody named: the session's first group */
}

/* --- the end -------------------------------------------------------------- */

/* Every program of `tty` loses it; the terminal is nobody's again. */
static void tty_stacca(uint32_t tty)
{
    uint32_t *s = tty_sessione(tty), i;

    for (i = 0; i < g_proc_posti; i++)
        if (PROC_POSTO(i)->state != PROC_UNUSED && PROC_POSTO(i)->tty == tty) PROC_POSTO(i)->tty = 0;
    if (s) *s = 0;
}

void sessione_fine_locked(Process *p)
{
    uint32_t tty = p->tty;

    /* ! THE LAST OF THE FOREGROUND GROUP IS GONE: the keyboard would stay with
     * a group of ghosts and the prompt would read the end of input for ever */
    if (tty != 0 && tty_fg(tty) == -(int32_t)p->pgid &&
        !gruppo_vivo(p->pgid, p)) tty_metti_fg(tty, 0);

    if (p->sid != p->pid || tty == 0) return;
    /* the leader ends: SIGHUP to who is in the foreground, as POSIX */
    if (tty_primo_piano(tty) != p->pgid) {
        fg_segnale_locked(-(int32_t)tty_primo_piano(tty), SIGHUP_);
        fg_segnale_locked(-(int32_t)tty_primo_piano(tty), SIGCONT_);
    }
    tty_stacca(tty);
}

/* The terminal hung up: telnet's client left, the window was closed. */
void sessione_appendi_locked(int h)
{
    TtySessione *t = pty_sessione(h);
    Process     *c;

    if (t == NULL || t->sessione == 0) return;
    c = proc_get_by_pid(t->sessione);
    if (c != NULL && c->state != PROC_ZOMBIE && c->state != PROC_UNUSED) {
        segnali_manda_con_locked(c, SIGHUP_, NULL);
        segnali_manda_con_locked(c, SIGCONT_, NULL);
    }
    if (c == NULL || tty_primo_piano(TTY_PTY(h)) != c->pgid)
        fg_segnale_locked(-(int32_t)tty_primo_piano(TTY_PTY(h)), SIGHUP_);
    tty_stacca(TTY_PTY(h));
    t->fg = 0;
}

/* --- the calls ------------------------------------------------------------ */

/* SYS_SETPGID (338): ebx = pid (0 = me), ecx = pgid (0 = that pid) */
int32_t sys_setpgid(InterruptFrame *frame)
{
    int32_t   pid = (int32_t)FR_A1(frame), pgid = (int32_t)FR_A2(frame), r = 0;
    Process  *io  = capo(proc_get_current()), *p;
    uintptr_t fl;

    if (io == NULL)            return ERR(ESRCH);
    if (pid < 0 || pgid < 0)   return ERR(EINVAL);
    fl = chiudi();
    p = pid ? proc_get_by_pid((uint32_t)pid) : io;
    if (p == NULL || p->state == PROC_UNUSED || p->tgid != p->pid) r = ERR(ESRCH);
    else if (p != io) {
        Process *pa = proc_get_by_pid(p->ppid);         /* the thread that made it */

        if (p->ppid != io->pid && (pa == NULL || pa->tgid != io->pid)) r = ERR(ESRCH);
        else if (p->sid != io->sid) r = ERR(EPERM);
        else if (p->exec_fatta)     r = ERR(EACCES);
    }
    if (r == 0) {
        if (pgid == 0) pgid = (int32_t)p->pid;
        if (p->sid == p->pid) r = ERR(EPERM);           /* leads a session */
        else if ((uint32_t)pgid != p->pid && gruppo_uno((uint32_t)pgid, io->sid) == NULL)
            r = ERR(EPERM);                             /* no such group here */
        else p->pgid = (uint32_t)pgid;
    }
    riapri(fl);
    return r;
}

static int32_t chiedi(InterruptFrame *frame, int sessione)
{
    int32_t   pid = (int32_t)FR_A1(frame);
    uintptr_t fl  = chiudi();
    Process  *p   = pid ? (pid > 0 ? proc_get_by_pid((uint32_t)pid) : NULL) : proc_get_current();
    int32_t   r;

    if (p == NULL || p->state == PROC_UNUSED) r = ERR(ESRCH);
    else r = (int32_t)(sessione ? sessione_di(p) : gruppo_di(p));
    riapri(fl);
    return r;
}
int32_t sys_getpgid(InterruptFrame *frame) { return chiedi(frame, 0); }     /* 339 */
int32_t sys_getsid(InterruptFrame *frame)  { return chiedi(frame, 1); }     /* 341 */

/* SYS_SETSID (340): the new sid. EPERM for who already leads a group. */
int32_t sys_setsid(InterruptFrame *frame)
{
    Process  *io = capo(proc_get_current());
    uintptr_t fl;
    int32_t   r;

    (void)frame;
    if (io == NULL) return ERR(ESRCH);
    fl = chiudi();
    if (gruppo_uno(io->pid, 0) != NULL) r = ERR(EPERM);
    else {
        io->pgid = io->sid = io->pid;
        io->tty  = 0;
        r = (int32_t)io->pid;
    }
    riapri(fl);
    return r;
}

int32_t sessione_ioctl(Process *p, uint32_t tty, int master, uint32_t req, uintptr_t arg)
{
    Process  *io = capo(p);
    uint32_t *s;
    uintptr_t fl;
    int32_t   r = 0, v = 0;
    int       fuori = 0;

    switch (req) {
    case TIOCSPGRP_:
        if (!syscall_verify_ptr((void *)arg, sizeof(int32_t))) return ERR(EFAULT);
        v = *(const int32_t *)arg;
        break;
    case TIOCGPGRP_: case TIOCGSID_:
        if (!syscall_verify_scrivi((void *)arg, sizeof(int32_t))) return ERR(EFAULT);
        break;
    case TIOCSCTTY_: case TIOCNOTTY_:
        break;
    default:
        return 1;
    }

    fl = chiudi();
    s = tty_sessione(tty);
    if (s == NULL || io == NULL) r = ERR(ENOTTY);
    else switch (req) {
    case TIOCGPGRP_:
    case TIOCGSID_:
        /* who holds the master may ask, though it is not its terminal */
        if (!master && io->tty != tty) { r = ERR(ENOTTY); break; }
        v = (int32_t)(req == TIOCGSID_ ? *s : tty_primo_piano(tty));
        fuori = 1;
        break;
    case TIOCSPGRP_:
        if (io->tty != tty || *s != io->sid)                   r = ERR(ENOTTY);
        else if (v <= 0)                                       r = ERR(EINVAL);
        else if (gruppo_uno((uint32_t)v, 0) == NULL)           r = ERR(ESRCH);
        else if (gruppo_uno((uint32_t)v, io->sid) == NULL)     r = ERR(EPERM);
        else tty_metti_fg(tty, -v);
        break;
    case TIOCSCTTY_:
        if (io->tty == tty) break;                              /* already */
        if (io->sid != io->pid || io->tty != 0) { r = ERR(EPERM); break; }
        if (*s != 0) {
            if (arg != 1 || io->uid != 0) { r = ERR(EPERM); break; }
            tty_stacca(tty);                                    /* root steals it */
        }
        *s = io->sid;
        io->tty = tty;
        tty_metti_fg(tty, -(int32_t)io->pgid);
        break;
    case TIOCNOTTY_:
        if (io->tty != tty) { r = ERR(ENOTTY); break; }
        if (io->sid == io->pid) {
            fg_segnale_locked(-(int32_t)tty_primo_piano(tty), SIGHUP_);
            fg_segnale_locked(-(int32_t)tty_primo_piano(tty), SIGCONT_);
            tty_stacca(tty);
            tty_metti_fg(tty, 0);
        } else io->tty = 0;
        break;
    }
    riapri(fl);
    if (fuori) *(int32_t *)arg = v;
    return r;
}
