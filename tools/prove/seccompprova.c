/* tools/prove/seccompprova.c - seccomp filters as Linux's (D42)
 *
 * Runs on Linux too, and must pass there: that is the reference. Every
 * filter is written in Linux's numbers; EX-OS's kernel shows its calls in
 * Linux's view (kernel/syscall/seccomp_linux.c).
 *
 *     seccompprova            all the checks, "SK FINE TUTTO" at the end
 *     seccompprova -dopo-exec (run by itself after exec, filtered)
 */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/inotify.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <time.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <ucontext.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>

#if defined(__x86_64__)
#define ARCH       AUDIT_ARCH_X86_64
#define REG_NR     REG_RAX
#else
#define ARCH       AUDIT_ARCH_I386
#define REG_NR     REG_EAX
#endif

#ifndef SYS_SECCOMP
#define SYS_SECCOMP 1      /* si_code; glibc hides it in some versions */
#endif

static int male;
static const char *argv0_;

#define CONTROLLA(cond, ...) do { if (cond) printf("SK BENE " __VA_ARGS__); \
    else { printf("SK MALE " __VA_ARGS__); male++; } printf("\n"); fflush(stdout); } while (0)

static long sc(unsigned op, unsigned flag, void *arg)
{
    return syscall(SYS_seccomp, op, flag, arg);
}

static int metti(struct sock_filter *f, unsigned short n, unsigned flag)
{
    struct sock_fprog p = { n, f };

    return (int)sc(SECCOMP_SET_MODE_FILTER, flag, &p);
}

#define CARICA(campo)  BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, campo))

/* the main filter: dup -> E2BIG, getppid -> TRAP 42, kill(.., SIGUSR2) ->
 * KILL_PROCESS, a foreign architecture -> KILL, the rest allowed */
static struct sock_filter principale[] = {
    CARICA(arch),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, ARCH, 1, 0),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
    CARICA(nr),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_dup, 0, 1),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | E2BIG),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_getppid, 0, 1),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRAP | 42),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_kill, 0, 3),
    CARICA(args[1]),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SIGUSR2, 0, 1),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
};

/* the second: dup allowed (the first still says E2BIG: the strictest
 * wins), close -> EXDEV, a scratch word stored and read back */
static struct sock_filter secondo[] = {
    CARICA(nr),
    BPF_STMT(BPF_ST, 3),
    BPF_STMT(BPF_LD | BPF_MEM, 3),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_close, 0, 1),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EXDEV),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
};

static volatile int    t_preso, t_codice, t_nr, t_errno, t_reg;
static volatile unsigned t_arch;
static volatile void  *t_dove;

static void gestore(int sig, siginfo_t *si, void *ctx)
{
    ucontext_t *uc = ctx;

    (void)sig;
    t_preso  = 1;
    t_codice = si->si_code;
    t_nr     = si->si_syscall;
    t_arch   = si->si_arch;
    t_errno  = si->si_errno;
    t_dove   = si->si_call_addr;
    t_reg    = (int)uc->uc_mcontext.gregs[REG_NR];  /* Chromium's check */
    uc->uc_mcontext.gregs[REG_NR] = 4242;           /* the call's result */
}

static int stato_di(pid_t p)
{
    int s = 0;

    while (waitpid(p, &s, 0) < 0 && errno == EINTR) ;
    return s;
}

static volatile int filo_via, filo_fatto, filo_esito, filo_errno;

static void *filo(void *x)
{
    (void)x;
    while (!filo_via) usleep(1000);
    filo_esito = dup(1);
    filo_errno = errno;
    filo_fatto = 1;
    return NULL;
}

static int dopo_exec(void)
{
    int r = dup(1), e = errno;

    CONTROLLA(r == -1 && e == E2BIG, "exec: il filtro resta (dup %d errno %d)", r, e);
    CONTROLLA(prctl(PR_GET_SECCOMP) == 2, "exec: PR_GET_SECCOMP 2");
    CONTROLLA(prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0) == 1, "exec: no_new_privs resta");
    return male ? 1 : 0;
}

