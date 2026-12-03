/* =============================================================================
 * lib/libc_gnu.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * What Mesa asks of the libc (voce 88, 7 November 2026)
 *
 * The list came from building Mesa 26.2.6 on the host and comparing what its
 * libraries leave undefined with what the EX-OS libraries define. Every name
 * here is POSIX 2008 or the GNU/BSD extension every Unix libc has; Mesa is the
 * first to ask, others (Qt, LLVM, Python) ask the same.
 *
 *     open_memstream, getline, getdelim         stdio
 *     pthread_barrier_*                          threads
 *     newlocale, duplocale, freelocale,
 *     uselocale, strtod_l, strtof_l, strtold_l   locale objects
 *     stpcpy, stpncpy, qsort_r, reallocarray,
 *     secure_getenv                              strings, memory, environment
 *     sched_getaffinity, sched_setaffinity,
 *     sched_getcpu, __sched_cpucount,
 *     pthread_getaffinity_np, pthread_setaffinity_np,
 *     pthread_getcpuclockid                      processors
 *     getpriority, setpriority                   priority
 *     program_invocation_short_name              (libc_avvio.c)
 *
 * ! THEY SAY WHAT THE SYSTEM IS, NOT WHAT A PROGRAM WOULD LIKE. EX-OS has one
 * locale ("C") and one priority (sched_get_priority_min/max say 0). So a
 * locale object other than "C" is refused with ENOENT, a priority other than
 * 0 with EACCES. Processors: since kernel 0.319 the affinity calls are real
 * (SYS_CPU_AFFINITA) and sysconf gives the true count. When the kernel learns more, these
 * learn it with it; a yes here would be a lie the program builds upon.
 *
 * Included by lib/libc.c inside its static-only part: ported software links
 * libc.a, and the floppy's libc.so has no room for what no EX-OS program
 * calls. It sees the libc's own statics (struct _FILE, scarica).
 * ============================================================================= */

/* ---------------------------------------------------------------------------
 * open_memstream: a stream that writes into a buffer from malloc
 *
 * The stream is an ordinary FILE without a descriptor (fd -1): scarica()
 * hands its buffer to memstream_scarica instead of SYS_WRITE. After every
 * fflush and at fclose *dove points to the bytes written, always followed by
 * a '\0', and *quanti says how many (the position, as POSIX wants). The
 * buffer belongs to the caller: fclose does not free it.
 * --------------------------------------------------------------------------- */
static int memstream_cresce(FILE *f, size_t serve)
{
    size_t cap = f->mem_cap ? f->mem_cap : 64;
    char  *n;

    while (cap < serve + 1) {
        if (cap > (size_t)-1 / 2) { errno = ENOMEM; return -1; }
        cap *= 2;
    }
    if (cap == f->mem_cap) return 0;
    n = (char *)realloc(f->mem, cap);
    if (n == NULL) { errno = ENOMEM; return -1; }
    f->mem = n;
    f->mem_cap = cap;
    return 0;
}

static void memstream_annuncia(FILE *f)
{
    *f->mem_dove   = f->mem;
    *f->mem_quanti = f->mem_pos < f->mem_fine ? f->mem_pos : f->mem_fine;
}

static int memstream_scarica(FILE *f)
{
    size_t n = f->pos;

    f->pos = 0;
    if (n == 0) { memstream_annuncia(f); return 0; }
    if (memstream_cresce(f, f->mem_pos + n) != 0) { f->flag |= _F_ERR; return -1; }
    /* a seek past the end leaves a hole: POSIX fills it with zeros */
    if (f->mem_pos > f->mem_fine) memset(f->mem + f->mem_fine, 0, f->mem_pos - f->mem_fine);
    memcpy(f->mem + f->mem_pos, f->buf, n);
    f->mem_pos += n;
    if (f->mem_pos > f->mem_fine) f->mem_fine = f->mem_pos;
    f->mem[f->mem_fine] = '\0';
    memstream_annuncia(f);
    return 0;
}

