/* =============================================================================
 * lib/libc_jdk.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * What OpenJDK asks of the libc (D29, 9 December 2026)
 *
 * The list came from HotSpot's and java.base's sources (in_lavorazione,
 * voce 161): what they call and the libc did not have.
 *
 *     strsep, confstr                            strings, the system's PATH
 *     sendfile                                   file to file or socket
 *     getloadavg, sysinfo, get_nprocs...         kernel 0.388's load average
 *     getcpu                                     the processor, the node
 *     mallinfo, mallinfo2, malloc_trim           the heap (NMT, the GC)
 *     dlvsym                                     a symbol of a version
 *
 * The processor clocks (clock_getcpuclockid, CPU time in clock_gettime) are
 * in libc.c and libc_gnu.c, madvise in libc.c (kernel 0.388).
 *
 * ! WHAT THE SYSTEM IS, AS libc_gnu.c SAYS: confstr knows the names whose
 * answer EX-OS has, the GNU ones (_CS_GNU_LIBC_VERSION) answer EINVAL as
 * musl does - this is not glibc.
 *
 * Included by lib/libc.c inside its static-only part, after libc_glib.c.
 * ============================================================================= */

/* libc.c has no headers of its own: the types as <sys/sysinfo.h> and
 * <malloc.h> declare them (keep them equal) */
struct sysinfo {
    long           uptime;
    unsigned long  loads[3];
    unsigned long  totalram, freeram, sharedram, bufferram;
    unsigned long  totalswap, freeswap;
    unsigned short procs;
    unsigned short pad;
    unsigned long  totalhigh, freehigh;
    unsigned int   mem_unit;
    char           _f[20 - 2 * sizeof(long) - sizeof(int) > 0 ? 20 - 2 * sizeof(long) - sizeof(int) : 1];
};
struct mallinfo {
    int arena, ordblks, smblks, hblks, hblkhd, usmblks, fsmblks, uordblks, fordblks, keepcost;
};
struct mallinfo2 {
    size_t arena, ordblks, smblks, hblks, hblkhd, usmblks, fsmblks, uordblks, fordblks, keepcost;
};
#define JDK_MADV_DONTNEED 4

/* -------------------------------------------------------------------------- */
char *strsep(char **s, const char *sep)
{
    char *inizio = *s, *p;

    if (inizio == NULL) return NULL;
    for (p = inizio; *p; p++)
        if (strchr(sep, *p)) { *p = '\0'; *s = p + 1; return inizio; }
    *s = NULL;
    return inizio;
}

/* -------------------------------------------------------------------------- */
/* _CS_PATH: where the standard programs are (execvp's default) */
size_t confstr(int nome, char *buf, size_t lung)
{
    const char *v;
    size_t      n;

    switch (nome) {
    case 0:  v = "/bin:/exos/bin"; break;       /* _CS_PATH */
    default: errno = EINVAL; return 0;
    }
    n = strlen(v) + 1;
    if (buf && lung) {
        size_t k = n < lung ? n : lung;

        memcpy(buf, v, k - 1);
        buf[k - 1] = '\0';
    }
    return n;
}

/* -------------------------------------------------------------------------- */
/* With pos: read from *pos and move it, the descriptor's place stays; without:
 * from the descriptor's place, which moves. Pieces of 64 KB through a buffer
 * (EX-OS has no page cache to splice from). Returns the bytes written. */
ssize_t sendfile(int fuori, int dentro, off_t *pos, size_t quanti)
{
    enum { PEZZO = 65536 };
    char   *b = (char *)malloc(quanti < PEZZO ? (quanti ? quanti : 1) : PEZZO);
    size_t  fatto = 0;

    if (b == NULL) { errno = ENOMEM; return -1; }
    while (fatto < quanti) {
        size_t  k = quanti - fatto < PEZZO ? quanti - fatto : PEZZO;
        ssize_t l, s, w = 0;

        l = pos ? pread(dentro, b, k, (long)(*pos + (off_t)fatto)) : read(dentro, b, k);
        if (l < 0) { if (fatto) break; free(b); return -1; }
        if (l == 0) break;
        while (w < l) {
            s = write(fuori, b + w, (size_t)(l - w));
            if (s < 0) {
                int e = errno;

                /* what was read and not written goes back (no position: the
                 * descriptor's place moved past it) */
                if (!pos) lseek(dentro, -(long)(l - w), SEEK_CUR);
                fatto += (size_t)w;
                free(b);
                if (pos) *pos += (off_t)fatto;
                if (fatto) return (ssize_t)fatto;
                errno = e;
                return -1;
            }
            w += s;
        }
        fatto += (size_t)l;
        if ((size_t)l < k) break;
    }
    free(b);
    if (pos) *pos += (off_t)fatto;
    return (ssize_t)fatto;
}

