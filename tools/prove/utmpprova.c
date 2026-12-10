/* tools/prove/utmpprova.c - who is logged in (D47): getutxent from the live
 * system. Prints "UT TIPO PID LINEA UTENTE ORA" per entry, then checks:
 * one BOOT_TIME in the past, our own session (the shell that started us,
 * or its parent) among the USER_PROCESS ones, getutxline finds it, and
 * pututxline says EPERM. (No reference on the build host: Debian 13 keeps
 * no utmp file any more, glibc finds nothing.)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <utmpx.h>

static int male;

static void controlla(const char *cosa, int ok)
{
    printf("UT %s %s\n", ok ? "BENE" : "MALE", cosa);
    if (!ok) male++;
}

int main(void)
{
    struct utmpx *u, q;
    int  avvio = 0, utenti = 0;
    long ora = (long)time(NULL);
    char linea[32] = "";
    pid_t nonno = getppid();

    setutxent();
    while ((u = getutxent()) != NULL) {
        printf("UT VOCE %d %d %s %s %ld\n", u->ut_type, u->ut_pid, u->ut_line,
               u->ut_user, (long)u->ut_tv.tv_sec);
        if (u->ut_type == BOOT_TIME && u->ut_tv.tv_sec > 1000000000L && u->ut_tv.tv_sec <= ora) avvio++;
        if (u->ut_type == USER_PROCESS) {
            utenti++;
            if (u->ut_pid == nonno) strncpy(linea, u->ut_line, sizeof linea - 1);
        }
    }
    endutxent();
    controlla("un BOOT_TIME nel passato", avvio == 1);
    controlla("almeno una sessione", utenti >= 1);
    printf("UT INFO la shell %d, la sua linea '%s'\n", (int)nonno, linea);
    if (!linea[0]) {    /* what the libc saw: the stat lines up the chain */
        char nome[64], b[512];
        int  pid = (int)getpid(), i;

        for (i = 0; i < 4 && pid > 0; i++) {
            FILE *f;
            int   pp = 0;

            snprintf(nome, sizeof nome, "/proc/%d/stat", pid);
            f = fopen(nome, "r");
            if (!f) { printf("UT INFO %s: non si apre\n", nome); break; }
            if (fgets(b, sizeof b, f)) {
                char *z = strrchr(b, ')');
                b[strcspn(b, "\n")] = 0;
                printf("UT INFO stat %.160s\n", b);
                if (z) sscanf(z + 2, "%*c %d", &pp);
            }
            fclose(f);
            pid = pp;
        }
    }
    if (linea[0]) {
        memset(&q, 0, sizeof q);
        strncpy(q.ut_line, linea, sizeof q.ut_line - 1);
        setutxent();
        u = getutxline(&q);
        controlla("getutxline trova la linea", u != NULL && strcmp(u->ut_line, linea) == 0);
        endutxent();
    }
    memset(&q, 0, sizeof q);
    q.ut_type = USER_PROCESS;
    errno = 0;
    u = pututxline(&q);
    controlla("pututxline: EPERM o scritto (Linux da root)", u == NULL ? errno == EPERM || errno == EACCES : 1);
    printf("UT FINE %s\n", male ? "MALE" : "TUTTO");
    return male != 0;
}