FILE *open_memstream(char **dove, size_t *quanti)
{
    FILE *f;

    if (dove == NULL || quanti == NULL) { errno = EINVAL; return NULL; }
    f = fdopen(0, "w");             /* the buffer and the lock, set as for a file */
    if (f == NULL) return NULL;
    f->fd = -1;                     /* no descriptor: fclose closes nothing */
    f->mem_dove = dove;
    f->mem_quanti = quanti;
    if (memstream_cresce(f, 0) != 0) { fclose(f); return NULL; }
    f->mem[0] = '\0';
    memstream_annuncia(f);
    return f;
}

static long memstream_dove(FILE *f)
{
    return (long)f->mem_pos + ((f->flag & _F_INSCRIT) ? (long)f->pos : 0);
}

static int memstream_vai(FILE *f, long off, int da)
{
    long base;

    if (memstream_scarica(f) != 0) return -1;
    f->flag &= ~(unsigned)_F_INSCRIT;
    base = da == 0 ? 0 : da == 1 ? (long)f->mem_pos : da == 2 ? (long)f->mem_fine : -1;
    if (base < 0 || (off < 0 && -off > base)) { errno = EINVAL; return -1; }
    f->mem_pos = (size_t)(base + off);
    f->flag &= ~(unsigned)_F_EOF;
    memstream_annuncia(f);
    return 0;
}

/* ---------------------------------------------------------------------------
 * getline, getdelim: a whole line, however long, in a buffer that grows
 * --------------------------------------------------------------------------- */
ssize_t getdelim(char **riga, size_t *dim, int delim, FILE *f)
{
    size_t n = 0;
    int    c;

    if (riga == NULL || dim == NULL || f == NULL) { errno = EINVAL; return -1; }
    if (*riga == NULL) *dim = 0;

    flockfile(f);
    for (;;) {
        c = fgetc_unlocked(f);
        if (c == EOF) break;
        if (n + 2 > *dim) {
            size_t nuova = *dim ? *dim * 2 : 128;
            char  *p;
            while (nuova < n + 2) nuova *= 2;
            p = (char *)realloc(*riga, nuova);
            if (p == NULL) { funlockfile(f); errno = ENOMEM; return -1; }
            *riga = p;
            *dim  = nuova;
        }
        (*riga)[n++] = (char)c;
        if (c == delim) break;
    }
    funlockfile(f);

    if (n == 0) return -1;          /* end of file (or an error) before any byte */
    (*riga)[n] = '\0';
    return (ssize_t)n;
}

ssize_t getline(char **riga, size_t *dim, FILE *f)
{
    return getdelim(riga, dim, '\n', f);
}

/* ---------------------------------------------------------------------------
 * pthread_barrier: N threads wait until the last one arrives
 *
 * A mutex, a condition and a generation counter. The generation is what
 * makes a barrier reusable: a thread released from round k that runs ahead
 * and waits again is in round k+1, and the threads of round k still waking
 * up compare against THEIR round, not against a count already reset.
 * --------------------------------------------------------------------------- */
typedef struct {
    pthread_mutex_t m;
    pthread_cond_t  c;
    unsigned int    quanti;     /* how many must arrive */
    unsigned int    arrivati;   /* how many are waiting in this round */
    unsigned int    giro;       /* the round */
} pthread_barrier_t;
typedef struct { int condiviso; } pthread_barrierattr_t;
#define PTHREAD_BARRIER_SERIAL_THREAD  (-1)

int pthread_barrierattr_init(pthread_barrierattr_t *a)    { if (!a) return EINVAL; a->condiviso = 0; return 0; }
int pthread_barrierattr_destroy(pthread_barrierattr_t *a) { return a ? 0 : EINVAL; }
int pthread_barrierattr_getpshared(const pthread_barrierattr_t *a, int *v)
{
    if (!a || !v) return EINVAL;
    *v = a->condiviso;
    return 0;
}
int pthread_barrierattr_setpshared(pthread_barrierattr_t *a, int v)
{
    /* PTHREAD_PROCESS_SHARED (1) would need the mutex in shared memory to
     * work across processes: EX-OS's threads are inside one process. */
    if (!a || (v != 0 && v != 1)) return EINVAL;
    if (v == 1) return 95;      /* ENOTSUP */
    a->condiviso = v;
    return 0;
}

