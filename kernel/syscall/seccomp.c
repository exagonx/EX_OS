/* =============================================================================
 * kernel/syscall/seccomp.c — syscall filters as Linux's seccomp (D42, A)
 *
 * The user, 9 December 2026: "A". Firefox's sandbox is Chromium's
 * seccomp-bpf code with a policy written in Linux's syscall numbers; on
 * EX-OS a page's process could do whatever its user can. Here:
 *
 *   seccomp(SET_MODE_FILTER)   classic BPF over struct seccomp_data, checked
 *                              when loaded as Linux checks it (the same
 *                              opcodes, the same refusals), run at every
 *                              syscall's entry, newest filter first, the
 *                              strictest answer wins (Linux's order)
 *   the Linux view             the filter sees Linux's number and arguments
 *                              of the EX-OS call (seccomp_linux.c): the
 *                              policy is Firefox's own, unchanged
 *   TRAP                       SIGSYS with Linux's siginfo (SYS_SECCOMP,
 *                              si_call_addr, si_syscall, si_arch, si_errno)
 *                              and, in the handler's ucontext, the Linux
 *                              view in Linux's registers: Chromium's
 *                              Trap::SigSys rebuilds seccomp_data from
 *                              them and dies if the number differs; the
 *                              real registers come back at its sigreturn,
 *                              but the result the handler wrote
 *   inheritance                fork, spawn and threads share the filters;
 *                              exec keeps them; no_new_privs stops SYS_SU
 *
 * What Linux has and this has not: SECCOMP_FILTER_FLAG_NEW_LISTENER (the
 * user notification fd; Firefox does not ask), SECCOMP_RET_TRACE with a
 * tracer (there is no ptrace: -ENOSYS, as Linux without one), and
 * KILL_THREAD on a group's first thread takes the group (EX-OS has no
 * zombie leader).
 * ============================================================================= */
#include "kernel.h"
#include "seccomp.h"
#include "sched.h"
#include "syscall.h"
#include "kmalloc.h"
#include "vfs.h"

#define BPF_CLASSE(c)   ((c) & 0x07)
#define BPF_LD          0x00
#define BPF_LDX         0x01
#define BPF_ST          0x02
#define BPF_STX         0x03
#define BPF_ALU         0x04
#define BPF_JMP         0x05
#define BPF_RET         0x06
#define BPF_MISC        0x07
#define BPF_W           0x00
#define BPF_IMM         0x00
#define BPF_ABS         0x20
#define BPF_MEM         0x60
#define BPF_LEN         0x80
#define BPF_K           0x00
#define BPF_X           0x08
#define BPF_A           0x10
#define BPF_OP(c)       ((c) & 0xf0)
#define BPF_ADD         0x00
#define BPF_SUB         0x10
#define BPF_MUL         0x20
#define BPF_DIV         0x30
#define BPF_OR          0x40
#define BPF_AND         0x50
#define BPF_LSH         0x60
#define BPF_RSH         0x70
#define BPF_NEG         0x80
#define BPF_MOD         0x90
#define BPF_XOR         0xa0
#define BPF_JA          0x00
#define BPF_JEQ         0x10
#define BPF_JGT         0x20
#define BPF_JGE         0x30
#define BPF_JSET        0x40
#define BPF_TAX         0x00
#define BPF_TXA         0x80

#define BPF_MAXINSNS    4096    /* one filter, as Linux */
#define BPF_MEMWORDS    16
#define MAX_INSNS_PER_PATH 32768u  /* every filter of a thread, with 4 each for the overhead */

/* the registers a TRAP covered with the Linux view, one per SIGSYS frame
 * not returned from yet (a handler may trap again: a list, no ceiling) */
typedef struct SeccompTrap {
    struct SeccompTrap *succ;
    uintptr_t           sp;      /* the interrupted context's stack */
    uintptr_t           ip;
    InterruptFrame      reg;
} SeccompTrap;

