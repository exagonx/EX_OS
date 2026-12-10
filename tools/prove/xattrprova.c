/* =============================================================================
 * tools/prove/xattrprova.c - extended attributes (kernel 0.388, D29)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * xattrprova DIR: setxattr, getxattr, listxattr, removexattr and the f/l
 * forms in DIR (an ext2/3/4 folder), as root. Lines "XA ok"/"XA MALE",
 * then "XA FINE TUTTO" or "XA FINE CON ERRORI". It passes on Linux (ext4)
 * too. It leaves DIR/tenuto (the attributes read again from outside) and
 * reads DIR/linux.txt when it is there (user.dalinux, put by debugfs).
 * Also statx, copy_file_range and posix_fadvise (java.base asks them).
 * ============================================================================= */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/xattr.h>

static int g_male = 0;
static char g_dir[256];

static void esito(int ok, const char *cosa, long v)
{
    printf("XA %s %s (%ld)\n", ok ? "ok  " : "MALE", cosa, v);
    if (!ok) g_male++;
}

static const char *in(const char *nome)
{
    static char p[2][512];
    static int k = 0;

    k ^= 1;
    snprintf(p[k], sizeof(p[k]), "%s/%s", g_dir, nome);
    return p[k];
}

/* does the 0-separated list l[0..n) hold name */
static int ha(const char *l, long n, const char *nome)
{
    long i = 0;

    while (i < n) {
        if (strcmp(l + i, nome) == 0) return 1;
        i += (long)strlen(l + i) + 1;
    }
    return 0;
}

static void crea(const char *p)
{
    int fd = open(p, O_CREAT | O_TRUNC | O_WRONLY, 0644);

    if (fd >= 0) { write(fd, "dati\n", 5); close(fd); }
}

