/* =============================================================================
 * tools/prove/latenzaprova.c - how long a woken process waits for the CPU
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The user, 7 December 2026: "quando avvio una applicazione o questa e' sotto
 * carico tutto il resto dell'interfaccia compreso il mouse inizia a muoversi
 * a scatti". The mouse goes IRQ12 -> kbd.drv (high priority) -> ipc_send ->
 * wserver (normal priority) -> the pointer. This program plays the same
 * chain: S (high priority, like kbd.drv) sleeps 20 ms, wakes, sends the
 * time stamp to R (normal priority, like wserver), which waits in ipc_recv.
 *
 *   S wake    how late S runs after its sleep ends (the tick included)
 *   S -> R    from S's ipc_send to R out of ipc_recv
 *   total     from the end of S's sleep to R: what the pointer waits
 *
 * Scenarios, one after the other: nobody else; N programs that compute
 * (a program loading, a filter in GIMP); N programs making system calls
 * (open, read, close: a program loading its libraries, the kernel's lock).
 *
 *     latenzaprova [N [seconds [scenario]]]   N = 4, seconds = 5 by default;
 *                                             scenario: vuoto, calcolo, chiamate
 *
 * Lines "LAT ..." on stdout; times in microseconds by the TSC, measured
 * against uptime_ms over one second.
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <fcntl.h>
#include <time.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <libc.h>

#define T_DATI   1u
#define T_FINE   2u
#define CAMPIONI 4096
#define PASSO_MS 20

static unsigned long long tsc(void)
{
    unsigned int lo, hi;
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi));
    return ((unsigned long long)hi << 32) | lo;
}

static unsigned long long g_cpus;
static int g_vivi;     /* load programs a SIGKILL did not end */   /* TSC cycles per microsecond */

typedef struct { unsigned long long sveglia_attesa, inviato; } Dati;

static int cmp(const void *a, const void *b)
{
    unsigned int x = *(const unsigned int *)a, y = *(const unsigned int *)b;
    return x < y ? -1 : x > y;
}

static void riga(const char *scen, const char *cosa, unsigned int *v, unsigned int n)
{
    unsigned long long s = 0;
    unsigned int i;

    if (n == 0) { printf("LAT %-9s %-8s nessun campione\n", scen, cosa); return; }
    qsort(v, n, sizeof(*v), cmp);
    for (i = 0; i < n; i++) s += v[i];
    printf("LAT %-9s %-8s n=%u media=%u p50=%u p95=%u p99=%u max=%u us\n", scen, cosa, n,
           (unsigned int)(s / n), v[n / 2], v[n * 95 / 100], v[n * 99 / 100], v[n - 1]);
    fflush(stdout);
}

/* R: like wserver, normal priority, waits in ipc_recv */
static void ricevente(const char *scen)
{
    static unsigned int sr[CAMPIONI], tot[CAMPIONI];
    unsigned int n = 0;
    IpcMessage m;
    Dati d;

    for (;;) {
        if (ipc_recv(&m, &d, sizeof(d)) != 0) continue;
        if (m.tipo == T_FINE) break;
        if (m.tipo != T_DATI || n >= CAMPIONI) continue;
        {
            unsigned long long ora = tsc();
            sr[n]  = (unsigned int)((ora - d.inviato) / g_cpus);
            tot[n] = (unsigned int)((ora - d.sveglia_attesa) / g_cpus);
            n++;
        }
    }
    riga(scen, "S->R", sr, n);
    riga(scen, "totale", tot, n);
    _exit(0);
}

static void calcola(void)
{
    volatile unsigned int x = 1;
    for (;;) x = x * 1103515245u + 12345u;
}

static void chiama(const char *file)
{
    char buf[4096];
    for (;;) {
        int fd = open(file, O_RDONLY);
        if (fd >= 0) { (void)read(fd, buf, sizeof(buf)); close(fd); }
        (void)getpid();
    }
}

