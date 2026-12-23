/* =============================================================================
 * tools/prove/gruppiprova.c - supplementary groups, ENOTDIR (kernel 0.404)
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     gruppiprova DIR     as root, DIR on a volume with owners;
 *                         "GRU FINE TUTTO" at the end; on Linux too
 * ========================================================================== */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int no;
static void esito(int ok, const char *cosa)
{
    printf("GRU %s %s\n", ok ? "ok" : "NO", cosa);
    if (!ok) { no++; printf("GRU   errno %d\n", errno); }
    fflush(stdout);
}
static int sono(const gid_t *att, int n)
{
    gid_t g[8];
    int   r = getgroups(8, g);
    return r == n && memcmp(g, att, (size_t)n * sizeof(gid_t)) == 0;
}
static int stato_dice(const char *voluto)
{
    char  b[4096], *p, *f;
    int   fd = open("/proc/self/status", O_RDONLY);
    ssize_t n = fd < 0 ? -1 : read(fd, b, sizeof b - 1);
    if (fd >= 0) close(fd);
    if (n <= 0) return 0;
    b[n] = 0;
    if ((p = strstr(b, "Groups:\t")) == 0 || (f = strchr(p, '\n')) == 0) return 0;
    *f = 0;
    return strcmp(p + 8, voluto) == 0;
}
static const gid_t tre[3] = { 50, 200, 3000 };
static void *filo(void *a) { (void)a; return (void *)(long)sono(tre, 3); }
static volatile int via;
static void *filo2(void *a) { (void)a; while (!via) usleep(1000); return (void *)(long)getgroups(0, 0); }

/* the child's exit code: how many NO */
static void figlio(const char *nome, int (*f)(const char *), const char *dir)
{
    int   st = -1;
    pid_t p = fork();
    if (p == 0) _exit(f(dir));
    waitpid(p, &st, 0);
    errno = 0;
    esito(WIFEXITED(st) && WEXITSTATUS(st) == 0, nome);
    if (WIFEXITED(st) && WEXITSTATUS(st)) printf("GRU   punto %d\n", WEXITSTATUS(st));
}
static char f1[300], f2[300], f3[300];
static int utente(const char *dir)
{
    int fd;
    (void)dir;
    if (setgid(1000) || setuid(1000)) return 1;
    if (!sono(tre, 3)) return 2;                                  /* kept after setuid */
    if ((fd = open(f1, O_RDWR)) < 0) return 3;                    /* 0660 root:200 */
    close(fd);
    if (open(f2, O_RDONLY) >= 0 || errno != EACCES) return 4;     /* 0660 root:201 */
    if (access(f1, R_OK | W_OK) != 0) return 5;
    if (setgroups(0, 0) == 0 || errno != EPERM) return 6;
    if (chown(f3, (uid_t)-1, 3000) != 0) return 7;                /* mine, to a group of mine */
    if (chown(f3, (uid_t)-1, 201) == 0 || errno != EPERM) return 8;
    if (chown(f3, 0, (gid_t)-1) == 0 || errno != EPERM) return 9;
    if (chown(f1, (uid_t)-1, 200) == 0 || errno != EPERM) return 10;
    return 0;
}
static int senza(const char *dir)
{
    (void)dir;
    if (setgroups(0, 0) || getgroups(0, 0) != 0) return 1;
    if (setgid(1000) || setuid(1000)) return 2;
    if (open(f1, O_RDONLY) >= 0 || errno != EACCES) return 3;
    return 0;
}
static void crea(char *dove, const char *dir, const char *n, uid_t u, gid_t g)
{
    int fd;
    snprintf(dove, 300, "%s/%s", dir, n);
    unlink(dove);
    fd = open(dove, O_CREAT | O_RDWR, 0660);
    if (fd >= 0) close(fd);
    if (chown(dove, u, g) || chmod(dove, 0660)) printf("GRU   chown %s errno %d\n", dove, errno);
}

