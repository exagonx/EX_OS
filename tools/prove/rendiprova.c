/* =============================================================================
 * tools/prove/rendiprova.c - free() gives the RAM of a big block back (D64)
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * With a thread alive (the heap's top can no longer come down), 64 MB in
 * 8 MB blocks are taken and touched, then freed: VmRSS must fall by most of
 * it. The block between two live small ones too (it cannot merge with the
 * top). A block taken again after the free reads zeros where its pages were
 * given back (calloc's promise holds either way). Lines "RE ok/MALE".
 * Passes on Linux too (glibc gives big blocks back with munmap).
 * ============================================================================= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>

static int g_male;

static void esito(int ok, const char *cosa)
{
    printf("RE %s %s\n", ok ? "ok" : "MALE", cosa);
    if (!ok) g_male++;
}

static long rss_kb(void)
{
    char  riga[128];
    long  kb = -1;
    FILE *f = fopen("/proc/self/status", "r");

    if (!f) return -1;
    while (fgets(riga, sizeof(riga), f))
        if (strncmp(riga, "VmRSS:", 6) == 0) kb = atol(riga + 6);
    fclose(f);
    return kb;
}

static void *dorme(void *x) { (void)x; sleep(30); return NULL; }

int main(void)
{
    pthread_t t;
    char     *b[8], *piccolo1, *piccolo2, *medio;
    long      prima, pieno, dopo;
    int       i;
    char      msg[160];

    pthread_create(&t, NULL, dorme, NULL);          /* heap_restituisci is off now */
    prima = rss_kb();
    piccolo1 = malloc(64);
    for (i = 0; i < 8; i++) { b[i] = malloc(8u << 20); if (b[i]) memset(b[i], 0x5A, 8u << 20); }
    piccolo2 = malloc(64);                          /* the blocks are not at the top */
    pieno = rss_kb();
    for (i = 0; i < 8; i++) free(b[i]);
    dopo = rss_kb();
    snprintf(msg, sizeof(msg), "VmRSS %ld kB, con 64 MB %ld kB, dopo free %ld kB", prima, pieno, dopo);
    esito(prima >= 0 && pieno - prima > 60000, msg);
    esito(pieno - dopo > 56000, "free rende almeno 56 MB dei 64");

    /* a block taken again where the pages went: what calloc gives is zero */
    medio = calloc(1, 4u << 20);
    {
        int zero = 1;
        size_t k;

        for (k = 0; medio && k < (4u << 20); k += 4096) if (medio[k]) zero = 0;
        esito(medio && zero, "calloc da 4 MB dopo free: tutto zero");
    }
    /* a small free never asks the kernel: nothing to check but that it works */
    free(medio); free(piccolo1); free(piccolo2);
    esito(1, "free dei blocchi piccoli");
    printf("RE FINE %s\n", g_male ? "MALE" : "TUTTO");
    return g_male ? 1 : 0;
}
