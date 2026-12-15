/* =============================================================================
 * kernel/include/seccomp.h — syscall filters as Linux's seccomp (D42, A)
 *
 * The user, 9 December 2026, D42: "A" - a filter in the kernel that reasons
 * in LINUX's numbers, so Firefox's sandbox (Chromium's seccomp-bpf code)
 * runs its own Linux policy unchanged. A filter is classic BPF over
 * struct seccomp_data; the kernel shows it the Linux view of each EX-OS
 * call (kernel/syscall/seccomp_linux.c): Linux's number and arguments.
 * ============================================================================= */
#ifndef SECCOMP_H
#define SECCOMP_H

#include "kernel.h"
#include "idt.h"

/* seccomp(2)'s operations, flags and actions: Linux's values */
#define SECCOMP_SET_MODE_STRICT     0u
#define SECCOMP_SET_MODE_FILTER     1u
#define SECCOMP_GET_ACTION_AVAIL    2u
#define SECCOMP_GET_NOTIF_SIZES     3u
/* EX-OS's own, for prctl in the libc (no prctl syscall here) */
#define SECCOMP_EXOS_NNP_METTI      100u    /* PR_SET_NO_NEW_PRIVS */
#define SECCOMP_EXOS_NNP_LEGGI      101u    /* PR_GET_NO_NEW_PRIVS */
#define SECCOMP_EXOS_MODO           102u    /* PR_GET_SECCOMP */

#define SECCOMP_FILTER_FLAG_TSYNC               (1u << 0)
#define SECCOMP_FILTER_FLAG_LOG                 (1u << 1)
#define SECCOMP_FILTER_FLAG_SPEC_ALLOW          (1u << 2)
#define SECCOMP_FILTER_FLAG_NEW_LISTENER        (1u << 3)
#define SECCOMP_FILTER_FLAG_TSYNC_ESRCH         (1u << 4)
#define SECCOMP_FILTER_FLAG_WAIT_KILLABLE_RECV  (1u << 5)

#define SECCOMP_RET_KILL_PROCESS    0x80000000u
#define SECCOMP_RET_KILL_THREAD     0x00000000u
#define SECCOMP_RET_TRAP            0x00030000u
#define SECCOMP_RET_ERRNO           0x00050000u
#define SECCOMP_RET_USER_NOTIF      0x7fc00000u
#define SECCOMP_RET_TRACE           0x7ff00000u
#define SECCOMP_RET_LOG             0x7ffc0000u
#define SECCOMP_RET_ALLOW           0x7fff0000u
#define SECCOMP_RET_ACTION_FULL     0xffff0000u
#define SECCOMP_RET_DATA            0x0000ffffu

#define AUDIT_ARCH_I386             0x40000003u
#define AUDIT_ARCH_X86_64           0xC000003Eu

/* EX-OS calls Linux has no number for: 1000 + their own (outside every
 * Linux table, so a policy's default action takes them) */
#define SECCOMP_NR_EXOS             1000

typedef struct {
    uint16_t code;
    uint8_t  jt, jf;
    uint32_t k;
} SeccompIstr;                      /* struct sock_filter */

typedef struct {
    int32_t  nr;
    uint32_t arch;
    uint64_t ip;
    uint64_t args[6];
} SeccompDati;                      /* struct seccomp_data */

typedef struct SeccompFiltro {
    struct SeccompFiltro *prec;     /* installed before: also run */
    volatile uint32_t     conta;    /* threads that have it + newer filters */
    uint32_t              n;
    uint8_t               log;      /* SECCOMP_FILTER_FLAG_LOG */
    SeccompIstr           prog[];
} SeccompFiltro;

struct Process;

/* the Linux view of the call in f (seccomp_linux.c) */
void    seccomp_vista(const InterruptFrame *f, uint32_t num, SeccompDati *d);

/* at the syscall's entry: 1 = go on; 0 = done, *ret is the result; -1 =
 * TRAP, the frame already holds the Linux view for SIGSYS: write nothing */
int     seccomp_controlla(InterruptFrame *f, uint32_t num, int32_t *ret);

void    seccomp_eredita(struct Process *figlio, const struct Process *padre);
void    seccomp_libera(struct Process *p);
void    seccomp_dopo_exec(struct Process *p);
/* at the end of a sigreturn: a TRAP's registers back (seccomp.c) */
void    seccomp_dopo_ritorno(InterruptFrame *f);
int32_t sys_seccomp(InterruptFrame *frame);
int32_t sys_presa(InterruptFrame *frame);
/* may this process send message `tipo` to ip.drv? 1 yes (sys_ipc_send) */
int     seccomp_rete_ammette(const struct Process *p, uint32_t tipo);

#endif