/* in a child: everything that leaves the process filtered */
static int filtrato(const char *io)
{
    struct sigaction sa;
    volatile int     prima = 12345;     /* lives across the TRAP */
    int              r, e;
    long             pp;
    pid_t            p;

    CONTROLLA(prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0) == 0, "no_new_privs spento all'inizio");
    if (getuid() != 0) {
        r = metti(principale, sizeof principale / sizeof principale[0], 0); e = errno;
        CONTROLLA(r == -1 && e == EACCES, "senza no_new_privs EACCES (%d %d)", r, e);
    } else printf("SK INFO root: il filtro senza no_new_privs e' permesso\n");
    CONTROLLA(prctl(PR_SET_NO_NEW_PRIVS, 2, 0, 0, 0) == -1 && errno == EINVAL, "PR_SET_NO_NEW_PRIVS 2: EINVAL");
    CONTROLLA(prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0, "PR_SET_NO_NEW_PRIVS");
    CONTROLLA(prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0) == 1, "no_new_privs acceso");

    {   /* the checks at load time */
        struct sock_filter senza_ret[] = { CARICA(nr) };
        struct sock_filter fuori[] = { CARICA(nr), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 1, 5, 0),
                                       BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW) };
        struct sock_filter oltre[] = { BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 64),
                                       BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW) };
        struct sock_filter storto[] = { BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 2),
                                        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW) };
        struct sock_filter mem[] = { BPF_STMT(BPF_LD | BPF_MEM, 2),
                                     BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW) };
        struct sock_filter byte[] = { BPF_STMT(BPF_LD | BPF_B | BPF_ABS, 0),
                                      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW) };
        struct sock_filter divz[] = { BPF_STMT(BPF_ALU | BPF_DIV | BPF_K, 0),
                                      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW) };

        r = metti(senza_ret, 1, 0); e = errno;
        CONTROLLA(r == -1 && e == EINVAL, "filtro senza RET in fondo: EINVAL (%d %d)", r, e);
        r = metti(fuori, 3, 0); e = errno;
        CONTROLLA(r == -1 && e == EINVAL, "salto fuori dal filtro: EINVAL (%d %d)", r, e);
        r = metti(oltre, 2, 0); e = errno;
        CONTROLLA(r == -1 && e == EINVAL, "lettura oltre seccomp_data: EINVAL (%d %d)", r, e);
        r = metti(storto, 2, 0); e = errno;
        CONTROLLA(r == -1 && e == EINVAL, "lettura non allineata: EINVAL (%d %d)", r, e);
        r = metti(mem, 2, 0); e = errno;
        CONTROLLA(r == -1 && e == EINVAL, "memoria letta prima di scriverla: EINVAL (%d %d)", r, e);
        r = metti(byte, 2, 0); e = errno;
        CONTROLLA(r == -1 && e == EINVAL, "BPF_B non e' di seccomp: EINVAL (%d %d)", r, e);
        r = metti(divz, 2, 0); e = errno;
        CONTROLLA(r == -1 && e == EINVAL, "divisione per zero costante: EINVAL (%d %d)", r, e);
        r = metti(senza_ret, 0, 0); e = errno;
        CONTROLLA(r == -1 && e == EINVAL, "filtro vuoto: EINVAL (%d %d)", r, e);
        r = metti(principale, 1, SECCOMP_FILTER_FLAG_NEW_LISTENER << 8); e = errno;
        CONTROLLA(r == -1 && e == EINVAL, "flag sconosciuto: EINVAL (%d %d)", r, e);
    }
    {
        unsigned a = SECCOMP_RET_TRAP, b = 0x12340000u;

        CONTROLLA(sc(SECCOMP_GET_ACTION_AVAIL, 0, &a) == 0, "GET_ACTION_AVAIL TRAP");
        r = (int)sc(SECCOMP_GET_ACTION_AVAIL, 0, &b); e = errno;
        CONTROLLA(r == -1 && e == EOPNOTSUPP, "GET_ACTION_AVAIL sconosciuta: EOPNOTSUPP (%d %d)", r, e);
    }
    CONTROLLA(prctl(PR_GET_SECCOMP) == 0, "PR_GET_SECCOMP 0 prima del filtro");

    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = gestore;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSYS, &sa, NULL);

    r = metti(principale, sizeof principale / sizeof principale[0], 0);
    CONTROLLA(r == 0, "filtro principale (%d errno %d)", r, r ? errno : 0);
    CONTROLLA(prctl(PR_GET_SECCOMP) == 2, "PR_GET_SECCOMP 2");

    r = dup(1); e = errno;
    CONTROLLA(r == -1 && e == E2BIG, "dup: ERRNO E2BIG dal filtro (%d %d)", r, e);

    pp = (long)getppid();
    CONTROLLA(t_preso && pp == 4242, "getppid: TRAP, il gestore da' 4242 (%ld)", pp);
    CONTROLLA(t_codice == SYS_SECCOMP && t_nr == __NR_getppid && t_arch == ARCH && t_errno == 42,
              "SIGSYS: si_code %d si_syscall %d si_arch 0x%x si_errno %d", t_codice, t_nr, t_arch, t_errno);
    CONTROLLA(t_reg == __NR_getppid, "nel contesto il numero di Linux (%d)", t_reg);
    CONTROLLA(t_dove != NULL, "si_call_addr %p", (void *)t_dove);
    CONTROLLA(prima == 12345, "i registri del programma tornano dopo il TRAP");

    /* before the second filter: with close refused the loader cannot start */
    p = fork();
    if (p == 0) {
        execl(io, io, "-dopo-exec", (char *)NULL);
        _exit(10);
    }
    r = stato_di(p);
    CONTROLLA(WIFEXITED(r) && WEXITSTATUS(r) == 0, "exec: il programma nuovo e' filtrato (0x%x)", r);

    r = close(100); e = errno;
    CONTROLLA(r == -1 && e == EBADF, "close senza il secondo filtro: EBADF (%d)", e);
    r = metti(secondo, sizeof secondo / sizeof secondo[0], 0);
    CONTROLLA(r == 0, "secondo filtro (%d)", r);
    r = close(100); e = errno;
    CONTROLLA(r == -1 && e == EXDEV, "close: EXDEV dal secondo (%d %d)", r, e);
    r = dup(1); e = errno;
    CONTROLLA(r == -1 && e == E2BIG, "dup: vince il piu' severo (%d %d)", r, e);

    p = fork();
    if (p == 0) {
        r = dup(1);
        _exit(r == -1 && errno == E2BIG ? 7 : 8);
    }
    r = stato_di(p);
    CONTROLLA(WIFEXITED(r) && WEXITSTATUS(r) == 7, "fork: il figlio eredita i filtri (0x%x)", r);

    p = fork();
    if (p == 0) {
        kill(getpid(), SIGUSR2);
        _exit(9);
    }
    r = stato_di(p);
    CONTROLLA(WIFSIGNALED(r) && WTERMSIG(r) == SIGSYS, "kill SIGUSR2: KILL_PROCESS, morto di SIGSYS (0x%x)", r);

    return 0;
}