#if defined(__x86_64__)
#define ARCH_QUI   AUDIT_ARCH_X86_64
#else
#define ARCH_QUI   AUDIT_ARCH_I386
#endif

/* --- the check, as Linux's bpf_check_classic + seccomp_check_filter ---------- */

/* the opcodes seccomp lets through, after the rewrite of the loads */
static int ammesso(uint16_t c)
{
    switch (c) {
    case BPF_RET | BPF_K: case BPF_RET | BPF_A:
    case BPF_ALU | BPF_ADD | BPF_K: case BPF_ALU | BPF_ADD | BPF_X:
    case BPF_ALU | BPF_SUB | BPF_K: case BPF_ALU | BPF_SUB | BPF_X:
    case BPF_ALU | BPF_MUL | BPF_K: case BPF_ALU | BPF_MUL | BPF_X:
    case BPF_ALU | BPF_DIV | BPF_K: case BPF_ALU | BPF_DIV | BPF_X:
    case BPF_ALU | BPF_AND | BPF_K: case BPF_ALU | BPF_AND | BPF_X:
    case BPF_ALU | BPF_OR  | BPF_K: case BPF_ALU | BPF_OR  | BPF_X:
    case BPF_ALU | BPF_XOR | BPF_K: case BPF_ALU | BPF_XOR | BPF_X:
    case BPF_ALU | BPF_LSH | BPF_K: case BPF_ALU | BPF_LSH | BPF_X:
    case BPF_ALU | BPF_RSH | BPF_K: case BPF_ALU | BPF_RSH | BPF_X:
    case BPF_ALU | BPF_MOD | BPF_K: case BPF_ALU | BPF_MOD | BPF_X:
    case BPF_ALU | BPF_NEG:
    case BPF_LD  | BPF_W | BPF_ABS:     /* rewritten: only seccomp_data */
    case BPF_LD  | BPF_IMM: case BPF_LDX | BPF_IMM:
    case BPF_MISC | BPF_TAX: case BPF_MISC | BPF_TXA:
    case BPF_LD  | BPF_MEM: case BPF_LDX | BPF_MEM:
    case BPF_ST: case BPF_STX:
    case BPF_JMP | BPF_JA:
    case BPF_JMP | BPF_JEQ | BPF_K: case BPF_JMP | BPF_JEQ | BPF_X:
    case BPF_JMP | BPF_JGE | BPF_K: case BPF_JMP | BPF_JGE | BPF_X:
    case BPF_JMP | BPF_JGT | BPF_K: case BPF_JMP | BPF_JGT | BPF_X:
    case BPF_JMP | BPF_JSET | BPF_K: case BPF_JMP | BPF_JSET | BPF_X:
        return 1;
    }
    return 0;
}

/* a scratch word read before it is surely written: Linux refuses the filter
 * (check_load_and_stores). Each instruction gets the words valid on EVERY
 * path into it. */
static int memoria_valida(const SeccompIstr *p, uint32_t n)
{
    uint16_t *vale = kmalloc(n * sizeof(uint16_t));
    uint32_t  i, m = 0;            /* nothing written at the start */
    int       ok = 1;

    if (vale == NULL) return -ENOMEM;
    for (i = 0; i < n; i++) vale[i] = 0xffff;
    for (i = 0; i < n && ok; i++) {
        m &= vale[i];
        switch (p[i].code) {
        case BPF_ST: case BPF_STX:
            m |= (uint16_t)(1u << p[i].k);
            break;
        case BPF_LD | BPF_MEM: case BPF_LDX | BPF_MEM:
            if (!(m & (1u << p[i].k))) ok = 0;
            break;
        case BPF_JMP | BPF_JA:
            vale[i + 1 + p[i].k] &= (uint16_t)m;
            m = 0xffff;
            break;
        case BPF_RET | BPF_K: case BPF_RET | BPF_A:
            m = 0xffff;
            break;
        default:
            if (BPF_CLASSE(p[i].code) == BPF_JMP) {
                vale[i + 1 + p[i].jt] &= (uint16_t)m;
                vale[i + 1 + p[i].jf] &= (uint16_t)m;
                m = 0xffff;
            }
        }
    }
    kfree(vale);
    return ok ? 0 : -EINVAL;
}

