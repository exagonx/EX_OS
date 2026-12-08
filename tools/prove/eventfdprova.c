/* =============================================================================
 * tools/prove/eventfdprova.c - eventfd (kernel 0.386, voce 160)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * What GLib's main loop does with it, and Linux's edges: the count adds up
 * and a read takes it all, EFD_SEMAPHORE takes 1, a read on 0 waits (or
 * EAGAIN), poll, short buffers and the forbidden value, dup and fork share
 * the counter, a blocked read wakes when another process writes, the
 * descriptor is not lost. Every line "EV OK" or "EV NO"; the last
 * "EV FINE TUTTO" only when everything passed. tools/prova_eventfd.sh.
 * ============================================================================= */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/eventfd.h>

static int errori;

static void esito(int ok, const char *cosa)
{
    printf("EV %s %s\n", ok ? "OK" : "NO", cosa);
    if (!ok) errori++;
}

static int pronto(int fd, short ev)
{
    struct pollfd p = { fd, ev, 0 };
    return poll(&p, 1, 0) == 1 ? p.revents : 0;
}

int main(void)
{
    eventfd_t v = 0;
    uint32_t corto = 0;
    int fd, d, i, st;
    char riga[96];

    fd = eventfd(0, 0);
    if (fd < 0) {
        printf("EV NO eventfd: %s (kernel prima della 0.386?)\n", strerror(errno));
        return 1;
    }
    esito(1, "eventfd(0, 0)");

    /* the count adds up, a read takes it all */
    eventfd_write(fd, 3); eventfd_write(fd, 4);
    esito(eventfd_read(fd, &v) == 0 && v == 7, "3 + 4 letti insieme: 7");

    /* poll on 0 and after a write */
    esito((pronto(fd, POLLIN | POLLOUT) & (POLLIN | POLLOUT)) == POLLOUT, "a 0: POLLOUT senza POLLIN");
    eventfd_write(fd, 1);
    esito((pronto(fd, POLLIN) & POLLIN) != 0, "dopo una scrittura: POLLIN");
    eventfd_read(fd, &v);

    /* the edges */
    errno = 0;
    esito(read(fd, &corto, 4) < 0 && errno == EINVAL, "read di 4 byte: EINVAL");
    v = 0xffffffffffffffffULL; errno = 0;
    esito(write(fd, &v, 8) < 0 && errno == EINVAL, "scrivere 2^64-1: EINVAL");
    close(fd);

    /* non-blocking, semaphore, close-on-exec */
    fd = eventfd(3, EFD_SEMAPHORE | EFD_NONBLOCK | EFD_CLOEXEC);
    for (i = 0; i < 3; i++)
        if (eventfd_read(fd, &v) != 0 || v != 1) break;
    esito(i == 3, "EFD_SEMAPHORE: tre volte 1");
    errno = 0;
    esito(eventfd_read(fd, &v) < 0 && errno == EAGAIN, "a 0 con EFD_NONBLOCK: EAGAIN");
    esito((fcntl(fd, F_GETFD) & FD_CLOEXEC) != 0, "EFD_CLOEXEC: FD_CLOEXEC");
    esito((fcntl(fd, F_GETFL) & O_NONBLOCK) != 0, "EFD_NONBLOCK: O_NONBLOCK");
    errno = 0;
    esito(eventfd(0, 0x40) < 0 && errno == EINVAL, "flag sconosciuta: EINVAL");
    close(fd);

    /* dup shares the counter; fstat answers */
    fd = eventfd(0, 0);
    d = dup(fd);
    eventfd_write(d, 5);
    esito(eventfd_read(fd, &v) == 0 && v == 5, "dup: lo stesso contatore");
    {
        struct stat s;
        esito(fstat(fd, &s) == 0 && !S_ISREG(s.st_mode) && !S_ISDIR(s.st_mode), "fstat: non un file");
    }
    close(d);

    /* a blocked read wakes when another process writes */
    if (fork() == 0) {
        usleep(300000);
        eventfd_write(fd, 42);
        _exit(0);
    }
    v = 0;
    esito(eventfd_read(fd, &v) == 0 && v == 42, "read bloccata svegliata dal figlio: 42");
    wait(&st);

    /* poll waits too */
    if (fork() == 0) {
        usleep(200000);
        eventfd_write(fd, 1);
        _exit(0);
    }
    {
        struct pollfd p = { fd, POLLIN, 0 };
        int n = poll(&p, 1, 5000);
        esito(n == 1 && (p.revents & POLLIN), "poll in attesa svegliata dal figlio");
    }
    wait(&st);
    eventfd_read(fd, &v);
    close(fd);

    /* no handle is lost: as many as GLib's sources open and close */
    for (i = 0; i < 5000; i++) {
        fd = eventfd(0, EFD_NONBLOCK);
        if (fd < 0) break;
        eventfd_write(fd, 1);
        close(fd);
    }
    snprintf(riga, sizeof riga, "5000 aperti e chiusi (fermo a %d)", i);
    esito(i == 5000, riga);

    if (errori) { printf("EV ERRORI %d\n", errori); return 1; }
    printf("EV FINE TUTTO\n");
    return 0;
}
