/* tools/prove/sessioniprova.c [sh]: process groups, sessions, controlling
 * terminal (listabug L11). "SP OK <what>", "SP NO <what>", "SP FINE <errors>".
 * Passes on Linux too; with "sh" it also drives EX-OS's shell on a pty. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <termios.h>
#include <pty.h>
#include <utmp.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <sys/stat.h>

static int errori;
static void esito(int buono, const char *cosa)
{
    int e = errno;
    if (buono) printf("SP OK %s\n", cosa);
    else { printf("SP NO %s: errno %d\n", cosa, e); errori++; }
    fflush(stdout);
    errno = 0;
}
static volatile int visti[32];
static void preso(int s) { visti[s]++; }
static void ms(int n) { usleep(n * 1000); }
static int finito(int pid, int *st)     /* within 3 s, without reaping others */
{
    int i;
    for (i = 0; i < 150; i++) { if (waitpid(pid, st, WNOHANG) == pid) return 1; ms(20); }
    return 0;
}
static int dorme(int gruppo)            /* a child that sleeps, in that group */
{
    int p = fork();
    if (p == 0) { if (gruppo >= 0) setpgid(0, gruppo); sleep(30); _exit(0); }
    if (gruppo >= 0) setpgid(p, gruppo ? gruppo : p);
    return p;
}
static int morto_di(int pid, int sig) { int st; return finito(pid, &st) && WIFSIGNALED(st) && WTERMSIG(st) == sig; }
/* what comes out of the master within t ms, into b */
static int legge(int m, char *b, int max, int t, const char *finche)
{
    int n = 0, r;
    fcntl(m, F_SETFL, O_NONBLOCK);
    for (; t > 0 && n < max - 1; t -= 20) {
        while (n < max - 1 && (r = read(m, b + n, max - 1 - n)) > 0) n += r;
        b[n] = 0;
        if (finche && strstr(b, finche)) break;
        ms(20);
    }
    b[n] = 0;
    return n;
}
static int campo(int pid, int quale)    /* field of /proc/PID/stat, from 3 on */
{
    char p[64], b[512], *s;
    int  f, n, k;
    snprintf(p, sizeof p, "/proc/%d/stat", pid);
    f = open(p, O_RDONLY);
    n = f < 0 ? 0 : read(f, b, sizeof b - 1);
    if (f >= 0) close(f);
    b[n > 0 ? n : 0] = 0;
    s = strrchr(b, ')');
    if (!s) return -99;
    for (s += 2, k = 3; k < quale; k++) { s = strchr(s, ' '); if (!s) return -99; s++; }
    return atoi(s);
}

/* the leader of a session on a pty: tells the parent through a pipe */
static void capo_sessione(int w)
{
    int a, b, st, r;
    signal(SIGINT, SIG_IGN); signal(SIGQUIT, SIG_IGN);
    dprintf(w, "%c", getsid(0) == getpid() && tcgetsid(0) == getpid() ? 'S' : 's');
    dprintf(w, "%c", tcgetpgrp(0) == getpgrp() ? 'G' : 'g');
    r = open("/dev/tty", O_RDWR);
    dprintf(w, "%c", r >= 0 && write(r, "TTY!", 4) == 4 ? 'T' : 't');
    close(r);
    dprintf(w, "%c", campo(getpid(), 8) == getpgrp() && campo(getpid(), 7) != 0 ? 'P' : 'p');
    errno = 0;
    dprintf(w, "%c", tcsetpgrp(0, 999999) == -1 && errno == ESRCH ? 'E' : 'e');
    /* a job of two programs in the foreground */
    signal(SIGTTOU, SIG_IGN);
    a = fork(); if (a == 0) { setpgid(0, 0); signal(SIGINT, SIG_DFL); sleep(30); _exit(0); }
    setpgid(a, a);
    b = fork(); if (b == 0) { setpgid(0, a); signal(SIGINT, SIG_DFL); sleep(30); _exit(0); }
    setpgid(b, a);
    dprintf(w, "%c", tcsetpgrp(0, a) == 0 && tcgetpgrp(0) == a ? 'F' : 'f');
    ms(100);
    dprintf(w, "%c", '1');                              /* now: Ctrl+C */
    dprintf(w, "%c", morto_di(a, SIGINT) && morto_di(b, SIGINT) ? 'C' : 'c');
    /* the same with Ctrl+\ */
    a = fork(); if (a == 0) { setpgid(0, 0); signal(SIGQUIT, SIG_DFL); sleep(30); _exit(0); }
    setpgid(a, a); tcsetpgrp(0, a); ms(100);
    dprintf(w, "%c", '2');
    dprintf(w, "%c", morto_di(a, SIGQUIT) ? 'Q' : 'q');
    tcsetpgrp(0, getpgrp());
    signal(SIGWINCH, preso); signal(SIGHUP, preso);
    dprintf(w, "%c", '3');                              /* now: a new size */
    for (r = 0; r < 100 && !visti[SIGWINCH]; r++) ms(20);
    dprintf(w, "%c", visti[SIGWINCH] ? 'W' : 'w');
    dprintf(w, "%c", '4');                              /* now: the master closes */
    for (r = 0; r < 100 && !visti[SIGHUP]; r++) ms(20);
    dprintf(w, "%c", visti[SIGHUP] ? 'H' : 'h');
    (void)st;
    _exit(0);
}

