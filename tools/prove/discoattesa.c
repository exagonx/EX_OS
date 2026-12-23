/* =============================================================================
 * tools/prove/discoattesa.c - how long a read that must wait takes (voce 194)
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     discoattesa FILE N [fsync]   N reads of 4 KB, far apart and never the
 *                                  same (the cache has none of them), each
 *                                  block checked: its first word is its
 *                                  number; "fsync": N small writes, each
 *                                  with an fsync, on FILE instead
 *     discoattesa FILE N carico K S  the reads while K processes only compute:
 *                                  how much of their work is left to them;
 *                                  S = blocks of the sequence to skip
 * Prints "ATTESA <what> <N> <us per operation> <longest us>", and with carico
 * "ATTESA calcolo <percent of what they do with the disk still>".
 * ========================================================================== */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static unsigned long long us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long)t.tv_sec * 1000000u + (unsigned long long)t.tv_nsec / 1000u;
}

/* the first line of /proc/stat: ticks at work and idle, all processors */
static void cpu(unsigned long *lavoro, unsigned long *ozio)
{
    unsigned long a = 0, b = 0, d = 0;
    FILE *f = fopen("/proc/stat", "r");
    *lavoro = *ozio = 0;
    if (f == NULL) return;
    if (fscanf(f, "cpu %lu %lu %lu %lu", &a, &b, &d, ozio) == 4) *lavoro = a + b + d;
    fclose(f);
}

int main(int argc, char **argv)
{
    static unsigned char b[4096];
    int                scrivi = argc > 3 && strcmp(argv[3], "fsync") == 0;
    int                fd, i, n;
    struct stat        s;
    unsigned           blocchi, k = 7;
    unsigned long long t0, t, peggio = 0, prima = 0, fermo = 0;
    int                carico = argc > 4 && strcmp(argv[3], "carico") == 0 ? atoi(argv[4]) : 0;
    volatile unsigned long *giri = 0;
    pid_t              figli[16];
    unsigned long      l0, o0, l1, o1;

    if (argc < 3) return 2;
    n  = atoi(argv[2]);
    fd = open(argv[1], scrivi ? O_CREAT | O_RDWR | O_TRUNC : O_RDONLY, 0644);
    if (fd < 0 || fstat(fd, &s) != 0) { perror(argv[1]); return 1; }
    blocchi = (unsigned)(s.st_size / 4096);
    if (carico > 16) carico = 16;
    /* blocks not read by an earlier run: from the cache a read never waits */
    for (i = argc > 5 ? atoi(argv[5]) : 0; i > 0; i--) k = (k + blocchi / 3 * 2 + 41) % blocchi;
    if (carico) {
        giri = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        if (giri == MAP_FAILED) { perror("mmap"); return 1; }
        for (i = 0; i < carico; i++)
            if ((figli[i] = fork()) == 0)
                for (;;) { volatile unsigned z; for (z = 0; z < 1000; z++) { } giri[i * 16]++; }
        usleep(200000);
        t0 = us(); for (i = 0; i < carico; i++) prima += giri[i * 16];
        usleep(1000000);
        for (i = 0; i < carico; i++) fermo += giri[i * 16];
        fermo = (fermo - prima) * 1000 / ((us() - t0) / 1000);         /* a second, disk still */
        for (prima = 0, i = 0; i < carico; i++) prima += giri[i * 16];
    }
    cpu(&l0, &o0);
    t0 = us();
    for (i = 0; i < n; i++) {
        t = us();
        if (scrivi) {
            memset(b, i, 512);
            if (write(fd, b, 512) != 512 || fsync(fd) != 0) { perror("fsync"); return 1; }
        } else {
            unsigned v;
            k = (k + blocchi / 3 * 2 + 41) % blocchi;       /* far from the last one */
            if (lseek(fd, (off_t)k * 4096, SEEK_SET) < 0 || read(fd, b, 4096) != 4096) { perror("read"); return 1; }
            memcpy(&v, b, 4);
            if (v != k) { printf("ATTESA DATI SBAGLIATI blocco %u: %u\n", k, v); return 1; }
        }
        t = us() - t;
        if (t > peggio) peggio = t;
    }
    t0 = us() - t0;
    cpu(&l1, &o1);
    if (!carico) printf("ATTESA cpu %lu ticks at work, %lu idle\n", l1 - l0, o1 - o0);
    if (carico) {
        unsigned long long dopo = 0;
        for (i = 0; i < carico; i++) dopo += giri[i * 16];
        for (i = 0; i < carico; i++) kill(figli[i], SIGKILL);
        while (wait(0) > 0) { }
        printf("ATTESA calcolo %llu\n", (dopo - prima) * 1000 / (t0 / 1000 + 1) * 100 / (fermo ? fermo : 1));
    }
    printf("ATTESA %s %d %llu %llu\n", scrivi ? "fsync" : carico ? "sottocarico" : "lettura", n, t0 / (unsigned)n, peggio);
    return 0;
}
