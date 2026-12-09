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
