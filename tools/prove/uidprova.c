/* =============================================================================
 * tools/prove/uidprova.c - POSIX's real, effective and saved ids (0.397)
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     uidprova DIR        as root, DIR writable; "UID FINE TUTTO" at the end
 *
 * What vsftpd does after a login: seteuid to the user, chdir into the
 * user's folder with the user's rights, seteuid(0), chroot, then drop for
 * good. And the rules around it: who may go back up, what fork and exec
 * keep, /proc/self/status, kill between ids. Runs on Linux as root too.
 * ========================================================================== */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define UTENTE 1000

static int no;

static void esito(int ok, const char *cosa)
{
    printf("UID %s %s\n", ok ? "ok" : "NO", cosa);
    if (!ok) no++;
    fflush(stdout);
}

static int ids_sono(uid_t r, uid_t e, uid_t s)
{
    uid_t a, b, c;

    if (getresuid(&a, &b, &c) != 0) return 0;
    if (a != r || b != e || c != s) {
        printf("UID   (ids %u %u %u, attesi %u %u %u)\n", (unsigned)a, (unsigned)b,
               (unsigned)c, (unsigned)r, (unsigned)e, (unsigned)s);
        return 0;
    }
    return 1;
}

/* /proc/self/status's "Uid:" line, as four numbers in one string */
static int riga_uid(const char *attesa)
{
    char  buf[4096], *p;
    int   fd = open("/proc/self/status", O_RDONLY);
    long  n;

    if (fd < 0) return 0;
    n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = '\0';
    p = strstr(buf, "Uid:");
    if (p == NULL) return 0;
    p += 4;
    while (*p == '\t' || *p == ' ') p++;
    {
        char *f = strchr(p, '\n');

        if (f) *f = '\0';
    }
    if (strcmp(p, attesa) != 0) { printf("UID   (Uid: \"%s\")\n", p); return 0; }
    return 1;
}

/* runs fn in a child, gives its exit code (the number of its NO) */
static int nel_figlio(int (*fn)(const char *), const char *dir)
{
    pid_t f = fork();
    int   st = 0;

    if (f < 0) return 99;
    if (f == 0) { no = 0; _exit(fn(dir)); }
    if (waitpid(f, &st, 0) != f) return 98;
    return WIFEXITED(st) ? WEXITSTATUS(st) : 97;
}

/* vsftpd's login, as twoprocess.c and secutil.c do it */
static int come_vsftpd(const char *dir)
{
    char casa[512];

    snprintf(casa, sizeof(casa), "%s/u/casa", dir);
    esito(setegid(UTENTE) == 0 && seteuid(UTENTE) == 0, "vsftpd: setegid, seteuid all'utente");
    esito(chdir(casa) == 0, "vsftpd: chdir nella casa (0700 dell'utente) da utente");
    esito(setreuid(-1, 0) == 0 && geteuid() == 0, "vsftpd: setreuid(-1, 0), di nuovo root");
    esito(setregid(-1, 0) == 0 && getegid() == 0, "vsftpd: setregid(-1, 0)");
    esito(chroot(".") == 0, "vsftpd: chroot(\".\")");
    esito(setgid(UTENTE) == 0 && setuid(UTENTE) == 0, "vsftpd: setgid, setuid all'utente");
    esito(ids_sono(UTENTE, UTENTE, UTENTE), "vsftpd: i tre uid dell'utente");
    errno = 0;
    esito(seteuid(0) == -1 && errno == EPERM, "vsftpd: seteuid(0) dopo la discesa: EPERM");
    errno = 0;
    esito(setuid(0) == -1 && errno == EPERM, "vsftpd: setuid(0): EPERM");
    errno = 0;
    esito(setresuid(0, 0, 0) == -1 && errno == EPERM, "vsftpd: setresuid(0, 0, 0): EPERM");
    errno = 0;
    esito(kill(getppid(), 0) == -1 && errno == EPERM, "kill del padre root da utente: EPERM");
    return no;
}

/* real 0, effective the user: kill reaches the root parent (real ids) */
static int reale_root(const char *dir)
{
    (void)dir;
    esito(seteuid(UTENTE) == 0, "reale 0, effettivo utente");
    esito(kill(getppid(), 0) == 0, "kill del padre root con il reale 0: permesso");
    return no;
}