int pthread_barrier_init(pthread_barrier_t *b, const pthread_barrierattr_t *a, unsigned int quanti)
{
    (void)a;
    if (b == NULL || quanti == 0) return EINVAL;
    pthread_mutex_init(&b->m, NULL);
    pthread_cond_init(&b->c, NULL);
    b->quanti = quanti;
    b->arrivati = 0;
    b->giro = 0;
    return 0;
}

int pthread_barrier_destroy(pthread_barrier_t *b)
{
    if (b == NULL) return EINVAL;
    pthread_mutex_lock(&b->m);
    if (b->arrivati > 0) { pthread_mutex_unlock(&b->m); return EBUSY; }
    pthread_mutex_unlock(&b->m);
    pthread_cond_destroy(&b->c);
    pthread_mutex_destroy(&b->m);
    return 0;
}

int pthread_barrier_wait(pthread_barrier_t *b)
{
    unsigned int mio;

    if (b == NULL) return EINVAL;
    pthread_mutex_lock(&b->m);
    mio = b->giro;
    if (++b->arrivati == b->quanti) {
        b->arrivati = 0;
        b->giro++;
        pthread_cond_broadcast(&b->c);
        pthread_mutex_unlock(&b->m);
        return PTHREAD_BARRIER_SERIAL_THREAD;   /* exactly one thread per round */
    }
    while (mio == b->giro) pthread_cond_wait(&b->c, &b->m);
    pthread_mutex_unlock(&b->m);
    return 0;
}

/* ---------------------------------------------------------------------------
 * Locale objects (1 December 2026: two of them). "C" and "C.UTF-8" differ in
 * LC_CTYPE only (see setlocale in libc.c), so there is one static object for
 * each; the _l functions of numbers behave as their plain versions because
 * both locales write numbers the C way: the decimal point of strtod is '.',
 * which is what Mesa wants it for.
 * --------------------------------------------------------------------------- */
struct __exos_locale { int utf8; };
typedef struct __exos_locale *locale_t;
static struct __exos_locale g_locale_c = { 0 }, g_locale_cu = { 1 };
#define LC_GLOBAL_LOCALE_V ((locale_t)-1L)
static locale_t g_locale_in_uso = LC_GLOBAL_LOCALE_V;

locale_t newlocale(int maschera, const char *nome, locale_t base)
{
    int utf8 = (base && base != LC_GLOBAL_LOCALE_V) ? base->utf8 : 0;
    int c;
    if ((maschera & ~0x7F) || !nome) { errno = EINVAL; return (locale_t)0; }
    for (c = 1; c <= 6; c++) {
        const char *n;
        int v;
        if (!(maschera & (1 << c))) continue;
        n = nome[0] ? nome : loc_ambiente(c);
        v = loc_nome(n, strlen(n));
        if (v < 0) { errno = ENOENT; return (locale_t)0; }
        if (c == 2) utf8 = v;                   /* LC_CTYPE */
    }
    return utf8 ? &g_locale_cu : &g_locale_c;
}

locale_t duplocale(locale_t l)
{
    if (l == (locale_t)0) { errno = EINVAL; return (locale_t)0; }
    if (l == LC_GLOBAL_LOCALE_V) return g_mb_globale ? &g_locale_cu : &g_locale_c;
    return l;
}

void freelocale(locale_t l) { (void)l; }   /* the two objects are static */

/* ! ONE SETTING FOR THE WHOLE PROCESS, not one per thread (the libc has no
 * thread-local data of its own): a program that switches a thread to
 * "C.UTF-8" switches them all. Mesa and Qt only ever ask for "C". */
