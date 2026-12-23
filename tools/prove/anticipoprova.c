/* =============================================================================
 * tools/prove/anticipoprova.c - what is typed ahead is not lost (listabug K15)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * A shell on a pty; a line written before its first prompt, one while a
 * command runs, two together. Used by tools/prova_anticipo.sh.
 * ============================================================================= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <poll.h>
#include <time.h>
#include <sys/wait.h>
#include <pty.h>

static int g_m, g_male, g_n;
static char g_b[65536];

static double ora(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static int aspetta(const char *cosa, double s)
{
    double fine = ora() + s;

    while (ora() < fine) {
        struct pollfd p = { g_m, POLLIN, 0 };

        if (strstr(g_b, cosa)) return 1;
        if (poll(&p, 1, 100) > 0 && g_n < (int)sizeof(g_b) - 1) {
            int r = (int)read(g_m, g_b + g_n, sizeof(g_b) - 1 - g_n);

            if (r <= 0) break;
            g_n += r; g_b[g_n] = 0;
        }
    }
    return strstr(g_b, cosa) != 0;
}
static void dico(int ok, const char *c)
{
    int i;

    printf("AN %s %s\n", ok ? "ok" : "MALE", c);
    if (!ok) { g_male++; printf("AN visto: "); for (i = 0; i < g_n; i++) if (g_b[i] == 27) printf("<E>"); else if (g_b[i] == '\n') printf("<N>"); else if (g_b[i] != '\r') putchar(g_b[i]); printf("\n"); }
    fflush(stdout);
}
static void manda(const char *s) { if (write(g_m, s, strlen(s)) < 0) perror("AN write"); }

int main(int argc, char **argv)
{
    int k, attesa[8] = { 0, 20, 200, 2000, 0, 20, 200, 2000 };
    char *a[] = { (char *)"sh", 0 };

    (void)argc; (void)argv;
    for (k = 0; k < 8; k++) {
        char t[64];
        int  pid;

        if (k < 4) {
            pid = forkpty(&g_m, 0, 0, 0);
            if (pid == 0) { execv("/bin/sh", a); _exit(127); }
        } else {                        /* as sshd and telnetd do */
            int        fd[2], i;
            SpawnRedir red[3];

            if (pty_apri(fd) != 0) { perror("AN pty_apri"); return 1; }
            pty_ctl(fd[0], PTY_CTL_MISURA, (24u << 16) | 80u);
            for (i = 0; i < 3; i++) { red[i].fd = i; red[i].flags = 0; red[i].percorso = 0; red[i].fd_padre = fd[1]; }
            pid = spawn_ex("/bin/sh", a, environ, red, 3);
            close(fd[1]);
            g_m = fd[0];
        }
        if (pid < 0) { perror("AN figlio"); return 1; }
        g_n = 0; g_b[0] = 0;
        usleep((unsigned)attesa[k] * 1000);
        manda("echo pro\"\"va42\n");
        snprintf(t, sizeof(t), "una riga %d ms dopo l'avvio (%s)", attesa[k], k < 4 ? "forkpty" : "spawn");
        dico(aspetta("prova42", 6), t);
        if (k % 4 == 3) {
            g_n = 0; g_b[0] = 0;
            manda("sleep 1500\n"); usleep(500000);
            manda("echo pri\"\"ma\necho secon\"\"da\n"); usleep(100000); manda("echo me");
            aspetta("seconda", 6); usleep(300000); manda("\"\"ta\n");
            dico(aspetta("meta", 6) && strstr(g_b, "prima") && strstr(g_b, "seconda") && strstr(g_b, "prima") < strstr(g_b, "seconda"), "due righe e mezza mentre un comando gira");
        }
        manda("exit\n"); usleep(200000); close(g_m); waitpid(pid, 0, 0);
    }
    printf("AN FINE %s\n", g_male ? "MALE" : "TUTTO");
    return g_male != 0;
}
