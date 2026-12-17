/* =============================================================================
 * tools/prove/bloccaprova.c - mlock, munlock, mlockall, munlockall and
 * RLIMIT_MEMLOCK as Linux (kernel 0.393, voce 181 step 1)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *   bloccaprova              the calls (as root; a child as uid 1000 for the
 *                            limit): populate, ENOMEM, EINVAL, the limit
 *   bloccaprova -swap MB     4 MB locked and 4 MB not, then another program
 *                            eats MB of RAM: the locked ones never leave it
 *   bloccaprova -mangia MB   (the eater) touches MB of fresh pages, then ends
 * Lines "BL ok|MALE ...", "BL FINE TUTTO". The calls part passes on Linux too.
 * ============================================================================= */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>

static int g_male = 0;
static long g_pag;

static void esito(int ok, const char *cosa, long v)
{
    printf("BL %s %s (%ld)\n", ok ? "ok  " : "MALE", cosa, v);
    fflush(stdout);
    if (!ok) g_male++;
}

static long residenti(void *a, size_t l)
{
    unsigned char v[4096];
    size_t        n = (l + g_pag - 1) / g_pag, i;
    long          s = 0;

    if (n > sizeof(v) || mincore(a, l, v) != 0) return -1;
    for (i = 0; i < n; i++) s += v[i] & 1;
    return s;
}

static void *mappa(size_t l)
{
    void *p = mmap(NULL, l, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    return p == MAP_FAILED ? NULL : p;
}

static int le_chiamate(void)
{
    struct rlimit r;
    size_t        l = 2u << 20;
    char         *p = mappa(l), *q;
    int           st, e;
    pid_t         f;

    esito(getrlimit(RLIMIT_MEMLOCK, &r) == 0 && r.rlim_cur == RLIM_INFINITY,
          "root: RLIMIT_MEMLOCK infinito", (long)(r.rlim_cur >> 10));
    esito(p && residenti(p, l) == 0, "2 MB appena mappati: nessuna pagina in RAM", residenti(p, l));
    esito(mlock(p, l) == 0, "mlock 2 MB", errno);
    esito(residenti(p, l) == (long)(l / g_pag), "dopo mlock tutte le pagine in RAM", residenti(p, l));
    esito(mlock(p + 100, 10) == 0 && munlock(p, l) == 0, "mlock non allineato, munlock", errno);
    q = mappa(1u << 20);
    munmap(q, 1u << 20);
    errno = 0;
    e = mlock(q, 1u << 20);
    esito(e == -1 && errno == ENOMEM, "mlock di memoria non mappata: ENOMEM", errno);
    errno = 0;
    esito(mlockall(0) == -1 && errno == EINVAL, "mlockall(0): EINVAL", errno);
    esito(mlockall(MCL_CURRENT | MCL_FUTURE) == 0, "mlockall(MCL_CURRENT | MCL_FUTURE)", errno);
    esito(munlockall() == 0, "munlockall", errno);

    /* a user: the limit */
    f = fork();
    if (f == 0) {
        size_t lim;
        char  *g;

        if (setuid(1000) != 0) _exit(10);
        if (getrlimit(RLIMIT_MEMLOCK, &r) != 0 || r.rlim_cur == RLIM_INFINITY || r.rlim_cur == 0) _exit(11);
        lim = (size_t)r.rlim_cur;
        g = mappa(lim + (1u << 20));
        if (!g) _exit(12);
        if (mlock(g, lim / 2) != 0) _exit(13);
        errno = 0;
        if (mlock(g + lim / 2, lim / 2 + (1u << 20)) != -1 || errno != ENOMEM) _exit(14);
        if (munlock(g, lim / 2) != 0 || mlock(g, lim) != 0) _exit(15);
        printf("BL     utente: limite %lu KB\n", (unsigned long)(lim >> 10));
        _exit(0);
    }
    waitpid(f, &st, 0);
    esito(WIFEXITED(st) && WEXITSTATUS(st) == 0,
          "utente 1000: meta' del limite si', oltre ENOMEM, il limite intero si'", WEXITSTATUS(st));
    return 0;
}

static int mangia(long mb)
{
    long  i, n = mb << 20;
    char *p = malloc((size_t)n);

    if (!p) { printf("BL mangia: malloc %ld MB fallita\n", mb); return 1; }
    for (i = 0; i < n; i += g_pag) p[i] = (char)i;
    printf("BL mangia: %ld MB toccati\n", mb);
    return 0;
}

static int sotto_pressione(long mb)
{
    size_t l = 4u << 20, i;
    char  *b = mappa(l), *u = mappa(l), cmd[96];
    long   rb, ru;
    int    giusti = 1;

    if (!b || !u) { esito(0, "mmap 2 x 4 MB", 0); return 1; }
    for (i = 0; i < l; i++) { b[i] = (char)(i * 7); u[i] = (char)(i * 13); }
    esito(mlock(b, l) == 0, "mlock dei primi 4 MB", errno);
    snprintf(cmd, sizeof(cmd), "/bloccaprova -mangia %ld", mb);
    system(cmd);
    rb = residenti(b, l); ru = residenti(u, l);
    esito(rb == (long)(l / g_pag), "sotto pressione: le pagine bloccate tutte in RAM", rb);
    esito(ru >= 0 && ru < (long)(l / g_pag), "sotto pressione: quelle libere in parte sul disco (controllo)", ru);
    for (i = 0; i < l; i++) if (b[i] != (char)(i * 7) || u[i] != (char)(i * 13)) { giusti = 0; break; }
    esito(giusti, "il contenuto delle due zone e' intatto", (long)i);
    return 0;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    g_pag = sysconf(_SC_PAGESIZE);
    if (argc > 2 && strcmp(argv[1], "-mangia") == 0) return mangia(atol(argv[2]));
    if (argc > 2 && strcmp(argv[1], "-swap") == 0) sotto_pressione(atol(argv[2]));
    else le_chiamate();
    printf("BL FINE %s\n", g_male ? "CON ERRORI" : "TUTTO");
    return g_male != 0;
}