static int sincrono(void)
{
    pthread_t t;
    struct sock_filter f[] = {
        CARICA(nr),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_dup, 0, 1),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | E2BIG),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    int r;

    pthread_create(&t, NULL, filo, NULL);
    usleep(20000);
    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    r = metti(f, 4, SECCOMP_FILTER_FLAG_TSYNC);
    CONTROLLA(r == 0, "TSYNC (%d errno %d)", r, r ? errno : 0);
    filo_via = 1;
    pthread_join(t, NULL);
    CONTROLLA(filo_esito == -1 && filo_errno == E2BIG, "TSYNC: il filo nato prima e' filtrato (%d %d)",
              filo_esito, filo_errno);
    return 0;
}

/* step 2: the calls as a Linux policy sees them, by their arguments -
 * one block per call: nr, then an argument, then ERRNO */
#define ARG(i, alto)  BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args) + 8 * (i) + 4 * (alto))
#define BLOCCO(n, i, val, e) \
    CARICA(nr), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, n, 0, 3), ARG(i, 0), \
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (val), 0, 1), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (e))
/* EX-OS's <sys/syscall.h> names only what its syscall() answers; a
 * filter needs Linux's number anyway */
#ifndef __NR_clone
#if defined(__x86_64__)
#define __NR_clone 56
#else
#define __NR_clone 120
#endif
#endif
#if defined(__x86_64__)
#define NR_MMAP   __NR_mmap
#else
#define NR_MMAP   __NR_mmap2
#endif
#define FD_ALTO   0u                /* glibc passes the fd as an int: top half 0 */
#define NR_WAIT   __NR_wait4        /* glibc 2.41: wait4 at 32 bit too */