locale_t uselocale(locale_t l)
{
    locale_t prima = g_locale_in_uso;
    if (l != (locale_t)0) {
        g_locale_in_uso = l;
        g_mb_uso = (l == LC_GLOBAL_LOCALE_V) ? -1 : l->utf8;
    }
    return prima;
}

/* getlocalename_l (POSIX 2024; 2/12/2026, gnulib in gettext's libintl):
 * the name of one category of a locale object. LC_GLOBAL_LOCALE asks the
 * global one, as setlocale(category, NULL). The two objects differ in
 * LC_CTYPE only, so every other category of either is "C"; LC_ALL of an
 * object: its LC_CTYPE, the name that tells them apart. */
const char *getlocalename_l(int categoria, locale_t l)
{
    if (l == (locale_t)0 || categoria < 0 || categoria > 6) { errno = EINVAL; return NULL; }
    if (l == LC_GLOBAL_LOCALE_V) return setlocale(categoria, NULL);
    if (categoria == 2 || categoria == 0) return l->utf8 ? "C.UTF-8" : "C";
    return "C";
}

double      strtod_l(const char *s, char **fine, locale_t l)  { (void)l; return strtod(s, fine); }
float       strtof_l(const char *s, char **fine, locale_t l)  { (void)l; return strtof(s, fine); }
long double strtold_l(const char *s, char **fine, locale_t l) { (void)l; return strtold(s, fine); }

/* ---------------------------------------------------------------------------
 * nl_langinfo (1 December 2026, voce 144: LibreOffice's sal reads CODESET
 * to turn the system's bytes into Unicode). POSIX's answers, the same in
 * "C" and "C.UTF-8" but CODESET: UTF-8, or ISO-8859-1 in "C" (not glibc's
 * ANSI_X3.4-1968: here mbrtowc makes byte 0xE8 the character U+00E8, and a
 * program converting with the name it reads must get the same characters).
 * An unknown item gives "", as POSIX says.
 * --------------------------------------------------------------------------- */
#include <langinfo.h>
static const char *const nl_giorni[14] = {
    "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat",
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *const nl_mesi[24] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    "January", "February", "March", "April", "May", "June", "July", "August",
    "September", "October", "November", "December" };

char *nl_langinfo(nl_item it)
{
    const char *r = "";
    if (it >= ABDAY_1 && it <= DAY_7) r = nl_giorni[it - ABDAY_1];
    else if (it >= ABMON_1 && it <= MON_12) r = nl_mesi[it - ABMON_1];
    else switch (it) {
    case AM_STR:      r = "AM"; break;
    case PM_STR:      r = "PM"; break;
    case D_T_FMT:     r = "%a %b %e %H:%M:%S %Y"; break;
    case D_FMT:       r = "%m/%d/%y"; break;
    case T_FMT:       r = "%H:%M:%S"; break;
    case T_FMT_AMPM:  r = "%I:%M:%S %p"; break;
    case CODESET:     r = mb_utf8() ? "UTF-8" : "ISO-8859-1"; break;
    case RADIXCHAR:   r = "."; break;
    case CRNCYSTR:    r = "-"; break;
    case YESEXPR:     r = "^[yY]"; break;
    case NOEXPR:      r = "^[nN]"; break;
    default:          break;      /* THOUSEP, ERA..., YESSTR, NOSTR: empty */
    }
    return (char *)r;
}

char *nl_langinfo_l(nl_item it, locale_t l)
{
    if (it == CODESET && l && l != LC_GLOBAL_LOCALE_V)
        return (char *)(l->utf8 ? "UTF-8" : "ISO-8859-1");
    return nl_langinfo(it);
}

/* ---------------------------------------------------------------------------
 * backtrace (1 December 2026, voce 144: LibreOffice's sal). The unwinder of
 * libgcc walks the .eh_frame tables, so frame pointers are not needed.
 * ! STRONG ONLY IN THE SYSROOT'S LIBC (EXOS_LIBC_PORTATI): there gcc always
 * links libgcc.a after -lc and the reference finds it; the system's own
 * programs link no libgcc, so for them it is weak and a missing unwinder
 * means 0 frames, never a link error.
 * --------------------------------------------------------------------------- */