int main(int argc, char **argv)
{
    char   b[8192], l[8192], nome[64], lungo[300];
    long   r, n;
    int    i, fd, e;
    char   f[512];                  /* its own: in()'s two buffers rotate */

    snprintf(g_dir, sizeof(g_dir), "%s", argc > 1 ? argv[1] : ".");
    snprintf(f, sizeof(f), "%s", in("prova"));
    crea(f);

    r = setxattr(f, "user.prova", "valore", 6, 0);
    esito(r == 0, "setxattr user.prova", r);
    r = getxattr(f, "user.prova", NULL, 0);
    esito(r == 6, "getxattr con dimensione 0: la lunghezza", r);
    memset(b, 0, sizeof(b));
    r = getxattr(f, "user.prova", b, sizeof(b));
    esito(r == 6 && memcmp(b, "valore", 6) == 0, "getxattr: il valore", r);
    r = getxattr(f, "user.prova", b, 3); e = errno;
    esito(r == -1 && e == ERANGE, "getxattr in 3 byte: ERANGE", e);
    r = setxattr(f, "user.prova", "x", 1, XATTR_CREATE); e = errno;
    esito(r == -1 && e == EEXIST, "XATTR_CREATE su uno che c'e': EEXIST", e);
    r = setxattr(f, "user.manca", "x", 1, XATTR_REPLACE); e = errno;
    esito(r == -1 && e == ENODATA, "XATTR_REPLACE su uno che manca: ENODATA", e);
    r = getxattr(f, "user.manca", b, sizeof(b)); e = errno;
    esito(r == -1 && e == ENODATA, "getxattr di uno che manca: ENODATA", e);
    r = setxattr(f, "user.prova", "un valore nuovo e piu' lungo", 28, XATTR_REPLACE);
    r = r == 0 ? getxattr(f, "user.prova", b, sizeof(b)) : -1;
    esito(r == 28 && memcmp(b, "un valore nuovo e piu' lungo", 28) == 0, "XATTR_REPLACE cambia il valore", r);

    for (i = 0, e = 0; i < 20; i++) {
        char v[16];

        snprintf(nome, sizeof(nome), "user.a%02d", 19 - i);       /* out of order */
        snprintf(v, sizeof(v), "v%d", 19 - i);
        if (setxattr(f, nome, v, strlen(v), 0) != 0) e++;
    }
    esito(e == 0, "20 attributi in disordine", e);
    n = listxattr(f, NULL, 0);
    r = listxattr(f, l, sizeof(l));
    for (i = 0, e = 0; i < 20; i++) {
        snprintf(nome, sizeof(nome), "user.a%02d", i);
        if (!ha(l, r, nome)) e++;
    }
    esito(r > 0 && r == n && e == 0 && ha(l, r, "user.prova"), "listxattr: tutti, la dimensione giusta", r);
    for (i = 0, e = 0; i < 20; i++) {
        char v[16];

        snprintf(nome, sizeof(nome), "user.a%02d", i);
        snprintf(v, sizeof(v), "v%d", i);
        if (getxattr(f, nome, b, sizeof(b)) != (long)strlen(v) || memcmp(b, v, strlen(v))) e++;
    }
    esito(e == 0, "ognuno col suo valore", e);
    r = listxattr(f, l, 10); e = errno;
    esito(r == -1 && e == ERANGE, "listxattr in 10 byte: ERANGE", e);
    r = removexattr(f, "user.a05");
    esito(r == 0, "removexattr user.a05", r);
    r = getxattr(f, "user.a05", b, sizeof(b)); e = errno;
    esito(r == -1 && e == ENODATA, "tolto: ENODATA", e);
    r = removexattr(f, "user.a05"); e = errno;
    esito(r == -1 && e == ENODATA, "tolto di nuovo: ENODATA", e);
    r = getxattr(f, "user.a06", b, sizeof(b));
    esito(r == 2 && memcmp(b, "v6", 2) == 0, "il vicino resta", r);

    r = setxattr(f, "user.vuoto", "", 0, 0);
    r = r == 0 ? getxattr(f, "user.vuoto", b, sizeof(b)) : -1;
    esito(r == 0, "un valore vuoto", r);
    for (i = 0; i < 200; i++) l[i] = (char)(i * 7);
    r = setxattr(f, "user.binario", l, 200, 0);
    r = r == 0 ? getxattr(f, "user.binario", b, sizeof(b)) : -1;
    esito(r == 200 && memcmp(b, l, 200) == 0, "200 byte con zeri e byte alti", r);

    fd = open(f, O_RDWR);
    r = fsetxattr(fd, "user.fd", "da-fd", 5, 0);
    esito(r == 0, "fsetxattr", r);
    r = fgetxattr(fd, "user.fd", b, sizeof(b));
    esito(r == 5 && memcmp(b, "da-fd", 5) == 0, "fgetxattr", r);
    r = flistxattr(fd, l, sizeof(l));
    esito(r > 0 && ha(l, r, "user.fd") && ha(l, r, "user.prova"), "flistxattr", r);
    r = fremovexattr(fd, "user.fd");
    esito(r == 0 && getxattr(f, "user.fd", b, sizeof(b)) == -1, "fremovexattr", r);
    close(fd);

    {
        char *grande = calloc(1, 70000);

        r = setxattr(f, "user.enorme", grande, 65537, 0); e = errno;
        esito(r == -1 && (e == E2BIG || e == ENOSPC), "65537 byte: E2BIG", e);
        r = setxattr(f, "user.grande", grande, 6000, 0); e = errno;
        esito(r == -1 && (e == ENOSPC || e == E2BIG), "6000 byte, piu' di un blocco: ENOSPC", e);
        free(grande);
    }
    r = setxattr(f, "system.exos_prova", "x", 1, 0); e = errno;
    esito(r == -1 && e == EOPNOTSUPP, "system.*: ENOTSUP", e);
    r = setxattr(f, "pippo.x", "x", 1, 0); e = errno;
    esito(r == -1 && e == EOPNOTSUPP, "un prefisso sconosciuto: ENOTSUP", e);
    memset(lungo, 'n', sizeof(lungo)); memcpy(lungo, "user.", 5); lungo[260] = 0;
    r = setxattr(f, lungo, "x", 1, 0); e = errno;
    esito(r == -1 && e == ERANGE, "un nome di 260 caratteri: ERANGE", e);

    if (getuid() == 0) {
        r = setxattr(f, "trusted.fiducia", "t", 1, 0);
        esito(r == 0, "trusted.* da root", r);
        r = setxattr(f, "security.etichetta", "s", 1, 0);
        esito(r == 0, "security.* da root", r);
        r = listxattr(f, l, sizeof(l));
        esito(ha(l, r, "trusted.fiducia") && ha(l, r, "security.etichetta"), "root li vede nella lista", r);
    }

    unlink(in("tubo"));
    if (mkfifo(in("tubo"), 0644) == 0) {
        r = setxattr(in("tubo"), "user.x", "x", 1, 0); e = errno;
        esito(r == -1 && e == EPERM, "user.* su un FIFO: EPERM", e);
        r = getxattr(in("tubo"), "user.x", b, sizeof(b)); e = errno;
        esito(r == -1 && e == ENODATA, "user.* letto su un FIFO: ENODATA", e);
        unlink(in("tubo"));
    } else esito(0, "mkfifo", errno);

    unlink(in("legame"));
    if (symlink("prova", in("legame")) == 0) {
        r = lsetxattr(in("legame"), "user.x", "x", 1, 0); e = errno;
        esito(r == -1 && e == EPERM, "lsetxattr user.* su un collegamento: EPERM", e);
        r = getxattr(in("legame"), "user.prova", b, sizeof(b));
        esito(r == 28, "getxattr attraverso il collegamento", r);
        r = lgetxattr(in("legame"), "user.prova", b, sizeof(b)); e = errno;
        esito(r == -1 && e == ENODATA, "lgetxattr sul collegamento stesso: ENODATA", e);
        unlink(in("legame"));
    } else esito(0, "symlink", errno);

    mkdir(in("cartella"), 0755);
    r = setxattr(in("cartella"), "user.d", "dir", 3, 0);
    r = r == 0 ? getxattr(in("cartella"), "user.d", b, sizeof(b)) : -1;
    esito(r == 3, "una cartella", r);
    removexattr(in("cartella"), "user.d");
    rmdir(in("cartella"));

    /* every attribute away: the block goes (checked from outside on tenuto's
     * neighbour svuotato) */
    crea(in("svuotato"));
    setxattr(in("svuotato"), "user.uno", "1", 1, 0);
    setxattr(in("svuotato"), "user.due", "2", 1, 0);
    removexattr(in("svuotato"), "user.uno");
    removexattr(in("svuotato"), "user.due");
    r = listxattr(in("svuotato"), l, sizeof(l));
    esito(r == 0, "tutti tolti: lista vuota", r);

    if (access(in("linux.txt"), F_OK) == 0) {
        r = getxattr(in("linux.txt"), "user.dalinux", b, sizeof(b));
        esito(r == 13 && memcmp(b, "ciao da linux", 13) == 0, "l'attributo scritto da Linux (nell'inode)", r);
        r = setxattr(in("linux.txt"), "user.daexos", "ciao da ex-os", 13, 0);
        esito(r == 0, "un altro sullo stesso file", r);
        r = listxattr(in("linux.txt"), l, sizeof(l));
        esito(ha(l, r, "user.dalinux") && ha(l, r, "user.daexos"), "tutti e due nella lista", r);
        r = getxattr(in("linux.txt"), "user.dalinux", b, sizeof(b));
        esito(r == 13 && memcmp(b, "ciao da linux", 13) == 0, "quello di Linux c'e' ancora", r);
    }

    r = getxattr("/proc/self/status", "user.x", b, sizeof(b)); e = errno;
    esito(r == -1 && (e == EOPNOTSUPP || e == ENODATA), "/proc: ENOTSUP", e);

    /* statx, copy_file_range, posix_fadvise */
    {
        struct statx sx;
        struct stat  st;
        off64_t      pi = 2, po = 0;
        int          a, b;

        memset(&sx, 0xAA, sizeof(sx));
        r = statx(AT_FDCWD, in("svuotato"), 0, STATX_BASIC_STATS | STATX_BTIME, &sx);
        stat(in("svuotato"), &st);
        esito(r == 0 && (sx.stx_mask & STATX_BASIC_STATS) == STATX_BASIC_STATS &&
              sx.stx_size == (uint64_t)st.st_size && sx.stx_ino == (uint64_t)st.st_ino &&
              sx.stx_mode == st.st_mode && sx.stx_mtime.tv_sec == st.st_mtime,
              "statx: gli stessi valori di stat", r);
        a = open(in("svuotato"), O_RDONLY);
        r = statx(a, "", AT_EMPTY_PATH, STATX_SIZE, &sx);
        esito(r == 0 && sx.stx_size == 5, "statx con AT_EMPTY_PATH su un descrittore", r);
        r = statx(AT_FDCWD, in("manca"), 0, STATX_SIZE, &sx); e = errno;
        esito(r == -1 && e == ENOENT, "statx di uno che manca: ENOENT", e);

        b = open(in("copia"), O_CREAT | O_TRUNC | O_WRONLY, 0644);
        r = copy_file_range(a, &pi, b, &po, 100, 0);
        esito(r == 3 && pi == 5 && po == 3, "copy_file_range: dal byte 2 alla fine, gli spostamenti", r);
        r = copy_file_range(a, NULL, b, NULL, 100, 0);
        esito(r == 5, "copy_file_range con le posizioni dei file", r);
        r = copy_file_range(a, NULL, b, NULL, 100, 0);
        esito(r == 0, "alla fine: 0", r);
        r = copy_file_range(a, NULL, b, NULL, 10, 1); e = errno;
        esito(r == -1 && e == EINVAL, "flags non zero: EINVAL", e);
        close(b);
        b = open(in("copia"), O_RDONLY);
        memset(l, 0, 16);
        r = read(b, l, 16);
        /* the first call's offsets left the output's position at 0 */
        esito(r == 5 && memcmp(l, "dati\n", 5) == 0, "la copia ha i byte giusti", r);
        r = posix_fadvise(b, 0, 0, POSIX_FADV_SEQUENTIAL);
        esito(r == 0, "posix_fadvise SEQUENTIAL", r);
        r = posix_fadvise(b, 0, 0, 99);
        esito(r == EINVAL, "posix_fadvise sconosciuto: EINVAL", r);
        close(b); close(a);
        r = posix_fadvise(b, 0, 0, POSIX_FADV_NORMAL);
        esito(r == EBADF, "posix_fadvise su un descrittore chiuso: EBADF", r);
        unlink(in("copia"));
    }

    crea(in("tenuto"));
    r = setxattr(in("tenuto"), "user.tenuto", "dal mondo di ex-os", 18, 0);
    esito(r == 0, "tenuto: user.tenuto per il controllo da fuori", r);
    unlink(f);

    printf(g_male ? "XA FINE CON ERRORI\n" : "XA FINE TUTTO\n");
    return g_male ? 1 : 0;
}
