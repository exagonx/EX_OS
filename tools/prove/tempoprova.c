/* =============================================================================
 * tools/prove/tempoprova.c - the fine timer (voce 179 J, listabug K8)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *   tempoprova            every wait: never early, late less than 2 ms (median)
 *   tempoprova battito    the same without the APIC: late less than 12 ms
 *
 * The same program passes on Linux. "TP OK name", "TP NO name", "TP FINE n".
 * ============================================================================= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <poll.h>
#include <pthread.h>
#include <sys/time.h>
#include <sys/wait.h>

static int  sbagli;
static long tetto = 2000;           /* us of lateness allowed, on the median */

static long long ora(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

static void esito(int bene, const char *nome)
{
    printf("TP %s %s\n", bene ? "OK" : "NO", nome);
    if (!bene) sbagli++;
}

static int cresce(const void *a, const void *b)
{
    long x = *(const long *)a, y = *(const long *)b;

    return x < y ? -1 : x > y;
}

/* n measures of something that must last `chiesti` us */
static void giudica(const char *nome, long *v, int n, long chiesti)
{
    char r[160];

    qsort(v, n, sizeof(*v), cresce);
    snprintf(r, sizeof(r), "%s: chiesti %ld us, min %ld, mediana %ld, max %ld",
             nome, chiesti, v[0], v[n / 2], v[n - 1]);
    esito(v[0] >= chiesti && v[n / 2] < chiesti + tetto, r);
}

static volatile sig_atomic_t arrivati;
static void preso(int s) { (void)s; arrivati++; }

int main(int argc, char **argv)
{
    long             v[200];
    int              i, st;
    long long        t0, t1;
    struct timespec  ts, resta;
    struct sigaction sa;
    struct sigevent  se;
    struct itimerspec it;
    struct itimerval tv;
    sigset_t         ss;
    timer_t          tm;
    pthread_mutex_t  mu = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t   co = PTHREAD_COND_INITIALIZER;
    pid_t            p, figli[40];

    if (argc > 1) tetto = 12000;
    setvbuf(stdout, NULL, _IOLBF, 0);

    for (i = 0; i < 200; i++) { t0 = ora(); usleep(1000); v[i] = ora() - t0; }
    giudica("usleep", v, 200, 1000);
    for (i = 0; i < 200; i++) { ts.tv_sec = 0; ts.tv_nsec = 300000; t0 = ora(); nanosleep(&ts, NULL); v[i] = ora() - t0; }
    giudica("nanosleep", v, 200, 300);
    for (i = 0; i < 30; i++) { ts.tv_nsec = 23456000; t0 = ora(); nanosleep(&ts, NULL); v[i] = ora() - t0; }
    giudica("nanosleep oltre il battito", v, 30, 23456);
    for (i = 0; i < 50; i++) { t0 = ora(); poll(NULL, 0, 5); v[i] = ora() - t0; }
    giudica("poll", v, 50, 5000);
    pthread_mutex_lock(&mu);
    for (i = 0; i < 50; i++) {
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += 4000000;
        if (ts.tv_nsec >= 1000000000L) { ts.tv_nsec -= 1000000000L; ts.tv_sec++; }
        t0 = ora();
        while (pthread_cond_timedwait(&co, &mu, &ts) == 0) ;
        v[i] = ora() - t0 + 1000;           /* REALTIME and MONOTONIC: 1 ms of slack */
    }
    pthread_mutex_unlock(&mu);
    giudica("pthread_cond_timedwait (+1 ms)", v, 50, 4000);

    /* an instant, a hundred times: the delays must not add up */
    t0 = ora();
    clock_gettime(CLOCK_MONOTONIC, &ts);
    for (i = 0; i < 100; i++) {
        ts.tv_nsec += 2000000;
        if (ts.tv_nsec >= 1000000000L) { ts.tv_nsec -= 1000000000L; ts.tv_sec++; }
        if (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) != 0) break;
    }
    v[0] = ora() - t0;
    esito(i == 100 && v[0] >= 200000 && v[0] < 200000 + tetto + 3000, "100 istanti ogni 2 ms: 200 ms, senza deriva");

    /* the POSIX timers */
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = preso;
    sigaction(SIGUSR1, &sa, NULL);
    sigaction(SIGALRM, &sa, NULL);
    memset(&se, 0, sizeof(se));
    se.sigev_notify = SIGEV_SIGNAL;
    se.sigev_signo  = SIGUSR1;
    if (timer_create(CLOCK_MONOTONIC, &se, &tm) != 0) { esito(0, "timer_create"); return 1; }
    memset(&it, 0, sizeof(it));
    for (i = 0; i < 10; i++) {
        arrivati = 0;
        it.it_value.tv_nsec = 50000000;
        t0 = ora();
        timer_settime(tm, 0, &it, NULL);
        while (!arrivati) pause();
        v[i] = ora() - t0;
    }
    giudica("timer_settime", v, 10, 50000);

    arrivati = 0;
    it.it_value.tv_nsec = it.it_interval.tv_nsec = 20000000;
    t0 = ora();
    timer_settime(tm, 0, &it, NULL);
    while (arrivati < 25) pause();
    v[0] = ora() - t0;
    esito(v[0] >= 500000 && v[0] < 500000 + tetto + 3000, "timer periodico: 25 giri di 20 ms, 500 ms");
    timer_gettime(tm, &it);
    esito(it.it_interval.tv_nsec == 20000000 && it.it_value.tv_nsec > 0 && it.it_value.tv_nsec <= 20000000,
          "timer_gettime: l'intervallo e quel che manca");

    /* ! ONE MICROSECOND, FOR EVER: the machine must go on, and count */
    sigemptyset(&ss);
    sigaddset(&ss, SIGUSR1);
    sigprocmask(SIG_BLOCK, &ss, NULL);
    it.it_value.tv_nsec = it.it_interval.tv_nsec = 1000;
    timer_settime(tm, 0, &it, NULL);
    t0 = ora();
    usleep(100000);
    t1 = ora() - t0;
    {
        siginfo_t        info;
        struct timespec  subito = { 0, 0 };

        while (sigtimedwait(&ss, &info, &subito) == SIGUSR1 && timer_getoverrun(tm) < 1000) ;
    }
    st = timer_getoverrun(tm);
    esito(t1 >= 100000 && t1 < 100000 + tetto + 20000 && st >= 1000, "timer di 1 us: la macchina va avanti, i giri si contano");
    timer_delete(tm);
    while (1) {
        struct timespec subito = { 0, 0 };
        if (sigtimedwait(&ss, NULL, &subito) != SIGUSR1) break;
    }

    for (i = 0; i < 20; i++) {
        ts.tv_sec = 0; ts.tv_nsec = 15000000;
        t0 = ora();
        if (sigtimedwait(&ss, NULL, &ts) != -1 || errno != EAGAIN) break;
        v[i] = ora() - t0;
    }
    if (i == 20) giudica("sigtimedwait", v, 20, 15000); else esito(0, "sigtimedwait: EAGAIN");

    memset(&tv, 0, sizeof(tv));
    for (i = 0; i < 20; i++) {
        arrivati = 0;
        tv.it_value.tv_usec = 7000;
        t0 = ora();
        setitimer(ITIMER_REAL, &tv, NULL);
        while (!arrivati) pause();
        v[i] = ora() - t0;
    }
    giudica("setitimer", v, 20, 7000);

    /* a signal cuts it short, and says what was left */
    tv.it_value.tv_usec = 30000;
    setitimer(ITIMER_REAL, &tv, NULL);
    ts.tv_sec = 5; ts.tv_nsec = 0;
    st = nanosleep(&ts, &resta);
    t1 = (long long)resta.tv_sec * 1000000LL + resta.tv_nsec / 1000;
    esito(st == -1 && errno == EINTR && t1 <= 4970000 + 100 && t1 > 4970000 - tetto - 5000, "nanosleep interrotta: EINTR e il resto");

    p = fork();
    if (p == 0) { sleep(1000); _exit(0); }
    usleep(50000);
    t0 = ora();
    kill(p, SIGKILL);
    waitpid(p, &st, 0);
    t1 = ora() - t0;
    esito(t1 < 40000, "SIGKILL a chi dorme: subito");

    /* many at once, each its own length */
    t0 = ora();
    for (i = 0; i < 40; i++) {
        figli[i] = fork();
        if (figli[i] == 0) {
            int k, male = 0;

            for (k = 0; k < 50; k++) {
                long long a = ora();

                usleep(500 + i * 137);
                if (ora() - a < 500 + i * 137) male = 1;
            }
            _exit(male);
        }
    }
    for (i = 0, st = 0; i < 40; i++) { int s = 1; waitpid(figli[i], &s, 0); if (s) st++; }
    t1 = ora() - t0;
    esito(st == 0 && t1 < 293000 + 50 * tetto + 1000000, "40 processi, 2000 dormite: nessuna in anticipo, nessuno perso");

    printf("TP FINE %d\n", sbagli);
    return sbagli ? 1 : 0;
}