static void scenario(const char *scen, int tipo, int n, int secondi, const char *file)
{
    static unsigned int sv[CAMPIONI];
    pid_t r, c[64];
    unsigned int k = 0, giri = (unsigned int)(secondi * 1000 / PASSO_MS);
    int i;

    r = fork();
    if (r == 0) { setpriority(PRIO_PROCESS, 0, 0); ricevente(scen); }
    for (i = 0; i < n && tipo; i++) {
        c[i] = fork();
        if (c[i] == 0) {
            setpriority(PRIO_PROCESS, 0, 0);
            if (tipo == 1) calcola(); else chiama(file);
        }
    }
    printf("LAT %-9s avviati: R %d, %d di carico\n", scen, (int)r, tipo ? n : 0);
    fflush(stdout);
    usleep(200000);     /* R into ipc_recv, the load running */
    while (k < giri && k < CAMPIONI) {
        Dati d;
        unsigned long long t0 = tsc(), ora;

        usleep(PASSO_MS * 1000);
        ora = tsc();
        /* the sleep cannot end before PASSO_MS: what is past it is the wait
         * for the tick and for the processor */
        d.sveglia_attesa = t0 + (unsigned long long)PASSO_MS * 1000u * g_cpus;
        if (ora < d.sveglia_attesa) d.sveglia_attesa = ora;
        sv[k++] = (unsigned int)((ora - d.sveglia_attesa) / g_cpus);
        d.inviato = tsc();
        ipc_send((unsigned int)r, T_DATI, &d, sizeof(d));
    }
    riga(scen, "S-sveglia", sv, k);
    ipc_send((unsigned int)r, T_FINE, NULL, 0);
    waitpid(r, NULL, 0);
    /* ! a SIGKILL that does not kill: a program computing on another
     * processor never entered the kernel (.253, 7 December 2026); say it,
     * do not wait for ever */
    for (i = 0; i < n && tipo; i++) {
        int ms;

        kill(c[i], SIGKILL);
        for (ms = 0; ms < 15000 && waitpid(c[i], NULL, WNOHANG) == 0; ms += 10) {
            if (ms == 2000 || ms == 8000) {     /* where it stands, if it lingers */
                char nome[48], riga[256];
                int fd, k;

                snprintf(nome, sizeof(nome), "/proc/%d/stat", (int)c[i]);
                fd = open(nome, O_RDONLY);
                k = fd >= 0 ? (int)read(fd, riga, sizeof(riga) - 1) : -1;
                if (fd >= 0) close(fd);
                if (k > 0) { riga[k] = 0; printf("LAT %-9s pid %d a %d ms: %s", scen, (int)c[i], ms, riga); }
                snprintf(nome, sizeof(nome), "/proc/%d/status", (int)c[i]);
                fd = open(nome, O_RDONLY);
                k = fd >= 0 ? (int)read(fd, riga, sizeof(riga) - 1) : -1;
                if (fd >= 0) close(fd);
                if (k > 0) { riga[k] = 0; printf("%s\n", riga); }
                fflush(stdout);
            }
            usleep(10000);
        }
        if (ms >= 15000) { printf("LAT %-9s NON MUORE pid %d dopo SIGKILL (15 s)\n", scen, (int)c[i]); g_vivi++; }
        else if (ms > 100) printf("LAT %-9s pid %d morto dopo %d ms\n", scen, (int)c[i], ms);
    }
    fflush(stdout);
}

int main(int argc, char **argv)
{
    int n = argc > 1 ? atoi(argv[1]) : 4;
    int sec = argc > 2 ? atoi(argv[2]) : 5;
    unsigned int u0, u1;
    unsigned long long t0, t1;

    if (n < 1) n = 1;
    if (n > 64) n = 64;
    if (sec < 1) sec = 1;
    u0 = uptime_ms(); t0 = tsc();
    usleep(1000000);
    u1 = uptime_ms(); t1 = tsc();
    g_cpus = (t1 - t0) / ((unsigned long long)(u1 - u0) * 1000u);
    if (g_cpus == 0) g_cpus = 1;
    /* S plays kbd.drv: high priority (root: nice -10 = PRIO_HIGH) */
    if (setpriority(PRIO_PROCESS, 0, -10) != 0)
        printf("LAT attenzione: S senza priorita' alta (serve root)\n");
    printf("LAT INIZIO tsc=%llu MHz, %d programmi di carico, %d s per prova, pid %d prio %d\n",
           g_cpus, n, sec, (int)getpid(), getpriority(PRIO_PROCESS, 0));
    fflush(stdout);
    if (argc <= 3 || !strcmp(argv[3], "vuoto")) scenario("vuoto", 0, 0, sec, argv[0]);
    if (argc <= 3 || !strcmp(argv[3], "calcolo")) scenario("calcolo", 1, n, sec, argv[0]);
    if (argc <= 3 || !strcmp(argv[3], "chiamate")) scenario("chiamate", 2, n, sec, argv[0]);
    printf("LAT FINE %s\n", g_vivi ? "CON PROGRAMMI VIVI" : "puliti");
    return g_vivi ? 2 : 0;
}
