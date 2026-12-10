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
#define BLOCCO(nr, i, val, e) \
    CARICA(nr), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, nr, 0, 3), ARG(i, 0), \
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (val), 0, 1), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (e))
#if defined(__x86_64__)
#define NR_MMAP   __NR_mmap
#define FD_ALTO   0xFFFFFFFFu       /* glibc passes the fd as a long */
#define NR_WAIT   __NR_wait4
#else
#define NR_MMAP   __NR_mmap2
#define FD_ALTO   0u
#define NR_WAIT   __NR_waitpid      /* i386 glibc's waitpid */
#endif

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