int main(int argc, char **argv)
{
    char  u[512], casa[512], f[512], segreto[512];
    struct stat st;
    int   fd, r;

    if (argc == 3 && strcmp(argv[1], "dopo-exec") == 0) {
        /* exec'd with real 0, effective the user, saved 0 */
        esito(ids_sono(0, UTENTE, UTENTE), "exec: il salvato prende l'effettivo");
        esito(setuid(0) == 0 && ids_sono(0, 0, UTENTE), "dopo exec: setuid(0) col reale 0 (solo l'effettivo)");
        return no;
    }
    if (argc < 2) { fprintf(stderr, "uso: uidprova DIR\n"); return 2; }

    snprintf(u, sizeof(u), "%s/u", argv[1]);
    snprintf(casa, sizeof(casa), "%s/u/casa", argv[1]);
    snprintf(f, sizeof(f), "%s/u/casa/nuovo", argv[1]);
    snprintf(segreto, sizeof(segreto), "%s/u/segreto", argv[1]);
    mkdir(u, 0755); mkdir(casa, 0700);
    unlink(f);
    fd = open(segreto, O_CREAT | O_WRONLY | O_TRUNC, 0600);
    if (fd >= 0) close(fd);
    chmod(u, 0755); chmod(casa, 0700); chmod(segreto, 0600);

    esito(ids_sono(0, 0, 0) && getuid() == 0 && geteuid() == 0, "root: 0 0 0");
    esito(chown(casa, UTENTE, UTENTE) == 0, "chown della casa all'utente");

    esito(seteuid(UTENTE) == 0, "seteuid(utente) da root");
    esito(getuid() == 0 && geteuid() == UTENTE && ids_sono(0, UTENTE, 0), "reale 0, effettivo utente, salvato 0");
    esito(riga_uid("0\t1000\t0\t1000"), "/proc/self/status Uid: 0 1000 0 1000");
    fd = open(f, O_CREAT | O_WRONLY, 0644);
    esito(fd >= 0, "un file nella casa da effettivo utente");
    if (fd >= 0) close(fd);
    esito(stat(f, &st) == 0 && st.st_uid == UTENTE, "il file nuovo e' dell'utente");
    errno = 0;
    esito(open(segreto, O_RDONLY) == -1 && errno == EACCES, "un file 0600 di root: EACCES");
    errno = 0;
    esito(access(segreto, R_OK) == -1 && errno == EACCES, "access(R_OK) sul file di root: EACCES");
    r = nel_figlio(reale_root, argv[1]);
    esito(r == 0, "fork: il figlio tiene i tre uid");
    esito(seteuid(0) == 0 && ids_sono(0, 0, 0), "seteuid(0): di nuovo root");

    /* setreuid as Linux: a new effective other than the real moves the saved */
    esito(setreuid(-1, UTENTE) == 0 && ids_sono(0, UTENTE, UTENTE), "setreuid(-1, utente): salvato = utente");
    /* back to the old real id: Linux leaves the saved one where it was */
    esito(setreuid(-1, 0) == 0 && ids_sono(0, 0, UTENTE), "setreuid(-1, 0): col reale 0 si torna, salvato utente");
    esito(setresuid(-1, -1, 0) == 0 && ids_sono(0, 0, 0), "setresuid(-1, -1, 0): il salvato di nuovo 0");

    /* the saved id alone takes it back up */
    esito(setresuid(UTENTE, UTENTE, 0) == 0 && ids_sono(UTENTE, UTENTE, 0), "setresuid(utente, utente, 0)");
    esito(getuid() == UTENTE, "getuid() rende il reale");
    esito(seteuid(0) == 0 && ids_sono(UTENTE, 0, 0), "seteuid(0) col salvato 0");
    esito(setresuid(0, 0, 0) == 0 && ids_sono(0, 0, 0), "setresuid(0, 0, 0) da effettivo 0");

    errno = 0;
    esito(setresuid(-1, -1, -1) == 0 && ids_sono(0, 0, 0), "setresuid(-1, -1, -1) non cambia niente");
    esito(setegid(UTENTE) == 0 && getegid() == UTENTE && getgid() == 0, "setegid(utente): effettivo del gruppo");
    esito(setegid(0) == 0 && getegid() == 0, "setegid(0)");

    r = nel_figlio(come_vsftpd, argv[1]);
    esito(r == 0, "la discesa di vsftpd, in un figlio");
    esito(ids_sono(0, 0, 0), "il padre resta root");

    /* exec: real 0, effective the user, saved 0 -> saved becomes the user */
    {
        pid_t pf = fork();
        int   s = 0;

        if (pf == 0) {
            char *a[] = { argv[0], "dopo-exec", argv[1], NULL };

            if (seteuid(UTENTE) != 0) _exit(90);
            execv(argv[0], a);
            _exit(91);
        }
        waitpid(pf, &s, 0);
        esito(WIFEXITED(s) && WEXITSTATUS(s) == 0, "exec di se stesso da effettivo utente");
    }

    unlink(f);
    printf("UID FINE %s (%d no)\n", no ? "CON ERRORI" : "TUTTO", no);
    return no;
}