/* -------------------------------------------------------------------------- */
/* /proc/loadavg (kernel 0.388): "0.52 0.58 0.59 2/123 4567" */
static int carico_leggi(double c[3], unsigned long *tutti)
{
    char  r[96];
    int   fd = open("/proc/loadavg", O_RDONLY), n;
    char *p;
    int   k;

    if (fd < 0) return -1;
    n = (int)read(fd, r, sizeof(r) - 1);
    close(fd);
    if (n <= 0) return -1;
    r[n] = '\0';
    p = r;
    for (k = 0; k < 3; k++) c[k] = strtod(p, &p);
    if (tutti) {
        p = strchr(p, '/');
        *tutti = p ? strtoul(p + 1, NULL, 10) : 0;
    }
    return 0;
}

int getloadavg(double carico[], int n)
{
    double c[3];
    int    k;

    if (n < 0) return -1;
    if (carico_leggi(c, NULL) != 0) return -1;
    if (n > 3) n = 3;
    for (k = 0; k < n; k++) carico[k] = c[k];
    return n;
}

/* a "Name:   123 kB" line of /proc/meminfo, in kB; 0 when not there */
static unsigned long meminfo_kb(const char *testo, const char *nome)
{
    const char *p = strstr(testo, nome);

    return p ? strtoul(p + strlen(nome), NULL, 10) : 0;
}

int sysinfo(struct sysinfo *s)
{
    char   *m;
    int     fd, n;
    double  c[3], su = 0;
    unsigned long tutti = 0;

    if (s == NULL) { errno = EFAULT; return -1; }
    memset(s, 0, sizeof(*s));
    m = (char *)malloc(4096);
    if (m == NULL) { errno = ENOMEM; return -1; }
    fd = open("/proc/meminfo", O_RDONLY);
    n  = fd >= 0 ? (int)read(fd, m, 4095) : -1;
    if (fd >= 0) close(fd);
    if (n <= 0) { free(m); errno = ENOSYS; return -1; }
    m[n] = '\0';
    s->mem_unit  = 1024;                /* in kB: 4 GB and more fit at 32 bit */
    s->totalram  = meminfo_kb(m, "MemTotal:");
    s->freeram   = meminfo_kb(m, "MemFree:");
    s->bufferram = meminfo_kb(m, "Buffers:");
    s->totalswap = meminfo_kb(m, "SwapTotal:");
    s->freeswap  = meminfo_kb(m, "SwapFree:");
    s->sharedram = meminfo_kb(m, "Shmem:");
    fd = open("/proc/uptime", O_RDONLY);
    n  = fd >= 0 ? (int)read(fd, m, 63) : -1;
    if (fd >= 0) close(fd);
    if (n > 0) { m[n] = '\0'; su = strtod(m, NULL); }
    s->uptime = (long)su;
    free(m);
    if (carico_leggi(c, &tutti) == 0) {
        int k;

        for (k = 0; k < 3; k++) s->loads[k] = (unsigned long)(c[k] * 65536.0);
        s->procs = (unsigned short)(tutti > 65535ul ? 65535ul : tutti);
    }
    return 0;
}

/* glibc's short forms of sysconf */
int  get_nprocs(void)       { return (int)sysconf(_SC_NPROCESSORS_ONLN); }
int  get_nprocs_conf(void)  { return (int)sysconf(83); }      /* _SC_NPROCESSORS_CONF */
long get_phys_pages(void)   { return sysconf(_SC_PHYS_PAGES); }
long get_avphys_pages(void) { return sysconf(_SC_AVPHYS_PAGES); }

/* -------------------------------------------------------------------------- */
/* one memory node: EX-OS knows no NUMA */
int getcpu(unsigned int *cpu, unsigned int *nodo)
{
    int c = sched_getcpu();

    if (c < 0) return -1;
    if (cpu)  *cpu  = (unsigned int)c;
    if (nodo) *nodo = 0;
    return 0;
}

