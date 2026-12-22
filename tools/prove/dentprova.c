/* tools/prove/dentprova.c <dir>: getdents64 and stat into the libc's own
 * struct stat (kernel 0.395, D57). <dir> holds a, bb, ccc (files of 1, 2,
 * 3 bytes), a subdirectory sub with x inside and a symbolic link lnk -> a.
 * Lines: "DE OK <what>" or "DE NO <what>: <why>", last "DE FINE <errors>".
 * Passes on Linux too (getdents64 is the system's, the reference). */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
/* syscall() takes Linux's numbers on EX-OS too (D45): getdents64 goes
 * through it as a ported program's would. SYS_STATAT is EX-OS's own call,
 * asked raw (int $0x80 and the libc's registers, at 32 and 64 bit). */
#include <sys/syscall.h>
#define NR_GETDENTS64 SYS_getdents64
#ifdef __exos__
#define NR_STATAT     317
static long statat(long dirfd, const char *p, void *st, long flag, long misura)
{
    int r;

    __asm__ volatile("int $0x80" : "=a"(r)
                     : "a"(NR_STATAT), "b"(dirfd), "c"(p), "d"(st), "S"(flag), "D"(misura)
                     : "memory");
    if (r < 0 && r > -4096) { errno = -r; return -1; }
    return r;
}
#endif

static int errori;

static void esito(int buono, const char *cosa, const char *perche)
{
    if (buono) printf("DE OK %s\n", cosa);
    else { printf("DE NO %s: %s\n", cosa, perche); errori++; }
}

/* the names getdents64 gives, in one string "a,bb,..." sorted by the caller */
static int conta_nomi(int fd, char *visti, size_t max, int dim_buf, int *tipi_ok)
{
    char  *buf = malloc((size_t)dim_buf);
    int    n, tot = 0;

    visti[0] = 0;
    *tipi_ok = 1;
    while ((n = (int)syscall(NR_GETDENTS64, fd, buf, dim_buf)) > 0) {
        int i = 0;
        while (i < n) {
            unsigned short rec;
            unsigned char  t = (unsigned char)buf[i + 18];
            const char    *nome = buf + i + 19;
            unsigned long long ino;

            memcpy(&rec, buf + i + 16, 2);
            memcpy(&ino, buf + i, 8);
            if (rec == 0 || rec % 8) { free(buf); return -2; }
            if (strcmp(nome, ".") && strcmp(nome, "..")) {
                struct stat s;
                char p[64];

                if (strcmp(nome, "sub") == 0 && t != DT_DIR) *tipi_ok = 0;
                if (strcmp(nome, "lnk") == 0 && t != DT_LNK) *tipi_ok = 0;
                if (strcmp(nome, "a") == 0 && t != DT_REG) *tipi_ok = 0;
                snprintf(p, sizeof(p), "%s", nome);
                if (fstatat(fd, p, &s, AT_SYMLINK_NOFOLLOW) != 0 || (unsigned long long)s.st_ino != ino)
                    *tipi_ok = 0;
                if (strlen(visti) + strlen(nome) + 2 < max) { strcat(visti, nome); strcat(visti, ","); }
                tot++;
            }
            i += rec;
        }
    }
    free(buf);
    return n < 0 ? -1 : tot;
}

