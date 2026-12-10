/* =============================================================================
 * tools/prove/attendiprova.c - a child's end as Unix encodes it (D44,
 * kernel 0.388): waitpid's status and the W* macros, waitid, SIGCHLD's
 * si_code, system(); on EX-OS also the old SYS_WAITPID, which keeps the old
 * status for the programs built before. Passes on Linux too (the reference).
 *
 *     attendiprova            all the checks, "AT MALE ..." for each fault,
 *                             "AT FINE TUTTO" at the end, exit 0 if all right
 *     attendiprova -esci N    exit(N) (for system() and the shell's $?)
 *     attendiprova -segv      dies of SIGSEGV (the shell's $? = 139)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * ============================================================================= */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

static int g_male;
static volatile int g_cld_codice, g_cld_stato, g_cld_visti;

static void controlla(const char *cosa, int ok, int valore)
{
    if (ok) printf("AT BENE %s\n", cosa);
    else { printf("AT MALE %s (stato %d = 0x%x)\n", cosa, valore, valore); g_male++; }
    fflush(stdout);
}

static void figlio_finito(int sig, siginfo_t *si, void *uc)
{
    (void)sig; (void)uc;
    g_cld_codice = si->si_code;
    g_cld_stato = si->si_status;
    g_cld_visti++;
}

/* a child that ends as `come` says: 0 exit(3), 1 SIGSEGV, 2 SIGTERM, 3 SIGKILL */
static pid_t figlio(int come)
{
    pid_t p = fork();

    if (p != 0) return p;
    switch (come) {
    case 0: _exit(3);
    case 1: *(volatile int *)0 = 1; break;
    case 2: raise(SIGTERM); break;
    case 3: kill(getpid(), SIGKILL); break;
    }
    sleep(5);
    _exit(99);
}

#ifdef __exos__
/* SYS_WAITPID (7) by hand, as lib/libc.c's _syscall3: int 0x80 at 32 and 64 bit */
static int vecchia_attesa(pid_t p, int32_t *st)
{
    int32_t r;
    __asm__ volatile("int $0x80" : "=a"(r)
                     : "a"(7), "b"((uintptr_t)p), "c"((uintptr_t)st), "d"(0) : "memory");
    return r;
}
/* libc.h names waitpid __exos_waitpid_u (D44): this is the old symbol */
extern int waitpid_di_prima(int, int32_t *, int) __asm__("waitpid");
#endif

static int aspetta(pid_t p)
{
    int st = -1;

    if (waitpid(p, &st, 0) != p) { printf("AT MALE waitpid %d\n", (int)p); g_male++; }
    return st;
}

int main(int argc, char **argv)
{
    struct sigaction sa;
    siginfo_t        info;
    int              st, k;
    pid_t            p;

    if (argc >= 3 && strcmp(argv[1], "-esci") == 0) return atoi(argv[2]);
    if (argc >= 2 && strcmp(argv[1], "-segv") == 0) { *(volatile int *)0 = 1; return 0; }

    st = aspetta(figlio(0));
    controlla("exit(3): WIFEXITED, WEXITSTATUS 3, non WIFSIGNALED",
              WIFEXITED(st) && WEXITSTATUS(st) == 3 && !WIFSIGNALED(st), st);
    controlla("exit(3): lo stato e' 3 << 8", st == (3 << 8), st);
    st = aspetta(figlio(1));
    controlla("SIGSEGV: WIFSIGNALED, WTERMSIG 11, non WIFEXITED",
              WIFSIGNALED(st) && WTERMSIG(st) == SIGSEGV && !WIFEXITED(st), st);
    st = aspetta(figlio(2));
    controlla("raise(SIGTERM): WTERMSIG 15", WIFSIGNALED(st) && WTERMSIG(st) == SIGTERM, st);
    st = aspetta(figlio(3));
    controlla("SIGKILL a se': WTERMSIG 9", WIFSIGNALED(st) && WTERMSIG(st) == SIGKILL, st);

    /* waitid: CLD_EXITED with the code, CLD_KILLED with the signal */
    p = figlio(0);
    memset(&info, 0, sizeof(info));
    k = waitid(P_PID, (id_t)p, &info, WEXITED);
    controlla("waitid exit(3): CLD_EXITED, si_status 3",
              k == 0 && info.si_code == CLD_EXITED && info.si_status == 3, info.si_status);
    p = figlio(2);
    memset(&info, 0, sizeof(info));
    k = waitid(P_PID, (id_t)p, &info, WEXITED);
    controlla("waitid SIGTERM: CLD_KILLED, si_status 15",
              k == 0 && info.si_code == CLD_KILLED && info.si_status == SIGTERM, info.si_status);

    /* SIGCHLD with SA_SIGINFO */
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = figlio_finito;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGCHLD, &sa, NULL);
    g_cld_visti = 0;
    p = figlio(1);
    for (k = 0; k < 200 && !g_cld_visti; k++) usleep(10000);
    aspetta(p);
    controlla("SIGCHLD di un SIGSEGV: CLD_KILLED, si_status 11",
              g_cld_visti && g_cld_codice == CLD_KILLED && g_cld_stato == SIGSEGV, g_cld_stato);
    g_cld_visti = 0;
    p = figlio(0);
    for (k = 0; k < 200 && !g_cld_visti; k++) usleep(10000);
    aspetta(p);
    controlla("SIGCHLD di exit(3): CLD_EXITED, si_status 3",
              g_cld_visti && g_cld_codice == CLD_EXITED && g_cld_stato == 3, g_cld_stato);
    signal(SIGCHLD, SIG_DFL);

    /* system() gives the status, the shell's code inside */
    if (argc >= 2) {
        char c[300];
        snprintf(c, sizeof c, "%s -esci 5", argv[1]);
        st = system(c);
        controlla("system(\"... -esci 5\"): WEXITSTATUS 5", WIFEXITED(st) && WEXITSTATUS(st) == 5, st);
    }

#ifdef __exos__
    /* ! THE OLD CALL KEEPS THE OLD STATUS: the static programs built until
     * now read it with the old macros (WEXITSTATUS = s & 0xFF) */
    {
        int32_t vecchio = -1;

        p = figlio(0);
        k = vecchia_attesa(p, &vecchio);
        controlla("SYS_WAITPID vecchio, exit(3): 3", k == p && vecchio == 3, vecchio);
        p = figlio(2);
        k = vecchia_attesa(p, &vecchio);
        controlla("SYS_WAITPID vecchio, SIGTERM: 128 + 15", k == p && vecchio == 128 + 15, vecchio);
        /* the libc's OLD symbol, the one programs built before call */
        p = figlio(0);
        k = waitpid_di_prima(p, &vecchio, 0);
        controlla("il simbolo waitpid di prima, exit(3): 3", k == p && vecchio == 3, vecchio);
        p = figlio(1);
        k = waitpid_di_prima(p, &vecchio, 0);
        controlla("il simbolo waitpid di prima, SIGSEGV: 128 + 11 o -11, come prima",
                  k == p && (vecchio == 128 + 11 || vecchio == -11), vecchio);
    }
#endif
    printf(g_male ? "AT FINE %d MALE\n" : "AT FINE TUTTO\n", g_male);
    return g_male != 0;
}