static int32_t controlla(SeccompIstr *p, uint32_t n)
{
    uint32_t i;

    if (n == 0 || n > BPF_MAXINSNS) return ERR(EINVAL);
    for (i = 0; i < n; i++) {
        SeccompIstr *x = &p[i];

        /* the loads seccomp knows: a word of seccomp_data, or its size */
        if (x->code == (BPF_LD | BPF_W | BPF_ABS)) {
            if (x->k >= sizeof(SeccompDati) || (x->k & 3)) return ERR(EINVAL);
        } else if (x->code == (BPF_LD | BPF_W | BPF_LEN)) {
            x->code = BPF_LD | BPF_IMM; x->k = sizeof(SeccompDati);
        } else if (x->code == (BPF_LDX | BPF_W | BPF_LEN)) {
            x->code = BPF_LDX | BPF_IMM; x->k = sizeof(SeccompDati);
        }
        if (!ammesso(x->code)) return ERR(EINVAL);
        switch (x->code) {
        case BPF_ALU | BPF_DIV | BPF_K: case BPF_ALU | BPF_MOD | BPF_K:
            if (x->k == 0) return ERR(EINVAL);
            break;
        case BPF_ALU | BPF_LSH | BPF_K: case BPF_ALU | BPF_RSH | BPF_K:
            if (x->k >= 32) return ERR(EINVAL);
            break;
        case BPF_LD | BPF_MEM: case BPF_LDX | BPF_MEM: case BPF_ST: case BPF_STX:
            if (x->k >= BPF_MEMWORDS) return ERR(EINVAL);
            break;
        case BPF_JMP | BPF_JA:
            if (x->k >= n - i - 1) return ERR(EINVAL);
            break;
        default:
            if (BPF_CLASSE(x->code) == BPF_JMP &&
                (i + 1u + x->jt >= n || i + 1u + x->jf >= n)) return ERR(EINVAL);
        }
    }
    if (BPF_CLASSE(p[n - 1].code) != BPF_RET) return ERR(EINVAL);
    return memoria_valida(p, n);
}

/* --- the run --------------------------------------------------------------- */

