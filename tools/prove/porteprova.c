/* tools/prove/porteprova.c - /dev/tty, reads that do not wait, the I/O
 * ports and the clock, as Linux gives them (voce 173: FreeBASIC's unix
 * runtime layer)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Runs on Linux too, and must pass there: that is the reference. It wants
 * a terminal (on Linux: script -qec ./porteprova /dev/null). As root it
 * also opens ports and sets the clock (and puts it back); as a user it
 * checks the EPERMs.
 *
 *     porteprova            all the checks, "PT FINE TUTTO" at the end
 *     porteprova -dopo-exec (run by itself after exec, ports still open)
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/io.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>

static int male;

#define CONTROLLA(cond, ...) do { if (cond) printf("PT BENE " __VA_ARGS__); \
    else { printf("PT MALE " __VA_ARGS__); male++; } printf("\n"); fflush(stdout); } while (0)

/* the CMOS: index in 0x70, data in 0x71; register 0x0A is harmless to read */
static int leggi_cmos(void)
{
    outb(0x0A, 0x70);
    return inb(0x71);
}

static int stato_di(pid_t p)
{
    int s = 0;

    while (waitpid(p, &s, 0) < 0 && errno == EINTR) {}
    return s;
}

static void terminale(void)
{
    struct stat st;
    char        c;
    int         fd, fl, r;
    ssize_t     n;

    fd = open("/dev/tty", O_RDWR);
    CONTROLLA(fd >= 0, "/dev/tty si apre (%d errno %d)", fd, fd < 0 ? errno : 0);
    if (fd < 0) return;
    CONTROLLA(isatty(fd), "/dev/tty e' un terminale");
    r = fstat(fd, &st);
    CONTROLLA(r == 0 && S_ISCHR(st.st_mode), "fstat di /dev/tty: dispositivo a caratteri (%d 0%o)", r, (unsigned)st.st_mode);
    r = stat("/dev/tty", &st);
    CONTROLLA(r == 0 && S_ISCHR(st.st_mode), "stat di /dev/tty per nome (%d)", r);
    r = fstat(0, &st);
    CONTROLLA(r == 0 && S_ISCHR(st.st_mode), "fstat dello standard input: dispositivo a caratteri (%d errno %d)", r, r ? errno : 0);
    n = write(fd, "PT INFO scritto su /dev/tty\n", 28);
    CONTROLLA(n == 28, "write su /dev/tty (%ld)", (long)n);

    fl = fcntl(fd, F_GETFL, 0);
    r = fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    CONTROLLA(r == 0, "O_NONBLOCK su /dev/tty");
    n = read(fd, &c, 1);
    CONTROLLA(n == -1 && errno == EAGAIN, "read senza tasti: EAGAIN subito (%ld errno %d)", (long)n, errno);
    fcntl(fd, F_SETFL, fl);
    close(fd);

    /* stdin itself, as FreeBASIC's INKEY reads it */
    fl = fcntl(0, F_GETFL, 0);
    fcntl(0, F_SETFL, fl | O_NONBLOCK);
    n = read(0, &c, 1);
    CONTROLLA(n == -1 && errno == EAGAIN, "read dello standard input senza tasti: EAGAIN (%ld errno %d)", (long)n, errno);
    fcntl(0, F_SETFL, fl);
}