/* -------------------------------------------------------------------------- */
/* The heap as glibc tells it: arena = every byte of the heap's blocks,
 * ordblks = the free blocks, uordblks / fordblks = in use / free, keepcost =
 * the free block at the top (what trimming could give back). EX-OS's malloc
 * has no mmap'd chunks: hblks and hblkhd are 0. */
static void heap_conta(size_t *arena, size_t *liberi, size_t *usato, size_t *libero, size_t *cima)
{
    Blocco *b;

    *arena = *liberi = *usato = *libero = *cima = 0;
    mutex_prendi(&g_heap_lucchetto);
    for (b = heap_primo; b; b = b->succ) {
        *arena += BLOCCO_HDR + b->dim;
        if (b->libero) { (*liberi)++; *libero += b->dim; }
        else           *usato += b->dim;
    }
    if (heap_ultimo && heap_ultimo->libero) *cima = heap_ultimo->dim;
    mutex_lascia(&g_heap_lucchetto);
}

struct mallinfo mallinfo(void)
{
    struct mallinfo m;
    size_t a, l, u, f, c;

    heap_conta(&a, &l, &u, &f, &c);
    memset(&m, 0, sizeof(m));
    m.arena = (int)a; m.ordblks = (int)l; m.uordblks = (int)u; m.fordblks = (int)f; m.keepcost = (int)c;
    return m;
}

struct mallinfo2 mallinfo2(void)
{
    struct mallinfo2 m;
    size_t a, l, u, f, c;

    heap_conta(&a, &l, &u, &f, &c);
    memset(&m, 0, sizeof(m));
    m.arena = a; m.ordblks = l; m.uordblks = u; m.fordblks = f; m.keepcost = c;
    return m;
}

/* ! THE FREE BLOCKS' WHOLE PAGES GO BACK (madvise MADV_DONTNEED, kernel
 * 0.388), as glibc's malloc_trim does: not only the top. The two pointers of
 * a free block's drawer (Legami) live in its first bytes and stay. With one
 * thread the top is given back to sbrk as heap_free does. 1 = something went
 * back. */
int malloc_trim(size_t resto)
{
    Blocco *b;
    int     reso = 0;

    mutex_prendi(&g_heap_lucchetto);
    for (b = heap_primo; b; b = b->succ) {
        uintptr_t da, a;

        if (!b->libero || b->dim < 2 * HEAP_PAGINA) continue;
        da = ((uintptr_t)BLOCCO_DATI(b) + sizeof(Legami) + HEAP_PAGINA - 1) & ~(uintptr_t)(HEAP_PAGINA - 1);
        a  = ((uintptr_t)BLOCCO_DATI(b) + b->dim) & ~(uintptr_t)(HEAP_PAGINA - 1);
        if (b == heap_ultimo && a - da > resto) a -= resto & ~(size_t)(HEAP_PAGINA - 1);
        if (a > da && madvise((void *)da, a - da, JDK_MADV_DONTNEED) == 0) reso = 1;
    }
    if (heap_ultimo && heap_ultimo->libero) heap_restituisci();
    mutex_lascia(&g_heap_lucchetto);
    return reso;
}

/* -------------------------------------------------------------------------- */
/* ! EX-OS'S SHARED OBJECTS CARRY NO SYMBOL VERSIONS, and glibc's loader
 * matches an unversioned definition to any version asked (check_match: no
 * l_versyms, accepted). So dlvsym finds what dlsym finds. */
void *dlvsym(void *h, const char *nome, const char *versione)
{
    (void)versione;
    if (h == (void *)-1 && nome) {          /* RTLD_NEXT: after OUR caller's module */
        void *p = dl_dopo(__builtin_return_address(0), nome);

        if (!p) dl_sbaglio("undefined symbol", nome);
        return p;
    }
    return dlsym(h, nome);
}

/* =============================================================================
 * getutxent & c. (D47, the user's answer 2: no file)
 *
 * Who is logged in, built from the live system at every setutxent: a
 * BOOT_TIME entry (now less /proc/uptime) and one USER_PROCESS per session -
 * a process whose parent is login (a console, or the pty of telnetd and
 * sshd) or accesso (the desktop), its user from /proc/PID/status, its line
 * from tty_nr in /proc/PID/stat (kernel 0.388: pts/N, ttyN; the desktop
 * ":0"), its start from starttime. It cannot be wrong after a crash, as a
 * file would; there is no history and nothing to write (pututxline: EPERM).
 * ! THE SAME LAYOUT AS lib/include/utmpx.h: keep identical.
 * ============================================================================= */
