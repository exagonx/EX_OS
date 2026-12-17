/* =============================================================================
 * tools/prove/tcbprova.c - errno, pthread_self and dlopen's __thread per
 * thread, read from the TCB (kernel 0.393, voce 180 J)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * 40 threads at once each keep their own errno across yields and
 * pthread_self equal to what pthread_create gave; 200 detached threads that
 * end at once while new ones start (the TCB's descriptor of a dead thread
 * never handed on); fork from a thread: the child's pthread_self and errno;
 * the main thread's pthread_self made on first ask and kept; dlerror per
 * thread; errno read by the last of 100 live threads. Passes on
 * Linux too. Prints "TC FINE TUTTO" and the ns of an errno read.
 * ============================================================================= */
#define _GNU_SOURCE
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <sched.h>
#include <sys/wait.h>
#include <dlfcn.h>

static int g_male = 0;

static void esito(int ok, const char *cosa, long v)
{
    printf("TC %s %s (%ld)\n", ok ? "ok  " : "MALE", cosa, v);
    fflush(stdout);
    if (!ok) g_male++;
}

#define FILI 40
static pthread_t        g_t[FILI];
static volatile int     g_pronti;
static volatile long    g_storti;

static void *filo(void *a)
{
    long      k = (long)a, giro;
    pthread_t io = pthread_self();

    __atomic_add_fetch(&g_pronti, 1, __ATOMIC_SEQ_CST);
    while (g_pronti < FILI) sched_yield();
    for (giro = 0; giro < 2000; giro++) {
        errno = (int)(1000 + k);
        sched_yield();
        if (errno != (int)(1000 + k)) __atomic_add_fetch(&g_storti, 1, __ATOMIC_SEQ_CST);
        if (!pthread_equal(pthread_self(), io)) __atomic_add_fetch(&g_storti, 1, __ATOMIC_SEQ_CST);
    }
    return (void *)(pthread_self() == g_t[k] ? 1L : 0L);
}

static volatile int g_staccati;
static pthread_t    g_creati[200], g_visti[200];

static void *staccato(void *a)
{
    g_visti[(long)a] = pthread_self();
    errno = 77;
    __atomic_add_fetch(&g_staccati, 1, __ATOMIC_SEQ_CST);
    return 0;
}

static void *forca(void *a)
{
    pthread_t io = pthread_self();
    int       st = -1;
    pid_t     p;

    (void)a;
    errno = 5;
    p = fork();
    if (p == 0) {
        int ok = pthread_equal(pthread_self(), io) && errno == 5;
        errno = 9;
        _exit(ok && errno == 9 ? 0 : 3);
    }
    waitpid(p, &st, 0);
    return (void *)(long)(WIFEXITED(st) && WEXITSTATUS(st) == 0 && errno == 5);
}

/* 6. errno read by the last of 100 live threads: the old tables put it
 * behind 99 others */
static int g_tubo[2];

static void dormi_poco(void)
{
    struct timespec t = { 0, 200000000L };

    nanosleep(&t, NULL);
}

static void *aspetta(void *a)
{
    char c;

    (void)a;
    errno = 1;
    read(g_tubo[0], &c, 1);
    return 0;
}

static void *misura(void *a)
{
    struct timespec x, y;
    volatile int    somma = 0;
    long            k;

    (void)a;
    clock_gettime(CLOCK_MONOTONIC, &x);
    for (k = 0; k < 2000000; k++) somma += errno;
    clock_gettime(CLOCK_MONOTONIC, &y);
    return (void *)(((long)(y.tv_sec - x.tv_sec) * 1000000000L + (y.tv_nsec - x.tv_nsec)) / 2000000);
}

/* 7. dlerror per thread: B's failure does not replace A's message, and a
 * thread with no failure of its own reads NULL */
static volatile int g_fase;

