/* =============================================================================
 * tools/exos-esegui/agente.c - the EX-OS side of exos-esegui (D35)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     agente <host> <porta>          (exos-esegui.py starts it in QEMU)
 *
 * A cross build (meson's exe_wrapper: GIMP, gobject-introspection) wants to
 * RUN programs it has just compiled for EX-OS. qemu-user has no EX-OS, so a
 * QEMU with EX-OS stays on and this agent runs them: one TCP connection to
 * the host, one job after the other, never two at once.
 *
 * The host does the thinking (which files, which paths, which environment):
 * every path it sends is already the guest's one, under /disk/m. The agent
 * writes the files, runs the program with its output in two files, then
 * sends back the output, the exit code and every file written during the
 * run under the directories it was told to look at.
 *
 * Records, both ways: one letter, a space, the length in decimal, '\n', then
 * that many bytes. Host -> agent:
 *     F path\0mode\0data    a file (mode in octal); its time is set to 1970,
 *                           so that "written during the run" means mtime
 *                           at or after the start
 *     D path                a directory (made with its parents)
 *     C path                the working directory
 *     A arg                 argv, in order (argv[0] is the program)
 *     E NAME=value          the whole environment, nothing inherited
 *     S path                a directory to look into for written files
 *     G                     go
 * Agent -> host:
 *     H text                hello, once, at connection
 *     O data / R data       standard output / standard error
 *     F path\0data          a file written during the run
 *     X code                exit code (128 + signal when killed)
 *     Z                     end of the job
 * ============================================================================= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <dirent.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define USCITA "/disk/esegui.out"
#define ERRORI "/disk/esegui.err"

static int g_s = -1;

static void muori(const char *cosa)
{
    fprintf(stderr, "agente: %s: %s\n", cosa, strerror(errno));
    exit(1);
}

static void leggi_tutto(void *dst, size_t n)
{
    unsigned char *p = dst;
    while (n) {
        ssize_t r = read(g_s, p, n);
        if (r <= 0) { if (r < 0 && errno == EINTR) continue; fprintf(stderr, "agente: connessione chiusa\n"); exit(0); }
        p += r; n -= (size_t)r;
    }
}

static void scrivi_tutto(const void *src, size_t n)
{
    const unsigned char *p = src;
    while (n) {
        ssize_t r = write(g_s, p, n);
        if (r <= 0) { if (r < 0 && errno == EINTR) continue; muori("scrittura sul socket"); }
        p += r; n -= (size_t)r;
    }
}

/* one record: the letter, and a malloc'ed payload with a '\0' after it */
static int ricevi(char **dati, size_t *len)
{
    char testa[32];
    int i = 0;
    size_t n = 0;
    do {
        leggi_tutto(&testa[i], 1);
    } while (testa[i] != '\n' && ++i < (int)sizeof(testa) - 1);
    if (testa[i] != '\n' || i < 3 || testa[1] != ' ') { fprintf(stderr, "agente: record guasto\n"); exit(1); }
    for (int k = 2; k < i; k++) n = n * 10 + (size_t)(testa[k] - '0');
    *dati = malloc(n + 1);
    if (!*dati) muori("malloc");
    leggi_tutto(*dati, n);
    (*dati)[n] = '\0';
    *len = n;
    return testa[0];
}

static void manda(char tipo, const void *a, size_t na, const void *b, size_t nb)
{
    char testa[32];
    int k = snprintf(testa, sizeof(testa), "%c %lu\n", tipo, (unsigned long)(na + nb));
    scrivi_tutto(testa, (size_t)k);
    if (na) scrivi_tutto(a, na);
    if (nb) scrivi_tutto(b, nb);
}

static void cartelle(const char *percorso)
{
    char p[4096];
    size_t n = strlen(percorso);
    if (n >= sizeof(p)) return;
    memcpy(p, percorso, n + 1);
    for (size_t i = 1; i < n; i++)
        if (p[i] == '/') { p[i] = '\0'; mkdir(p, 0755); p[i] = '/'; }
    mkdir(p, 0755);
}

static void scrivi_file(char *d, size_t n)
{
    char *percorso = d, *modo = d + strlen(d) + 1, *dati = modo + strlen(modo) + 1;
    size_t nd = n - (size_t)(dati - d);
    char *barra = strrchr(percorso, '/');
    struct timeval t[2] = { { 1, 0 }, { 1, 0 } };
    int fd;

    if (barra && barra != percorso) { *barra = '\0'; cartelle(percorso); *barra = '/'; }
    unlink(percorso);
    fd = open(percorso, O_WRONLY | O_CREAT | O_TRUNC, (mode_t)strtoul(modo, NULL, 8));
    if (fd < 0) { fprintf(stderr, "agente: %s: %s\n", percorso, strerror(errno)); return; }
    while (nd) {
        ssize_t r = write(fd, dati, nd);
        if (r <= 0) { fprintf(stderr, "agente: %s: %s\n", percorso, strerror(errno)); break; }
        dati += r; nd -= (size_t)r;
    }
    close(fd);
    chmod(percorso, (mode_t)strtoul(modo, NULL, 8));
    utimes(percorso, t);
}