static uint32_t esegui(const SeccompFiltro *f, const SeccompDati *d)
{
    const SeccompIstr *p = f->prog;
    uint32_t A = 0, X = 0, M[BPF_MEMWORDS], pc = 0;

    for (;;) {
        const SeccompIstr *x = &p[pc++];
        uint32_t k = x->k;

        switch (x->code) {
        case BPF_LD | BPF_W | BPF_ABS:  A = *(const uint32_t *)((const uint8_t *)d + k); break;
        case BPF_LD | BPF_IMM:          A = k; break;
        case BPF_LDX | BPF_IMM:         X = k; break;
        case BPF_LD | BPF_MEM:          A = M[k]; break;
        case BPF_LDX | BPF_MEM:         X = M[k]; break;
        case BPF_ST:                    M[k] = A; break;
        case BPF_STX:                   M[k] = X; break;
        case BPF_MISC | BPF_TAX:        X = A; break;
        case BPF_MISC | BPF_TXA:        A = X; break;
        case BPF_ALU | BPF_ADD | BPF_K: A += k; break;
        case BPF_ALU | BPF_ADD | BPF_X: A += X; break;
        case BPF_ALU | BPF_SUB | BPF_K: A -= k; break;
        case BPF_ALU | BPF_SUB | BPF_X: A -= X; break;
        case BPF_ALU | BPF_MUL | BPF_K: A *= k; break;
        case BPF_ALU | BPF_MUL | BPF_X: A *= X; break;
        case BPF_ALU | BPF_DIV | BPF_K: A /= k; break;
        case BPF_ALU | BPF_DIV | BPF_X: if (X == 0) return 0; A /= X; break;  /* Linux: returns 0 */
        case BPF_ALU | BPF_MOD | BPF_K: A %= k; break;
        case BPF_ALU | BPF_MOD | BPF_X: if (X == 0) return 0; A %= X; break;
        case BPF_ALU | BPF_AND | BPF_K: A &= k; break;
        case BPF_ALU | BPF_AND | BPF_X: A &= X; break;
        case BPF_ALU | BPF_OR  | BPF_K: A |= k; break;
        case BPF_ALU | BPF_OR  | BPF_X: A |= X; break;
        case BPF_ALU | BPF_XOR | BPF_K: A ^= k; break;
        case BPF_ALU | BPF_XOR | BPF_X: A ^= X; break;
        case BPF_ALU | BPF_LSH | BPF_K: A <<= k; break;
        case BPF_ALU | BPF_LSH | BPF_X: A = X < 32 ? A << X : 0; break;
        case BPF_ALU | BPF_RSH | BPF_K: A >>= k; break;
        case BPF_ALU | BPF_RSH | BPF_X: A = X < 32 ? A >> X : 0; break;
        case BPF_ALU | BPF_NEG:         A = (uint32_t)-(int32_t)A; break;
        case BPF_JMP | BPF_JA:          pc += k; break;
        case BPF_JMP | BPF_JEQ | BPF_K: pc += A == k ? x->jt : x->jf; break;
        case BPF_JMP | BPF_JEQ | BPF_X: pc += A == X ? x->jt : x->jf; break;
        case BPF_JMP | BPF_JGT | BPF_K: pc += A >  k ? x->jt : x->jf; break;
        case BPF_JMP | BPF_JGT | BPF_X: pc += A >  X ? x->jt : x->jf; break;
        case BPF_JMP | BPF_JGE | BPF_K: pc += A >= k ? x->jt : x->jf; break;
        case BPF_JMP | BPF_JGE | BPF_X: pc += A >= X ? x->jt : x->jf; break;
        case BPF_JMP | BPF_JSET | BPF_K: pc += (A & k) ? x->jt : x->jf; break;
        case BPF_JMP | BPF_JSET | BPF_X: pc += (A & X) ? x->jt : x->jf; break;
        case BPF_RET | BPF_K:           return k;
        case BPF_RET | BPF_A:           return A;
        default:                        return SECCOMP_RET_KILL_PROCESS;  /* checked at load: never */
        }
    }
}

/* every filter, the strictest action wins: Linux compares the actions as
 * signed (KILL_PROCESS, 0x80000000, is the smallest) */
static uint32_t esegui_tutti(const SeccompFiltro *f, const SeccompDati *d, const SeccompFiltro **chi)
{
    uint32_t r = SECCOMP_RET_ALLOW;

    *chi = NULL;
    for (; f != NULL; f = f->prec) {
        uint32_t q = esegui(f, d);

        if ((int32_t)(q & SECCOMP_RET_ACTION_FULL) < (int32_t)(r & SECCOMP_RET_ACTION_FULL)) {
            r = q; *chi = f;
        }
    }
    return r;
}

/* --- references --------------------------------------------------------------- */

static void lascia(SeccompFiltro *f)
{
    while (f != NULL && __sync_sub_and_fetch(&f->conta, 1u) == 0) {
        SeccompFiltro *prec = f->prec;

        kfree(f);
        f = prec;
    }
}

void seccomp_eredita(Process *figlio, const Process *padre)
{
    figlio->sc_modo  = padre->sc_modo;
    figlio->sc_nnp   = padre->sc_nnp;
    figlio->sc_rete  = padre->sc_rete;     /* its sockets come along too */
    figlio->sc_trap  = NULL;
    figlio->sc_filtro = padre->sc_filtro;
    if (figlio->sc_filtro) __sync_add_and_fetch(&figlio->sc_filtro->conta, 1u);
}