static void *dl_a(void *a)
{
    const char *e;

    (void)a;
    dlopen("/non-esiste-aaa.so", RTLD_NOW);
    g_fase = 1;
    while (g_fase < 2) sched_yield();
    e = dlerror();
    return (void *)(long)(e && strstr(e, "aaa") && !strstr(e, "bbb"));
}

static void *dl_b(void *a)
{
    (void)a;
    while (g_fase < 1) sched_yield();
    dlopen("/non-esiste-bbb.so", RTLD_NOW);
    g_fase = 2;
    return 0;
}

int main(void)
{
    pthread_t        uno, due;
    pthread_attr_t   at;
    void            *r;
    long             k, buoni = 0;
    struct timespec  a, b;
    volatile int     somma = 0;

    setvbuf(stdout, NULL, _IONBF, 0);

    /* 1. the main thread's descriptor: made once, then the same */
    uno = pthread_self(); due = pthread_self();
    esito(pthread_equal(uno, due), "pthread_self del filo principale stabile", 0);

    /* 2. 40 threads, each its errno and its self */
    for (k = 0; k < FILI; k++) pthread_create(&g_t[k], NULL, filo, (void *)k);
    for (k = 0; k < FILI; k++) { pthread_join(g_t[k], &r); buoni += (long)r; }
    esito(g_storti == 0, "40 fili: errno e pthread_self di ognuno, 2000 giri", g_storti);
    esito(buoni == FILI, "40 fili: pthread_self == cio' che pthread_create ha dato", buoni);
    errno = 0;
    esito(pthread_equal(pthread_self(), uno) && errno == 0, "il principale ha ancora il suo", errno);

    /* 3. detached threads ending while new ones start */
    g_storti = 0;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    for (k = 0; k < 200; k++) {
        while (pthread_create(&g_creati[k], &at, staccato, (void *)k) != 0) sched_yield();
        if (k % 8 == 7) while (g_staccati <= k) sched_yield();
    }
    while (g_staccati < 200) sched_yield();
    for (k = 0; k < 200; k++) if (!pthread_equal(g_creati[k], g_visti[k])) g_storti++;
    esito(g_storti == 0, "200 fili staccati: ognuno il suo pthread_self", g_storti);

    /* 4. fork from a thread */
    pthread_create(&due, NULL, forca, NULL);
    pthread_join(due, &r);
    esito(r == (void *)1L, "fork da un filo: pthread_self ed errno nel figlio", (long)r);

    /* 5. how long an errno read takes */
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (k = 0; k < 2000000; k++) somma += errno;
    clock_gettime(CLOCK_MONOTONIC, &b);
    printf("TC errno: %ld ns a lettura\n",
           ((long)(b.tv_sec - a.tv_sec) * 1000000000L + (b.tv_nsec - a.tv_nsec)) / 2000000);

    {
        pthread_t vivi[99], m;
        void     *ns;

        pipe(g_tubo);
        for (k = 0; k < 99; k++) pthread_create(&vivi[k], NULL, aspetta, NULL);
        dormi_poco();
        pthread_create(&m, NULL, misura, NULL);
        pthread_join(m, &ns);
        printf("TC errno con 100 fili vivi: %ld ns a lettura\n", (long)ns);
        for (k = 0; k < 99; k++) write(g_tubo[1], "x", 1);
        for (k = 0; k < 99; k++) pthread_join(vivi[k], NULL);
    }

    {
        pthread_t ta, tb;
        void     *ra;

        dlerror();
        pthread_create(&ta, NULL, dl_a, NULL);
        pthread_create(&tb, NULL, dl_b, NULL);
        pthread_join(ta, &ra);
        pthread_join(tb, NULL);
        esito(ra == (void *)1L, "dlerror per filo: il messaggio di A resta di A", (long)ra);
        esito(dlerror() == NULL, "dlerror: il principale non ha errori suoi", 0);
    }

    printf("TC FINE %s\n", g_male ? "CON ERRORI" : "TUTTO");
    return g_male != 0;
}
