/* =============================================================================
 * tools/prove/forkfiliprova.c - fork with other threads busy, detached
 * threads that end at once, the environment from several threads
 * (voce 180 C, D, E)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * forkfiliprova: lines "FF ok"/"FF MALE", then "FF FINE TUTTO" or
 * "FF FINE CON ERRORI". It passes on Linux too (the reference).
 * ============================================================================= */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/wait.h>

static int g_male = 0;

static void esito(int ok, const char *cosa)
{
    printf("FF %s %s\n", ok ? "ok  " : "MALE", cosa);
    fflush(stdout);
    if (!ok) g_male++;
}

/* the child's exit code, or -1 if it is still there after `ms` (killed) */
static int aspetta_figlio(pid_t p, int ms)
{
    int st, t;

    for (t = 0; t < ms; t += 10) {
        pid_t r = waitpid(p, &st, WNOHANG);
        if (r == p) return WIFEXITED(st) ? WEXITSTATUS(st) : 200;
        if (r < 0) return -2;
        usleep(10000);
    }
    kill(p, SIGKILL);
    waitpid(p, &st, 0);
    return -1;
}

/* --- C: a thread holds a stream at the fork ------------------------------- */
static FILE           *g_tenuto;
static volatile int    g_preso, g_lascia;

static void *tiene(void *a)
{
    (void)a;
    flockfile(g_tenuto);
    g_preso = 1;
    while (!g_lascia) usleep(5000);
    funlockfile(g_tenuto);
    return NULL;
}

static int fork_con_tenuto(FILE *f, const char *nome)
{
    pthread_t t;
    pid_t     p;
    int       r;

    g_tenuto = f; g_preso = 0; g_lascia = 0;
    pthread_create(&t, NULL, tiene, NULL);
    while (!g_preso) usleep(1000);
    p = fork();
    if (p == 0) {
        /* the child: the holder does not exist here */
        fprintf(f, "FF figlio scrive su %s\n", nome);
        fflush(f);
        _exit(7);
    }
    r = aspetta_figlio(p, 5000);
    g_lascia = 1;
    pthread_join(t, NULL);
    return r;
}

/* --- C: fork while other threads print, malloc, setenv --------------------- */
static volatile int g_basta;

static void *chiacchiera(void *a)
{
    FILE *f = (FILE *)a;
    while (!g_basta) { fprintf(f, "x"); if (rand() % 64 == 0) fflush(f); }
    return NULL;
}

static void *alloca_libera(void *a)
{
    (void)a;
    while (!g_basta) { void *p = malloc(100 + rand() % 5000); free(p); }
    return NULL;
}

static void *ambiente(void *a)
{
    char n[32], v[32];
    int  i = 0, k = (int)(long)a;

    while (!g_basta) {
        snprintf(n, sizeof n, "FF_V%d_%d", k, i % 50);
        snprintf(v, sizeof v, "%d", i);
        setenv(n, v, 1);
        if (i % 3 == 0) unsetenv(n);
        i++;
    }
    return NULL;
}

/* --- D: detached threads end at once, joinable ones must keep their tid --- */
static volatile int g_fine_d;

static void *subito(void *a) { (void)a; return NULL; }

static void *staccati(void *a)
{
    pthread_attr_t at;
    (void)a;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    while (!g_fine_d) {
        pthread_t t;
        if (pthread_create(&t, &at, subito, NULL) != 0) usleep(1000);
    }
    return NULL;
}

static void *attende(void *a)
{
    volatile int *via = (volatile int *)a;
    while (!*via) usleep(1000);
    return (void *)42;
}

/* --- E: readers of a fixed name while writers change others -------------- */
static volatile int g_letti_male;

static void *lettore(void *a)
{
    (void)a;
    while (!g_basta) {
        const char *v = getenv("FF_FISSO");
        if (v == NULL || strcmp(v, "valore-fisso") != 0) g_letti_male++;
    }
    return NULL;
}