enum { RUN_LVL_U = 1, BOOT_TIME_U = 2, OLD_TIME_U = 4, INIT_PROCESS_U = 5,
       LOGIN_PROCESS_U = 6, USER_PROCESS_U = 7, DEAD_PROCESS_U = 8 };   /* <utmpx.h> */

typedef struct {
    short ut_type;
    int   ut_pid;
    char  ut_line[32];
    char  ut_id[4];
    char  ut_user[32];
    char  ut_host[256];
    short e_termination, e_exit;
    int   ut_session;
    int   tv_sec, tv_usec;
    int   ut_addr_v6[4];
    char  riserva[20];
} UtVoce;

static UtVoce *g_ut;            /* the snapshot, grown as needed: no ceiling */
static int     g_ut_n, g_ut_i = -1;
static UtVoce  g_ut_uno;        /* what getutxent hands out */

/* a whole small /proc file into b; its length, or -1 */
static int ut_leggi(const char *nome, char *b, int n)
{
    int fd = open(nome, 0), k, t = 0;

    if (fd < 0) return -1;
    while (t < n - 1 && (k = (int)read(fd, b + t, (size_t)(n - 1 - t))) > 0) t += k;
    close(fd);
    b[t] = 0;
    return t;
}

/* /proc/PID/stat: the name between the brackets, then the fields after it
 * (3 = state is campo[0]); 0 if the process went away meanwhile */
static int ut_stat(unsigned pid, char *nome, int nn, unsigned long *campo, int nc)
{
    char  p[48], b[1024], *a, *z;
    int   i;

    snprintf(p, sizeof p, "/proc/%u/stat", pid);
    if (ut_leggi(p, b, sizeof b) <= 0) return 0;
    a = strchr(b, '(');
    z = strrchr(b, ')');
    if (!a || !z || z < a) return 0;
    i = (int)(z - a - 1);
    if (i >= nn) i = nn - 1;
    memcpy(nome, a + 1, (size_t)i);
    nome[i] = 0;
    a = z + 2;
    for (i = 0; i < nc && *a; i++) {
        while (*a == ' ') a++;
        campo[i] = (*a == '-') ? 0 : strtoul(a, &a, 10);
        while (*a && *a != ' ') a++;
    }
    return i == nc;
}

static unsigned ut_uid(unsigned pid)
{
    char p[48], b[2048], *u;

    snprintf(p, sizeof p, "/proc/%u/status", pid);
    if (ut_leggi(p, b, sizeof b) <= 0 || !(u = strstr(b, "Uid:"))) return 0;
    return (unsigned)strtoul(u + 4, NULL, 10);
}

static UtVoce *ut_nuova(void)
{
    static int posti;

    if (g_ut_n == posti) {
        int     n = posti ? posti * 2 : 16;
        UtVoce *v = (UtVoce *)realloc(g_ut, (size_t)n * sizeof(UtVoce));

        if (!v) return NULL;
        g_ut = v;
        posti = n;
    }
    memset(&g_ut[g_ut_n], 0, sizeof(UtVoce));
    return &g_ut[g_ut_n++];
}