#include <execinfo.h>

/* The walk along the frame pointers: frame -> [saved frame pointer, return
 * address]. Every frame must lie inside the thread's stack (the kernel says
 * where: SYS_THREAD_PILA, no malloc, fine in a signal handler) or the
 * signal stack, and the chain must go upwards: a function built without
 * frame pointer ends the walk, never a fault. Complete for code built with
 * -fno-omit-frame-pointer. salta = return addresses not reported. */
#ifndef SS_ONSTACK
#define SS_ONSTACK 1            /* as libc.h, which libc.c does not include */
#endif
static int bt_in(uintptr_t p, uintptr_t lo, uintptr_t hi)
{
    return lo < hi && p >= lo && p <= hi - 2 * sizeof(uintptr_t) && !(p & (sizeof(uintptr_t) - 1));
}

static inline __attribute__((always_inline)) int bt_cornici(void **buffer, int size, uintptr_t fp, int salta)
{
    uint32_t pila[2] = { 0, 0 };
    uintptr_t lo = 0, hi = 0, alo = 0, ahi = 0, prossimo;
    stack_t ss;
    int n = 0;
    if (size <= 0) return 0;
    if ((int32_t)_syscall2(SYS_THREAD_PILA, 0, (uintptr_t)pila) == 0) { lo = pila[0]; hi = pila[1]; }
    if (sigaltstack(NULL, &ss) == 0 && (ss.ss_flags & SS_ONSTACK)) {
        alo = (uintptr_t)ss.ss_sp; ahi = alo + ss.ss_size;
    }
    while (n < size && (bt_in(fp, lo, hi) || bt_in(fp, alo, ahi))) {
        uintptr_t ip = ((uintptr_t *)fp)[1];
        if (ip == 0) break;
        if (salta > 0) salta--;
        else buffer[n++] = (void *)ip;
        prossimo = ((uintptr_t *)fp)[0];
        /* upwards; or off the signal stack into the interrupted one */
        if (prossimo <= fp && !(bt_in(fp, alo, ahi) && bt_in(prossimo, lo, hi))) break;
        fp = prossimo;
    }
    return n;
}

#if defined(__x86_64__) && defined(EXOS_LIBC_PORTATI)
/* ! A 64-BIT PORT: THE UNWINDER OF libgcc (.eh_frame), right with
 * -fomit-frame-pointer too. In the static libc.a a direct reference (gcc
 * links libgcc.a after -lc). In the shared one, /lib/ld-exos.so, no name may
 * stay undefined (tools/costruisci-ld.sh): it is looked up when first needed
 * (libgcc_s.so of a C++ program); none -> the frame pointers.
 * backtrace is in assembly with its own CFI: the libc may be compiled
 * without unwind tables, and the unwinder stops at the first frame it has no
 * FDE for - backtrace itself, zero frames. */
struct _Unwind_Context;
typedef int (*bt_passo_fn)(struct _Unwind_Context *, void *);
typedef int (*bt_unwind_fn)(bt_passo_fn, void *);
typedef unsigned long (*bt_getip_fn)(struct _Unwind_Context *);
static bt_getip_fn g_bt_getip;
typedef struct { void **buf; int max, n, salta; } BtRaccolta;

static int __attribute__((used)) bt_passo(struct _Unwind_Context *ctx, void *arg)
{
    BtRaccolta *r = arg;
    unsigned long ip = g_bt_getip(ctx);
    if (r->salta > 0) { r->salta--; return 0; }      /* backtrace itself */
    if (r->n >= r->max || ip == 0) return 5;          /* _URC_END_OF_STACK */
    r->buf[r->n++] = (void *)ip;
    return 0;                                         /* _URC_NO_REASON */
}

