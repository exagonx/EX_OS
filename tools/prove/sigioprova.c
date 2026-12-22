/* =============================================================================
 * tools/prove/sigioprova.c - SIGIO, O_ASYNC, F_SETOWN, F_SETSIG (D67)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * What alsa-lib's async.c and the old programs ask: the kernel sends SIGIO
 * (or the signal of F_SETSIG, with si_fd, si_band and si_code POLL_IN /
 * POLL_OUT) to the owner of a descriptor with O_ASYNC when it becomes ready.
 * Pipes both ways, a unix socket pair, a pty, an eventfd (EX-OS only: Linux's
 * eventfd has no fasync), the owner as a process group, O_ASYNC taken away,
 * the descriptor closed, a parent asleep in sigsuspend woken by a child. Every
 * line "SI OK" or "SI NO"; the last "SI FINE TUTTO" only when everything
 * passed. tools/prova_sigio.sh; it passes on Linux too (the reference).
 * ============================================================================= */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/socket.h>
#if defined(__exos__)
#include <sys/eventfd.h>
#endif

#ifndef POLL_IN
#define POLL_IN  1
#define POLL_OUT 2
#endif

static int errori;
static volatile sig_atomic_t g_io, g_usr, g_fd, g_codice;
static volatile long g_band;

static void esito(int ok, const char *cosa)
{
    printf("SI %s %s\n", ok ? "OK" : "NO", cosa);
    if (!ok) errori++;
}

static void su_io(int s) { (void)s; g_io++; }

static void su_usr(int s, siginfo_t *si, void *c)
{
    (void)s; (void)c;
    g_usr++;
    g_fd = si->si_fd;
    g_band = si->si_band;
    g_codice = si->si_code;
}

/* the signal is sent while the write runs; give it a moment all the same */
static int aspetta(volatile sig_atomic_t *v, int prima)
{
    int i;
    for (i = 0; i < 200 && *v == prima; i++) usleep(1000);
    return *v != prima;
}

static int asincrono(int fd, int pid)
{
    if (fcntl(fd, F_SETOWN, pid) < 0) return -1;
    return fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_ASYNC);
}