static char aspetta(int r, char c) { char x = 0; while (read(r, &x, 1) == 1 && x != c) ; return x; }

int main(int c, char **v)
{
    int  p, q, r, st, m, s, pp[2], io = getpid();
    char b[4096], nome[64], x;

    if (c > 2 && !strcmp(v[1], "dormi")) {              /* used by the shell part */
        FILE *f = fopen(v[2], "a");
        fprintf(f, "%d\n", io); fclose(f);
        sleep(40);
        f = fopen(v[2], "a"); fprintf(f, "SVEGLIO\n"); fclose(f);
        return 0;
    }
    if (c > 2 && !strcmp(v[1], "legge")) {              /* one line of the keyboard, in a file */
        FILE *f = fopen(v[2], "w");

        fprintf(f, "PRONTO\n"); fflush(f);
        if (fgets(b, sizeof b, stdin)) fprintf(f, "LETTO %s", b); else fprintf(f, "NIENTE\n");
        fclose(f);
        return 0;
    }
    if (c > 1 && !strcmp(v[1], "niente")) { sleep(2); return 0; }

    esito(getpgid(999999) == -1 && errno == ESRCH, "getpgid di nessuno: ESRCH");
    esito(getsid(999999) == -1 && errno == ESRCH, "getsid di nessuno: ESRCH");
    esito(setpgid(0, -1) == -1 && errno == EINVAL, "setpgid a -1: EINVAL");
    esito(getpgid(0) == getpgrp() && getpgid(io) == getpgrp() && getsid(0) == getsid(io), "0 sono io");

    p = dorme(-1);
    esito(getpgid(p) == getpgrp() && getsid(p) == getsid(0), "il figlio eredita gruppo e sessione");
    esito(setpgid(p, 999999) == -1 && errno == EPERM, "un gruppo che non c'e': EPERM");
    esito(setpgid(p, p) == 0 && getpgid(p) == p, "il padre lo mette in un gruppo suo");
    q = dorme(p);
    esito(getpgid(q) == p, "un secondo entra nel gruppo");
    r = dorme(-1);
    esito(campo(q, 5) == p && campo(q, 6) == getsid(0), "/proc/PID/stat dice gruppo e sessione");
    esito(waitpid(-p, &st, WNOHANG) == 0, "waitpid(-gruppo): vivi");
    esito(kill(-p, 0) == 0 && kill(-p, SIGTERM) == 0, "kill(-gruppo)");
    esito(waitpid(-p, &st, 0) > 0 && WTERMSIG(st) == SIGTERM && waitpid(-p, &st, 0) > 0 && WTERMSIG(st) == SIGTERM, "sono morti tutti e due");
    esito(waitpid(-p, &st, 0) == -1 && errno == ECHILD, "e nessun altro in quel gruppo: ECHILD");
    esito(waitpid(r, &st, WNOHANG) == 0, "chi non c'era e' vivo");
    esito(killpg(p, SIGTERM) == -1 && errno == ESRCH, "killpg di un gruppo finito: ESRCH");
    kill(r, SIGKILL); waitpid(r, &st, 0);

    /* setsid */
    p = fork();
    if (p == 0) {
        int e = 0;
        if (setsid() != getpid() || getsid(0) != getpid() || getpgrp() != getpid()) e |= 1;
        errno = 0; if (setsid() != -1 || errno != EPERM) e |= 2;
        errno = 0; if (setpgid(0, 0) != -1 || errno != EPERM) e |= 4;
        errno = 0; if (open("/dev/tty", O_RDWR) != -1 || errno != ENXIO) e |= 8;
        _exit(e);
    }
    waitpid(p, &st, 0); st = WEXITSTATUS(st);
    esito(!(st & 1), "setsid: sessione e gruppo nuovi");
    esito(!(st & 2), "un secondo setsid: EPERM");
    esito(!(st & 4), "setpgid di chi guida una sessione: EPERM");
    esito(!(st & 8), "/dev/tty senza terminale: ENXIO");

    /* kill(0): a group of its own, or it would take us too */
    p = fork();
    if (p == 0) {
        setpgid(0, 0);
        signal(SIGUSR1, preso);
        q = fork();
        if (q == 0) { for (r = 0; r < 100 && !visti[SIGUSR1]; r++) ms(20); _exit(visti[SIGUSR1] ? 7 : 1); }
        ms(200);
        kill(0, SIGUSR1);
        while (waitpid(q, &st, 0) < 0 && errno == EINTR) ;
        _exit(WEXITSTATUS(st) == 7 && visti[SIGUSR1] ? 7 : 1);
    }
    waitpid(p, &st, 0);
    esito(WEXITSTATUS(st) == 7, "kill(0): tutto il gruppo, e chi lo manda");

    /* after exec the parent may not move it */
    p = fork();
    if (p == 0) { execl(v[0], v[0], "niente", (char *)0); _exit(1); }
    ms(700);
    esito(setpgid(p, p) == -1 && errno == EACCES, "setpgid dopo l'exec del figlio: EACCES");
    kill(p, SIGKILL); waitpid(p, &st, 0);

    /* a session on a pty */
    if (openpty(&m, &s, nome, 0, 0) != 0 || pipe(pp) != 0) { esito(0, "openpty"); return 1; }
    p = fork();
    if (p == 0) { close(m); close(pp[0]); if (login_tty(s) != 0) _exit(9); capo_sessione(pp[1]); }
    close(s); close(pp[1]);
    read(pp[0], &x, 1); esito(x == 'S', "login_tty: la sessione e' del figlio, tcgetsid");
    read(pp[0], &x, 1); esito(x == 'G', "tcgetpgrp: il suo gruppo");
    read(pp[0], &x, 1); esito(x == 'T' && legge(m, b, sizeof b, 1000, "TTY!") && strstr(b, "TTY!"), "/dev/tty e' il pty");
    read(pp[0], &x, 1); esito(x == 'P', "/proc/PID/stat: tty_nr e tpgid");
    read(pp[0], &x, 1); esito(x == 'E', "tcsetpgrp di un gruppo che non c'e': ESRCH");
    read(pp[0], &x, 1); esito(x == 'F', "tcsetpgrp");
    aspetta(pp[0], '1'); (void)!write(m, "\003", 1);
    read(pp[0], &x, 1); esito(x == 'C', "Ctrl+C: SIGINT a tutto il gruppo in primo piano, non alla shell");
    aspetta(pp[0], '2'); (void)!write(m, "\034", 1);
    read(pp[0], &x, 1); esito(x == 'Q', "Ctrl+\\: SIGQUIT");
    {
        struct winsize w = { 40, 100, 0, 0 };
        aspetta(pp[0], '3'); ioctl(m, TIOCSWINSZ, &w);
        read(pp[0], &x, 1); esito(x == 'W', "la misura cambia: SIGWINCH");
    }
    aspetta(pp[0], '4'); close(m);
    read(pp[0], &x, 1); esito(x == 'H', "il master si chiude: SIGHUP");
    close(pp[0]); waitpid(p, &st, 0);
    esito(st == 0, "chi guida la sessione e' arrivato in fondo");

    /* O_NOCTTY, and the terminal taken by open() */
    openpty(&m, &s, nome, 0, 0);
    p = fork();
    if (p == 0) {
        int e = 0;
        close(m); close(s); setsid();
        signal(SIGHUP, SIG_IGN);                    /* TIOCNOTTY sends it to the leader */
        r = open(nome, O_RDWR | O_NOCTTY);
        if (r < 0 || open("/dev/tty", O_RDWR) != -1) e |= 1;
        close(r);
        r = open(nome, O_RDWR);
        if (r < 0 || (q = open("/dev/tty", O_RDWR)) < 0 || tcgetsid(r) != getpid()) e |= 2;
        if (ioctl(r, TIOCNOTTY) != 0) e |= 4;
        if (open("/dev/tty", O_RDWR) != -1) e |= 4;
        _exit(e);
    }
    waitpid(p, &st, 0);
    st = WIFSIGNALED(st) ? 7 : WEXITSTATUS(st);
    esito(!(st & 1), "O_NOCTTY: non diventa il suo terminale");
    esito(!(st & 2), "senza, si'");
    esito(!(st & 4), "TIOCNOTTY lo lascia");
    close(m); close(s);

    /* the leader ends: SIGHUP to the foreground */
    openpty(&m, &s, nome, 0, 0); (void)!pipe(pp);
    p = fork();
    if (p == 0) {
        login_tty(s); signal(SIGTTOU, SIG_IGN);
        q = fork();
        if (q == 0) { signal(SIGHUP, SIG_DFL); setpgid(0, 0); (void)!write(pp[1], "x", 1); sleep(30); (void)!write(pp[1], "V", 1); _exit(0); }
        setpgid(q, q); tcsetpgrp(0, q); ms(200); _exit(0);
    }
    close(pp[1]); close(s);
    waitpid(p, &st, 0);
    read(pp[0], &x, 1);
    esito(x == 'x' && read(pp[0], &x, 1) == 0, "chi guida finisce: SIGHUP al primo piano");
    close(m); close(pp[0]);

    if (c > 1 && !strcmp(v[1], "sh")) {
        FILE *f;
        int   n = 0, vivi = 0, k;

        /* EX-OS's shell: a script of two commands, and a pipeline */
        unlink("/tmp/sp.pid");
        f = fopen("/tmp/sp.sh", "w");
        fprintf(f, "%s dormi /tmp/sp.pid\n%s dormi /tmp/sp.pid\n", v[0], v[0]);
        fclose(f);
        p = forkpty(&m, nome, 0, 0);
        if (p == 0) { setenv("EXOS_AVVIO", "1", 1); execl("/bin/sh", "/bin/sh", (char *)0); _exit(127); }
        legge(m, b, sizeof b, 6000, ":/");
        (void)!write(m, "sh /tmp/sp.sh\n", 14);
        for (k = 0; k < 200 && access("/tmp/sp.pid", R_OK) != 0; k++) ms(20);
        ms(300);
        (void)!write(m, "\003", 1);
        ms(1500);
        f = fopen("/tmp/sp.pid", "r");
        while (f && fgets(b, sizeof b, f)) { n++; if (kill(atoi(b), 0) == 0) vivi++; }
        if (f) fclose(f);
        esito(n == 1 && vivi == 0, "sh: Ctrl+C ferma lo script intero, non solo il comando");
        unlink("/tmp/sp.pid");
        snprintf(b, sizeof b, "%s dormi /tmp/sp.pid | %s dormi /tmp/sp.pid\n", v[0], v[0]);
        (void)!write(m, b, strlen(b));
        ms(2000);
        f = fopen("/tmp/sp.pid", "r"); n = vivi = 0; k = -1;
        while (f && fgets(b, sizeof b, f)) { n++; if (k == -1) k = getpgid(atoi(b)); else if (k != getpgid(atoi(b))) k = -2; }
        if (f) fclose(f);
        esito(n == 2 && k > 0, "sh: una pipeline, un gruppo");
        (void)!write(m, "\003", 1);
        ms(1500);
        f = fopen("/tmp/sp.pid", "r"); n = 0;
        while (f && fgets(b, sizeof b, f)) { n++; if (kill(atoi(b), 0) == 0) vivi++; }
        if (f) fclose(f);
        esito(n == 2 && vivi == 0, "sh: Ctrl+C la ferma tutta");
        legge(m, b, sizeof b, 300, 0);
        (void)!write(m, "echo EC''CO\n", 12);
        legge(m, b, sizeof b, 4000, "ECCO");
        esito(waitpid(p, &st, WNOHANG) == 0 && strstr(b, "ECCO") != NULL, "sh: e la shell e' viva");
        close(m);
        esito(finito(p, &st), "sh: chiuso il terminale se ne va");
    }
    printf("SP FINE %d\n", errori);
    return errori != 0;
}
