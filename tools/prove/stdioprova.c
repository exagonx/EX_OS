/* =============================================================================
 * tools/prove/stdioprova.c - fopen's whole mode string and freopen keeping
 * its descriptor (voce 180 A and B)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * stdioprova DIR (a writable folder): lines "SP ok"/"SP MALE", then
 * "SP FINE TUTTO" or "SP FINE CON ERRORI". It passes on Linux too (the
 * reference). It leaves DIR/figlio.txt: what a child wrote on descriptor 2
 * after freopen(stderr).
 * ============================================================================= */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>

static int  g_male = 0;
static char g_dir[256];

static void esito(int ok, const char *cosa)
{
    printf("SP %s %s\n", ok ? "ok  " : "MALE", cosa);
    fflush(stdout);
    if (!ok) g_male++;
}

static const char *in(const char *nome)
{
    static char p[4][512];
    static int  k;
    k = (k + 1) & 3;
    snprintf(p[k], sizeof p[k], "%s/%s", g_dir, nome);
    return p[k];
}

/* the whole content of a file, at most 255 bytes */
static const char *leggi(const char *p)
{
    static char b[256];
    int fd = open(p, O_RDONLY), n;
    b[0] = 0;
    if (fd < 0) return "(non c'e')";
    n = (int)read(fd, b, sizeof b - 1);
    b[n > 0 ? n : 0] = 0;
    close(fd);
    return b;
}

static void scrivi(const char *p, const char *s)
{
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) { if (write(fd, s, strlen(s)) < 0) { } close(fd); }
}

int main(int argc, char **argv)
{
    FILE *f;
    char  b[64];
    int   fd, st;

    if (argc < 2) { fprintf(stderr, "uso: stdioprova DIR\n"); return 2; }
    snprintf(g_dir, sizeof g_dir, "%s", argv[1]);

    /* --- A: the mode string ------------------------------------------------ */
    scrivi(in("rb"), "abcdef");
    f = fopen(in("rb"), "rb+");
    esito(f != NULL, "fopen rb+ apre");
    if (f) {
        esito(fputs("XY", f) >= 0 && fflush(f) == 0, "rb+: scrive");
        fclose(f);
    }
    esito(strcmp(leggi(in("rb")), "XYcdef") == 0, "rb+: il file e' XYcdef");

    f = fopen(in("wb"), "wb+");
    esito(f != NULL, "fopen wb+ apre");
    if (f) {
        fputs("ciao", f); rewind(f);
        esito(fgets(b, sizeof b, f) && strcmp(b, "ciao") == 0, "wb+: rilegge quel che ha scritto");
        fclose(f);
    }

    scrivi(in("ab"), "uno");
    f = fopen(in("ab"), "ab+");
    esito(f != NULL, "fopen ab+ apre");
    if (f) {
        fputs("due", f); fflush(f); rewind(f);
        esito(fgets(b, sizeof b, f) && strcmp(b, "unodue") == 0, "ab+: accoda e rilegge");
        fclose(f);
    }

    f = fopen(in("rb"), "r+b");
    esito(f != NULL && fputc('Z', f) == 'Z' && fclose(f) == 0, "r+b scrive ancora");
    esito(leggi(in("rb"))[0] == 'Z', "r+b: il primo byte e' Z");

    f = fopen(in("rb"), "rb");
    esito(f != NULL && fputc('Q', f) == EOF, "rb: scrivere fallisce");
    if (f) fclose(f);

    f = fopen(in("rb"), "rt");
    esito(f != NULL, "rt (lettere sconosciute saltate) apre");
    if (f) fclose(f);

    errno = 0;
    f = fopen(in("rb"), "wx");
    esito(f == NULL && errno == EEXIST, "wx su un file che c'e': EEXIST");
    if (f) fclose(f);
    unlink(in("nuovo"));
    f = fopen(in("nuovo"), "wbx");
    esito(f != NULL, "wbx su un nome nuovo: apre");
    if (f) fclose(f);

    f = fopen(in("rb"), "re");
    esito(f != NULL && (fcntl(fileno(f), F_GETFD) & FD_CLOEXEC), "re: FD_CLOEXEC acceso");
    if (f) fclose(f);
    f = fopen(in("rb"), "r");
    esito(f != NULL && !(fcntl(fileno(f), F_GETFD) & FD_CLOEXEC), "r: FD_CLOEXEC spento");
    if (f) fclose(f);

    errno = 0;
    f = fopen(in("rb"), "q");
    esito(f == NULL && errno == EINVAL, "q: EINVAL");
    if (f) fclose(f);

    fd = open(in("rb"), O_RDWR);
    f = fd >= 0 ? fdopen(fd, "rb+") : NULL;
    esito(f != NULL && fputc('W', f) == 'W' && fclose(f) == 0, "fdopen rb+ scrive");
    esito(leggi(in("rb"))[0] == 'W', "fdopen rb+: il primo byte e' W");

    /* --- B: freopen -------------------------------------------------------- */
    {
        int salvo = dup(2);
        pid_t p;

        unlink(in("figlio.txt"));
        f = freopen(in("figlio.txt"), "w", stderr);
        esito(f == stderr, "freopen su stderr rende stderr");
        esito(fileno(stderr) == 2, "freopen: stderr resta sul descrittore 2");
        fputs("dal-padre ", stderr);
        fflush(stderr);
        p = fork();
        if (p == 0) {
            if (write(2, "dal-figlio", 10) < 0) { }
            _exit(0);
        }
        waitpid(p, &st, 0);
        esito(strcmp(leggi(in("figlio.txt")), "dal-padre dal-figlio") == 0,
              "freopen: padre e figlio scrivono nel file");
        dup2(salvo, 2);
        close(salvo);
    }

    scrivi(in("vecchio"), "vecchio");
    f = fopen(in("vecchio"), "r");
    fd = f ? fileno(f) : -1;
    errno = 0;
    esito(f && freopen(in("non/esiste/proprio"), "r", f) == NULL && errno == ENOENT,
          "freopen su un percorso che non c'e': NULL e ENOENT");
    esito(fd >= 0 && fcntl(fd, F_GETFD) < 0, "freopen fallito: il descrittore vecchio e' chiuso");

    f = fopen(in("vecchio"), "r+");
    esito(f && freopen(NULL, "a", f) == f, "freopen(NULL, \"a\"): stesso file");
    if (f) {
        esito(fcntl(fileno(f), F_GETFL) & O_APPEND, "freopen(NULL, \"a\"): O_APPEND acceso");
        fputs("+", f);
        fclose(f);
    }
    esito(strcmp(leggi(in("vecchio")), "vecchio+") == 0, "freopen(NULL, \"a\"): accoda");


    printf("SP FINE %s\n", g_male ? "CON ERRORI" : "TUTTO");
    return g_male ? 1 : 0;
}