int main(int argc, char **argv)
{
    char        visti[256], perche[300];
    int         fd, f, n, tipi;
    struct stat s, t;
    DIR        *d;
    struct dirent *e;
    const char *dir = argc > 1 ? argv[1] : ".";

    if (chdir(dir) != 0) { printf("DE NO chdir %s\nDE FINE 1\n", dir); return 1; }

    /* getdents64: every name once, types, d_ino = st_ino, records 8-aligned */
    fd = open(".", O_RDONLY | O_DIRECTORY);
    n = conta_nomi(fd, visti, sizeof(visti), 4096, &tipi);
    snprintf(perche, sizeof(perche), "%d nomi: %s", n, visti);
    esito(n == 5 && strstr(visti, "a,") && strstr(visti, "bb,") && strstr(visti, "ccc,") &&
          strstr(visti, "sub,") && strstr(visti, "lnk,"), "getdents64 da' i 5 nomi", perche);
    esito(tipi, "d_type e d_ino come fstatat", visti);
    esito(syscall(NR_GETDENTS64, fd, visti, sizeof(visti)) == 0, "alla fine 0", "non 0");
    /* lseek(0) rewinds, a small buffer goes on where it stopped */
    lseek(fd, 0, SEEK_SET);
    n = conta_nomi(fd, visti, sizeof(visti), 40, &tipi);
    snprintf(perche, sizeof(perche), "%d nomi: %s", n, visti);
    esito(n == 5, "lseek 0 e buffer da 40 byte: un record per volta", perche);
    lseek(fd, 0, SEEK_SET);
    errno = 0;
    esito(syscall(NR_GETDENTS64, fd, visti, 8) == -1 && errno == EINVAL,
          "buffer troppo piccolo: EINVAL", strerror(errno));
    f = open("a", O_RDONLY);
    errno = 0;
    esito(syscall(NR_GETDENTS64, f, visti, sizeof(visti)) == -1 && errno == ENOTDIR,
          "un file: ENOTDIR", strerror(errno));

    /* fstatat on the directory descriptor, followed and not */
    esito(fstatat(fd, "ccc", &s, 0) == 0 && s.st_size == 3 && S_ISREG(s.st_mode),
          "fstatat(dirfd, ccc): 3 byte", strerror(errno));
    esito(fstatat(fd, "sub/x", &s, 0) == 0 && S_ISREG(s.st_mode),
          "fstatat(dirfd, sub/x)", strerror(errno));
    esito(fstatat(fd, "lnk", &s, AT_SYMLINK_NOFOLLOW) == 0 && S_ISLNK(s.st_mode),
          "fstatat NOFOLLOW: il collegamento", strerror(errno));
    esito(fstatat(fd, "lnk", &t, 0) == 0 && t.st_size == 1 && S_ISREG(t.st_mode),
          "fstatat: segue il collegamento", strerror(errno));
    esito(fstatat(fd, "", &s, AT_EMPTY_PATH) == 0 && S_ISDIR(s.st_mode),
          "fstatat AT_EMPTY_PATH: la directory", strerror(errno));
    errno = 0;
    esito(fstatat(f, "x", &s, 0) == -1 && errno == ENOTDIR,
          "fstatat su un file: ENOTDIR", strerror(errno));
    errno = 0;
    esito(fstatat(fd, "manca", &s, 0) == -1 && errno == ENOENT,
          "fstatat di un nome che manca: ENOENT", strerror(errno));
    /* stat, lstat, fstat: the same file, the same answer */
    esito(stat("bb", &s) == 0 && fstat(open("bb", O_RDONLY), &t) == 0 &&
          s.st_ino == t.st_ino && s.st_size == 2 && t.st_size == 2 && s.st_mode == t.st_mode &&
          s.st_mtime == t.st_mtime && s.st_mtim.tv_sec == s.st_mtime,
          "stat e fstat uguali", strerror(errno));
    esito(lstat("lnk", &s) == 0 && S_ISLNK(s.st_mode) && stat("lnk", &t) == 0 && S_ISREG(t.st_mode),
          "lstat e stat di un collegamento", strerror(errno));
    esito(fstat(1, &s) == 0 && (s.st_mode & S_IFMT) != 0, "fstat(1): un tipo", strerror(errno));
#ifdef __exos__
    {   /* the size is the layout: anything else is EINVAL */
        unsigned char b[128];
        errno = 0;
        esito(statat(-100, "a", b, 0, 99) == -1 && errno == EINVAL,
              "statat con una misura sconosciuta: EINVAL", strerror(errno));
        memset(b, 0xEE, sizeof(b));
        esito(statat(-100, "ccc", b, 0, (long)sizeof(struct stat)) == 0 &&
              b[sizeof(struct stat)] == 0xEE && ((struct stat *)b)->st_size == 3,
              "statat scrive solo la sua struct", strerror(errno));
    }
#endif

    /* readdir, rewinddir, dirfd, fdopendir */
    d = opendir(".");
    n = 0;
    while ((e = readdir(d)) != NULL) if (e->d_name[0] != '.') n++;
    rewinddir(d);
    f = 0;
    while ((e = readdir(d)) != NULL) if (e->d_name[0] != '.') f++;
    snprintf(perche, sizeof(perche), "%d poi %d", n, f);
    esito(n == 5 && f == 5, "readdir 5 nomi, rewinddir di nuovo 5", perche);
    esito(dirfd(d) >= 0 && fstatat(dirfd(d), "a", &s, 0) == 0 && s.st_size == 1,
          "dirfd e fstatat", strerror(errno));
    closedir(d);
    d = fdopendir(open("sub", O_RDONLY | O_DIRECTORY));
    n = 0;
    while (d && (e = readdir(d)) != NULL) if (strcmp(e->d_name, "x") == 0) n++;
    esito(n == 1, "fdopendir(sub): x", "x non c'e'");
    if (d) closedir(d);
    {   /* opendir/closedir 300 times: no descriptor left behind */
        int i, prima = open("a", O_RDONLY), dopo;
        close(prima);
        for (i = 0; i < 300; i++) closedir(opendir("."));
        dopo = open("a", O_RDONLY);
        snprintf(perche, sizeof(perche), "fd %d prima, %d dopo", prima, dopo);
        esito(dopo == prima, "300 opendir e closedir: nessun descrittore perso", perche);
    }
    printf("DE FINE %d\n", errori);
    return errori ? 1 : 0;
}
