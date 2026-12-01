/*
 * tools/prove/dirfdprova.c - directory descriptors and the *at functions
 * (1 December 2026, voce 144: boost filesystem in LibreOffice, CPython)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     dirfdprova <a writable directory>
 *
 * One line "DF OK n. ..." or "DF NO n. ..." per check, "DF FINE TUTTO" if
 * all went well. Run by tools/prova_dirfd.sh.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>

static int g_male;

static void esito(int n, int ok, const char *cosa)
{
    printf("DF %s %d. %s", ok ? "OK" : "NO", n, cosa);
    if (!ok) { printf(" (errno %d)", errno); g_male = 1; }
    printf("\n");
}

static int in_elenco(DIR *d, const char *nome)
{
    struct dirent *e;
    int trovato = 0;

    while ((e = readdir(d)) != NULL)
        if (strcmp(e->d_name, nome) == 0) trovato = 1;
    return trovato;
}

int main(int argc, char **argv)
{
    char base[400], lungo[400], cwd[400];
    struct stat st;
    int fd, f, d2, r;
    DIR *d;

    if (argc < 2) { printf("uso: dirfdprova cartella\n"); return 2; }
    snprintf(base, sizeof(base), "%s/df", argv[1]);
    mkdir(base, 0755);

    /* 1. O_DIRECTORY on a directory, ENOTDIR on a file */
    fd = open(base, O_RDONLY | O_DIRECTORY);
    esito(1, fd >= 0, "open O_DIRECTORY di una cartella");
    f = open(argv[0], O_RDONLY | O_DIRECTORY);
    esito(2, f < 0 && errno == ENOTDIR, "open O_DIRECTORY di un file: ENOTDIR");

    /* 3. mkdirat, openat with O_CREAT, write */
    r = mkdirat(fd, "sub", 0755);
    f = openat(fd, "sub/f", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    esito(3, r == 0 && f >= 0 && write(f, "ciao!", 5) == 5, "mkdirat e openat O_CREAT");
    if (f >= 0) close(f);

    /* 4. fstatat on a name and AT_EMPTY_PATH on the directory itself */
    r = fstatat(fd, "sub/f", &st, 0);
    esito(4, r == 0 && st.st_size == 5 && S_ISREG(st.st_mode), "fstatat del file (5 byte)");
    r = fstatat(fd, "", &st, AT_EMPTY_PATH);
    esito(5, r == 0 && S_ISDIR(st.st_mode), "fstatat AT_EMPTY_PATH: la cartella");

    /* 6. renameat, faccessat */
    r = renameat(fd, "sub/f", fd, "g");
    esito(6, r == 0 && faccessat(fd, "g", F_OK, 0) == 0 && faccessat(fd, "sub/f", F_OK, 0) < 0,
          "renameat e faccessat");

    /* 7. renameat2 RENAME_NOREPLACE onto a name that is there */
    f = openat(fd, "h", O_WRONLY | O_CREAT, 0644);
    if (f >= 0) close(f);
    r = renameat2(fd, "g", fd, "h", RENAME_NOREPLACE);
    esito(7, r < 0 && errno == EEXIST && faccessat(fd, "g", F_OK, 0) == 0,
          "renameat2 RENAME_NOREPLACE: EEXIST");

    /* 8. a dup outlives the original */
    d2 = dup(fd);
    close(fd);
    f = openat(d2, "g", O_RDONLY);
    {
        char b[8] = {0};
        esito(8, f >= 0 && read(f, b, 5) == 5 && memcmp(b, "ciao!", 5) == 0,
              "dup: openat sulla copia dopo close dell'originale");
    }
    if (f >= 0) close(f);

    /* 9. fchmodat and utimensat on the descriptor */
    {
        struct timespec ts[2] = { { 1000000000, 0 }, { 1000000000, 0 } };
        r = utimensat(d2, "g", ts, 0);
        esito(9, r == 0 && fstatat(d2, "g", &st, 0) == 0 && st.st_mtime == 1000000000 &&
              fchmodat(d2, "g", 0600, 0) == 0, "utimensat e fchmodat sul descrittore");
    }

    /* 10. fchdir, getcwd */
    r = fchdir(d2);
    esito(10, r == 0 && getcwd(cwd, sizeof(cwd)) && strcmp(cwd, base) == 0, "fchdir e getcwd");
    chdir("/");

    /* 11. fdopendir owns the descriptor, dirfd gives it back */
    f = dup(d2);
    d = fdopendir(f);
    esito(11, d && dirfd(d) == f && in_elenco(d, "g") && in_elenco(d, "sub") == 0,
          "fdopendir legge, dirfd rende il descrittore");
    if (d) {
        rewinddir(d);
        esito(12, in_elenco(d, "sub"), "rewinddir e di nuovo l'elenco");
        closedir(d);
    }
    esito(13, fstat(f, &st) < 0 && errno == EBADF, "closedir chiude il descrittore");

    /* 14. dirfd on a DIR from opendir opens one */
    d = opendir(base);
    f = d ? dirfd(d) : -1;
    esito(14, f >= 0 && openat(f, "g", O_RDONLY) >= 0, "dirfd di opendir e openat");
    if (d) closedir(d);

    /* 15. a read-only open of a directory works as one too */
    f = open(base, O_RDONLY);
    esito(15, f >= 0 && fstatat(f, "sub", &st, 0) == 0 && S_ISDIR(st.st_mode),
          "open O_RDONLY di una cartella e fstatat");
    if (f >= 0) close(f);

    /* 16. errors: a file as dirfd, a closed descriptor */
    f = openat(d2, "g", O_RDONLY);
    r = openat(f, "x", O_RDONLY);
    esito(16, r < 0 && errno == ENOTDIR, "openat su un file: ENOTDIR");
    close(f);
    r = openat(f, "x", O_RDONLY);
    esito(17, r < 0 && errno == EBADF, "openat su un descrittore chiuso: EBADF");

    /* 18. unlinkat, AT_REMOVEDIR */
    r = unlinkat(d2, "g", 0) | unlinkat(d2, "h", 0) | unlinkat(d2, "sub", AT_REMOVEDIR);
    esito(18, r == 0 && fstatat(d2, "sub", &st, 0) < 0 && errno == ENOENT,
          "unlinkat e AT_REMOVEDIR");

    /* 19. opendir past the old 256 bytes */
    memset(lungo, 0, sizeof(lungo));
    snprintf(lungo, sizeof(lungo), "%s/", base);
    memset(lungo + strlen(lungo), 'a', 130);
    mkdir(lungo, 0755);
    strcat(lungo, "/");
    memset(lungo + strlen(lungo), 'b', 130);
    r = mkdir(lungo, 0755);
    strcat(lungo, "/c");
    f = open(lungo, O_WRONLY | O_CREAT, 0644);
    if (f >= 0) close(f);
    lungo[strlen(lungo) - 2] = 0;
    d = opendir(lungo);
    esito(19, r == 0 && strlen(lungo) > 256 && d && in_elenco(d, "c"),
          "opendir di un percorso oltre 256 byte");
    if (d) closedir(d);
    close(d2);

    if (!g_male) printf("DF FINE TUTTO\n");
    return g_male;
}