static void trap_libera(Process *p)
{
    while (p->sc_trap != NULL) {
        SeccompTrap *t = p->sc_trap;

        p->sc_trap = t->succ;
        kfree(t);
    }
}

void seccomp_libera(Process *p)
{
    SeccompFiltro *f = p->sc_filtro;

    p->sc_filtro = NULL;
    p->sc_modo = 0;
    p->sc_nnp = 0;
    p->sc_rete = 0;
    trap_libera(p);
    lascia(f);
}

/* exec: the filters stay (Linux), a pending TRAP's registers do not */
void seccomp_dopo_exec(Process *p)
{
    trap_libera(p);
}

/* --- the TRAP's registers ---------------------------------------------------- */

/* the Linux view into the frame the handler's ucontext is made of; the
 * number in the result register, as Linux's syscall_rollback leaves it */
static int trap_prepara(Process *p, InterruptFrame *f, const SeccompDati *d)
{
    SeccompTrap *t = kmalloc(sizeof(SeccompTrap));

    if (t == NULL) return 0;
    t->reg = *f;
    t->sp  = FR_SP(f);
    t->ip  = FR_IP(f);
    t->succ = p->sc_trap;
    p->sc_trap = t;
#if defined(__x86_64__)
    f->rax = (uint64_t)(int64_t)d->nr;
    f->rdi = d->args[0]; f->rsi = d->args[1]; f->rdx = d->args[2];
    f->r10 = d->args[3]; f->r8  = d->args[4]; f->r9  = d->args[5];
#else
    f->eax = (uint32_t)d->nr;
    f->ebx = (uint32_t)d->args[0]; f->ecx = (uint32_t)d->args[1]; f->edx = (uint32_t)d->args[2];
    f->esi = (uint32_t)d->args[3]; f->edi = (uint32_t)d->args[4]; f->ebp = (uint32_t)d->args[5];
#endif
    return 1;
}

/* after a sigreturn: if it went back to the call a TRAP stopped, every
 * register but the result is the program's again. Frames a handler left
 * with longjmp (deeper in the stack than here) are dropped. */
void seccomp_dopo_ritorno(InterruptFrame *f)
{
    Process *p = proc_get_current();

    while (p != NULL && p->sc_trap != NULL) {
        SeccompTrap *t = p->sc_trap;

        if (t->sp == FR_SP(f) && t->ip == FR_IP(f)) {
#if defined(__x86_64__)
            uint64_t ris = f->rax;
#else
            uint32_t ris = f->eax;
#endif
            *f = t->reg;
            FR_RET(f) = ris;
            p->sc_trap = t->succ;
            kfree(t);
            return;
        }
        if (t->sp >= FR_SP(f)) return;  /* an outer frame's: still to come */
        p->sc_trap = t->succ;           /* abandoned */
        kfree(t);
    }
}

/* --- at every syscall ---------------------------------------------------------- */

static void uccidi(Process *p, int thread_solo)
{
    vfs_sync();
    if (thread_solo && p->pid != p->tgid) proc_exit(128 + 31);
    proc_esci_segnale(128 + 31, 31);    /* SIGSYS, as Linux reports it */
}

/* strict mode: read, write, exit and sigreturn, or SIGKILL */
static int stretta(uint32_t num)
{
    return num == SYS_READ || num == SYS_WRITE || num == SYS_EXIT ||
           num == SYS_THREAD_ESCI || num == SYS_SEG_RITORNO;
}

