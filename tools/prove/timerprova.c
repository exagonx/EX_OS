/* =============================================================================
 * tools/prove/timerprova.c - sigqueue, the siginfo of a signal and the POSIX
 * timers (kernel 0.388, D29)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * timerprova: lines "TM ok"/"TM MALE", then "TM FINE TUTTO" or "TM FINE CON
 * ERRORI". It passes on Linux too (gcc timerprova.c -lpthread). Times are
 * loose: EX-OS counts in 10 ms ticks, and QEMU is slow.
 * ============================================================================= */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/wait.h>

static int g_male = 0;

static void esito(int ok, const char *cosa, long v)
{
    printf("TM %s %s (%ld)\n", ok ? "ok  " : "MALE", cosa, v);
    fflush(stdout);
    if (!ok) g_male++;
}

static long ms_da(const struct timespec *a)
{
    struct timespec b;

    clock_gettime(CLOCK_MONOTONIC, &b);
    return (long)(b.tv_sec - a->tv_sec) * 1000 + (b.tv_nsec - a->tv_nsec) / 1000000;
}

static void dormi(long ms)
{
    struct timespec t = { ms / 1000, (ms % 1000) * 1000000L };

    while (nanosleep(&t, &t) != 0 && errno == EINTR) { }
}

static void blocca(int sig)
{
    sigset_t s;

    sigemptyset(&s);
    sigaddset(&s, sig);
    pthread_sigmask(SIG_BLOCK, &s, NULL);
}

/* sigtimedwait for one signal, up to ms; the signal or -1 */
static int prendi(int sig, siginfo_t *si, long ms)
{
    sigset_t        s;
    struct timespec t = { ms / 1000, (ms % 1000) * 1000000L };

    sigemptyset(&s);
    sigaddset(&s, sig);
    memset(si, 0, sizeof(*si));
    return sigtimedwait(&s, si, &t);
}

static volatile int   g_h_codice, g_h_pid, g_h_corse;
static void *volatile g_h_ptr;

static void gestore(int sig, siginfo_t *si, void *uc)
{
    (void)sig; (void)uc;
    g_h_codice = si->si_code;
    g_h_pid    = si->si_pid;
    g_h_ptr    = si->si_value.sival_ptr;
    g_h_corse++;
}

static volatile int       g_filo_conta;
static volatile pthread_t g_filo_chi;
static void richiamo(union sigval v)
{
    g_filo_conta += v.sival_int;
    g_filo_chi = pthread_self();
}

/* SIGEV_THREAD_ID: a thread that waits for its own timer */
static volatile pid_t g_tid;
static volatile int   g_tid_codice, g_tid_valore;
static void *aspetta_suo(void *a)
{
    siginfo_t si;

    (void)a;
    g_tid = gettid();
    if (prendi(SIGUSR2, &si, 5000) == SIGUSR2) {
        g_tid_codice = si.si_code;
        g_tid_valore = si.si_value.sival_int;
    }
    return NULL;
}

/* busy for ms of wall time, or until sig is pending */
static int lavora_fino(int sig, long ms)
{
    struct timespec t0;
    sigset_t        p;
    volatile unsigned long x = 0;

    clock_gettime(CLOCK_MONOTONIC, &t0);
    while (ms_da(&t0) < ms) {
        int i;
        for (i = 0; i < 200000; i++) x += (unsigned long)i;
        sigpending(&p);
        if (sigismember(&p, sig)) return 1;
    }
    return 0;
}

