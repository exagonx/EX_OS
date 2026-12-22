/* =============================================================================
 * tools/prove/nxprova.c - code where only data should be (kernel 0.400)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Voce 193: NX at 64 bit and UMIP. Each try runs in a child: a jump into the
 * stack, .data, the heap, an mmap without PROT_EXEC, a thread's stack must
 * die of SIGSEGV; a JIT (write, then mprotect to run) must work. On Linux
 * every line says OK. "NX FINE n" = how many went wrong. At 32 bit there is
 * no NX (it wants PAE) and the program expects the code to run.
 * ============================================================================= */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <signal.h>
#include <pthread.h>
#include <setjmp.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#define ATTESO_NX (sizeof(void *) == 8)
static const unsigned char COD[] = { 0xb8, 0x2a, 0, 0, 0, 0xc3 };    /* mov eax,42; ret */
static unsigned char g_dati[64] = { 1 };
static int male;
/* ! WITHOUT THE BARRIER gcc throws the memcpy away: nobody reads those bytes,
 * says the smartass, and we jumped into garbage (32 bit, stack and heap) */
static __attribute__((noinline)) int corri(void *p)
{
    __asm__ volatile("" : : "r"(p) : "memory");
    return ((int (*)(void))p)();
}
static int pila(void)  { unsigned char b[64]; memcpy(b, COD, 6); return corri(b); }
static int dati(void)  { memcpy(g_dati, COD, 6); return corri(g_dati); }
static int heap(void)  { unsigned char *p = malloc(64); memcpy(p, COD, 6); return corri(p); }
static int grande(void){ unsigned char *p = malloc(1 << 20); memcpy(p, COD, 6); return corri(p); }
static unsigned char *mappa(int prot) { return mmap(0, 8192, prot, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); }
static int mrw(void)   { unsigned char *p = mappa(3); memcpy(p, COD, 6); return corri(p); }
static int mrwx(void)  { unsigned char *p = mappa(7); memcpy(p, COD, 6); return corri(p); }
static int jit(void)   { unsigned char *p = mappa(3); memcpy(p, COD, 6); mprotect(p, 8192, PROT_READ | PROT_EXEC); return corri(p); }
static int jitno(void) { unsigned char *p = mappa(7); memcpy(p, COD, 6); mprotect(p, 8192, PROT_READ | PROT_WRITE); return corri(p); }
static int riserva(void){ unsigned char *p = mappa(0); mprotect(p, 4096, 7); memcpy(p, COD, 6); return corri(p); }
static int cow(void)   { int s; unsigned char *p = mappa(7); memcpy(p, COD, 6); if (fork() == 0) { p[1] = 43; _exit(corri(p)); } wait(&s); return WEXITSTATUS(s) == 43 ? corri(p) : 1; }
static int cown(void)  { unsigned char *p = mappa(3); memcpy(p, COD, 6); if (fork() == 0) { p[1] = 43; corri(p); _exit(0); } { int s; wait(&s); if (WIFSIGNALED(s) && WTERMSIG(s) == 11) raise(SIGSEGV); } return corri(p); }
static void *f(void *a) { unsigned char b[64]; (void)a; memcpy(b, COD, 6); return (void *)(long)corri(b); }
static int filo(void)  { pthread_t t; void *r; pthread_create(&t, 0, f, 0); pthread_join(t, &r); return (int)(long)r; }
static int g_cod; static void *g_ind;
static void sg(int n, siginfo_t *i, void *c) { (void)n; (void)c; _exit(i->si_code == 2 && i->si_addr == g_ind ? 42 : 7); }
static int codice(void){ struct sigaction a; unsigned char *p = mappa(3); memset(&a, 0, sizeof a); a.sa_sigaction = sg; a.sa_flags = SA_SIGINFO; sigaction(11, &a, 0); memcpy(p, COD, 6); g_ind = p; corri(p); return 42 * !ATTESO_NX; }
static void prova(const char *n, int (*fn)(void), int muore)
{
    int s = 0, ok; pid_t p;
    fflush(stdout); p = fork();
    if (p == 0) _exit(fn());
    waitpid(p, &s, 0);
    ok = muore ? (WIFSIGNALED(s) && WTERMSIG(s) == 11) : (WIFEXITED(s) && WEXITSTATUS(s) == 42);
    if (!ok) male++;
    printf("NX %-8s %s (stato 0x%x)\n", n, ok ? "OK" : "NO", s);
}
/* UMIP: where the kernel keeps its tables is none of our business */
static sigjmp_buf g_j;
static void su(int n) { siglongjmp(g_j, n); }
#define TABELLA(n, ist) do { unsigned char b[16] = {0}; int r; signal(SIGSEGV, su); r = sigsetjmp(g_j, 1); \
    if (!r) __asm__ volatile(ist " %0" : "=m"(b)); \
    printf("UM %-5s %s\n", n, r == 11 ? "SIGSEGV" : "passa"); } while (0)
static int umip(void)
{
    TABELLA("sgdt", "sgdt"); TABELLA("sidt", "sidt"); TABELLA("smsw", "smsw");
    TABELLA("sldt", "sldt"); TABELLA("str", "str");
    fflush(stdout);
    return 42;
}
int main(void)
{
    int d = ATTESO_NX; (void)g_cod;
    prova("pila", pila, d); prova("dati", dati, d); prova("heap", heap, d); prova("grande", grande, d);
    prova("mmaprw", mrw, d); prova("jitno", jitno, d); prova("filo", filo, d); prova("cown", cown, d);
    prova("mmaprwx", mrwx, 0); prova("jit", jit, 0); prova("riserva", riserva, 0); prova("cow", cow, 0); prova("accerr", codice, 0);
    prova("umip", umip, 0);
    printf("NX FINE %d\n", male);
    return male != 0;
}
