/* =============================================================================
 * tools/prove/pieprova.c - a program linked as PIE (kernel 0.404, voce 189)
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     pieprova            "PIE FINE TUTTO" at the end; on Linux too
 *
 * Everything that breaks when the program's addresses are not the linked
 * ones: pointers in data (RELATIVE), functions and data of the libc (JUMP_SLOT,
 * GLOB_DAT, COPY), constructors, __thread, dladdr, dl_iterate_phdr, a
 * library's callback into the program, fork, exec of itself.
 * ========================================================================== */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <link.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int no;
static void esito(int ok, const char *cosa)
{
    printf("PIE %s %s\n", ok ? "ok" : "NO", cosa);
    if (!ok) no++;
    fflush(stdout);
}

int pubblica(int x) { return x + 1; }
static const char *const parole[] = { "uno", "due", "tre" };
static int (*const funzioni[])(int) = { pubblica, abs };
static int costruito;
__attribute__((constructor)) static void prima(void) { costruito = 7; }
static __thread int mia = 41;
static void *filo(void *a) { mia += *(int *)a; return (void *)(long)mia; }
static int per_qsort(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

static int trovato;
static int fase(struct dl_phdr_info *i, size_t n, void *d)
{
    int k;
    (void)n; (void)d;
    for (k = 0; k < i->dlpi_phnum; k++) {
        unsigned long a = i->dlpi_addr + i->dlpi_phdr[k].p_vaddr, p = (unsigned long)&pubblica;
        if (i->dlpi_phdr[k].p_type == PT_LOAD && p >= a && p < a + i->dlpi_phdr[k].p_memsz) trovato = 1;
    }
    return trovato;
}

int main(int argc, char **argv)
{
    int       v[] = { 3, 1, 2 }, due = 2, st = -1;
    pthread_t t;
    void     *r = 0;
    Dl_info   d;
    pid_t     p;

    if (argc > 1 && strcmp(argv[1], "figlio") == 0) return costruito == 7 && mia == 41 ? 42 : 1;
    printf("PIE main a %p\n", (void *)&main);
    esito(strcmp(parole[2], "tre") == 0 && funzioni[0](1) == 2 && funzioni[1](-5) == 5, "puntatori nei dati");
    esito(costruito == 7, "costruttore");
    qsort(v, 3, sizeof v[0], per_qsort);
    esito(v[0] == 1 && v[2] == 3, "la libreria chiama il programma");
    esito(mia == 41 && pthread_create(&t, 0, filo, &due) == 0 && pthread_join(t, &r) == 0 &&
          (long)r == 43 && mia == 41, "__thread, uno per filo");
    esito(environ != 0 && stdout != 0 && getenv("PIE_NON_C_E") == 0, "dati della libc");
    memset(&d, 0, sizeof d);
    esito(dladdr((void *)&pubblica, &d) != 0 && d.dli_fbase != 0 &&
          memcmp(d.dli_fbase, "\177ELF", 4) == 0, "dladdr: la base e' la testata ELF");
    dl_iterate_phdr(fase, 0);
    esito(trovato, "dl_iterate_phdr");
    if ((p = fork()) == 0) { execl(argv[0], argv[0], "figlio", (char *)0); _exit(9); }
    waitpid(p, &st, 0);
    esito(WIFEXITED(st) && WEXITSTATUS(st) == 42, "fork ed exec di se stesso");
    printf(no ? "PIE FINE %d NO\n" : "PIE FINE TUTTO\n", no);
    return no != 0;
}
