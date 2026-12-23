/* =============================================================================
 * tools/prove/velusb.c - a file on a stick: how fast, and is it the same (196)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * velusb FILE        read it all: KB/s and a sum
 * velusb -w FILE KB  write a pattern, sync: KB/s and the sum
 * velusb -c FILE N   N writes of any length anywhere in the file, the same
 *                    done to a copy in memory, some reads in between: the
 *                    runs that skip FAT's cache and the sectors that do not
 *                    must never see each other's old data
 * ============================================================================= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#define MB (1024 * 1024)
static unsigned char b[65536], m[MB], z[MB];
static unsigned caso = 12345;
static unsigned r_(void) { caso = caso * 1103515245u + 12345u; return caso >> 8; }
static unsigned ms(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned)t.tv_sec * 1000u + (unsigned)(t.tv_nsec / 1000000);
}
static unsigned somma(unsigned s, const unsigned char *p, unsigned n) { while (n--) s = s * 31 + *p++; return s; }

static int caotico(const char *f, int giri)
{
    unsigned dim = 0, i, da, n; int fd = open(f, O_RDWR | O_CREAT | O_TRUNC, 0644), g;
    if (fd < 0) { printf("VELUSB: non apro (%d)\n", errno); return 1; }
    for (g = 0; g < giri; g++) {
        da = r_() % (dim + 1); if (r_() % 3 == 0) da &= ~511u;
        n = r_() % 4 ? r_() % 9000 + 1 : r_() % 70000 + 1;
        if (n > sizeof(b)) n = sizeof(b);
        if (da + n > MB) n = MB - da;
        if (n == 0) continue;
        if (r_() % 4 == 0 && dim > da) {                    /* a read */
            unsigned q = n < dim - da ? n : dim - da;
            if (pread(fd, z, q, da) != (int)q || memcmp(z, m + da, q)) { printf("VELUSB caos: giro %d, letto altro a %u per %u\n", g, da, q); return 1; }
            continue;
        }
        for (i = 0; i < n; i++) b[i] = (unsigned char)r_();
        if (pwrite(fd, b, n, da) != (int)n) { printf("VELUSB caos: scrittura errno %d\n", errno); return 1; }
        memcpy(m + da, b, n); if (da + n > dim) dim = da + n;
    }
    close(fd); sync();
    fd = open(f, O_RDONLY); n = 0;
    while ((g = read(fd, z + n, dim - n > 65536 ? 65536 : dim - n)) > 0) n += (unsigned)g;
    close(fd);
    printf("VELUSB caos %s, %u byte, somma %08x\n", n == dim && !memcmp(z, m, dim) ? "GIUSTO" : "SBAGLIATO", dim, somma(0, m, dim));
    return 0;
}

int main(int c, char **v)
{
    unsigned t, n = 0, s = 0, i, tot; int fd, r, w = c == 4 && !strcmp(v[1], "-w");
    if (c == 4 && !strcmp(v[1], "-c")) return caotico(v[2], atoi(v[3]));
    fd = open(v[w ? 2 : 1], w ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY, 0644);
    for (i = 0; fd < 0 && !w && i < 100; i++) { usleep(300000); fd = open(v[1], O_RDONLY); }
    if (fd < 0) { printf("VELUSB: non apro (%d)\n", errno); return 1; }
    t = ms();
    if (w) {
        for (tot = (unsigned)atoi(v[3]) * 1024; n < tot; n += (unsigned)r) {
            for (i = 0; i < sizeof(b); i++) b[i] = (unsigned char)((n + i) * 2654435761u >> 24);
            if ((r = write(fd, b, sizeof(b))) <= 0) { printf("VELUSB: scrittura errno %d\n", errno); return 1; }
            s = somma(s, b, (unsigned)r);
        }
        sync();
    } else while ((r = read(fd, b, sizeof(b))) > 0) { s = somma(s, b, (unsigned)r); n += (unsigned)r; }
    close(fd); t = ms() - t; if (!t) t = 1;
    printf("VELUSB %s %u KB, %u KB/s, somma %08x\n", w ? "scritti" : "letti", n / 1024, n / 1024 * 1000 / t, s);
    return 0;
}
