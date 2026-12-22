/* =============================================================================
 * tools/prove/chrootprova.c - chroot (kernel 0.397, voce 189: vsftpd)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     chrootprova DIR      DIR writable, on a filesystem with symbolic links
 *
 * Run as root. Builds DIR/cr/gabbia with a file and two symbolic links (one
 * absolute, one climbing with ".."), then: chroot refused to a user, to a
 * file, to nothing; chdir + chroot(".") as vsftpd; getcwd "/", the file by
 * "/f" and by "../../f", both links inside, ".." stopping at the root, the
 * world outside gone; a child of fork inside too; an exec of a static copy
 * of itself inside; a chroot inside the chroot; getcwd ENOENT for a chroot
 * without chdir. Prints "CR OK/NO ...", the last line "CR FINE TUTTO" or
 * "CR FINE n NO". The same on Linux (as root).
 * ============================================================================= */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

static int g_no;

static void esito(int ok, const char *cosa)
{
    printf("CR %s %s\n", ok ? "OK" : "NO", cosa);
    if (!ok) g_no++;
}

/* the file's first line is `atteso` */
static int legge(const char *p, const char *atteso)
{
    char b[64];
    int  fd = open(p, O_RDONLY), n;

    if (fd < 0) return 0;
    n = (int)read(fd, b, sizeof(b) - 1);
    close(fd);
    if (n <= 0) return 0;
    b[n] = '\0';
    if (b[n - 1] == '\n') b[n - 1] = '\0';
    return strcmp(b, atteso) == 0;
}

static int scrivi(const char *p, const char *testo)
{
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);

    if (fd < 0) return 0;
    if (write(fd, testo, strlen(testo)) != (ssize_t)strlen(testo)) { close(fd); return 0; }
    return close(fd) == 0;
}

/* the checks made from inside the jail; 0 if all passed */
static int dentro(void)
{
    char        cwd[256];
    DIR        *d;
    struct dirent *e;
    int         visti = 0;
    struct stat st;

    esito(getcwd(cwd, sizeof(cwd)) && strcmp(cwd, "/") == 0, "getcwd = /");
    esito(legge("/f", "dentro"), "/f si legge");
    esito(legge("f", "dentro"), "f (relativo) si legge");
    esito(legge("../../f", "dentro"), "../../f si ferma alla radice");
    esito(legge("/../../../f", "dentro"), "/../../../f si ferma alla radice");
    esito(legge("/ass", "dentro"), "collegamento assoluto /f: dentro");
    esito(legge("/rel", "dentro"), "collegamento ../../../../f: dentro");
    esito(stat("/fuori.txt", &st) != 0 && errno == ENOENT, "il file di fuori non c'e'");
    esito(stat("/../fuori.txt", &st) != 0 && errno == ENOENT, "/../fuori.txt non c'e'");
    if ((d = opendir("/")) != NULL) {
        while ((e = readdir(d)) != NULL)
            if (!strcmp(e->d_name, "f") || !strcmp(e->d_name, "ass") || !strcmp(e->d_name, "rel")) visti++;
        closedir(d);
    }
    esito(visti == 3, "readdir(\"/\") mostra la gabbia");
    esito((mkdir("/nuova", 0755) == 0 || errno == EEXIST) && stat("/nuova", &st) == 0 && S_ISDIR(st.st_mode), "mkdir /nuova dentro");
    esito(chdir("/nuova") == 0 && getcwd(cwd, sizeof(cwd)) && strcmp(cwd, "/nuova") == 0, "chdir /nuova, getcwd /nuova");
    esito(chdir("..") == 0 && getcwd(cwd, sizeof(cwd)) && strcmp(cwd, "/") == 0, "chdir .. torna a /");
    esito(chdir("..") == 0 && getcwd(cwd, sizeof(cwd)) && strcmp(cwd, "/") == 0, "chdir .. dalla radice resta /");
    return g_no;
}

