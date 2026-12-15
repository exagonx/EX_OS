/* =============================================================================
 * tools/prove/zonecarico.c - programs that share libc.so while others exit
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The .253 (4 processors, 15 December 2026): during netupdate -verifica grep
 * died on a page of libc.so it had never touched ("pagina assente", no ZONE
 * line), and the desktop's pm the same way a moment later, each time while
 * another process was leaving with the kernel lock held 250-300 ms. This
 * does what the scripts do, many at once: a child starts a grep that reads
 * a big file and exits at once, as a shell does; another runs sh -c with a
 * pipeline of greps. The orphans are init's.
 *
 *     zonecarico FILE ROUNDS PARALLEL
 *
 * Prints "zonecarico: N giri" at the end; the verdict is the kernel log (no
 * FAULT). The grandchildren are counted by a pipe each writes one byte to
 * when its grep ends well (the exit status of an orphan is not ours to read).
 * ============================================================================= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>

static void grep_e_segnala(const char *file, int scrivi)
{
    pid_t g = fork();

    if (g == 0) {
        int nul = open("/dev/null", O_WRONLY);

        if (nul >= 0) { dup2(nul, 1); close(nul); }
        execl("/bin/grep", "grep", "-c", "zebra", file, (char *)NULL);
        _exit(127);
    }
    if (g > 0) {
        int st = 0;

        /* this middle one waits and tells; its parent did not wait for it */
        if (waitpid(g, &st, 0) == g && WIFEXITED(st) && WEXITSTATUS(st) <= 1)
            (void)!write(scrivi, "k", 1);
        else
            (void)!write(scrivi, "x", 1);
    }
}

int main(int argc, char **argv)
{
    char riga[512];
    int  giri, par, i, k, fd[2], ok = 0, male = 0;

    if (argc < 4) { fprintf(stderr, "uso: zonecarico FILE GIRI PARALLELI\n"); return 2; }
    giri = atoi(argv[2]);
    par  = atoi(argv[3]);
    if (pipe(fd) != 0) { perror("pipe"); return 1; }
    snprintf(riga, sizeof riga, "grep zebra %s | grep -c zebra > /dev/null", argv[1]);

    for (i = 0; i < giri; i++) {
        for (k = 0; k < par; k++) {
            pid_t c = fork();

            if (c == 0) {
                close(fd[0]);
                if (k & 1) {
                    /* the shell way: a grandchild that outlives us */
                    if (fork() == 0) { grep_e_segnala(argv[1], fd[1]); _exit(0); }
                    _exit(0);
                }
                execl("/bin/sh", "sh", "-c", riga, (char *)NULL);
                _exit(127);
            }
        }
        for (k = 0; k < par; k++) {
            int st = 0;

            if (wait(&st) < 0) break;
            if (WIFEXITED(st) && WEXITSTATUS(st) == 0) ok++;
            else { male++; fprintf(stderr, "zonecarico: un figlio stato 0x%x\n", st); }
        }
    }
    close(fd[1]);
    {
        char b[256];
        ssize_t n;
        int     buoni = 0, cattivi = 0;

        /* every grandchild's byte, once the last has closed the pipe */
        while ((n = read(fd[0], b, sizeof b)) > 0)
            for (i = 0; i < n; i++) { if (b[i] == 'k') buoni++; else cattivi++; }
        printf("zonecarico: %d giri, figli %d bene %d male, grep orfani %d bene %d male\n",
               giri, ok, male, buoni, cattivi);
    }
    return male != 0;
}