static void ut_fotografa(void)
{
    char           b[128], nome[64], padre[64];
    unsigned long  c[20], cp[2];
    long           acceso = 0, ora = (long)time(NULL);
    DIR           *d;
    struct dirent *e;
    UtVoce        *v;

    g_ut_n = 0;
    if (ut_leggi("/proc/uptime", b, sizeof b) > 0) acceso = strtol(b, NULL, 10);
    if ((v = ut_nuova()) != NULL) {
        v->ut_type = BOOT_TIME_U;
        strcpy(v->ut_line, "~");
        strcpy(v->ut_id, "~~");
        strcpy(v->ut_user, "reboot");
        v->tv_sec = (int)(ora - acceso);
    }
    if (!(d = opendir("/proc"))) return;
    while ((e = readdir(d)) != NULL) {
        unsigned pid = (unsigned)strtoul(e->d_name, NULL, 10), tty, uid;
        int      desktop;

        if (pid == 0) continue;
        /* state ppid pgrp session tty_nr ... starttime is the 20th after state */
        if (!ut_stat(pid, nome, sizeof nome, c, 20)) continue;
        if (!ut_stat((unsigned)c[1], padre, sizeof padre, cp, 2)) continue;
        if (strcmp(nome, "login") == 0 || strcmp(nome, "accesso") == 0) continue;
        desktop = strcmp(padre, "accesso") == 0;
        if (!desktop && strcmp(padre, "login") != 0) continue;
        if (!(v = ut_nuova())) break;
        tty = (unsigned)c[4];
        uid = ut_uid(pid);
        v->ut_type = USER_PROCESS_U;
        v->ut_pid = (int)pid;
        v->ut_session = (int)c[3];
        if (desktop)                 strcpy(v->ut_line, ":0");
        else if ((tty >> 8 & 0xFFF) == 136)
            snprintf(v->ut_line, sizeof v->ut_line, "pts/%u", (tty & 0xFF) | (tty >> 12 & ~0xFFu));
        else if ((tty >> 8) == 4)    snprintf(v->ut_line, sizeof v->ut_line, "tty%u", tty & 0xFF);
        else                         strcpy(v->ut_line, "console");
        {   /* ut_id: the line's last four characters, as login(1) */
            size_t l = strlen(v->ut_line);
            memcpy(v->ut_id, v->ut_line + (l > 4 ? l - 4 : 0), l > 4 ? 4 : l);
        }
        {
            struct passwd *pw = getpwuid((uid_t)uid);

            if (pw && pw->pw_name) strncpy(v->ut_user, pw->pw_name, sizeof v->ut_user - 1);
            else snprintf(v->ut_user, sizeof v->ut_user, "%u", uid);
        }
        v->tv_sec = (int)(ora - acceso + (long)(c[19] / 100));   /* starttime (field 22): 10 ms ticks */
    }
    closedir(d);
}

void setutxent(void) { ut_fotografa(); g_ut_i = 0; }
void endutxent(void) { g_ut_i = -1; }

void *getutxent(void)
{
    if (g_ut_i < 0) setutxent();
    if (g_ut_i >= g_ut_n) return NULL;
    g_ut_uno = g_ut[g_ut_i++];
    return &g_ut_uno;
}

/* the next entry of the kind asked (POSIX): the times by type, the
 * processes by ut_id */
void *getutxid(const void *chi)
{
    const UtVoce *q = (const UtVoce *)chi;
    UtVoce       *v;

    while ((v = (UtVoce *)getutxent()) != NULL) {
        if (q->ut_type >= RUN_LVL_U && q->ut_type <= OLD_TIME_U) {
            if (v->ut_type == q->ut_type) return v;
        } else if (q->ut_type >= INIT_PROCESS_U && q->ut_type <= DEAD_PROCESS_U) {
            if (v->ut_type >= INIT_PROCESS_U && v->ut_type <= DEAD_PROCESS_U &&
                strncmp(v->ut_id, q->ut_id, 4) == 0) return v;
        }
    }
    return NULL;
}

void *getutxline(const void *chi)
{
    const UtVoce *q = (const UtVoce *)chi;
    UtVoce       *v;

    while ((v = (UtVoce *)getutxent()) != NULL)
        if ((v->ut_type == USER_PROCESS_U || v->ut_type == LOGIN_PROCESS_U) &&
            strncmp(v->ut_line, q->ut_line, sizeof v->ut_line) == 0) return v;
    return NULL;
}

void *pututxline(const void *chi) { (void)chi; errno = EPERM; return NULL; }
int utmpxname(const char *f) { return (f && strcmp(f, "/var/run/utmp") == 0) ? 0 : (errno = ENOENT, -1); }
void updwtmpx(const char *f, const void *u) { (void)f; (void)u; }

/* <utmp.h>'s names: the same list and layout */
void  setutent(void)              { setutxent(); }
void  endutent(void)              { endutxent(); }
void *getutent(void)              { return getutxent(); }
void *getutid(const void *u)      { return getutxid(u); }
void *getutline(const void *u)    { return getutxline(u); }
void *pututline(const void *u)    { return pututxline(u); }
int   utmpname(const char *f)     { return utmpxname(f); }
void  updwtmp(const char *f, const void *u) { updwtmpx(f, u); }
