/* ripprova.c - sigreturn to addresses that are not the program's (kernel
 * 0.407, listabug K1). At 64 bit one that is not canonical was a #GP inside
 * the kernel's iretq: panic, from any user. Each try is a child: it has to
 * die of SIGSEGV, and the machine has to be there to say so. */
#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <ucontext.h>
#include <unistd.h>

#ifdef __x86_64__
#define PC REG_RIP
#define SP REG_RSP
static const unsigned long long dove[] = {
    0x8000000000000000ull, 0x0000800000000000ull, 0xFFFF7FFFFFFFFFFFull,
    0xFFFFFFFF80000000ull, 0xFFFFFFFFFFFFFFFFull, 0x0000000100000000ull,
    0xFFFF0000ull, 0x10ull };
#else
#define PC REG_EIP
#define SP REG_UESP
static const unsigned long long dove[] = {
    0xC0000000ull, 0xC0100000ull, 0xFFFFFFFFull, 0x10ull };
#endif

static volatile int g_reg;
static volatile unsigned long long g_val;

static void sporca(int s, siginfo_t *i, void *c)
{
    (void)s; (void)i;
    ((ucontext_t *)c)->uc_mcontext.gregs[g_reg] = (greg_t)g_val;
}

static void buono(int s) { (void)s; g_val++; }

int main(void)
{
    struct sigaction a;
    unsigned k, r;
    int no = 0, st, bene;

    if (getuid() == 0 && (setgid(1000) != 0 || setuid(1000) != 0)) no++;
    printf("RIP uid %d\n", (int)getuid());
    for (r = 0; r < 2; r++)
        for (k = 0; k < sizeof dove / sizeof dove[0]; k++) {
            pid_t p;

            fflush(stdout);
            p = fork();
            if (p == 0) {
                g_reg = r ? SP : PC; g_val = dove[k];
                memset(&a, 0, sizeof a);
                a.sa_sigaction = sporca; a.sa_flags = SA_SIGINFO;
                sigaction(SIGUSR1, &a, NULL);
                raise(SIGUSR1);
                { volatile char pila[64]; pila[k] = 1; (void)pila[k]; }
                _exit(7);
            }
            st = 0; waitpid(p, &st, 0);
            /* a stack that is not canonical is a SIGBUS on Linux */
            bene = WIFSIGNALED(st) && (WTERMSIG(st) == SIGSEGV || (r && WTERMSIG(st) == SIGBUS));
            printf("RIP %s %s %llx: %s %d\n", bene ? "OK" : "NO", r ? "sp" : "pc",
                   dove[k], WIFSIGNALED(st) ? "signal" : "exit",
                   WIFSIGNALED(st) ? WTERMSIG(st) : WEXITSTATUS(st));
            if (!bene) no++;
        }
    /* and the good ones still come back */
    memset(&a, 0, sizeof a); a.sa_handler = buono; g_val = 0;
    sigaction(SIGUSR1, &a, NULL);
    for (k = 0; k < 1000; k++) raise(SIGUSR1);
    if (g_val != 1000) { printf("RIP NO: %llu handlers of 1000\n", g_val); no++; }
    printf(no ? "RIP FINE %d NO\n" : "RIP FINE TUTTO\n", no);
    return no != 0;
}