static void manda_file(char tipo, const char *percorso, int col_nome)
{
    int fd = open(percorso, O_RDONLY);
    struct stat st;
    char *b;
    if (fd < 0 || fstat(fd, &st) < 0) { if (fd >= 0) close(fd); if (!col_nome) manda(tipo, "", 0, "", 0); return; }
    b = malloc((size_t)st.st_size + 1);
    if (!b) muori("malloc");
    size_t fatti = 0;
    while (fatti < (size_t)st.st_size) {
        ssize_t r = read(fd, b + fatti, (size_t)st.st_size - fatti);
        if (r <= 0) break;
        fatti += (size_t)r;
    }
    close(fd);
    if (col_nome) manda(tipo, percorso, strlen(percorso) + 1, b, fatti);
    else manda(tipo, b, fatti, "", 0);
    free(b);
}

/* every regular file under `dir` written at or after `da` */
static void scorri(const char *dir, time_t da, int prof)
{
    DIR *d;
    struct dirent *e;
    char p[4096];
    struct stat st;

    if (prof > 64 || !(d = opendir(dir))) return;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (snprintf(p, sizeof(p), "%s/%s", dir, e->d_name) >= (int)sizeof(p)) continue;
        if (lstat(p, &st) < 0) continue;
        if (S_ISDIR(st.st_mode)) scorri(p, da, prof + 1);
        else if (S_ISREG(st.st_mode) && st.st_mtime >= da) {
            /* ! BACK TO 1970 ONCE SENT: the clock counts seconds, and a job
             * starting in the same second would send it again */
            struct timeval t[2] = { { 1, 0 }, { 1, 0 } };
            manda_file('F', p, 1);
            utimes(p, t);
        }
    }
    closedir(d);
}

int main(int argc, char **argv)
{
    struct sockaddr_in a;

    if (argc != 3) { fprintf(stderr, "uso: agente <host> <porta>\n"); return 2; }
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)atoi(argv[2]));
    if (inet_pton(AF_INET, argv[1], &a.sin_addr) != 1) { fprintf(stderr, "agente: indirizzo %s\n", argv[1]); return 2; }
    for (int tentativo = 0;; tentativo++) {
        g_s = socket(AF_INET, SOCK_STREAM, 0);
        if (g_s < 0) muori("socket");
        if (connect(g_s, (struct sockaddr *)&a, sizeof(a)) == 0) break;
        close(g_s);
        if (tentativo == 120) muori("connect");
        sleep(1);
    }
    manda('H', "EXOS-AGENTE 1", 13, "", 0);
    printf("agente: collegato a %s:%s\n", argv[1], argv[2]);
    fflush(stdout);

    for (;;) {
        char **av = NULL, **ev = NULL, **sc = NULL, *cwd = NULL, *d;
        int na = 0, ne = 0, ns = 0, t;
        size_t n;

        while ((t = ricevi(&d, &n)) != 'G') {
            switch (t) {
            case 'F': scrivi_file(d, n); free(d); break;
            case 'D': cartelle(d); free(d); break;
            case 'C': free(cwd); cwd = d; break;
            case 'A': av = realloc(av, sizeof(char *) * (size_t)(na + 2)); av[na++] = d; av[na] = NULL; break;
            case 'E': ev = realloc(ev, sizeof(char *) * (size_t)(ne + 2)); ev[ne++] = d; ev[ne] = NULL; break;
            case 'S': sc = realloc(sc, sizeof(char *) * (size_t)(ns + 1)); sc[ns++] = d; break;
            default: fprintf(stderr, "agente: record '%c' sconosciuto\n", t); free(d); break;
            }
            if (!av) { av = calloc(1, sizeof(char *)); }
            if (!ev) { ev = calloc(1, sizeof(char *)); }
        }
        free(d);

        posix_spawn_file_actions_t fa;
        pid_t pid;
        int stato = 0, codice;
        time_t inizio = time(NULL) - 1;

        posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_addopen(&fa, 1, USCITA, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        posix_spawn_file_actions_addopen(&fa, 2, ERRORI, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (cwd) { cartelle(cwd); posix_spawn_file_actions_addchdir_np(&fa, cwd); }
        if (na == 0) {
            codice = 127;
            unlink(USCITA); unlink(ERRORI);
        } else if ((errno = posix_spawn(&pid, av[0], &fa, NULL, av, ev)) != 0) {
            FILE *f = fopen(ERRORI, "w");
            unlink(USCITA);
            if (f) { fprintf(f, "exos-esegui: %s: %s\n", av[0], strerror(errno)); fclose(f); }
            codice = 127;
        } else {
            while (waitpid(pid, &stato, 0) < 0 && errno == EINTR) ;
            codice = WIFEXITED(stato) ? WEXITSTATUS(stato) : 128 + WTERMSIG(stato);
        }
        posix_spawn_file_actions_destroy(&fa);

        manda_file('O', USCITA, 0);
        manda_file('R', ERRORI, 0);
        for (int i = 0; i < ns; i++) scorri(sc[i], inizio, 0);
        char c[16];
        int k = snprintf(c, sizeof(c), "%d", codice);
        manda('X', c, (size_t)k, "", 0);
        manda('Z', "", 0, "", 0);

        for (int i = 0; i < na; i++) free(av[i]);
        for (int i = 0; i < ne; i++) free(ev[i]);
        for (int i = 0; i < ns; i++) free(sc[i]);
        free(av); free(ev); free(sc); free(cwd);
    }
}