int main(void)
{
    pthread_t t[8];
    int       i, r, male;
    char      b[128];

    setvbuf(stdout, NULL, _IOLBF, 0);

    /* C */
    r = fork_con_tenuto(stdout, "stdout");
    snprintf(b, sizeof b, "fork con stdout tenuto da un altro filo: il figlio scrive (codice %d)", r);
    esito(r == 7, b);
    {
        FILE *f = fopen("/dev/null", "w");
        r = f ? fork_con_tenuto(f, "un file") : -3;
        snprintf(b, sizeof b, "fork con un FILE tenuto da un altro filo (codice %d)", r);
        esito(r == 7, b);
        if (f) fclose(f);
    }
    {
        FILE *f = fopen("/dev/null", "w");
        int   ok = 0, giri = 40;

        g_basta = 0;
        pthread_create(&t[0], NULL, chiacchiera, f);
        pthread_create(&t[1], NULL, chiacchiera, stderr);
        pthread_create(&t[2], NULL, alloca_libera, NULL);
        pthread_create(&t[3], NULL, ambiente, (void *)1L);
        for (i = 0; i < giri; i++) {
            pid_t p;
            usleep(3000);
            p = fork();
            if (p == 0) {
                char *m = malloc(1000);
                fprintf(f, "figlio");
                fflush(f);
#ifdef __exos__
                /* EX-OS takes the environment's lock at the fork; glibc does
                 * not, and its child may wait for ever here (POSIX allows
                 * only async-signal-safe calls after a threaded fork) */
                setenv("FF_FIGLIO", "si", 1);
                _exit(m && strcmp(getenv("FF_FIGLIO"), "si") == 0 ? 0 : 1);
#else
                _exit(m ? 0 : 1);
#endif
            }
            if (p > 0 && aspetta_figlio(p, 5000) == 0) ok++;
        }
        g_basta = 1;
        for (i = 0; i < 4; i++) pthread_join(t[i], NULL);
        fclose(f);
        fprintf(stderr, "\n");
        snprintf(b, sizeof b, "fork con fili che scrivono, allocano, cambiano l'ambiente: %d su %d", ok, giri);
        esito(ok == giri, b);
    }

    /* D */
    {
        pthread_t     cr;
        int           giri = 0, morti = 0, join_male = 0, crea_male = 0;
        volatile int  via;

        g_fine_d = 0;
        pthread_create(&cr, NULL, staccati, NULL);
        for (giri = 0; giri < 300; giri++) {
            pthread_t j;
            void     *ris = NULL;

            via = 0;
            r = pthread_create(&j, NULL, attende, (void *)&via);
            if (r != 0) {
                if (crea_male++ < 3) {
                    snprintf(b, sizeof b, "  giro %d: pthread_create %d (%s)", giri, r, strerror(r));
                    esito(1, b);
                }
                continue;
            }
            usleep(500);
            if (pthread_kill(j, 0) != 0) morti++;
            via = 1;
            r = pthread_join(j, &ris);
            if (r != 0 || ris != (void *)42) {
                if (join_male++ < 3) {
                    snprintf(b, sizeof b, "  giro %d: pthread_join %d (%s), risultato %p", giri, r, strerror(r), ris);
                    esito(1, b);
                }
            }
        }
        g_fine_d = 1;
        pthread_join(cr, NULL);
        snprintf(b, sizeof b, "fili staccati che finiscono subito, su 300: %d create fallite, %d vivi dati per morti, %d join sbagliati", crea_male, morti, join_male);
        esito(crea_male == 0 && morti == 0 && join_male == 0, b);
    }

    /* E */
    {
        const char *tenuto;

        setenv("FF_FISSO", "valore-fisso", 1);
        tenuto = getenv("FF_FISSO");
        g_basta = 0; g_letti_male = 0;
        for (i = 0; i < 3; i++) pthread_create(&t[i], NULL, ambiente, (void *)(long)(i + 10));
        for (i = 3; i < 5; i++) pthread_create(&t[i], NULL, lettore, NULL);
        usleep(800000);
        g_basta = 1;
        for (i = 0; i < 5; i++) pthread_join(t[i], NULL);
        male = g_letti_male;
        snprintf(b, sizeof b, "getenv da due fili mentre tre cambiano l'ambiente: %d letture sbagliate", male);
        esito(male == 0, b);
        esito(tenuto && strcmp(tenuto, "valore-fisso") == 0, "il puntatore di getenv resta buono dopo migliaia di setenv");
        r = setenv("FF_FISSO", "altro", 0);
        esito(r == 0 && strcmp(getenv("FF_FISSO"), "valore-fisso") == 0, "setenv senza sovrascrivere lascia il valore");
        unsetenv("FF_FISSO");
        esito(getenv("FF_FISSO") == NULL, "unsetenv toglie il nome");
        esito(strcmp(tenuto, "valore-fisso") == 0, "il puntatore di getenv resta buono dopo unsetenv");
    }

    printf("FF FINE %s\n", g_male ? "CON ERRORI" : "TUTTO");
    return g_male ? 1 : 0;
}