static int tabella(void)
{
    struct sock_filter f[] = {
        BLOCCO(__NR_getrandom, 1, 7, 71),
        BLOCCO(__NR_clone, 0, 0x01200011u, 72),        /* glibc's fork */
        BLOCCO(NR_WAIT, 0, 7654321, 73),
        BLOCCO(__NR_pread64, 2, 5, 74),
        /* mmap(.., 12288, .., fd -1): length, then both halves of the fd */
        CARICA(nr), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR_MMAP, 0, 7), ARG(1, 0),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 12288, 0, 5), ARG(4, 0),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 0xFFFFFFFFu, 0, 3), ARG(4, 1),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, FD_ALTO, 0, 1),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | 75),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    char  b[16];
    int   fd, st, r;
    long  l;
    void *m;

    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    fd = open(argv0_, O_RDONLY);
    r = metti(f, sizeof(f) / sizeof(f[0]), 0);
    CONTROLLA(r == 0, "tabella: filtro caricato (%d errno %d)", r, r ? errno : 0);
    l = syscall(SYS_getrandom, b, 7, 0);
    CONTROLLA(l == -1 && errno == 71, "getrandom di 7 byte: ERRNO 71 (%ld %d)", l, errno);
    l = syscall(SYS_getrandom, b, 8, 0);
    CONTROLLA(l == 8, "getrandom di 8 byte passa (%ld)", l);
    r = fork();
    if (r == 0) _exit(0);
    CONTROLLA(r == -1 && errno == 72, "fork e' clone con i flag di glibc: ERRNO 72 (%d %d)", r, errno);
    r = waitpid(7654321, &st, WNOHANG);
    CONTROLLA(r == -1 && errno == 73, "waitpid col pid negli argomenti: ERRNO 73 (%d %d)", r, errno);
    l = pread(fd, b, 5, 0);
    CONTROLLA(l == -1 && errno == 74, "pread64 di 5 byte: ERRNO 74 (%ld %d)", l, errno);
    l = pread(fd, b, 4, 0);
    CONTROLLA(l == 4 && memcmp(b, "\177ELF", 4) == 0, "pread64 di 4 byte passa (%ld)", l);
    m = mmap(NULL, 12288, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CONTROLLA(m == MAP_FAILED && errno == 75, "mmap anonima di 12288 con fd -1: ERRNO 75 (%p %d)", m, errno);
    m = mmap(NULL, 16384, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CONTROLLA(m != MAP_FAILED, "mmap di 16384 passa (%p)", m);
    return 0;
}

/* step 2 continued: the calls whose Linux view is not EX-OS's own layout.
 * Linux's numbers by hand (EX-OS's <sys/syscall.h> names only what its
 * syscall() answers). statx and clone3 answer ENOSYS as Firefox's policy
 * does, so Linux's glibc goes on to the calls EX-OS shows. */
#if defined(__x86_64__)
#define L(a, b) (a)
#else
#define L(a, b) (b)
#endif
#define LN_openat      L(257, 295)
#define LN_mkdir       L(83, 39)
#define LN_pipe2       L(293, 331)
#define LN_fstatat     L(262, 300)    /* newfstatat / fstatat64 */
#define LN_statx       L(332, 383)
#define LN_clone       L(56, 120)
#define LN_clone3      435
#define LN_sigprocmask L(14, 175)
#define LN_socketpair  L(53, 360)
#define LN_madvise     L(28, 219)
#define LN_memfd       L(319, 356)
#define LN_timer_crea  L(222, 259)
#define LN_clock_get   L(228, 403)    /* clock_gettime64 at 32 */
#define LN_setprio     L(141, 97)
#define LN_readlink    L(89, 85)
#define LN_inotify_agg L(254, 292)
#define NIENTE(n, e) \
    CARICA(nr), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, n, 0, 1), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (e))

static void *filo_vuoto(void *x) { return x; }

