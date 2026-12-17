/* =============================================================================
 * lib/libc_glib.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * What GLib asks of the libc (voce 160, 5 December 2026)
 *
 * The list came from GLib 2.90.2's meson setup against the sysroot
 * (tools/glib-exos/costruisci.sh): what it looked for and did not find.
 * GLib is the base of GTK3, GTK4, Glade and GIMP; OpenJDK asks some of the
 * same (voce 161).
 *
 *     eventfd, eventfd_read, eventfd_write      kernel 0.386's FD_EVENTFD
 *     mkostemp, mkostemps                        temporary files with flags
 *     prctl (PR_SET_NAME, PR_GET_NAME)           the thread's name
 *     getresuid, getresgid, gettid               ids
 *     memmem, wcsnlen, strtoll_l, strtoull_l     strings
 *     valloc                                     memory
 *     nftw, ftw                                  walking a tree
 *     setmntent, getmntent, getmntent_r,
 *     addmntent, endmntent, hasmntopt            /proc/mounts and /etc/fstab
 *     close_range                                closing descriptors
 *     posix_fallocate, fallocate                 room for a file
 *
 * ! WHAT THE SYSTEM IS, AS libc_gnu.c SAYS: a prctl option of Linux's
 * kernel answers EINVAL, as Linux answers an option it does not know;
 * fallocate with a mode other than 0 answers EOPNOTSUPP, as Linux does on a
 * file system without it. No yes the program would build upon.
 *
 * Included by lib/libc.c inside its static-only part, after libc_gnu.c.
 * ============================================================================= */

/* what libc.c itself never needed */
#ifndef S_ISLNK
#define S_ISLNK(m)  (((m) & S_IFMT) == 0120000)
#endif
#ifndef S_ISFIFO
#define S_ISFIFO(m) (((m) & S_IFMT) == 0010000)
#endif
#ifndef ESPIPE
#define ESPIPE 29
#endif

/* --------------------------------------------------------------------------
 * eventfd: the descriptor is the kernel's (read, write, poll, close, dup,
 * fork as any other). A kernel before 0.386 answers ENOSYS and GLib goes
 * back to its pipe pair, as on a system without eventfd.
 * -------------------------------------------------------------------------- */
#define SYS_EVENTFD 297

int eventfd(unsigned int iniziale, int flag)
{
    if (flag & ~(1 /* EFD_SEMAPHORE */ | 0x800 /* EFD_NONBLOCK */ | 0x80000 /* EFD_CLOEXEC */)) {
        errno = EINVAL; return -1;
    }
    return (int)err_posix(_syscall2(SYS_EVENTFD, (uint32_t)iniziale, (uint32_t)flag));
}

int eventfd_read(int fd, uint64_t *valore)
{
    return read(fd, valore, 8) == 8 ? 0 : -1;
}

int eventfd_write(int fd, uint64_t valore)
{
    return write(fd, &valore, 8) == 8 ? 0 : -1;
}

/* --------------------------------------------------------------------------
 * mkostemps: mkstemps with the open flags (O_CLOEXEC, O_APPEND, O_SYNC).
 * The six X are checked (EINVAL otherwise, as glibc), O_EXCL makes the name
 * ours or EEXIST.
 * -------------------------------------------------------------------------- */