int main(void)
{
    struct sigaction sa;
    int p[2], s[2], r, prima, st;
    char b[512];

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = su_io;
    sigaction(SIGIO, &sa, NULL);
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = su_usr;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGUSR1, &sa, NULL);

    /* --- the owner and the flag ------------------------------------------ */
    if (pipe(p) < 0) { printf("SI NO pipe: %s\n", strerror(errno)); return 1; }
    r = fcntl(p[0], F_SETOWN, getpid());
    esito(r == 0, "F_SETOWN getpid()");
    if (r != 0) printf("SI   F_SETOWN: %s\n", strerror(errno));
    esito(fcntl(p[0], F_GETOWN) == getpid(), "F_GETOWN rende il proprietario");
    esito(fcntl(p[0], F_SETFL, fcntl(p[0], F_GETFL) | O_ASYNC) == 0, "F_SETFL O_ASYNC");
    esito((fcntl(p[0], F_GETFL) & O_ASYNC) != 0, "F_GETFL mostra O_ASYNC");
    esito(fcntl(p[0], F_GETSIG) == 0, "F_GETSIG di serie 0 (SIGIO)");

    /* --- a pipe, data in: SIGIO ------------------------------------------ */
    prima = g_io;
    write(p[1], "x", 1);
    esito(aspetta(&g_io, prima), "pipe: dati in arrivo -> SIGIO");
    read(p[0], b, sizeof(b));

    /* --- F_SETSIG: the chosen signal with si_fd, si_band, si_code -------- */
    esito(fcntl(p[0], F_SETSIG, SIGUSR1) == 0, "F_SETSIG SIGUSR1");
    esito(fcntl(p[0], F_GETSIG) == SIGUSR1, "F_GETSIG rende SIGUSR1");
    prima = g_usr; g_fd = -1; g_band = 0; g_codice = 0;
    write(p[1], "y", 1);
    esito(aspetta(&g_usr, prima), "pipe con F_SETSIG: arriva SIGUSR1");
    esito(g_fd == p[0], "si_fd e' il descrittore");
    esito((g_band & POLLIN) != 0, "si_band ha POLLIN");
    esito(g_codice == POLL_IN, "si_code POLL_IN");
    read(p[0], b, sizeof(b));

    /* --- O_ASYNC taken away: nothing ------------------------------------- */
    fcntl(p[0], F_SETFL, fcntl(p[0], F_GETFL) & ~O_ASYNC);
    prima = g_usr;
    write(p[1], "z", 1);
    usleep(50000);
    esito(g_usr == prima, "senza O_ASYNC nessun segnale");
    read(p[0], b, sizeof(b));

    /* --- the write end: room again, POLL_OUT ----------------------------- */
    fcntl(p[1], F_SETFL, fcntl(p[1], F_GETFL) | O_NONBLOCK);
    while (write(p[1], b, sizeof(b)) > 0) {}
    fcntl(p[1], F_SETSIG, SIGUSR1);
    asincrono(p[1], getpid());
    prima = g_usr; g_fd = -1; g_codice = 0;
    while (read(p[0], b, sizeof(b)) == (ssize_t)sizeof(b) && g_usr == prima) {}
    esito(aspetta(&g_usr, prima), "pipe piena svuotata -> segnale allo scrittore");
    esito(g_fd == p[1] && g_codice == POLL_OUT, "si_fd lo scrittore, si_code POLL_OUT");
    close(p[0]); close(p[1]);

    /* --- closed: the owner is forgotten with the descriptor -------------- */
    pipe(p);
    asincrono(p[0], getpid());
    close(p[0]);
    prima = g_io;
    signal(SIGPIPE, SIG_IGN);
    write(p[1], "w", 1);
    usleep(50000);
    esito(g_io == prima, "descrittore chiuso: niente segnale");
    close(p[1]);

    /* --- a unix socket pair ---------------------------------------------- */
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0) {
        asincrono(s[0], getpid());
        prima = g_io;
        write(s[1], "s", 1);
        esito(aspetta(&g_io, prima), "socketpair: dati -> SIGIO");
        close(s[0]); close(s[1]);
    } else esito(0, "socketpair");

    /* --- a pty: the slave writes, the master is told --------------------- */
    {
        int m = posix_openpt(O_RDWR | O_NOCTTY), sl;
        if (m >= 0 && grantpt(m) == 0 && unlockpt(m) == 0 && (sl = open(ptsname(m), O_RDWR | O_NOCTTY)) >= 0) {
            asincrono(m, getpid());
            prima = g_io;
            write(sl, "t", 1);
            esito(aspetta(&g_io, prima), "pty: lo slave scrive -> SIGIO al master");
            close(sl);
            close(m);
        } else esito(0, "pty");
    }

#if defined(__exos__)
    /* --- an eventfd (EX-OS: Linux's eventfd has no fasync) --------------- */
    {
        int e = eventfd(0, 0);
        eventfd_t v = 1;
        asincrono(e, getpid());
        prima = g_io;
        write(e, &v, sizeof(v));
        esito(aspetta(&g_io, prima), "eventfd: un conto -> SIGIO");
        close(e);
    }
#endif

    /* --- the owner is a process group ------------------------------------ */
    pipe(p);
    r = fcntl(p[0], F_SETOWN, -getpgrp());
    esito(r == 0 && fcntl(p[0], F_GETOWN) == -getpgrp(), "F_SETOWN -gruppo");
    fcntl(p[0], F_SETFL, fcntl(p[0], F_GETFL) | O_ASYNC);
    prima = g_io;
    write(p[1], "g", 1);
    esito(aspetta(&g_io, prima), "proprietario un gruppo: SIGIO arriva");
    close(p[0]); close(p[1]);

    /* --- asleep in sigsuspend, woken by a child writing ------------------ */
    {
        sigset_t blocca, vecchia, vuota;
        pid_t f;

        pipe(p);
        asincrono(p[0], getpid());
        sigemptyset(&blocca);
        sigaddset(&blocca, SIGIO);
        sigprocmask(SIG_BLOCK, &blocca, &vecchia);
        prima = g_io;
        f = fork();
        if (f == 0) { usleep(200000); write(p[1], "f", 1); _exit(0); }
        sigemptyset(&vuota);
        if (f > 0) while (g_io == prima) sigsuspend(&vuota);
        sigprocmask(SIG_SETMASK, &vecchia, NULL);
        esito(f > 0 && g_io != prima, "sigsuspend svegliato dal figlio che scrive");
        if (f > 0) waitpid(f, &st, 0);
        close(p[0]); close(p[1]);
    }

    if (errori == 0) printf("SI FINE TUTTO\n");
    else printf("SI %d controlli falliti\n", errori);
    return errori ? 1 : 0;
}
