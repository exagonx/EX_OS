/* =============================================================================
 * bin/traccia/traccia.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * =============================================================================
 *
 * The syscalls of a command, on the serial line (kernel 0.382, voce 144):
 *
 *   traccia comando ...        every syscall that FAILS, of comando and of
 *                              the processes and threads it makes
 *   traccia -t comando ...     every syscall, failed or not (a lot)
 *
 * One line each: "TRACCIA pid nome numero(a1,a2,a3) -> risultato", the path
 * in quotes for the calls that take one; a negative result is -errno. Only
 * the serial line (COM1, or QEMU's -serial file): the consoles stay clean.
 * Made to find why LibreOffice "could not load" a file, with no rebuild of
 * LibreOffice and no strace.
 * ============================================================================= */
#include "libc.h"

EX_VERSIONE("traccia", "0.001");

int main(int argc, char **argv)
{
    int i = 1, livello = 1, r;

    if (argc < 2 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
        printf("uso: traccia [-t] comando [argomenti]\n");
        printf("     scrive sulla seriale le syscall fallite del comando e dei suoi figli\n");
        printf("     -t  tutte, anche quelle riuscite\n");
        printf("Righe: TRACCIA pid nome numero(a1,a2,a3) -> risultato (-errno se fallita)\n");
        return argc < 2 ? 1 : 0;
    }
    if (strcmp(argv[1], "-t") == 0) { livello = 2; i = 2; }
    if (i >= argc) { printf("traccia: manca il comando\n"); return 1; }
    r = traccia_syscall(livello);
    if (r < 0) {
        printf("traccia: il kernel non sa tracciare (%s): serve il 0.382\n", strerror(errno));
        return 1;
    }
    execvp(argv[i], &argv[i]);
    traccia_syscall(0);
    printf("traccia: %s: %s\n", argv[i], strerror(errno));
    return errno == ENOENT ? 127 : 126;
}