#ifdef EXOS_LIBC_ELF
#define RTLD_DEFAULT_V ((void *)0)    /* RTLD_DEFAULT of libc.h */
static bt_unwind_fn g_bt_unwind;
static int g_bt_cercato;
static bt_unwind_fn __attribute__((used)) bt_trova(void)
{
    if (!g_bt_cercato) {
        void *u = dlsym(RTLD_DEFAULT_V, "_Unwind_Backtrace");
        void *g = dlsym(RTLD_DEFAULT_V, "_Unwind_GetIP");
        if (u && g) { g_bt_getip = (bt_getip_fn)g; g_bt_unwind = (bt_unwind_fn)u; }
        g_bt_cercato = 1;
    }
    return g_bt_unwind;
}
#else
extern int _Unwind_Backtrace(bt_passo_fn, void *);
extern unsigned long _Unwind_GetIP(struct _Unwind_Context *);
static bt_unwind_fn __attribute__((used)) bt_trova(void)
{
    g_bt_getip = _Unwind_GetIP;
    return _Unwind_Backtrace;
}
#endif

/* called from the assembly when there is no unwinder: its own return
 * address (into backtrace) is skipped, then backtrace's frame (rbp-chained,
 * the assembly pushes it) leads to the caller */
static int __attribute__((used, noinline)) bt_senza(void **buffer, int size)
{
    return bt_cornici(buffer, size, (uintptr_t)__builtin_frame_address(0), 1);
}

/* int backtrace(void **buffer, int size): record at -32(%rbp) */
__asm__(".text\n.globl backtrace\n.type backtrace, @function\nbacktrace:\n"
        " .cfi_startproc\n pushq %rbp\n .cfi_def_cfa_offset 16\n .cfi_offset %rbp, -16\n"
        " movq %rsp, %rbp\n .cfi_def_cfa_register %rbp\n subq $32, %rsp\n"
        " movq %rdi, -32(%rbp)\n movl %esi, -24(%rbp)\n movl $0, -20(%rbp)\n movl $1, -16(%rbp)\n"
        " xorl %eax, %eax\n testl %esi, %esi\n jle 1f\n"
        " call bt_trova\n testq %rax, %rax\n jz 2f\n"
        " leaq -32(%rbp), %rsi\n leaq bt_passo(%rip), %rdi\n call *%rax\n"
        " movl -20(%rbp), %eax\n jmp 1f\n"
        "2: movq -32(%rbp), %rdi\n movl -24(%rbp), %esi\n call bt_senza\n"
        "1: leave\n .cfi_def_cfa %rsp, 8\n ret\n .cfi_endproc\n.size backtrace, .-backtrace\n");
#else
/* ! i386 AND THE SYSTEM'S OWN LIBC: THE FRAME POINTERS. The 32-bit libgcc
 * is SJLJ (unwind-sjlj.c): its _Unwind_Backtrace only knows the frames that
 * registered a setjmp context, and with none it reads through a NULL (page
 * fault at 0x4, langbtprova on 1/12/2026). The system's programs link no
 * libgcc at all. Inline here, so backtrace's own frame (it has one: it asks
 * for its frame address) is the first, and its return address the caller. */
int __attribute__((noinline)) backtrace(void **buffer, int size)
{
    return bt_cornici(buffer, size, (uintptr_t)__builtin_frame_address(0), 0);
}
#endif

/* finite (1 December 2026, LibreOffice): the old BSD/glibc function */
int finite(double x)       { return __builtin_isfinite(x); }
int finitef(float x)       { return __builtin_isfinite(x); }
int finitel(long double x) { return __builtin_isfinite(x); }