int seccomp_controlla(InterruptFrame *f, uint32_t num, int32_t *ret)
{
    Process             *p = proc_get_current();
    const SeccompFiltro *chi;
    SeccompDati          d;
    uint32_t             r, azione, dato;

    if (p->sc_modo == 1) {
        if (stretta(num)) return 1;
        vfs_sync();
        proc_esci_segnale(128 + 9, 9);
        return 0;
    }
    if (p->sc_filtro == NULL) return 1;

    seccomp_vista(f, num, &d);
    r = esegui_tutti(p->sc_filtro, &d, &chi);
    azione = r & SECCOMP_RET_ACTION_FULL;
    dato   = r & SECCOMP_RET_DATA;

    switch (azione) {
    case SECCOMP_RET_ALLOW:
        return 1;
    case SECCOMP_RET_LOG:
        klog(LOG_INFO, "SECCOMP: PID %u '%s' syscall %d (EX-OS %u) permessa e registrata",
             p->pid, p->name, d.nr, num);
        return 1;
    case SECCOMP_RET_ERRNO:
        *ret = -(int32_t)(dato > 4095u ? 4095u : dato);
        return 0;
    case SECCOMP_RET_TRAP: {
        SegDato s;

        __builtin_memset(&s, 0, sizeof(s));
        s.codice = 1;                               /* SYS_SECCOMP */
        s.vuoto  = dato;                            /* si_errno */
#if defined(__x86_64__)
        s.pid    = (uint32_t)d.ip;                  /* si_call_addr, 16 */
        s.uid    = (uint32_t)(d.ip >> 32);
        s.valore = (uint32_t)d.nr | ((uint64_t)d.arch << 32);  /* si_syscall 24, si_arch 28 */
#else
        s.pid    = (uint32_t)d.ip;                  /* si_call_addr, 12 */
        s.uid    = (uint32_t)d.nr;                  /* si_syscall, 16 */
        s.valore = d.arch;                          /* si_arch, 20 */
#endif
        if (!segnali_sigsys(p, &s) || !trap_prepara(p, f, &d)) {
            if (p->seg_pendenti & (1u << 31)) p->seg_pendenti &= ~(1u << 31);
            uccidi(p, 0);
        }
        *ret = (int32_t)d.nr;   /* not written over the view: see syscall.c */
        return -1;
    }
    case SECCOMP_RET_TRACE:
    case SECCOMP_RET_USER_NOTIF:
        *ret = ERR(ENOSYS);     /* no tracer, no listener: Linux says the same */
        return 0;
    case SECCOMP_RET_KILL_THREAD:
        if (chi && chi->log)
            klog(LOG_INFO, "SECCOMP: PID %u '%s' ucciso alla syscall %d (EX-OS %u)", p->pid, p->name, d.nr, num);
        uccidi(p, 1);
        return 0;
    default:                    /* KILL_PROCESS and anything unknown, as Linux */
        klog(LOG_INFO, "SECCOMP: PID %u '%s' ucciso alla syscall %d (EX-OS %u)", p->pid, p->name, d.nr, num);
        uccidi(p, 0);
        return 0;
    }
}

/* --- the syscall ------------------------------------------------------------- */

/* every filter of q is in the chain of f (or q has none): TSYNC may put f
 * on q without dropping anything q had */
static int antenato(const SeccompFiltro *q, const SeccompFiltro *f)
{
    if (q == NULL) return 1;
    for (; f != NULL; f = f->prec) if (f == q) return 1;
    return 0;
}

static uint32_t istruzioni(const SeccompFiltro *f)
{
    uint32_t n = 0;

    for (; f != NULL; f = f->prec) n += f->n + 4;
    return n;
}

