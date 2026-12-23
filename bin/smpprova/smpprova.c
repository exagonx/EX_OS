/* =============================================================================
 * bin/smpprova/smpprova.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * smpprova — i processori in piu' lavorano davvero? (tappa 3 dell'SMP)
 *
 *     smpprova            un giro da solo, poi due insieme, e il confronto
 *     smpprova N          N programmi insieme (da 1 in su: 0.003 toglie il
 *                         tetto di 8, una macchina ha i processori che ha)
 *     smpprova N SECONDI  quanto dura ogni giro (3)
 *     smpprova -accendi   mette al lavoro i processori in attesa, da adesso e
 *                         fino al riavvio (root): per provare senza toccare
 *                         kernel.cfg
 *     smpprova -fili N [SECONDI]
 *                         0.004: the same, with N THREADS of this one program
 *                         instead of N programs (kernel 0.321, voce 92 b: up
 *                         to 0.320 the threads of a program used one
 *                         processor at a time)
 *
 * Lancia N copie di se stesso che per qualche secondo fanno solo conti, senza
 * chiamare il kernel, e contano quanti ne hanno fatti. Con UN processore due
 * copie insieme fanno ciascuna la meta' dei conti di una sola: si dividono il
 * tempo. Con due processori che lavorano ne fanno ciascuna quanti una sola.
 * Il rapporto fra i due numeri e' la risposta, e non dipende da quanto e'
 * veloce la macchina.
 *
 * ! CONTA IL LAVORO FATTO, NON CHIEDE AL KERNEL «QUANTI PROCESSORI HAI». Quello
 * lo dice gia' hwinfo, e alle tappe 1 e 2 diceva «due» su una macchina dove
 * ne lavorava uno. Una prova che si fida della risposta non prova niente.
 * ============================================================================= */

#include "libc.h"

EX_VERSIONE("smpprova", "0.005");   /* 0.005: the counts come through a pipe */

/* Il lavoro: aritmetica in un ciclo, con l'orologio guardato di rado (ogni
 * chiamata di sistema e' tempo passato nel kernel, che e' di tutti). */
static volatile unsigned int g_scarico;     /* dove finisce il risultato dei conti */

static unsigned int lavora(unsigned int ms)
{
    unsigned int fine = uptime_ms() + ms, giri = 0, x = 12345u;

    for (;;) {
        unsigned int k;

        /* ! IL RISULTATO DEVE SERVIRE A QUALCOSA, o il compilatore toglie il
         * ciclo e resta solo la domanda dell'ora: la prima versione faceva
         * cinque milioni di chiamate di sistema al secondo e misurava il
         * lucchetto del kernel, non i processori. Qui x esce in una variabile
         * `volatile` a ogni giro. */
        for (k = 0; k < 200000u; k++) x = x * 1664525u + 1013904223u + (x >> 7);
        g_scarico = x;
        giri++;
        if ((int)(uptime_ms() - fine) >= 0) break;
    }
    return giri;
}

/* Lancia n figli, li aspetta, rende la somma dei loro conti. Ogni figlio dice
 * il suo conto in una pipe, che per lui e' il descrittore 1.
 * ! IT WAS THE EXIT CODE, and since D44 that has eight bits as on Unix: a
 * child that counted 300 said 44, and the ratios were pure bullshit (8.00
 * times one processor with two, or 1.11: 23 December 2026). */
static unsigned int giro(const char *io, int n, unsigned int ms, unsigned int *minimo)
{
    int     *pid, k, p[2];
    unsigned int somma = 0;
    char     t_ms[16];
    SpawnRedir r;

    *minimo = 0xFFFFFFFFu;
    pid = (int *)malloc((size_t)n * sizeof(int));
    if (pid == NULL) { printf("smpprova: niente memoria per %d figli\n", n); return 0; }
    if (pipe(p) < 0) { printf("smpprova: pipe: errno %d\n", errno); free(pid); return 0; }
    r.fd = 1; r.flags = 0; r.percorso = NULL; r.fd_padre = p[1];
    snprintf(t_ms, sizeof(t_ms), "%u", ms);
    for (k = 0; k < n; k++) {
        char *av[4];

        av[0] = (char *)io; av[1] = (char *)"-figlio"; av[2] = t_ms; av[3] = 0;
        pid[k] = spawn_ex(io, av, environ, &r, 1);
        if (pid[k] < 0) {
            printf("smpprova: non riesco a lanciare %s\n", io);
            while (--k >= 0) waitpid(pid[k], NULL, 0);
            close(p[0]); close(p[1]);
            free(pid);
            return 0;
        }
    }
    close(p[1]);            /* or the read below waits for us */
    for (k = 0; k < n; k++) {
        unsigned int c = 0;     /* a child that died says nothing: 0 */

        if (read(p[0], &c, sizeof(c)) != (int)sizeof(c)) c = 0;
        somma += c;
        if (c < *minimo) *minimo = c;
    }
    close(p[0]);
    for (k = 0; k < n; k++) waitpid(pid[k], NULL, 0);
    free(pid);
    return somma;
}