int mkostemps(char *modello, int suffisso, int flag)
{
    static const char cifre[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    size_t len;
    int    fd, tentativi, j;

    if (modello == NULL || suffisso < 0 || (flag & 3 /* O_ACCMODE */)) { errno = EINVAL; return -1; }
    len = strlen(modello);
    if (len < 6 + (size_t)suffisso) { errno = EINVAL; return -1; }
    for (j = 0; j < 6; j++)
        if (modello[len - (size_t)suffisso - 6 + (size_t)j] != 'X') { errno = EINVAL; return -1; }

    for (tentativi = 0; tentativi < 1000; tentativi++) {
        char         *x = modello + len - (size_t)suffisso - 6;
        unsigned long r = (unsigned long)random() ^ ((unsigned long)filo_id() << 12) ^ (unsigned long)tentativi;

        for (j = 0; j < 6; j++, r /= 62u) x[j] = cifre[r % 62u];
        fd = open(modello, O_RDWR | O_CREAT | 0x80 /* O_EXCL */ | flag, 0600);
        if (fd >= 0) return fd;
        if (errno != EEXIST) return -1;
    }
    errno = EEXIST;
    return -1;
}

int mkostemp(char *modello, int flag) { return mkostemps(modello, 0, flag); }

/* --------------------------------------------------------------------------
 * prctl: the name of the calling thread (16 bytes with the 0), what GLib,
 * Qt and HotSpot ask. Everything else is Linux's kernel: EINVAL.
 * -------------------------------------------------------------------------- */
int prctl(int opzione, ...)
{
    __builtin_va_list ap;
    unsigned long     a, b, c, d;
    int               r;

    /* four, as glibc reads them: prctl is a syscall with five arguments */
    __builtin_va_start(ap, opzione);
    a = __builtin_va_arg(ap, unsigned long);
    b = __builtin_va_arg(ap, unsigned long);
    c = __builtin_va_arg(ap, unsigned long);
    d = __builtin_va_arg(ap, unsigned long);
    __builtin_va_end(ap);
    switch (opzione) {
    /* (D42) seccomp and no_new_privs: the kernel says, errors as Linux's */
    case 38:                            /* PR_SET_NO_NEW_PRIVS: (1, 0, 0, 0) */
        if (a != 1 || b || c || d) { errno = EINVAL; return -1; }
        r = (int)_syscall3(SYS_SECCOMP, 100, 1, 0);
        if (r < 0) { errno = -r; return -1; }
        return 0;
    case 39:                            /* PR_GET_NO_NEW_PRIVS */
        if (a || b || c || d) { errno = EINVAL; return -1; }
        return (int)_syscall3(SYS_SECCOMP, 101, 0, 0);
    case 21:                            /* PR_GET_SECCOMP */
        return (int)_syscall3(SYS_SECCOMP, 102, 0, 0);
    case 22:                            /* PR_SET_SECCOMP: 1 strict, 2 filter (prog in b) */
        if (a == 1) r = (int)_syscall3(SYS_SECCOMP, 0, 0, 0);
        else if (a == 2) r = (int)_syscall3(SYS_SECCOMP, 1, 0, (uintptr_t)b);
        else r = -EINVAL;
        if (r < 0) { errno = -r; return -1; }
        return 0;
    case 15: {                          /* PR_SET_NAME */
        char nome[16];

        if (!a) { errno = EFAULT; return -1; }
        strncpy(nome, (const char *)a, 15);
        nome[15] = 0;
        r = pthread_setname_np(pthread_self(), nome);
        break;
    }
    case 16:                            /* PR_GET_NAME */
        if (!a) { errno = EFAULT; return -1; }
        r = pthread_getname_np(pthread_self(), (char *)a, 16);
        break;
    default:
        errno = EINVAL;
        return -1;
    }
    if (r) { errno = r; return -1; }
    return 0;
}

/* --------------------------------------------------------------------------
 * the ids. EX-OS changes the real and the effective id together (setuid),
 * there is no third: the saved one is the effective one.
 * -------------------------------------------------------------------------- */
int getresuid(uid_t *r, uid_t *e, uid_t *s)
{
    if (r) *r = getuid();
    if (e) *e = geteuid();
    if (s) *s = geteuid();
    return 0;
}

int getresgid(gid_t *r, gid_t *e, gid_t *s)
{
    if (r) *r = getgid();
    if (e) *e = getegid();
    if (s) *s = getegid();
    return 0;
}

pid_t gettid(void) { return (pid_t)filo_id(); }

/* -------------------------------------------------------------------------- */
void *memmem(const void *pagliaio, size_t lp, const void *ago, size_t la)
{
    const unsigned char *p = (const unsigned char *)pagliaio, *a = (const unsigned char *)ago;
    size_t               i = 0;

    if (la == 0) return (void *)pagliaio;
    while (la <= lp - i && lp >= la) {
        const unsigned char *q = (const unsigned char *)memchr(p + i, a[0], lp - la + 1 - i);

        if (q == NULL) return NULL;
        i = (size_t)(q - p);
        if (memcmp(q, a, la) == 0) return (void *)q;
        i++;
    }
    return NULL;
}

size_t wcsnlen(const wchar_t *s, size_t max)
{
    size_t n = 0;

    while (n < max && s[n]) n++;
    return n;
}

/* one locale, "C" (libc_gnu.c): the _l forms are the plain ones */
long long strtoll_l(const char *s, char **fine, int base, locale_t l)
{
    (void)l;
    return strtoll(s, fine, base);
}

unsigned long long strtoull_l(const char *s, char **fine, int base, locale_t l)
{
    (void)l;
    return strtoull(s, fine, base);
}

void *valloc(size_t n) { return memalign(4096, n); }

/* --------------------------------------------------------------------------
 * nftw / ftw (<ftw.h>): stat or (FTW_PHYS) lstat, the folder before or
 * (FTW_DEPTH) after what it holds, FTW_MOUNT stays on one st_dev, FTW_CHDIR
 * makes each object's folder the current one when fn sees it. The path grows
 * as needed: no ceiling on the depth, one descriptor open per level.
 * -------------------------------------------------------------------------- */
struct FTW { int base; int level; };
typedef int (*nftw_fn)(const char *, const struct stat *, int, struct FTW *);
typedef int (*ftw_fn)(const char *, const struct stat *, int);

typedef struct {
    char    *buf;
    size_t   posti;
    nftw_fn  fn;
    ftw_fn   fn_vecchia;               /* ftw: FTW_SLN does not exist there */
    int      flag;
    dev_t    dev;
} NftwGiro;

static int nftw_chiama(NftwGiro *g, const struct stat *st, int tipo, struct FTW *f)
{
    if ((g->flag & 4 /* FTW_CHDIR */) && f->base > 0) {
        char c = g->buf[f->base - 1 > 0 ? f->base - 1 : 1];
        int  dove = f->base - 1 > 0 ? f->base - 1 : 1;

        g->buf[dove] = 0;
        if (chdir(g->buf) < 0) { g->buf[dove] = c; return -1; }
        g->buf[dove] = c;
    }
    if (g->fn_vecchia) return g->fn_vecchia(g->buf, st, tipo == 6 /* FTW_SLN */ ? 3 /* FTW_NS */ : tipo);
    return g->fn(g->buf, st, tipo, f);
}

static int nftw_passo(NftwGiro *g, size_t len, int livello)
{
    struct stat st;
    struct FTW  f;
    int         tipo, r;
    size_t      b = len;

    while (b > 0 && g->buf[b - 1] != '/') b--;
    f.base = (int)b; f.level = livello;

    if (((g->flag & 1 /* FTW_PHYS */) ? lstat(g->buf, &st) : stat(g->buf, &st)) < 0) {
        if (!(g->flag & 1) && errno == ENOENT && lstat(g->buf, &st) == 0) tipo = 6;    /* FTW_SLN */
        else { tipo = 3; memset(&st, 0, sizeof(st)); }                                  /* FTW_NS */
    } else if (S_ISDIR(st.st_mode)) tipo = 1;                                           /* FTW_D */
    else if (S_ISLNK(st.st_mode))   tipo = 4;                                           /* FTW_SL */
    else                            tipo = 0;                                           /* FTW_F */

    if (livello == 0) g->dev = st.st_dev;
    else if ((g->flag & 2 /* FTW_MOUNT */) && tipo != 3 && st.st_dev != g->dev) return 0;

    if (tipo == 1) {
        DIR           *d = opendir(g->buf);
        struct dirent *e;

        if (d == NULL) return nftw_chiama(g, &st, 2 /* FTW_DNR */, &f);
        if (!(g->flag & 8 /* FTW_DEPTH */) && (r = nftw_chiama(g, &st, 1, &f)) != 0) { closedir(d); return r; }
        while ((e = readdir(d)) != NULL) {
            size_t ln, sep;

            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            ln  = strlen(e->d_name);
            sep = (len > 0 && g->buf[len - 1] != '/') ? 1u : 0u;
            if (len + sep + ln + 1 > g->posti) {
                size_t posti = (len + sep + ln + 1) * 2;
                char  *n     = (char *)realloc(g->buf, posti);

                if (n == NULL) { closedir(d); errno = ENOMEM; return -1; }
                g->buf = n; g->posti = posti;
            }
            if (sep) g->buf[len] = '/';
            memcpy(g->buf + len + sep, e->d_name, ln + 1);
            r = nftw_passo(g, len + sep + ln, livello + 1);
            g->buf[len] = 0;
            if (r != 0) { closedir(d); return r; }
        }
        closedir(d);
        if (g->flag & 8) return nftw_chiama(g, &st, 5 /* FTW_DP */, &f);
        return 0;
    }
    return nftw_chiama(g, &st, tipo, &f);
}

static int nftw_giro(const char *percorso, nftw_fn fn, ftw_fn vecchia, int flag)
{
    NftwGiro g;
    size_t   len, pre = 0;
    char     cwd[PERCORSO_MAX];
    int      r;

    if (percorso == NULL) { errno = EINVAL; return -1; }
    if ((len = strlen(percorso)) == 0) { errno = ENOENT; return -1; }
    /* FTW_CHDIR: the walk goes into folders, so the path must be absolute */
    if (getcwd(cwd, sizeof(cwd)) == NULL) {
        if (flag & 4) return -1;
        cwd[0] = 0;
    }
    if ((flag & 4) && percorso[0] != '/') pre = strlen(cwd) + 1;
    g.posti = pre + len + 256;
    if ((g.buf = (char *)malloc(g.posti)) == NULL) { errno = ENOMEM; return -1; }
    if (pre) { memcpy(g.buf, cwd, pre - 1); g.buf[pre - 1] = '/'; if (pre == 2) pre = 1; }
    memcpy(g.buf + pre, percorso, len + 1);
    len += pre;
    while (len > 1 && g.buf[len - 1] == '/') g.buf[--len] = 0;
    g.fn = fn; g.fn_vecchia = vecchia; g.flag = flag; g.dev = 0;
    r = nftw_passo(&g, len, 0);
    if ((flag & 4) && cwd[0]) chdir(cwd);
    free(g.buf);
    return r;
}

int nftw(const char *percorso, nftw_fn fn, int fd_max, int flag)
{
    (void)fd_max;
    if (fn == NULL) { errno = EINVAL; return -1; }
    return nftw_giro(percorso, fn, NULL, flag);
}

int ftw(const char *percorso, ftw_fn fn, int fd_max)
{
    (void)fd_max;
    if (fn == NULL) { errno = EINVAL; return -1; }
    return nftw_giro(percorso, NULL, fn, 0);
}

/* --------------------------------------------------------------------------
 * <mntent.h>: /proc/mounts (the kernel writes it, procfs.c f_mounts) and
 * /etc/fstab, a line per volume: device, folder, type, options, two numbers.
 * GIO's unix mounts read them; without it GIO does not build.
 * -------------------------------------------------------------------------- */
struct mntent {
    char *mnt_fsname;
    char *mnt_dir;
    char *mnt_type;
    char *mnt_opts;
    int   mnt_freq;
    int   mnt_passno;
};

FILE *setmntent(const char *file, const char *modo)
{
    return fopen(file, modo);
}

int endmntent(FILE *f)
{
    if (f) fclose(f);
    return 1;                           /* always 1, as glibc */
}

/* the fields are separated by blanks; "\040" and the others are octal
 * escapes of the blanks inside a name */
static char *mnt_campo(char **p)
{
    char *s = *p, *inizio, *d;

    while (*s == ' ' || *s == '\t') s++;
    if (*s == 0 || *s == '\n') { *p = s; return NULL; }
    inizio = d = s;
    while (*s && *s != ' ' && *s != '\t' && *s != '\n') {
        if (s[0] == '\\' && s[1] >= '0' && s[1] <= '3' && s[2] >= '0' && s[2] <= '7' && s[3] >= '0' && s[3] <= '7') {
            *d++ = (char)(((s[1] - '0') << 6) | ((s[2] - '0') << 3) | (s[3] - '0'));
            s += 4;
        } else *d++ = *s++;
    }
    if (*s) s++;
    *d = 0;
    *p = s;
    return inizio;
}

struct mntent *getmntent_r(FILE *f, struct mntent *m, char *buf, int dim)
{
    while (fgets(buf, dim, f) != NULL) {
        char *p = buf, *s;

        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\n' || *p == 0) continue;
        if ((m->mnt_fsname = mnt_campo(&p)) == NULL) continue;
        if ((m->mnt_dir = mnt_campo(&p)) == NULL) continue;
        if ((m->mnt_type = mnt_campo(&p)) == NULL) m->mnt_type = (char *)"";
        if ((m->mnt_opts = mnt_campo(&p)) == NULL) m->mnt_opts = (char *)"";
        s = mnt_campo(&p); m->mnt_freq   = s ? atoi(s) : 0;
        s = mnt_campo(&p); m->mnt_passno = s ? atoi(s) : 0;
        return m;
    }
    return NULL;
}

struct mntent *getmntent(FILE *f)
{
    static struct mntent m;
    static char         *buf;

    if (buf == NULL && (buf = (char *)malloc(4096)) == NULL) { errno = ENOMEM; return NULL; }
    return getmntent_r(f, &m, buf, 4096);
}

static void mnt_scrivi(FILE *f, const char *s)
{
    for (; *s; s++) {
        if (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\\') fprintf(f, "\\%03o", (unsigned char)*s);
        else fputc(*s, f);
    }
}

int addmntent(FILE *f, const struct mntent *m)
{
    if (fseek(f, 0, 2 /* SEEK_END */) < 0) return 1;
    mnt_scrivi(f, m->mnt_fsname); fputc(' ', f);
    mnt_scrivi(f, m->mnt_dir);    fputc(' ', f);
    mnt_scrivi(f, m->mnt_type);   fputc(' ', f);
    mnt_scrivi(f, m->mnt_opts);
    fprintf(f, " %d %d\n", m->mnt_freq, m->mnt_passno);
    return ferror(f) ? 1 : 0;
}

/* the option `opt` in the comma list: "ro" in "rw,noatime" no, in "ro" yes;
 * "uid" finds "uid=0" */
char *hasmntopt(const struct mntent *m, const char *opt)
{
    size_t n = strlen(opt);
    char  *p = m->mnt_opts;

    while (p && *p) {
        if (strncmp(p, opt, n) == 0 && (p[n] == 0 || p[n] == ',' || p[n] == '=')) return p;
        p = strchr(p, ',');
        if (p) p++;
    }
    return NULL;
}

/* --------------------------------------------------------------------------
 * close_range: every descriptor from primo to ultimo (to the table's end),
 * closed, or with CLOSE_RANGE_CLOEXEC marked close-on-exec. GLib's
 * g_spawn closes what the child must not inherit with it.
 * -------------------------------------------------------------------------- */
int close_range(unsigned int primo, unsigned int ultimo, int flag)
{
    long         max = sysconf(_SC_OPEN_MAX);
    unsigned int fd;

    if (primo > ultimo || (flag & ~4 /* CLOSE_RANGE_CLOEXEC */)) { errno = EINVAL; return -1; }
    if (max > 0 && ultimo >= (unsigned long)max) ultimo = (unsigned int)max - 1u;
    for (fd = primo; fd <= ultimo && fd < 0x7fffffffu; fd++) {
        if (flag & 4) fcntl((int)fd, 2 /* F_SETFD */, 1 /* FD_CLOEXEC */);
        else          close((int)fd);
        if (fd == ultimo) break;
    }
    return 0;
}

/* --------------------------------------------------------------------------
 * posix_fallocate: the file holds at least da+quanti bytes when it returns,
 * written with zeros where it was shorter (glibc does the same where the
 * file system cannot reserve blocks: ext4 under EX-OS writes them). The
 * error is returned, not put in errno (POSIX).
 * -------------------------------------------------------------------------- */
int posix_fallocate(int fd, off_t da, off_t quanti)
{
    struct stat st;
    long long   fine = (long long)da + (long long)quanti, pos;
    char        zeri[4096];

    if (da < 0 || quanti <= 0) return EINVAL;
    if (fstat(fd, &st) < 0) return errno;
    if (!S_ISREG(st.st_mode)) return S_ISFIFO(st.st_mode) ? ESPIPE : ENODEV;
    if ((long long)st.st_size >= fine) return 0;
    memset(zeri, 0, sizeof(zeri));
    for (pos = (long long)st.st_size; pos < fine; ) {
        long long n = fine - pos;
        ssize_t   w;

        if (n > (long long)sizeof(zeri)) n = (long long)sizeof(zeri);
        w = pwrite(fd, zeri, (size_t)n, (long)pos);
        if (w < 0) { if (errno == EINTR) continue; return errno; }
        pos += w;
    }
    return 0;
}

int fallocate(int fd, int modo, off_t da, off_t quanti)
{
    int r;

    if (modo != 0) { errno = EOPNOTSUPP; return -1; }
    if ((r = posix_fallocate(fd, da, quanti)) != 0) { errno = r; return -1; }
    return 0;
}

/* --------------------------------------------------------------------------
 * in6addr_any and in6addr_loopback (<netinet/in.h>, RFC 3493): GIO's
 * GInetAddress. libc.c has no struct in6_addr of its own: the same layout
 * as libc.h's, sixteen bytes.
 * -------------------------------------------------------------------------- */
struct in6_addr { union { unsigned char a8[16]; unsigned int a32[4]; } u; };   /* libc.h's shape: 4-aligned */
const struct in6_addr in6addr_any      = { { { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 } } };
const struct in6_addr in6addr_loopback = { { { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1 } } };
