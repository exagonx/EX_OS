/* =============================================================================
 * tools/prove/xtermprova.c - the ExWin terminal speaks xterm (exwin.so 0.046)
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     xtermprova FILE      (run inside the terminal; the results go to FILE)
 *
 * TERM is xterm-256color; CSI 5;10H then CSI 6n answers CSI 5;10R; CSI c
 * answers a DA; a red block (CSI 41m, ten blanks) at row 8 col 20 for the
 * screen photo; the word BERSAGLIO at row 12 col 30, then ?1000 + ?1006: the
 * click QEMU sends on it comes back as CSI < 0;col;row M and m. Each check
 * "XT BENE"/"XT MALE" in FILE, then "XT FINE". It passes in an xterm too.
 * ============================================================================= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <poll.h>
#include <errno.h>
#include <time.h>

static char g_perche[80];     /* why the last wait ended: shown when nothing came */

static FILE *g_f;
static int   g_male;

static void dice(int ok, const char *cosa, const char *dett)
{
    fprintf(g_f, "XT %s %s (%s)\n", ok ? "BENE" : "MALE", cosa, dett);
    fflush(g_f);
    if (!ok) g_male++;
}

static void scrivi(const char *s) { write(1, s, strlen(s)); }

/* the bytes the terminal sends back, up to `fine` or ms milliseconds */
static int risposta(char *b, int n, char fine, int ms)
{
    int k = 0, r;
    struct timespec t0, t1;

    clock_gettime(CLOCK_MONOTONIC, &t0);
    g_perche[0] = '\0';
    while (k < n - 1) {
        struct pollfd p = { 0, POLLIN, 0 };

        r = poll(&p, 1, ms);
        if (r <= 0) {
            clock_gettime(CLOCK_MONOTONIC, &t1);
            snprintf(g_perche, sizeof(g_perche), "poll %d errno %d dopo %ld ms", r, r < 0 ? errno : 0,
                     (long)((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000));
            break;
        }
        if ((r = (int)read(0, b + k, 1)) != 1) {
            snprintf(g_perche, sizeof(g_perche), "read %d errno %d revents %x", r, r < 0 ? errno : 0, p.revents);
            break;
        }
        k++;
        if (b[k - 1] == fine && k > 2) break;
    }
    b[k] = '\0';
    return k;
}

static void visibile(const char *in, char *out, int n)
{
    int k = 0;

    for (; *in && k < n - 5; in++) {
        if (*in == 0x1B) { memcpy(out + k, "ESC", 3); k += 3; }
        else out[k++] = *in;
    }
    out[k] = '\0';
}

int main(int argc, char **argv)
{
    struct termios vecchio, t;
    char           b[64], v[96];
    const char    *term = getenv("TERM");

    if (argc < 2) return 2;
    g_f = fopen(argv[1], "w");
    if (!g_f) return 2;
    dice(term && strcmp(term, "xterm-256color") == 0, "TERM", term ? term : "(nessuno)");

    tcgetattr(0, &vecchio);
    t = vecchio;
    t.c_lflag &= ~(ICANON | ECHO);
    t.c_cc[VMIN] = 1; t.c_cc[VTIME] = 0;
    tcsetattr(0, TCSANOW, &t);

    scrivi("\033[2J\033[5;10H\033[6n");
    risposta(b, sizeof(b), 'R', 3000);
    visibile(b, v, sizeof(v));
    dice(strcmp(b, "\033[5;10R") == 0, "CSI 6n dopo CSI 5;10H", v);

    scrivi("\033[c");
    risposta(b, sizeof(b), 'c', 3000);
    visibile(b, v, sizeof(v));
    dice(strncmp(b, "\033[?", 3) == 0 && b[strlen(b) - 1] == 'c', "CSI c", v);

    scrivi("\033[5n");
    risposta(b, sizeof(b), 'n', 3000);
    visibile(b, v, sizeof(v));
    dice(strcmp(b, "\033[0n") == 0, "CSI 5n", v);

    scrivi("\033[8;20H\033[41m          \033[0m");
    scrivi("\033[12;30HBERSAGLIO\033[?1000h\033[?1006h\033[14;1HXTPRONTO\n");
    fprintf(g_f, "XT INFO in attesa del clic\n"); fflush(g_f);
    risposta(b, sizeof(b), 'm', 90000);   /* qemu_drive takes its time: 2 s a command, punta's photos */
    visibile(b, v, sizeof(v));
    if (!b[0]) snprintf(v, sizeof(v), "niente: %s", g_perche);
    {
        unsigned bt = 99, c = 0, r = 0;
        int      ok = sscanf(b, "\033[<%u;%u;%uM", &bt, &c, &r) == 3;

        dice(ok && bt == 0 && r == 12 && c >= 30 && c <= 38 && strchr(b, 'm') != NULL,
             "clic su BERSAGLIO in SGR", v);
    }
    scrivi("\033[?1000l\033[?1006l\033[0m\033[2J\033[H");
    tcsetattr(0, TCSANOW, &vecchio);
    fprintf(g_f, "XT FINE %s %d\n", g_male ? "MALE" : "TUTTO", g_male);
    fclose(g_f);
    return g_male;
}