static int tabella2(void)
{
    struct sock_filter f[] = {
        NIENTE(LN_statx, ENOSYS),
        NIENTE(LN_clone3, ENOSYS),
        BLOCCO(LN_openat, 3, 0640, 81),             /* the mode, untagged */
        BLOCCO(LN_openat, 0, 0xFFFFFF9Cu, 80),      /* any other open: AT_FDCWD in front */
        BLOCCO(LN_mkdir, 1, 0750, 82),
        BLOCCO(LN_pipe2, 1, 0, 83),
        BLOCCO(LN_fstatat, 0, 0xFFFFFF9Cu, 84),     /* stat(path) */
        BLOCCO(LN_clone, 0, 0x003D0F00u, 85),       /* pthread_create's flags */
        BLOCCO(LN_sigprocmask, 0, SIG_UNBLOCK, 86),
        BLOCCO(LN_socketpair, 1, SOCK_STREAM | SOCK_CLOEXEC, 87),
        BLOCCO(LN_madvise, 2, MADV_DONTNEED, 88),
        BLOCCO(LN_memfd, 1, 1, 89),                 /* MFD_CLOEXEC */
        BLOCCO(LN_timer_crea, 0, CLOCK_MONOTONIC, 90),
        BLOCCO(LN_clock_get, 0, CLOCK_PROCESS_CPUTIME_ID, 91),
        BLOCCO(LN_setprio, 2, 5, 92),
        BLOCCO(LN_readlink, 2, 33, 94),
        BLOCCO(LN_inotify_agg, 2, IN_CREATE, 95),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    struct stat     st;
    struct timespec ts;
    pthread_t       t;
    sigset_t        ss;
    timer_t         tm;
    char            b[64];
    int             r, fds[2], in;
    long            l;
    void           *m;

    m = mmap(NULL, 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    in = inotify_init1(0);
    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    r = metti(f, sizeof(f) / sizeof(f[0]), 0);
    CONTROLLA(r == 0, "tabella2: filtro caricato (%d errno %d)", r, r ? errno : 0);
    r = open("/sk-modo", O_CREAT | O_WRONLY, 0640);
    CONTROLLA(r == -1 && errno == 81, "open con O_CREAT 0640 e' openat col modo 0640: ERRNO 81 (%d %d)", r, errno);
    r = open(argv0_, O_RDONLY);
    CONTROLLA(r == -1 && errno == 80, "open in lettura e' openat(AT_FDCWD, ...): ERRNO 80 (%d %d)", r, errno);
    r = mkdir("/sk-cartella", 0750);
    CONTROLLA(r == -1 && errno == 82, "mkdir 0750: ERRNO 82 (%d %d)", r, errno);
    r = pipe(fds);
    CONTROLLA(r == -1 && errno == 83, "pipe e' pipe2(fds, 0): ERRNO 83 (%d %d)", r, errno);
    r = stat(argv0_, &st);
    CONTROLLA(r == -1 && errno == 84, "stat e' fstatat(AT_FDCWD, ...): ERRNO 84 (%d %d)", r, errno);
    r = pthread_create(&t, NULL, filo_vuoto, NULL);
    CONTROLLA(r == 85, "pthread_create e' clone 0x3d0f00: 85 (%d)", r);
    sigemptyset(&ss);
    sigaddset(&ss, SIGUSR1);
    r = sigprocmask(SIG_UNBLOCK, &ss, NULL);
    CONTROLLA(r == -1 && errno == 86, "sigprocmask SIG_UNBLOCK e' rt_sigprocmask: ERRNO 86 (%d %d)", r, errno);
    r = sigprocmask(SIG_BLOCK, &ss, NULL);
    CONTROLLA(r == 0, "sigprocmask SIG_BLOCK passa (%d)", r);
#if defined(__exos__) || defined(__x86_64__)
    r = socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds);
    CONTROLLA(r == -1 && errno == 87, "socketpair AF_UNIX STREAM|CLOEXEC: ERRNO 87 (%d %d)", r, errno);
#else
    printf("SK INFO socketpair: Debian's i386 glibc goes through socketcall, not checked on Linux\n");
#endif
    r = m == MAP_FAILED ? -2 : madvise(m, 8192, MADV_DONTNEED);
    CONTROLLA(r == -1 && errno == 88, "madvise DONTNEED: ERRNO 88 (%d %d)", r, errno);
    r = memfd_create("sk", 1 /* MFD_CLOEXEC */);
    CONTROLLA(r == -1 && errno == 89, "memfd_create MFD_CLOEXEC: ERRNO 89 (%d %d)", r, errno);
    r = timer_create(CLOCK_MONOTONIC, NULL, &tm);
    CONTROLLA(r == -1 && errno == 90, "timer_create CLOCK_MONOTONIC: ERRNO 90 (%d %d)", r, errno);
    r = clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    CONTROLLA(r == -1 && errno == 91, "clock_gettime PROCESS_CPUTIME_ID: ERRNO 91 (%d %d)", r, errno);
    r = clock_gettime(CLOCK_MONOTONIC, &ts);
    CONTROLLA(r == 0, "clock_gettime MONOTONIC passa (%d)", r);
    r = setpriority(PRIO_PROCESS, 0, 5);
    CONTROLLA(r == -1 && errno == 92, "setpriority 5: ERRNO 92 (%d %d)", r, errno);
    l = readlink("/sk-nessuno", b, 33);
    CONTROLLA(l == -1 && errno == 94, "readlink di 33 byte: ERRNO 94 (%ld %d)", l, errno);
    r = in < 0 ? -2 : inotify_add_watch(in, "/", IN_CREATE);
    CONTROLLA(r == -1 && errno == 95, "inotify_add_watch IN_CREATE: ERRNO 95 (%d %d)", r, errno);
    return 0;
}

/* step 3: inet and netlink sockets are messages to ip.drv on EX-OS - the
 * libc asks the kernel Linux's socket() first, so a policy refuses them as
 * on Linux; and a filtered program that writes to ip.drv by itself, past
 * the libc, finds the door shut (epoll, which lives there too, stays open) */
#define LN_socket L(41, 359)
#ifdef __exos__
int ipc_send(unsigned int dest_pid, unsigned int tipo, const void *data, unsigned int len);
int ipc_lookup(const char *name);
#endif

static int tabella3(void)
{
    struct sock_filter f[] = {
        BLOCCO(LN_socket, 0, AF_INET, 96),
        BLOCCO(LN_socket, 0, AF_NETLINK, 97),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    struct ifaddrs *ia = NULL;
    int             r, fds[2];

    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    r = metti(f, sizeof(f) / sizeof(f[0]), 0);
    CONTROLLA(r == 0, "tabella3: filtro caricato (%d errno %d)", r, r ? errno : 0);
#if !defined(__exos__) && !defined(__x86_64__)
    printf("SK INFO socket: Debian's i386 glibc goes through socketcall, not checked on Linux\n");
    (void)ia;
#else
    r = socket(AF_INET, SOCK_DGRAM, 0);
    CONTROLLA(r == -1 && errno == 96, "socket AF_INET DGRAM: ERRNO 96 (%d %d)", r, errno);
    r = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    CONTROLLA(r == -1 && errno == 96, "socket AF_INET STREAM: ERRNO 96 (%d %d)", r, errno);
    r = socket(AF_NETLINK, SOCK_RAW, 0);
    CONTROLLA(r == -1 && errno == 97, "socket AF_NETLINK: ERRNO 97 (%d %d)", r, errno);
    r = getifaddrs(&ia);
    CONTROLLA(r == -1 && errno == 97, "getifaddrs chiede un netlink: ERRNO 97 (%d %d)", r, errno);
#endif
    r = socketpair(AF_UNIX, SOCK_STREAM, 0, fds);
    CONTROLLA(r == 0, "socketpair AF_UNIX passa (%d %d)", r, errno);
#ifdef __exos__
    {
        int ip = ipc_lookup("ip");
        unsigned int dati[8] = { 0 };

        if (ip <= 0) printf("SK INFO ip.drv non c'e' (%d): porta non provata\n", ip);
        else {
            r = ipc_send((unsigned)ip, 5 /* IP_MSG_UDP_APRI */, dati, sizeof(dati));
            CONTROLLA(r == -1 || r == -EPERM, "IPC diretto a ip.drv, UDP_APRI: porta chiusa (%d)", r);
            r = ipc_send((unsigned)ip, 28 /* IP_MSG_INTERFACCE */, dati, 4);
            CONTROLLA(r == -1 || r == -EPERM, "IPC diretto a ip.drv, INTERFACCE senza netlink: porta chiusa (%d)", r);
            r = ipc_send((unsigned)ip, 19 /* IP_MSG_INS_CREA: epoll */, dati, 0);
            CONTROLLA(r >= 0, "IPC a ip.drv, INS_CREA (epoll): passa (%d)", r);
        }
    }
#endif
    return 0;
}

/* the same, with a policy that lets AF_INET through: the socket is made */
static int tabella3b(void)
{
    struct sock_filter f[] = {
        BLOCCO(LN_socket, 0, AF_NETLINK, 97),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    int r;

    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    r = metti(f, sizeof(f) / sizeof(f[0]), 0);
    CONTROLLA(r == 0, "tabella3b: filtro caricato (%d errno %d)", r, r ? errno : 0);
    r = socket(AF_INET, SOCK_DGRAM, 0);
    CONTROLLA(r >= 0, "socket AF_INET permesso: fatto (%d %d)", r, errno);
    if (r >= 0) {
        struct sockaddr_in a;

        memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = htons(0);
        CONTROLLA(bind(r, (struct sockaddr *)&a, sizeof(a)) == 0, "bind del socket permesso (errno %d)", errno);
        close(r);
    }
    return 0;
}

int main(int argc, char **argv)
{
    pid_t p;
    int   s;

    if (argc > 1 && strcmp(argv[1], "-dopo-exec") == 0) return dopo_exec();
    setvbuf(stdout, NULL, _IONBF, 0);
    argv0_ = argv[0];

    p = fork();
    if (p == 0) { male = 0; filtrato(argv[0]); _exit(male ? 1 : 0); }
    s = stato_di(p);
    CONTROLLA(WIFEXITED(s) && WEXITSTATUS(s) == 0, "processo filtrato: tutto a posto (0x%x)", s);

    p = fork();
    if (p == 0) { male = 0; sincrono(); _exit(male ? 1 : 0); }
    s = stato_di(p);
    CONTROLLA(WIFEXITED(s) && WEXITSTATUS(s) == 0, "TSYNC a posto (0x%x)", s);

    p = fork();
    if (p == 0) { male = 0; tabella(); _exit(male ? 1 : 0); }
    s = stato_di(p);
    CONTROLLA(WIFEXITED(s) && WEXITSTATUS(s) == 0, "tabella delle chiamate a posto (0x%x)", s);

    p = fork();
    if (p == 0) { male = 0; tabella2(); _exit(male ? 1 : 0); }
    s = stato_di(p);
    CONTROLLA(WIFEXITED(s) && WEXITSTATUS(s) == 0, "tabella delle chiamate, seconda parte, a posto (0x%x)", s);

    p = fork();
    if (p == 0) { male = 0; tabella3(); _exit(male ? 1 : 0); }
    s = stato_di(p);
    CONTROLLA(WIFEXITED(s) && WEXITSTATUS(s) == 0, "i socket di ip.drv davanti al filtro (0x%x)", s);

    p = fork();
    if (p == 0) { male = 0; tabella3b(); _exit(male ? 1 : 0); }
    s = stato_di(p);
    CONTROLLA(WIFEXITED(s) && WEXITSTATUS(s) == 0, "un socket permesso si fa (0x%x)", s);

    p = fork();
    if (p == 0) {
        write(1, "SK INFO modo stretto: write passa\n", 34);
        if (syscall(SYS_seccomp, SECCOMP_SET_MODE_STRICT, 0, NULL) != 0) _exit(3);
        write(1, "SK INFO dentro il modo stretto\n", 31);
        syscall(SYS_getpid);
        _exit(4);
    }
    s = stato_di(p);
    CONTROLLA(WIFSIGNALED(s) && WTERMSIG(s) == SIGKILL, "modo stretto: getpid uccide con SIGKILL (0x%x)", s);

    CONTROLLA(prctl(PR_GET_SECCOMP) == 0, "il padre resta senza filtri");
    printf(male ? "SK FINE MALE %d\n" : "SK FINE TUTTO\n", male);
    return male ? 1 : 0;
}