static int32_t metti_filtro(Process *self, uint32_t flag, const void *uprog)
{
#if defined(__x86_64__)
    typedef struct { uint16_t len; uint16_t a, b, c; uint64_t filtro; } Fprog;
#else
    typedef struct { uint16_t len; uint16_t a; uint32_t filtro; } Fprog;
#endif
    const uint32_t noti = SECCOMP_FILTER_FLAG_TSYNC | SECCOMP_FILTER_FLAG_LOG |
                          SECCOMP_FILTER_FLAG_SPEC_ALLOW | SECCOMP_FILTER_FLAG_TSYNC_ESRCH;
    Fprog          fp;
    SeccompFiltro *f;
    int32_t        r;
    uint32_t       i;

    if (flag & SECCOMP_FILTER_FLAG_NEW_LISTENER) return ERR(EINVAL);  /* no notification fd */
    if (flag & ~noti) return ERR(EINVAL);
    if (!self->sc_nnp && self->uid != 0) return ERR(EACCES);
    if (self->sc_modo == 1) return ERR(EINVAL);         /* strict cannot become filter */
    if (!syscall_verify_ptr(uprog, sizeof(Fprog))) return ERR(EFAULT);
    fp = *(const Fprog *)uprog;
    if (fp.len == 0 || fp.len > BPF_MAXINSNS) return ERR(EINVAL);
    if (!syscall_verify_ptr((const void *)(uintptr_t)fp.filtro, fp.len * sizeof(SeccompIstr)))
        return ERR(EFAULT);
    if (istruzioni(self->sc_filtro) + fp.len + 4 > MAX_INSNS_PER_PATH) return ERR(ENOMEM);

    f = kmalloc(sizeof(SeccompFiltro) + fp.len * sizeof(SeccompIstr));
    if (f == NULL) return ERR(ENOMEM);
    __builtin_memcpy(f->prog, (const void *)(uintptr_t)fp.filtro, fp.len * sizeof(SeccompIstr));
    f->n = fp.len;
    f->log = (flag & SECCOMP_FILTER_FLAG_LOG) != 0;
    f->conta = 1;
    r = controlla(f->prog, f->n);
    if (r < 0) { kfree(f); return r; }

    if (flag & SECCOMP_FILTER_FLAG_TSYNC) {
        uintptr_t fl = read_eflags();
        uint32_t  n = 0;

        interrupts_disable();
        for (i = 0; i < g_proc_posti; i++) {        /* every thread first: all or none */
            Process *q = PROC_POSTO(i);

            if (q->state == PROC_UNUSED || q->state == PROC_ZOMBIE || q == self ||
                q->tgid != self->tgid) continue;
            if (q->sc_modo == 1 || !antenato(q->sc_filtro, self->sc_filtro)) {
                uint32_t tid = q->pid;

                if (fl & (1u << 9)) interrupts_enable();
                kfree(f);
                return (flag & SECCOMP_FILTER_FLAG_TSYNC_ESRCH) ? ERR(ESRCH) : (int32_t)tid;
            }
            n++;
        }
        f->prec = self->sc_filtro;                  /* the caller's reference moves here */
        f->conta += n;
        self->sc_filtro = f;
        self->sc_modo = 2;
        for (i = 0; i < g_proc_posti; i++) {
            Process       *q = PROC_POSTO(i);
            SeccompFiltro *vecchio;

            if (q->state == PROC_UNUSED || q->state == PROC_ZOMBIE || q == self ||
                q->tgid != self->tgid) continue;
            vecchio = q->sc_filtro;
            q->sc_filtro = f;
            q->sc_modo = 2;
            if (self->sc_nnp) q->sc_nnp = 1;
            /* the old one is in f's chain, held by it: never the last ref */
            if (vecchio) __sync_sub_and_fetch(&vecchio->conta, 1u);
        }
        if (fl & (1u << 9)) interrupts_enable();
        return 0;
    }
    f->prec = self->sc_filtro;
    self->sc_filtro = f;
    self->sc_modo = 2;
    return 0;
}

/* --- the sockets of ip.drv (step 3) ------------------------------------------- */

/* the filter already judged it as socket(domain, type, protocol): reaching
 * here means it passed, so the family is the process's to use */
