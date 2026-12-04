/*
 * tools/prove/collegamentiprova.c - symbolic and hard links (kernel 0.382,
 * voce 144, the user's choice: real links)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     collegamentiprova prima <dir>     the links Linux made (mke2fs -d) and
 *                                       the ones made here; prepares <dir>/rm
 *     collegamentiprova dopo <dir>      after `rm -r <dir>/rm/x` and tar:
 *                                       the target of a link is untouched
 *
 * One line "CL OK n. ..." or "CL NO n. ..." per check, "CL FINE TUTTO" if all
 * went well. Run by tools/prova_collegamenti.sh, which lays out on the host:
 *   linux/file.txt ("ciao dal disco\n"), linux/veloce -> file.txt,
 *   linux/lento -> <a target over 60 bytes>, linux/cartella -> sotto,
 *   linux/sotto/dentro.txt, linux/rotto -> non-c-e, linux/giro1 <-> giro2,
 *   linux/su -> ../linux/file.txt, linux/cd -> /bin
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <limits.h>
#include <sys/stat.h>

static int g_male;

static void esito(int n, int ok, const char *cosa)
{
    printf("CL %s %d. %s", ok ? "OK" : "NO", n, cosa);
    if (!ok) { printf(" (errno %d)", errno); g_male = 1; }
    printf("\n");
    fflush(stdout);
}

static int legge(const char *p, char *buf, int n)
{
    int fd = open(p, O_RDONLY), r;

    if (fd < 0) return -1;
    r = (int)read(fd, buf, (size_t)n - 1);
    close(fd);
    if (r >= 0) buf[r] = 0;
    return r;
}

static int scrive(const char *p, const char *testo)
{
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644), r;

    if (fd < 0) return -1;
    r = (int)write(fd, testo, strlen(testo));
    close(fd);
    return r;
}

static int legge_link(const char *p, char *buf, int n)
{
    ssize_t r = readlink(p, buf, (size_t)n - 1);

    if (r >= 0) buf[r] = 0;
    return (int)r;
}

#define LUNGO "un/bersaglio/molto/lungo/che/non/entra/nei/sessanta/byte/dell/inode/file.txt"

static int prima(const char *d)
{
    char p[300], q[300], b[300];
    struct stat st;
    int fd;

    /* 1-9: what Linux made */
    snprintf(p, sizeof(p), "%s/linux/veloce", d);
    esito(1, legge(p, b, sizeof(b)) > 0 && strcmp(b, "ciao dal disco\n") == 0, "un link veloce di Linux si apre e si legge");
    esito(2, lstat(p, &st) == 0 && S_ISLNK(st.st_mode) && st.st_size == 8, "lstat: S_ISLNK e la lunghezza del bersaglio");
    esito(3, stat(p, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == 15, "stat segue il link");
    esito(4, legge_link(p, b, sizeof(b)) == 8 && strcmp(b, "file.txt") == 0, "readlink");
    snprintf(p, sizeof(p), "%s/linux/lento", d);
    esito(5, legge_link(p, b, sizeof(b)) == (int)strlen(LUNGO) && strcmp(b, LUNGO) == 0, "readlink di un link lento (oltre 60 byte)");
    snprintf(p, sizeof(p), "%s/linux/cartella/dentro.txt", d);
    esito(6, legge(p, b, sizeof(b)) > 0 && strcmp(b, "dentro\n") == 0, "un link a cartella in mezzo al percorso");
    snprintf(p, sizeof(p), "%s/linux/rotto", d);
    errno = 0;
    esito(7, stat(p, &st) != 0 && errno == ENOENT && lstat(p, &st) == 0 && S_ISLNK(st.st_mode), "link rotto: stat ENOENT, lstat lo vede");
    snprintf(p, sizeof(p), "%s/linux/giro1", d);
    errno = 0;
    esito(8, stat(p, &st) != 0 && errno == ELOOP, "giro1 -> giro2 -> giro1: ELOOP");
    snprintf(p, sizeof(p), "%s/linux/su", d);
    esito(9, legge(p, b, sizeof(b)) > 0 && strcmp(b, "ciao dal disco\n") == 0, "bersaglio relativo con ..");
    snprintf(p, sizeof(p), "%s/linux/cd/sh", d);
    esito(10, stat(p, &st) == 0 && S_ISREG(st.st_mode), "un link verso un altro volume (/bin)");

    /* 11-17: made here */
    snprintf(p, sizeof(p), "%s/mio", d);
    mkdir(p, 0755);
    snprintf(p, sizeof(p), "%s/mio/dati.txt", d);
    scrive(p, "dati miei\n");
    snprintf(q, sizeof(q), "%s/mio/corto", d);
    esito(11, symlink("dati.txt", q) == 0 && legge(q, b, sizeof(b)) > 0 && strcmp(b, "dati miei\n") == 0,
          "symlink veloce creato qui, letto attraverso");
    snprintf(q, sizeof(q), "%s/mio/lungo", d);
    esito(12, symlink(LUNGO, q) == 0 && legge_link(q, b, sizeof(b)) == (int)strlen(LUNGO) && strcmp(b, LUNGO) == 0,
          "symlink lento creato qui");
    snprintf(q, sizeof(q), "%s/mio/corto", d);
    errno = 0;
    esito(13, symlink("altro", q) != 0 && errno == EEXIST, "symlink su un nome preso: EEXIST");
    errno = 0;
    fd = open(q, O_RDONLY | O_NOFOLLOW);
    esito(14, fd < 0 && errno == ELOOP, "O_NOFOLLOW su un link: ELOOP");
    if (fd >= 0) close(fd);
    errno = 0;
    fd = open(q, O_WRONLY | O_CREAT | O_EXCL, 0644);
    esito(15, fd < 0 && errno == EEXIST, "O_CREAT|O_EXCL su un link: EEXIST");
    if (fd >= 0) close(fd);
    snprintf(p, sizeof(p), "%s/mio/rinominato", d);
    esito(16, rename(q, p) == 0 && lstat(p, &st) == 0 && S_ISLNK(st.st_mode) && legge(p, b, sizeof(b)) > 0,
          "rename di un link sposta il link");
    snprintf(q, sizeof(q), "%s/mio/dati.txt", d);
    esito(17, unlink(p) == 0 && lstat(p, &st) != 0 && stat(q, &st) == 0, "unlink del link lascia il bersaglio");

    /* 18-21: hard links */
    snprintf(p, sizeof(p), "%s/mio/secondo", d);
    esito(18, link(q, p) == 0 && stat(q, &st) == 0 && st.st_nlink == 2, "link: due nomi, nlink 2");
    scrive(p, "scritto dal secondo\n");
    esito(19, legge(q, b, sizeof(b)) > 0 && strcmp(b, "scritto dal secondo\n") == 0, "scritto da un nome, letto dall'altro");
    esito(20, unlink(q) == 0 && legge(p, b, sizeof(b)) > 0 && stat(p, &st) == 0 && st.st_nlink == 1,
          "tolto un nome, l'altro resta con i dati");
    snprintf(q, sizeof(q), "%s/mio", d);
    snprintf(p, sizeof(p), "%s/mio/cartella2", d);
    errno = 0;
    esito(21, link(q, p) != 0 && errno == EPERM, "link a una cartella: EPERM");

    /* 22-26: around the edges */
    {
        DIR *dd;
        struct dirent *e;
        int visto = 0;

        snprintf(p, sizeof(p), "%s/linux", d);
        dd = opendir(p);
        while (dd && (e = readdir(dd)) != NULL)
            if (strcmp(e->d_name, "veloce") == 0 && e->d_type == DT_LNK) visto = 1;
        if (dd) closedir(dd);
        esito(22, visto, "readdir: d_type DT_LNK");
    }
    snprintf(p, sizeof(p), "%s/linux/cartella/../veloce", d);
    {
        char *r = realpath(p, NULL);
        char  atteso[300];

        snprintf(atteso, sizeof(atteso), "%s/linux/file.txt", d);
        esito(23, r && strcmp(r, atteso) == 0, "realpath risolve i link");
        if (r) printf("   realpath: %s\n", r);
        free(r);
    }
    snprintf(p, sizeof(p), "%s/linux/cartella/nuova", d);
    snprintf(q, sizeof(q), "%s/linux/sotto/nuova", d);
    esito(24, mkdir(p, 0755) == 0 && stat(q, &st) == 0 && S_ISDIR(st.st_mode), "mkdir attraverso un link a cartella");
    snprintf(p, sizeof(p), "%s/linux/cartella", d);
    errno = 0;
    esito(25, rmdir(p) != 0 && errno == ENOTDIR, "rmdir di un link a cartella: ENOTDIR");
    snprintf(p, sizeof(p), "%s/linux/veloce", d);
    esito(26, fstatat(AT_FDCWD, p, &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISLNK(st.st_mode) &&
              fstatat(AT_FDCWD, p, &st, 0) == 0 && S_ISREG(st.st_mode), "fstatat con e senza AT_SYMLINK_NOFOLLOW");

    /* for `rm -r` and tar: rm/x/l -> ../tenere, rm/tenere/importante.txt */
    snprintf(p, sizeof(p), "%s/rm", d);           mkdir(p, 0755);
    snprintf(p, sizeof(p), "%s/rm/x", d);         mkdir(p, 0755);
    snprintf(p, sizeof(p), "%s/rm/tenere", d);    mkdir(p, 0755);
    snprintf(p, sizeof(p), "%s/rm/tenere/importante.txt", d);
    scrive(p, "non toccare\n");
    snprintf(p, sizeof(p), "%s/rm/x/l", d);
    esito(27, symlink("../tenere", p) == 0, "preparato rm/x/l -> ../tenere");
    return g_male;
}

static int dopo(const char *d)
{
    char p[300], b[300];
    struct stat st;

    snprintf(p, sizeof(p), "%s/rm/tenere/importante.txt", d);
    esito(28, legge(p, b, sizeof(b)) > 0 && strcmp(b, "non toccare\n") == 0, "rm -r non entra nel link: il bersaglio c'e'");
    snprintf(p, sizeof(p), "%s/rm/x", d);
    esito(29, lstat(p, &st) != 0, "rm -r ha tolto la cartella col link");
    snprintf(p, sizeof(p), "%s/estratto/mio/lungo", d);       /* "corto" went at 16-17 */
    esito(30, lstat(p, &st) == 0 && S_ISLNK(st.st_mode) && legge_link(p, b, sizeof(b)) == (int)strlen(LUNGO) &&
              strcmp(b, LUNGO) == 0, "tar: il link esce come link");
    return g_male;
}

int main(int argc, char **argv)
{
    int r;

    if (argc < 3) { printf("uso: collegamentiprova prima|dopo cartella\n"); return 2; }
    r = strcmp(argv[1], "dopo") == 0 ? dopo(argv[2]) : prima(argv[2]);
    if (!r && strcmp(argv[1], "dopo") == 0) printf("CL FINE TUTTO\n");
    return r;
}