/* =============================================================================
 * -fili: N threads of this program instead of N programs (0.004)
 * ========================================================================== */
static unsigned int g_fili_ms;
static unsigned int g_fili_giri[256];

static void filo_lavora(void *arg)
{
    int k = (int)(long)arg;

    g_fili_giri[k] = lavora(g_fili_ms);
    thread_esci(0);
}

/* the sum of what n threads did; the slowest in *minimo */
static unsigned int giro_fili(int n, unsigned int ms, unsigned int *minimo)
{
    int tid[256], k, partiti = 0;
    unsigned int somma = 0;

    *minimo = 0xFFFFFFFFu;
    g_fili_ms = ms;
    for (k = 0; k < n; k++) {
        g_fili_giri[k] = 0;
        tid[k] = thread_crea(filo_lavora, (void *)(long)k);
        if (tid[k] < 0) { printf("smpprova: thread_crea: errno %d\n", errno); break; }
        partiti++;
    }
    for (k = 0; k < partiti; k++) {
        int codice = 0;

        thread_attendi(tid[k], &codice);
        somma += g_fili_giri[k];
        if (g_fili_giri[k] < *minimo) *minimo = g_fili_giri[k];
    }
    return partiti == n ? somma : 0;
}

int main(int argc, char **argv)
{
    unsigned int ms = 3000, uno, min1, tanti, min_n;
    int n = 2, fili = 0;

    if (argc >= 3 && strcmp(argv[1], "-figlio") == 0)
    {
        unsigned int c = lavora((unsigned int)atoi(argv[2]));

        return write(1, &c, sizeof(c)) == (int)sizeof(c) ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "-accendi") == 0) {
        int r = cpu_lavora();

        if (r < 0)       printf("smpprova: non si puo' (serve root)\n");
        else if (r == 0) printf("smpprova: non ci sono processori in attesa da mettere al lavoro\n"
                                "          (hwinfo dice quanti ce ne sono e in che stato)\n");
        else             printf("smpprova: %d processor%s in piu' adesso lavora%s. Fino al riavvio:\n"
                                "          per averlo sempre,  smp = 2  in [kernel] di /boot/kernel.cfg\n",
                                r, r == 1 ? "e" : "i", r == 1 ? "" : "no");
        return r > 0 ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "-fili") == 0) {
        fili = 1;
        argv++; argc--;
    }
    if (argc >= 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        printf("uso: smpprova [N [SECONDI]]\n");
        printf("     smpprova -fili N [SECONDI]   N fili di un programma solo\n");

        printf("     smpprova -accendi   i processori in attesa cominciano a lavorare,\n");
        printf("                         fino al riavvio (root)\n");
        printf("  N programmi insieme (2), ognuno fa conti per SECONDI (3).\n");
        printf("  Dice quanto lavoro fa ciascuno rispetto a uno da solo:\n");
        printf("  1.0 = un processore a testa, 0.5 = se ne dividono uno.\n");
        return 0;
    }
    if (argc >= 2) n = atoi(argv[1]);
    if (argc >= 3) ms = (unsigned int)atoi(argv[2]) * 1000u;
    if (n < 1) n = 1;
    if (fili && n > 256) n = 256;
    if (ms < 1000u) ms = 1000u;

    /* what the libc tells programs, the number they size their threads on
     * (0.003; always 1 up to kernel 0.318) */
    printf("smpprova: sysconf dice %ld processori al lavoro, %ld in tutto\n",
           sysconf(_SC_NPROCESSORS_ONLN), sysconf(83 /* _SC_NPROCESSORS_CONF */));

    printf("smpprova: %s da solo, %u secondi...\n", fili ? "un filo" : "un programma", ms / 1000u);
    uno = fili ? giro_fili(1, ms, &min1) : giro(argv[0], 1, ms, &min1);
    if (uno == 0) { printf("smpprova: il giro di riferimento non ha contato niente\n"); return 1; }
    printf("  da solo        %u giri\n", uno);

    printf("smpprova: %d %s insieme, %u secondi...\n", n, fili ? "fili di un programma" : "programmi",
           ms / 1000u);
    tanti = fili ? giro_fili(n, ms, &min_n) : giro(argv[0], n, ms, &min_n);
    printf("  in %d, somma    %u giri   (il piu' lento: %u)\n", n, tanti, min_n);

    {
        /* Due cifre dopo la virgola, senza virgola mobile. */
        unsigned int tot = (tanti * 100u) / uno, cias = (min_n * 100u) / uno;

        printf("  lavoro totale  %u.%02u volte quello di uno solo\n", tot / 100u, tot % 100u);
        printf("  il piu' lento  %u.%02u del lavoro di uno solo\n", cias / 100u, cias % 100u);
        if (n >= 2 && tot >= 150u)
            printf("smpprova: PIU' PROCESSORI LAVORANO (insieme fanno piu' di uno e mezzo)\n");
        else if (n >= 2)
            printf("smpprova: LAVORA UN PROCESSORE SOLO (insieme fanno quanto uno)\n");
    }
    return 0;
}