int32_t sys_presa(InterruptFrame *frame)
{
    Process *self = proc_get_current();
    Process *capo = proc_get_by_pid(self->tgid);
    uint32_t dom = FR_A1(frame), bit;

    if (dom == 2 || dom == 10) bit = PRESA_RETE_INET;          /* AF_INET, AF_INET6 */
    else if (dom == 16)        bit = PRESA_RETE_NETLINK;       /* AF_NETLINK */
    else return ERR(EAFNOSUPPORT);
    self->sc_rete |= (uint8_t)bit;
    if (capo != NULL && capo != self && capo->tgid == self->tgid) capo->sc_rete |= (uint8_t)bit;
    return 0;
}

/* ! THE DOOR, NOT THE POLICY: a filtered process that skipped the libc and
 * wrote to ip.drv straight would have a network its filter never saw. epoll
 * lives in ip.drv too (INS_*) and is no network: always allowed. The cards'
 * list and state, ARP and the wait are what netlink reads; the rest
 * (TCP, UDP, config...) wants an inet socket that passed. Unfiltered
 * processes never get here. */
int seccomp_rete_ammette(const Process *p, uint32_t tipo)
{
    const Process *capo;
    uint32_t       rete;

    if (p->sc_modo == 0) return 1;
    capo = proc_get_by_pid(p->tgid);
    rete = p->sc_rete | (capo != NULL && capo->tgid == p->tgid ? capo->sc_rete : 0u);
    if (tipo >= 19 && tipo <= 23) return 1;                 /* IP_MSG_INS_*: epoll */
    if (tipo == 2 || tipo == 4 || tipo == 18 || tipo == 28)  /* STATO, ARP, TCP_ASPETTA, INTERFACCE */
        return rete != 0;
    return (rete & PRESA_RETE_INET) != 0;
}

int32_t sys_seccomp(InterruptFrame *frame)
{
    Process *self = proc_get_current();
    uint32_t op   = FR_A1(frame);
    uint32_t flag = FR_A2(frame);
    void    *arg  = (void *)(uintptr_t)FR_A3(frame);

    if (self == NULL) return ERR(ESRCH);
    switch (op) {
    case SECCOMP_SET_MODE_STRICT:
        if (flag != 0 || arg != NULL) return ERR(EINVAL);
        if (self->sc_modo == 2) return ERR(EINVAL);
        self->sc_modo = 1;
        return 0;
    case SECCOMP_SET_MODE_FILTER:
        return metti_filtro(self, flag, arg);
    case SECCOMP_GET_ACTION_AVAIL: {
        uint32_t a;

        if (flag != 0) return ERR(EINVAL);
        if (!syscall_verify_ptr(arg, sizeof(uint32_t))) return ERR(EFAULT);
        a = *(const uint32_t *)arg;
        switch (a) {
        case SECCOMP_RET_KILL_PROCESS: case SECCOMP_RET_KILL_THREAD: case SECCOMP_RET_TRAP:
        case SECCOMP_RET_ERRNO: case SECCOMP_RET_TRACE: case SECCOMP_RET_LOG:
        case SECCOMP_RET_ALLOW:
            return 0;
        }
        return ERR(EOPNOTSUPP);
    }
    case SECCOMP_GET_NOTIF_SIZES: {
        uint16_t *m = arg;

        if (flag != 0) return ERR(EINVAL);
        if (!syscall_verify_scrivi(arg, 3 * sizeof(uint16_t))) return ERR(EFAULT);
        m[0] = 80; m[1] = 24; m[2] = sizeof(SeccompDati);   /* notif, resp, data: Linux's */
        return 0;
    }
    case SECCOMP_EXOS_NNP_METTI:            /* prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) */
        if (flag != 1 || arg != NULL) return ERR(EINVAL);
        self->sc_nnp = 1;
        return 0;
    case SECCOMP_EXOS_NNP_LEGGI:
        return self->sc_nnp;
    case SECCOMP_EXOS_MODO:                 /* PR_GET_SECCOMP */
        return self->sc_modo;
    }
    return ERR(EINVAL);
}