/* one line, glibc's form; returns its length (without the '\0') */
static int bt_riga(void *ip, char *out, size_t cap)
{
    DlInfo d;                      /* Dl_info of libc.h */
    if (!dladdr(ip, &d) || !d.dli_fname)
        return snprintf(out, cap, "[%p]", ip);
    if (d.dli_sname && d.dli_saddr)
        return snprintf(out, cap, "%s(%s+0x%lx) [%p]", d.dli_fname, d.dli_sname,
                        (unsigned long)((char *)ip - (char *)d.dli_saddr), ip);
    return snprintf(out, cap, "%s(+0x%lx) [%p]", d.dli_fname,
                    (unsigned long)((char *)ip - (char *)d.dli_fbase), ip);
}

/* ! ONE malloc, as glibc: the caller frees the array only */
char **backtrace_symbols(void *const *buffer, int size)
{
    size_t tot = 0, i;
    char riga[1024], **v, *p;
    if (size <= 0) return NULL;
    for (i = 0; i < (size_t)size; i++) {
        int l = bt_riga(buffer[i], riga, sizeof riga);
        tot += (size_t)(l < (int)sizeof riga ? l : (int)sizeof riga - 1) + 1;
    }
    v = malloc((size_t)size * sizeof(char *) + tot);
    if (!v) return NULL;
    p = (char *)(v + size);
    for (i = 0; i < (size_t)size; i++) {
        int l = bt_riga(buffer[i], riga, sizeof riga);
        if (l >= (int)sizeof riga) l = (int)sizeof riga - 1;
        memcpy(p, riga, (size_t)l + 1);
        v[i] = p;
        p += l + 1;
    }
    return v;
}

/* no malloc: usable from a signal handler after a crash */
void backtrace_symbols_fd(void *const *buffer, int size, int fd)
{
    char riga[1024];
    int i;
    for (i = 0; i < size; i++) {
        int l = bt_riga(buffer[i], riga, sizeof riga - 1);
        if (l > (int)sizeof riga - 2) l = (int)sizeof riga - 2;
        riga[l++] = '\n';
        write(fd, riga, (size_t)l);
    }
}

/* ---------------------------------------------------------------------------
 * Strings, memory, environment
 * --------------------------------------------------------------------------- */
char *stpcpy(char *d, const char *s)
{
    while ((*d = *s++) != '\0') d++;
    return d;                       /* the '\0' just written */
}

char *stpncpy(char *d, const char *s, size_t n)
{
    size_t i = 0;
    while (i < n && s[i]) { d[i] = s[i]; i++; }
    {
        char *fine = d + i;
        while (i < n) d[i++] = '\0';
        return fine;
    }
}

/* qsort_r, the GNU order (the context is the comparison's LAST argument, as
 * POSIX 2024 also chose). The same shell sort as qsort, and for its reasons. */
void qsort_r(void *base, size_t n, size_t dim,
             int (*cmp)(const void *, const void *, void *), void *ctx)
{
    char  *v = (char *)base;
    size_t salto;

    if (base == NULL || cmp == NULL || dim == 0) return;
    for (salto = n / 2; salto > 0; salto /= 2) {
        size_t i;
        for (i = salto; i < n; i++) {
            size_t j;
            for (j = i; j >= salto; j -= salto) {
                char *a = v + (j - salto) * dim;
                char *b = v + j * dim;
                size_t k;
                if (cmp(a, b, ctx) <= 0) break;
                for (k = 0; k < dim; k++) { char t = a[k]; a[k] = b[k]; b[k] = t; }
            }
        }
    }
}

void *reallocarray(void *p, size_t n, size_t dim)
{
    if (dim != 0 && n > (size_t)-1 / dim) { errno = ENOMEM; return NULL; }
    return realloc(p, n * dim);
}

/* secure_getenv: NULL in a program running with someone else's rights. */
char *secure_getenv(const char *nome)
{
    if (getuid() != geteuid()) return NULL;
    return getenv(nome);
}

/* ---------------------------------------------------------------------------
 * Processors. A set as glibc has it (1024 bits): the macros CPU_ZERO,
 * CPU_SET, CPU_ISSET, CPU_COUNT are in <sched.h>; CPU_COUNT calls
 * __sched_cpucount, the name glibc gives it, since programs built
 * elsewhere call that.
 * --------------------------------------------------------------------------- */
