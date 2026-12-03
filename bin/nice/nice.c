/* =============================================================================
 * bin/nice/nice.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * =============================================================================
 *
 * A command with another priority (kernel 0.377, voce 143 D8), as POSIX:
 *
 *   nice                       the priority in force (-20 .. 19)
 *   nice [-n N] comando ...    runs comando with the nice raised by N (10
 *                              without -n); N < 0 = more priority, root only
 *
 * The kernel has five classes: < 0 high, 0 normal, 1..10 low, 11..19 idle.
 * The command takes nice's place (execvp): same PID, same exit code.
 * ============================================================================= */
#include "libc.h"

EX_VERSIONE("nice", "0.001");

int main(int argc, char **argv)
{
    int quanto = 10, i = 1, ora;

    if (argc > 1 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        printf("uso: nice [-n N] comando [argomenti]\n");
        printf("     nice              la priorita' attuale (-20 alta .. 19 bassa)\n");
        printf("Senza -n, N = 10.  N negativo (piu' priorita') solo per root.\n");
        printf("Classi del kernel: < 0 alta, 0 normale, 1..10 bassa, 11..19 inattiva.\n");
        return 0;
    }
    if (argc > 2 && strcmp(argv[1], "-n") == 0) { quanto = atoi(argv[2]); i = 3; }
    else if (argc > 1 && argv[1][0] == '-' && argv[1][1] >= '0' && argv[1][1] <= '9') {
        quanto = atoi(argv[1] + 1); i = 2;      /* the old form: nice -5 comando */
    }
    errno = 0;
    ora = getpriority(PRIO_PROCESS, 0);
    if (ora == -1 && errno) { printf("nice: %s\n", strerror(errno)); return 125; }
    if (i >= argc) { printf("%d\n", ora); return 0; }
    if (nice(quanto) == -1 && errno)
        printf("nice: non posso cambiare la priorita' (%s): parto senza\n", strerror(errno));
    execvp(argv[i], &argv[i]);
    printf("nice: %s: %s\n", argv[i], strerror(errno));
    return errno == ENOENT ? 127 : 126;
}