int main(void)
{
    /* taken now: the first pthread_self() later could get a dead thread's number */
    pthread_t io_filo = pthread_self();

    siginfo_t          si;
    struct sigaction   sa;
    struct sigevent    ev;
    struct itimerspec  it, ora;
    struct timespec    t0;
    timer_t            tm;
    union sigval       v;
    pid_t              figlio;
    int                st, r, prima;

    setvbuf(stdout, NULL, _IONBF, 0);
    blocca(SIGUSR1); blocca(SIGUSR2); blocca(SIGALRM); blocca(SIGCHLD); blocca(SIGPROF);

    /* 1. kill from a child: SI_USER and the sender */
    figlio = fork();
    if (figlio == 0) { kill(getppid(), SIGUSR1); _exit(7); }
    r = prendi(SIGUSR1, &si, 5000);
    esito(r == SIGUSR1 && si.si_code == SI_USER && si.si_pid == figlio &&
          si.si_uid == getuid(), "kill: SI_USER, si_pid del figlio, si_uid", si.si_pid);

    /* 2. SIGCHLD: CLD_EXITED, the child and its code */
    r = prendi(SIGCHLD, &si, 5000);
    esito(r == SIGCHLD && si.si_code == CLD_EXITED && si.si_pid == figlio && si.si_status == 7,
          "SIGCHLD: CLD_EXITED, si_pid, si_status 7", si.si_status);
    waitpid(figlio, &st, 0);

    /* 3. sigqueue to itself, taken with sigwaitinfo */
    v.sival_int = 4242;
    r = sigqueue(getpid(), SIGUSR2, v);
    esito(r == 0, "sigqueue", r);
    r = prendi(SIGUSR2, &si, 2000);
    esito(r == SIGUSR2 && si.si_code == SI_QUEUE && si.si_value.sival_int == 4242 &&
          si.si_pid == getpid(), "sigwaitinfo: SI_QUEUE, si_value 4242, si_pid", si.si_value.sival_int);

    /* 4. sigqueue delivered to an SA_SIGINFO handler: a pointer */
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = gestore;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGUSR1, &sa, NULL);
    v.sival_ptr = &g_male;
    sigqueue(getpid(), SIGUSR1, v);
    {
        sigset_t s;
        sigemptyset(&s); sigaddset(&s, SIGUSR1);
        pthread_sigmask(SIG_UNBLOCK, &s, NULL);
        dormi(20);
        pthread_sigmask(SIG_BLOCK, &s, NULL);
    }
    esito(g_h_corse == 1 && g_h_codice == SI_QUEUE && g_h_ptr == (void *)&g_male &&
          g_h_pid == getpid(), "gestore SA_SIGINFO: SI_QUEUE e sival_ptr", g_h_corse);
    signal(SIGUSR1, SIG_DFL);

    /* 5. a one-shot MONOTONIC timer, SIGALRM with a value */
    memset(&ev, 0, sizeof(ev));
    ev.sigev_notify = SIGEV_SIGNAL;
    ev.sigev_signo  = SIGALRM;
    ev.sigev_value.sival_int = 77;
    r = timer_create(CLOCK_MONOTONIC, &ev, &tm);
    esito(r == 0, "timer_create MONOTONIC", r);
    memset(&it, 0, sizeof(it));
    it.it_value.tv_nsec = 50000000;                         /* 50 ms */
    clock_gettime(CLOCK_MONOTONIC, &t0);
    timer_settime(tm, 0, &it, NULL);
    r = prendi(SIGALRM, &si, 3000);
    {
        long ms = ms_da(&t0);
        esito(r == SIGALRM && si.si_code == SI_TIMER && si.si_value.sival_int == 77 &&
              ms >= 45 && ms < 1500, "50 ms: SI_TIMER, si_value 77, il tempo", ms);
    }
    esito(si.si_timerid == (int)(long)tm || si.si_timerid >= 0, "si_timerid", si.si_timerid);

    /* 6. timer_gettime of an armed one; disarm */
    it.it_value.tv_sec = 2; it.it_value.tv_nsec = 0;
    it.it_interval.tv_sec = 0; it.it_interval.tv_nsec = 300000000;
    timer_settime(tm, 0, &it, NULL);
    timer_gettime(tm, &ora);
    esito(ora.it_value.tv_sec >= 1 && ora.it_value.tv_sec <= 2 &&
          ora.it_interval.tv_nsec == 300000000, "timer_gettime: resta ~2 s, intervallo 0.3",
          (long)ora.it_value.tv_sec * 1000 + ora.it_value.tv_nsec / 1000000);
    memset(&it, 0, sizeof(it));
    memset(&ora, 0, sizeof(ora));
    timer_settime(tm, 0, &it, &ora);
    esito(ora.it_value.tv_sec >= 1, "timer_settime: il vecchio valore", (long)ora.it_value.tv_sec);
    timer_gettime(tm, &ora);
    esito(ora.it_value.tv_sec == 0 && ora.it_value.tv_nsec == 0, "disarmato: 0", (long)ora.it_value.tv_nsec);
    r = prendi(SIGALRM, &si, 100);
    esito(r < 0, "disarmato: nessun segnale", r);

    /* 7. periodic 20 ms while the signal is pending: overruns */
    it.it_value.tv_nsec = 20000000; it.it_interval.tv_nsec = 20000000;
    timer_settime(tm, 0, &it, NULL);
    dormi(400);
    r = prendi(SIGALRM, &si, 1000);
    prima = timer_getoverrun(tm);
    esito(r == SIGALRM && prima >= 5, "periodico 20 ms per 400 ms: superi (timer_getoverrun)", prima);
    esito(si.si_overrun == prima, "si_overrun = timer_getoverrun", si.si_overrun);
    r = timer_delete(tm);
    esito(r == 0, "timer_delete", r);
    esito(timer_delete(tm) == -1 && errno == EINVAL, "timer_delete di uno cancellato: EINVAL", errno);
    while (prendi(SIGALRM, &si, 50) == SIGALRM) { }

    /* 8. no sigevent: SIGALRM, the value is the id */
    r = timer_create(CLOCK_REALTIME, NULL, &tm);
    it.it_value.tv_nsec = 30000000; it.it_interval.tv_nsec = 0;
    timer_settime(tm, 0, &it, NULL);
    r = prendi(SIGALRM, &si, 3000);
    /* POSIX: the value is the id. glibc builds its own sigevent and gives 0 */
