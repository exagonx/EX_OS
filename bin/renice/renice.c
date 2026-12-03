/* =============================================================================
 * bin/renice/renice.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * =============================================================================
 *
 * The priority of running processes (kernel 0.377, voce 143 D8), as POSIX:
 *
 *   renice -n N [-p] pid ...   sets the nice to N (-20 .. 19), every thread
 *   renice pid ...             only says the priority of each
 *
 * ! THE KERNEL DECIDES WHO MAY (sys_priorita): root anything; a user only
 * his own processes, never a driver, and only downwards. Here the answer is
 * put into words. The kernel has five classes, so 5 becomes 10: what is
 * printed is what is in force.
 * ============================================================================= */
#include "libc.h"

EX_VERSIONE("renice", "0.001");

int main(int argc, char **argv)
{
    int n = 0, imposta = 0, i = 1, esito = 0;

    if (argc < 2 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
        printf("uso: renice -n N [-p] pid ...   la priorita' N (-20 alta .. 19 bassa)\n");
        printf("     renice pid ...             la priorita' attuale di ognuno\n");
        printf("Classi del kernel: < 0 alta, 0 normale, 1..10 bassa, 11..19 inattiva.\n");
        printf("Un utente: solo i suoi processi e solo verso il basso; driver e\n");
        printf("priorita' piu' alte solo root.\n");
        return argc < 2 ? 1 : 0;
    }
    if (strcmp(argv[1], "-n") == 0 && argc > 2) { n = atoi(argv[2]); imposta = 1; i = 3; }
    for (; i < argc; i++) {
        int pid, p;

        if (strcmp(argv[i], "-p") == 0) continue;
        pid = atoi(argv[i]);
        if (pid <= 0) { printf("renice: %s: non e' un pid\n", argv[i]); esito = 1; continue; }
        if (imposta && setpriority(PRIO_PROCESS, (unsigned int)pid, n) < 0) {
            printf("renice: %d: %s\n", pid,
                   errno == ESRCH  ? "nessun processo con questo numero" :
                   errno == EACCES ? "piu' priorita' la puo' dare solo root" :
                   errno == EPERM  ? "non e' tuo (o e' un driver): solo root" : strerror(errno));
            esito = 1;
            continue;
        }
        errno = 0;
        p = getpriority(PRIO_PROCESS, (unsigned int)pid);
        if (p == -1 && errno) { printf("renice: %d: %s\n", pid, strerror(errno)); esito = 1; continue; }
        printf("%d: priorita' %d\n", pid, p);
    }
    return esito;
}