static void porte(const char *io)
{
    pid_t p;
    int   s, r;

    r = ioperm(0x10000, 1, 1);
    CONTROLLA(r == -1 && errno == EINVAL, "ioperm oltre 65536: EINVAL (%d %d)", r, errno);
    r = iopl(4);
    CONTROLLA(r == -1 && errno == EINVAL, "iopl(4): EINVAL (%d %d)", r, errno);

    if (geteuid() != 0) {
        r = ioperm(0x70, 2, 1);
        CONTROLLA(r == -1 && errno == EPERM, "ioperm da utente: EPERM (%d %d)", r, errno);
        r = iopl(3);
        CONTROLLA(r == -1 && errno == EPERM, "iopl(3) da utente: EPERM (%d %d)", r, errno);
        printf("PT INFO non sono root: niente porte\n");
        return;
    }

    /* a port never opened faults */
    p = fork();
    if (p == 0) { leggi_cmos(); _exit(0); }
    s = stato_di(p);
    CONTROLLA(WIFSIGNALED(s) && WTERMSIG(s) == SIGSEGV, "una porta non aperta: SIGSEGV (0x%x)", s);

    r = ioperm(0x70, 2, 1);
    CONTROLLA(r == 0, "ioperm(0x70, 2, 1) da root (%d errno %d)", r, r ? errno : 0);
    r = leggi_cmos();
    CONTROLLA(r >= 0 && r <= 255, "inb dal CMOS senza chiamate al kernel (0x%x)", r);

    p = fork();
    if (p == 0) { leggi_cmos(); _exit(0); }
    s = stato_di(p);
    CONTROLLA(WIFEXITED(s) && WEXITSTATUS(s) == 0, "il figlio di fork ha le stesse porte (0x%x)", s);

    p = fork();
    if (p == 0) { execl(io, io, "-dopo-exec", (char *)NULL); _exit(99); }
    s = stato_di(p);
    CONTROLLA(WIFEXITED(s) && WEXITSTATUS(s) == 0, "dopo exec le porte restano (0x%x)", s);

    /* closing a part: 0x71 closed, 0x70 still open */
    p = fork();
    if (p == 0) {
        if (ioperm(0x71, 1, 0) != 0) _exit(3);
        outb(0x0A, 0x70);               /* still open */
        inb(0x71);                      /* closed: SIGSEGV */
        _exit(4);
    }
    s = stato_di(p);
    CONTROLLA(WIFSIGNALED(s) && WTERMSIG(s) == SIGSEGV, "chiusa 0x71, 0x70 resta: solo 0x71 fa SIGSEGV (0x%x)", s);

    r = iopl(3);
    CONTROLLA(r == 0, "iopl(3) da root (%d)", r);
    outb(0, 0x80);                      /* the POST port: any write is harmless */
    CONTROLLA(1, "iopl(3): outb sulla porta 0x80");
    r = iopl(0);
    CONTROLLA(r == 0, "iopl(0)");
    p = fork();
    if (p == 0) { leggi_cmos(); _exit(0); }
    s = stato_di(p);
    CONTROLLA(WIFSIGNALED(s) && WTERMSIG(s) == SIGSEGV, "dopo iopl(0) le porte sono chiuse (0x%x)", s);

    /* a user is refused even after root opened them */
    p = fork();
    if (p == 0) {
        if (setuid(1000) != 0) _exit(5);
        _exit(ioperm(0x70, 2, 1) == -1 && errno == EPERM ? 0 : 6);
    }
    s = stato_di(p);
    CONTROLLA(WIFEXITED(s) && WEXITSTATUS(s) == 0, "ioperm dopo setuid(1000): EPERM (0x%x)", s);
}

static void orologio(void)
{
    struct timespec ts;
    struct timeval  tv;
    time_t          t0, t1;
    int             r;

    r = clock_settime(CLOCK_MONOTONIC, &(struct timespec){ 0, 0 });
    CONTROLLA(r == -1 && errno == EINVAL, "clock_settime(CLOCK_MONOTONIC): EINVAL (%d %d)", r, errno);
    tv.tv_sec = time(NULL); tv.tv_usec = 2000000;
    r = settimeofday(&tv, NULL);
    CONTROLLA(r == -1 && errno == EINVAL, "settimeofday con 2000000 us: EINVAL (%d %d)", r, errno);

    if (geteuid() != 0) {
        tv.tv_sec = time(NULL); tv.tv_usec = 0;
        r = settimeofday(&tv, NULL);
        CONTROLLA(r == -1 && errno == EPERM, "settimeofday da utente: EPERM (%d %d)", r, errno);
        return;
    }
    t0 = time(NULL);
    tv.tv_sec = t0 + 3600; tv.tv_usec = 0;
    r = settimeofday(&tv, NULL);
    CONTROLLA(r == 0, "settimeofday un'ora avanti (%d errno %d)", r, r ? errno : 0);
    t1 = time(NULL);
    CONTROLLA(t1 >= t0 + 3599 && t1 <= t0 + 3603, "time() vede l'ora nuova (%ld)", (long)(t1 - t0));
    ts.tv_sec = time(NULL) - 3600; ts.tv_nsec = 0;
    r = clock_settime(CLOCK_REALTIME, &ts);
    CONTROLLA(r == 0, "clock_settime la rimette (%d)", r);
    t1 = time(NULL);
    CONTROLLA(t1 >= t0 - 1 && t1 <= t0 + 3, "di nuovo l'ora di prima (%ld)", (long)(t1 - t0));
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "-dopo-exec") == 0) { leggi_cmos(); return 0; }
    setvbuf(stdout, NULL, _IONBF, 0);
    terminale();
    porte(argv[0]);
    orologio();
    printf(male ? "PT FINE MALE %d\n" : "PT FINE TUTTO\n", male);
    return male ? 1 : 0;
}