int main(int argc, char **argv)
{
    const gid_t disordine[3] = { 3000, 50, 200 };
    gid_t      *tanti, due[2];
    pthread_t   t, t2;
    void       *r = 0, *r2 = 0;
    struct stat s;
    char        p[320], b[8];
    int         i, giusti;

    if (argc > 2 && strcmp(argv[2], "exec") == 0) return sono(tre, 3) ? 42 : 1;
    if (argc < 2) return 2;
    crea(f1, argv[1], "gru1", 0, 200);
    crea(f2, argv[1], "gru2", 0, 201);
    crea(f3, argv[1], "gru3", 1000, 1000);

    pthread_create(&t2, 0, filo2, 0);
    esito(setgroups(3, disordine) == 0 && sono(tre, 3), "setgroups, getgroups in ordine");
    via = 1;
    pthread_join(t2, &r2);
    esito((long)r2 == 3, "vale per un filo gia' nato");
    esito(getgroups(0, 0) == 3 && getgroups(2, due) == -1 && errno == EINVAL, "getgroups con poco posto: EINVAL");
    esito(setgroups(65537, disordine) == -1 && errno == EINVAL, "piu' di 65536: EINVAL");
    esito(setgroups(3, (const gid_t *)8) == -1 && errno == EFAULT && sono(tre, 3), "puntatore sbagliato: EFAULT, niente cambia");
    esito(getgroups(8, (gid_t *)8) == -1 && errno == EFAULT, "getgroups su un puntatore sbagliato: EFAULT");
    esito(stato_dice("50 200 3000 "), "/proc/self/status");
    pthread_create(&t, 0, filo, 0); pthread_join(t, &r);
    esito((long)r == 1, "un filo nuovo li eredita");
    figlio("un utente coi gruppi: file, access, chown", utente, argv[1]);
    figlio("un utente senza gruppi: EACCES", senza, argv[1]);
    { int st = -1; pid_t q = fork();
      if (q == 0) { execl(argv[0], argv[0], argv[1], "exec", (char *)0); _exit(9); }
      waitpid(q, &st, 0); esito(WIFEXITED(st) && WEXITSTATUS(st) == 42, "exec li tiene"); }
    esito(stat(f3, &s) == 0 && s.st_gid == 3000 && s.st_uid == 1000, "il gruppo cambiato dal proprietario");

    tanti = malloc(65536 * sizeof *tanti);
    for (i = 0; i < 65536; i++) tanti[i] = (gid_t)((i * 40503u) & 0xffffu);
    giusti = setgroups(65536, tanti) == 0;
    memset(tanti, 0xff, 65536 * sizeof *tanti);
    giusti = giusti && getgroups(65536, tanti) == 65536;
    for (i = 0; giusti && i < 65536; i++) giusti = tanti[i] == (gid_t)i;
    esito(giusti, "65536 gruppi");
    for (i = 0; i < 400; i++) if (setgroups(65536, tanti)) break;
    esito(i == 400, "400 volte: la memoria torna");
    free(tanti);
    esito(setgroups(0, 0) == 0 && getgroups(0, 0) == 0, "elenco vuoto");
    esito(initgroups("root", 77) == 0 && getgroups(0, 0) >= 1, "initgroups");
    setgroups(0, 0);

    snprintf(p, sizeof p, "%s/x", f1);
    esito(open(p, O_RDONLY) == -1 && errno == ENOTDIR, "open file/x: ENOTDIR");
    esito(open(p, O_RDWR | O_CREAT, 0644) == -1 && errno == ENOTDIR, "open file/x O_CREAT: ENOTDIR");
    esito(stat(p, &s) == -1 && errno == ENOTDIR, "stat");
    esito(access(p, F_OK) == -1 && errno == ENOTDIR, "access");
    esito(mkdir(p, 0755) == -1 && errno == ENOTDIR, "mkdir");
    esito(unlink(p) == -1 && errno == ENOTDIR, "unlink");
    esito(readlink(p, b, sizeof b) == -1 && errno == ENOTDIR, "readlink");
    strcat(p, "/y");
    esito(mkdir(p, 0755) == -1 && errno == ENOTDIR, "mkdir file/x/y: ENOTDIR");
    snprintf(p, sizeof p, "%s/non-c-e/x", argv[1]);
    esito(open(p, O_RDONLY) == -1 && errno == ENOENT, "una cartella che manca: ENOENT");
    unlink(f1); unlink(f2); unlink(f3);
    printf(no ? "GRU FINE %d NO\n" : "GRU FINE TUTTO\n", no);
    return no != 0;
}