typedef struct { unsigned long bit[1024 / (8 * sizeof(unsigned long))]; } cpu_set_t;

int __sched_cpucount(size_t dim, const cpu_set_t *s)
{
    const unsigned char *p = (const unsigned char *)s;
    int n = 0;
    size_t i;
    /* by hand: __builtin_popcount becomes a libgcc call (__popcountdi2),
     * and the system's programs link no libgcc */
    for (i = 0; i < dim; i++) {
        unsigned int b = p[i];
        while (b) { n += (int)(b & 1u); b >>= 1; }
    }
    return n;
}

/* The sets go to the kernel as 32-bit words: on a little-endian machine
 * the bytes of a set of unsigned long are the same bytes (kernel 0.319, voce
 * 92; up to then the answer was always {0}). A size that is not whole words
 * goes through a copy. pid 0 = the calling thread, as on Linux. */
static int affinita_dai(int pid, size_t dim, cpu_set_t *s)
{
    unsigned int parole = (unsigned int)((dim + 3) / 4), *w;
    int r;

    if (s == NULL || dim == 0) { errno = EINVAL; return -1; }
    w = (unsigned int *)calloc(parole, 4);
    if (w == NULL) { errno = ENOMEM; return -1; }
    r = cpu_aff_leggi(pid, w, parole);
    if (r >= 0) memcpy(s, w, dim);
    free(w);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

static int affinita_va(int pid, size_t dim, const cpu_set_t *s)
{
    unsigned int parole = (unsigned int)((dim + 3) / 4), *w;
    int r;

    if (s == NULL || dim == 0) { errno = EINVAL; return -1; }
    w = (unsigned int *)calloc(parole, 4);
    if (w == NULL) { errno = ENOMEM; return -1; }
    memcpy(w, s, dim);
    r = cpu_aff_scrivi(pid, w, parole);
    free(w);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

int sched_getaffinity(int pid, size_t dim, cpu_set_t *s)       { return affinita_dai(pid, dim, s); }
int sched_setaffinity(int pid, size_t dim, const cpu_set_t *s) { return affinita_va(pid, dim, s); }
int sched_getcpu(void)
{
    int r = cpu_qui();

    if (r < 0) { errno = -r; return -1; }
    return r;
}

/* the _np versions return the error instead of setting errno; a thread is
 * named by its kernel id (Filo.tid) */
int pthread_getaffinity_np(pthread_t t, size_t dim, cpu_set_t *s)
{
    return affinita_dai(((Filo *)t)->tid, dim, s) ? errno : 0;
}
int pthread_setaffinity_np(pthread_t t, size_t dim, const cpu_set_t *s)
{
    return affinita_va(((Filo *)t)->tid, dim, s) ? errno : 0;
}

/* A thread's CPU clock. clock_gettime answers CLOCK_THREAD_CPUTIME_ID with
 * the monotonic time (the kernel counts no CPU time per thread yet), and only
 * for the thread that asks: so only the calling thread has a clock. */
int pthread_getcpuclockid(pthread_t t, int *orologio)
{
    if (orologio == NULL) return EINVAL;
    if (t != pthread_self()) return ENOENT;     /* POSIX: not supported */
    *orologio = 3;                              /* CLOCK_THREAD_CPUTIME_ID */
    return 0;
}

/* ---------------------------------------------------------------------------
 * Priority: there is one, 0 (see sched_get_priority_min/max).
 * --------------------------------------------------------------------------- */
int getpriority(int quale, unsigned int chi)
{
    if (quale < 0 || quale > 2) { errno = EINVAL; return -1; }
    (void)chi;
    errno = 0;          /* -1 is a valid priority: callers look at errno */
    return 0;
}

int setpriority(int quale, unsigned int chi, int prio)
{
    if (quale < 0 || quale > 2) { errno = EINVAL; return -1; }
    (void)chi;
    if (prio != 0) { errno = EACCES; return -1; }
    return 0;
}