int main(int argc, char **argv)
{
    char base[256], gabbia[300], p[400], cwd[256];
    int  st;
    pid_t f;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 1 && strcmp(argv[1], "--dentro") == 0) {   /* the exec'd copy */
        int n = dentro();
        printf("CR FIGLIO %d\n", n);
        return n ? 1 : 0;
    }
    if (argc < 2) { fprintf(stderr, "uso: chrootprova DIR\n"); return 2; }
    snprintf(base, sizeof(base), "%s/cr", argv[1]);
    snprintf(gabbia, sizeof(gabbia), "%s/gabbia", base);
    mkdir(base, 0755);
    mkdir(gabbia, 0755);
    snprintf(p, sizeof(p), "%s/f", gabbia);          esito(scrivi(p, "dentro\n"), "gabbia/f scritto");
    snprintf(p, sizeof(p), "%s/fuori.txt", base);    scrivi(p, "fuori\n");
    snprintf(p, sizeof(p), "%s/ass", gabbia);        unlink(p); esito(symlink("/f", p) == 0, "collegamento ass -> /f");
    snprintf(p, sizeof(p), "%s/rel", gabbia);        unlink(p); esito(symlink("../../../../f", p) == 0, "collegamento rel -> ../../../../f");
    /* the copy of this program, for the exec inside */
    {
        char buf[65536];
        /* argv[0], not /proc/self/exe: on EX-OS that is a text file with
         * the path, not a link to the program (kernel/fs/procfs.c) */
        int  a = open(argv[0], O_RDONLY), b2;
        ssize_t n;

        snprintf(p, sizeof(p), "%s/me", gabbia);
        b2 = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0755);
        while (a >= 0 && b2 >= 0 && (n = read(a, buf, sizeof(buf))) > 0) write(b2, buf, (size_t)n);
        if (a >= 0) close(a);
        if (b2 >= 0) close(b2);
    }

    /* access(2) (SYS_ACCESS, 0.397): vsftpd's pre-login process, user ftp
     * chrooted into a 0555 folder of root's, must hear EACCES for W_OK */
    {
        char vuota[400], segreto[400], testo[400];

        snprintf(vuota, sizeof(vuota), "%s/vuota", base);
        snprintf(segreto, sizeof(segreto), "%s/segreto", base);
        snprintf(testo, sizeof(testo), "%s/testo", base);
        mkdir(vuota, 0555);
        chmod(vuota, 0555);
        scrivi(segreto, "no\n"); chmod(segreto, 0600);
        scrivi(testo, "si\n");   chmod(testo, 0644);
        esito(access(vuota, W_OK) == 0, "root: W_OK su 0555 si'");
        esito(access(testo, X_OK) == -1 && errno == EACCES, "root: X_OK su 0644 EACCES");
        esito(access(testo, 8) == -1 && errno == EINVAL, "modo 8: EINVAL");
        snprintf(p, sizeof(p), "%s/nessuno", base);
        esito(access(p, F_OK) == -1 && errno == ENOENT, "F_OK su niente: ENOENT");
        f = fork();
        if (f == 0) {
            int n0 = g_no;

            if (setuid(1000) != 0) _exit(99);
            esito(access(vuota, W_OK) == -1 && errno == EACCES, "utente: W_OK su 0555 di root EACCES");
            esito(access(vuota, R_OK | X_OK) == 0, "utente: R_OK|X_OK su 0555 si'");
            esito(access(segreto, R_OK) == -1 && errno == EACCES, "utente: R_OK su 0600 di root EACCES");
            esito(access(segreto, F_OK) == 0, "utente: F_OK su 0600 di root si'");
            esito(access(testo, R_OK) == 0 && access(testo, W_OK) == -1, "utente: 0644 di root, R si', W no");
            _exit(g_no - n0);
        }
        waitpid(f, &st, 0);
        if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) g_no++;
        /* vsftpd's own sequence: chroot as root, then the user, then "/" */
        f = fork();
        if (f == 0) {
            if (chdir(vuota) != 0 || chroot(".") != 0 || setuid(1000) != 0) _exit(99);
            _exit(access("/", W_OK) == -1 && errno == EACCES ? 0 : 1);
        }
        waitpid(f, &st, 0);
        esito(WIFEXITED(st) && WEXITSTATUS(st) == 0, "come vsftpd: chroot 0555, utente, access(\"/\", W_OK) EACCES");
    }

    /* refusals */
    f = fork();
    if (f == 0) {
        if (setuid(1000) != 0) _exit(3);
        _exit(chroot(gabbia) == -1 && errno == EPERM ? 0 : 1);
    }
    waitpid(f, &st, 0);
    esito(WIFEXITED(st) && WEXITSTATUS(st) == 0, "un utente: EPERM");
    snprintf(p, sizeof(p), "%s/f", gabbia);
    esito(chroot(p) == -1 && errno == ENOTDIR, "su un file: ENOTDIR");
    snprintf(p, sizeof(p), "%s/nessuno", gabbia);
    esito(chroot(p) == -1 && errno == ENOENT, "su niente: ENOENT");

    /* chroot without chdir: the directory is outside, getcwd says so */
    f = fork();
    if (f == 0) {
        if (chdir(base) != 0 || chroot(gabbia) != 0) _exit(3);
        _exit(getcwd(cwd, sizeof(cwd)) == NULL && errno == ENOENT ? 0 : 1);
    }
    waitpid(f, &st, 0);
    esito(WIFEXITED(st) && WEXITSTATUS(st) == 0, "chroot senza chdir: getcwd ENOENT");

    /* as vsftpd: chdir(dir), chroot(".") */
    esito(chdir(gabbia) == 0 && chroot(".") == 0, "chdir + chroot(\".\")");
    dentro();

    f = fork();
    if (f == 0) {
        int n0 = g_no;
        esito(legge("/f", "dentro") && legge("/ass", "dentro"), "il figlio di fork e' dentro");
        _exit(g_no > n0 ? 1 : 0);
    }
    waitpid(f, &st, 0);
    if (!(WIFEXITED(st) && WEXITSTATUS(st) == 0)) g_no++;

    f = fork();
    if (f == 0) {
        execl("/me", "me", "--dentro", (char *)NULL);
        _exit(4);
    }
    waitpid(f, &st, 0);
    esito(WIFEXITED(st) && WEXITSTATUS(st) == 0, "exec di /me dentro la gabbia");

    /* a chroot inside the chroot */
    mkdir("/sotto", 0755);
    scrivi("/sotto/g", "sotto\n");
    esito(chdir("/sotto") == 0 && chroot(".") == 0, "chroot dentro il chroot");
    esito(legge("/g", "sotto") && !legge("/f", "dentro"), "la seconda gabbia vede solo se'");
    esito(getcwd(cwd, sizeof(cwd)) && strcmp(cwd, "/") == 0, "getcwd = / nella seconda");

    if (g_no) printf("CR FINE %d NO\n", g_no);
    else      printf("CR FINE TUTTO\n");
    return g_no ? 1 : 0;
}