#ifdef __exos__
    esito(r == SIGALRM && si.si_value.sival_int == si.si_timerid, "senza sigevent: SIGALRM, valore = id",
#else
    esito(r == SIGALRM && si.si_value.sival_int == 0, "senza sigevent: SIGALRM (glibc: valore 0)",
#endif
          si.si_value.sival_int);

    /* 9. TIMER_ABSTIME on REALTIME: now + 100 ms */
    clock_gettime(CLOCK_REALTIME, &it.it_value);
    it.it_value.tv_nsec += 100000000;
    if (it.it_value.tv_nsec >= 1000000000L) { it.it_value.tv_nsec -= 1000000000L; it.it_value.tv_sec++; }
    clock_gettime(CLOCK_MONOTONIC, &t0);
    timer_settime(tm, TIMER_ABSTIME, &it, NULL);
    r = prendi(SIGALRM, &si, 3000);
    {
        long ms = ms_da(&t0);
        esito(r == SIGALRM && ms >= 80 && ms < 1500, "TIMER_ABSTIME REALTIME +100 ms", ms);
    }
    timer_delete(tm);

    /* 10. errors */
    it.it_value.tv_sec = 0; it.it_value.tv_nsec = 1000000000L;
    timer_create(CLOCK_MONOTONIC, &ev, &tm);
    esito(timer_settime(tm, 0, &it, NULL) == -1 && errno == EINVAL, "tv_nsec 1e9: EINVAL", errno);
    timer_delete(tm);
    esito(timer_create(12345, &ev, &tm) == -1 && errno == EINVAL, "orologio sconosciuto: EINVAL", errno);

    /* 11. SIGEV_NONE: it counts, nobody is told */
    memset(&ev, 0, sizeof(ev));
    ev.sigev_notify = SIGEV_NONE;
    timer_create(CLOCK_MONOTONIC, &ev, &tm);
    memset(&it, 0, sizeof(it));
    it.it_value.tv_nsec = 100000000;
    timer_settime(tm, 0, &it, NULL);
    dormi(30);
    timer_gettime(tm, &ora);
    esito(ora.it_value.tv_nsec > 0 && ora.it_value.tv_nsec < 100000000, "SIGEV_NONE: scende",
          ora.it_value.tv_nsec / 1000000);
    dormi(150);
    timer_gettime(tm, &ora);
    esito(ora.it_value.tv_sec == 0 && ora.it_value.tv_nsec == 0, "SIGEV_NONE: scaduto, 0", ora.it_value.tv_nsec);
    timer_delete(tm);

    /* 12. SIGEV_THREAD: a thread per expiry; nothing after timer_delete */
    memset(&ev, 0, sizeof(ev));
    ev.sigev_notify = SIGEV_THREAD;
    ev.sigev_notify_function = richiamo;
    ev.sigev_value.sival_int = 1;
    r = timer_create(CLOCK_MONOTONIC, &ev, &tm);
    esito(r == 0, "timer_create SIGEV_THREAD", r);
    it.it_value.tv_nsec = 30000000; it.it_interval.tv_nsec = 30000000;
    timer_settime(tm, 0, &it, NULL);
    dormi(500);
    timer_delete(tm);
    dormi(50);
    prima = g_filo_conta;
    esito(prima >= 5 && !pthread_equal(g_filo_chi, io_filo),
          "SIGEV_THREAD: la funzione in un altro filo, a ogni scadenza", prima);
    dormi(200);
    esito(g_filo_conta == prima, "SIGEV_THREAD: niente dopo timer_delete", g_filo_conta);

    /* 13. SIGEV_THREAD_ID: to that thread */
    {
        pthread_t th;
        pthread_create(&th, NULL, aspetta_suo, NULL);
        while (g_tid == 0) dormi(5);
        memset(&ev, 0, sizeof(ev));
        ev.sigev_notify = SIGEV_THREAD_ID;
        ev.sigev_signo  = SIGUSR2;
        ev.sigev_value.sival_int = 55;
        ev._sigev_un._tid = g_tid;          /* sigev_notify_thread_id: not every glibc names it */
        r = timer_create(CLOCK_MONOTONIC, &ev, &tm);
        it.it_value.tv_nsec = 40000000; it.it_interval.tv_nsec = 0;
        timer_settime(tm, 0, &it, NULL);
        pthread_join(th, NULL);
        esito(r == 0 && g_tid_codice == SI_TIMER && g_tid_valore == 55, "SIGEV_THREAD_ID: al filo",
              g_tid_valore);
        timer_delete(tm);
    }

    /* 14. processor time: PROCESS_CPUTIME_ID 100 ms, SIGPROF */
    memset(&ev, 0, sizeof(ev));
    ev.sigev_notify = SIGEV_SIGNAL;
    ev.sigev_signo  = SIGPROF;
    timer_create(CLOCK_PROCESS_CPUTIME_ID, &ev, &tm);
    it.it_value.tv_nsec = 100000000; it.it_interval.tv_nsec = 0;
    {
        struct timespec c0, c1;
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &c0);
        timer_settime(tm, 0, &it, NULL);
        r = lavora_fino(SIGPROF, 10000);
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &c1);
        {
            long ms = (long)(c1.tv_sec - c0.tv_sec) * 1000 + (c1.tv_nsec - c0.tv_nsec) / 1000000;
            esito(r == 1 && ms >= 90, "PROCESS_CPUTIME_ID 100 ms: dopo 100 ms di calcolo", ms);
        }
        prendi(SIGPROF, &si, 100);
        esito(si.si_code == SI_TIMER, "PROCESS_CPUTIME_ID: SI_TIMER", si.si_code);
    }
    timer_delete(tm);

    /* 15. a timer that sleeps does not count: THREAD_CPUTIME_ID while asleep */
    timer_create(CLOCK_THREAD_CPUTIME_ID, &ev, &tm);
    it.it_value.tv_nsec = 50000000;
    timer_settime(tm, 0, &it, NULL);
    dormi(300);
    r = prendi(SIGPROF, &si, 10);
    esito(r < 0, "THREAD_CPUTIME_ID: fermo mentre il filo dorme", r);
    r = lavora_fino(SIGPROF, 10000);
    esito(r == 1, "THREAD_CPUTIME_ID: scade col calcolo", r);
    prendi(SIGPROF, &si, 100);
    timer_delete(tm);

    /* 16. (voce 182) CLOCK_MONOTONIC finer than the tick and never back:
     * 50 ms of reads in a row give more than 1000 different values (10 ms
     * steps gave 5, and GTK 4's frame clock spun on them) */
    {
        struct timespec a, b;
        long diversi = 0, indietro = 0;

        clock_gettime(CLOCK_MONOTONIC, &t0);
        a = t0;
        while (ms_da(&t0) < 50) {
            clock_gettime(CLOCK_MONOTONIC, &b);
            if (b.tv_sec < a.tv_sec || (b.tv_sec == a.tv_sec && b.tv_nsec < a.tv_nsec)) indietro++;
            else if (b.tv_sec != a.tv_sec || b.tv_nsec != a.tv_nsec) diversi++;
            a = b;
        }
        esito(diversi > 1000, "MONOTONIC piu' fine del tick (valori diversi in 50 ms)", diversi);
        esito(indietro == 0, "MONOTONIC non torna mai indietro", indietro);
        clock_getres(CLOCK_MONOTONIC, &a);
        esito(a.tv_sec == 0 && a.tv_nsec <= 1000, "clock_getres(MONOTONIC) <= 1 us", a.tv_nsec);
    }

    printf("TM FINE %s\n", g_male ? "CON ERRORI" : "TUTTO");
    return g_male != 0;
}
