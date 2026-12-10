/* =============================================================================
 * tools/prove/umaskprova.c - umask, the mode of open/mkdir/mkfifo, fchmod and
 * fchown on files (kernel 0.388)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * umaskprova DIR (an ext2/3/4 folder, as root): lines "UM ok"/"UM MALE",
 * then "UM FINE TUTTO" or "UM FINE CON ERRORI". It passes on Linux too. It
 * leaves DIR/privato (0600) and DIR/cartella (0750) for a check from outside.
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

static void esito(int ok, const char *cosa, long v)
{
    printf("UM %s %s (%lo)\n", ok ? "ok  " : "MALE", cosa, v);
    if (!ok) g_male++;
}

static const char *in(const char *nome, char *p)
{
    snprintf(p, 512, "%s/%s", g_dir, nome);
    return p;
}

static unsigned modo_di(const char *p)
{
    struct stat st;

    return stat(p, &st) == 0 ? (unsigned)(st.st_mode & 07777) : 0xFFFFu;
}

int main(int argc, char **argv)
{
    char        a[512], b[512];
    mode_t      prima;
    int         fd, st;
    pid_t       f;
    struct stat s;

    snprintf(g_dir, sizeof(g_dir), "%s", argc > 1 ? argv[1] : ".");

    prima = umask(027);
    esito(prima == 022, "la umask di partenza e' 022", prima);
    esito(umask(027) == 027, "umask la ricorda", 027);

    unlink(in("f640", a));
    fd = open(a, O_CREAT | O_WRONLY | O_EXCL, 0666);
    close(fd);
    esito(modo_di(a) == 0640, "open(0666) con umask 027: 0640", modo_di(a));
    rmdir(in("d750", a));
    mkdir(a, 0777);
    esito(modo_di(a) == 0750, "mkdir(0777) con umask 027: 0750", modo_di(a));
    rmdir(a);

    unlink(in("tubo", a));
    mkfifo(a, 0666);
    esito(modo_di(a) == 0640, "mkfifo(0666) con umask 027: 0640", modo_di(a));
    unlink(a);

    umask(0);
    unlink(in("privato", a));
    fd = open(a, O_CREAT | O_WRONLY | O_EXCL, 0600);
    esito(modo_di(a) == 0600, "open(0600) con umask 0: 0600", modo_di(a));
    esito(fchmod(fd, 0640) == 0 && modo_di(a) == 0640, "fchmod(0640) del file aperto", modo_di(a));
    esito(fchmod(fd, 0600) == 0 && modo_di(a) == 0600, "fchmod(0600) di nuovo", modo_di(a));
    esito(fchown(fd, (uid_t)-1, (gid_t)-1) == 0, "fchown(-1, -1): niente cambia", 0);
    if (getuid() == 0) {
        esito(fchown(fd, 1000, (gid_t)-1) == 0 && stat(a, &s) == 0 && s.st_uid == 1000 && s.st_gid == 0,
              "fchown(1000, -1) da root: il proprietario, il gruppo resta", s.st_uid);
        esito(fchown(fd, 0, 0) == 0 && stat(a, &s) == 0 && s.st_uid == 0, "fchown(0, 0) di nuovo", s.st_uid);
    }
    close(fd);

    unlink(in("creat", b));
    umask(077);
    fd = creat(b, 0666);
    close(fd);
    esito(modo_di(b) == 0600, "creat(0666) con umask 077: 0600", modo_di(b));
    unlink(b);

    /* fork keeps it; the child's change stays in the child */
    umask(022);
    f = fork();
    if (f == 0) {
        mode_t m = umask(0);

        _exit(m == 022 ? 0 : 1);
    }
    waitpid(f, &st, 0);
    esito(WIFEXITED(st) && WEXITSTATUS(st) == 0, "il figlio di fork ha la stessa umask", st);
    esito(umask(022) == 022, "quella del padre non cambia", 022);

    rmdir(in("cartella", a));
    umask(027);
    mkdir(a, 0777);
    umask(022);

    /* an existing file keeps its mode: O_CREAT without O_EXCL does not
     * touch it */
    fd = open(in("privato", a), O_CREAT | O_WRONLY, 0666);
    close(fd);
    esito(modo_di(a) == 0600, "O_CREAT su un file che c'e': il modo resta", modo_di(a));

    printf(g_male ? "UM FINE CON ERRORI\n" : "UM FINE TUTTO\n");
    return g_male ? 1 : 0;
}
