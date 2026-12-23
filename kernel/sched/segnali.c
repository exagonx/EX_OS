/* =============================================================================
 * kernel/sched/segnali.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * SIGNALS, WITH REAL DELIVERY (kernel 0.227)
 *
 * Until 0.226 a signal was a name: the libc called the handler itself from
 * raise(), and a fault killed the process. Exilla needs more: SpiderMonkey
 * and Firefox install a SIGSEGV handler and expect it to run, with the
 * faulting address and the registers, on an alternate stack if they asked.
 *
 * HOW A SIGNAL ARRIVES
 *
 *   1. The kernel copies the interrupted registers into a SegTelaio (see
 *      syscall.h) that it writes on the user stack — or on the sigaltstack —
 *      and points EIP at the ONE dispatcher the libc registered with
 *      sigaction. ESP points at the frame.
 *   2. The dispatcher saves the FPU, looks up the handler in the libc's own
 *      table and calls it, restores the FPU, and calls SYS_SEG_RITORNO with
 *      the context.
 *   3. seg_ritorno reloads the registers from the context — the handler may
 *      have changed them — and the interrupted code goes on.
 *
 * WHEN
 *
 *   - A FAULT (#PF, #GP, #UD, #DE...) in ring 3: at once, from the exception
 *     handler. If the signal is not caught, or is blocked (a fault inside
 *     its own handler), the process dies as before.
 *   - A SENT signal (raise, kill, pthread_kill): it becomes PENDING on the
 *     target thread, and is delivered when that thread next leaves a
 *     syscall (syscall_handler calls segnali_consegna). sigreturn and
 *     sigprocmask are syscalls too, so a signal unblocked or queued behind
 *     another one comes out at the right moment.
 *
 * ! WHAT IS NOT THERE, and on purpose for now:
 *
 *   - A thread that never calls the kernel does not receive sent signals:
 *     delivery from the timer interrupt is the same work as terminating
 *     from it (see the comment at the bottom of syscall_handler).
 *   - A blocked wait is not interrupted by a caught signal (no EINTR): the
 *     signal waits for the wait to end. SA_RESTART is therefore what
 *     happens anyway, and is accepted.
 *   - A signal whose default is to terminate, sent to ANOTHER process that
 *     does not catch it, goes through proc_interrompi — the Ctrl+C path —
 *     and says which signal since 0.409 (it was 130 for all).
 *   - One bit per signal: two sends before a delivery are one signal, as
 *     POSIX allows for non-realtime signals. The siginfo of the first one
 *     stays with it (0.388, segna): si_code, si_pid, si_uid, si_value.
 *   - 32 signals, no real-time ones (SIGRTMIN...): sigset_t is 4 bytes in
 *     the libc, and growing it changes every ported program (D48).
 *
 * SIGWAIT AND SIGSUSPEND (0.279, for MariaDB, whose signal thread waits for
 * SIGTERM and SIGHUP with sigwait while every thread blocks them)
 *
 *   - A thread asleep in sigwait (seg_attesi) gets a signal of its set sent
 *     to ANY thread of its program, and wakes; sigwait also takes what is
 *     pending on the group leader, where kill(pid) lands.
 *   - A signal that another program sends and the target thread BLOCKS stays
 *     pending, as POSIX says, instead of going the Ctrl+C way: the program
 *     takes it with sigwait when it wants to.
 *   - sigsuspend sleeps with a mask until a signal it lets through is
 *     pending; the handler's context holds the OLD mask (seg_salvata), so
 *     sigreturn puts it back.
 * ============================================================================= */

#include "kernel.h"
#include "sched.h"
#include "tempofine.h"
#include "seccomp.h"
#include "vga.h"
#include "kmalloc.h"
#include "paging.h"
#include "syscall.h"
#include "vfs.h"    /* vfs_sync: dying of a signal flushes like any exit */
#include "zone.h"   /* the trace says which file a fault is in */

#define BIT(s)      (1u << (s))
#define SIGKILL_    9
#define SIGALRM_    14
#define SIGTERM_    15
#define SIGSTOP_    19
#define SIGCHLD_    17
#define SIGCONT_    18
#define SIGURG_     23
#define SIGWINCH_   28
#define NON_BLOCCABILI  (BIT(SIGKILL_) | BIT(SIGSTOP_))

/* EFLAGS bits a handler may change through the context: the arithmetic
 * flags, TF, DF and AC. IF, IOPL, VM and the rest stay the kernel's. */
#define EFL_UTENTE  0x00040DD5u

/* The actions are the program's: they live on the group leader. */
static Process *capo_di(Process *p)
{
    if (p != NULL && p->tgid != 0 && p->tgid != p->pid) {
        Process *c = proc_get_by_pid(p->tgid);
        if (c != NULL) return c;
    }
    return p;
}

/* A thread of p's program asleep in sigwait for sig, or NULL. Under cli. */
static Process *chi_attende(Process *p, int sig)
{
    uint32_t gruppo = p->tgid ? p->tgid : p->pid;
    uint32_t i;

    for (i = 0; i < g_proc_posti; i++) {
        Process *q = PROC_POSTO(i);

        if (q->state == PROC_UNUSED || q->state == PROC_ZOMBIE) continue;
        if ((q->tgid ? q->tgid : q->pid) != gruppo) continue;
        if (q->seg_attesi & BIT(sig)) return q;
    }
    return NULL;
}

static int predefinito_ignora(int sig)
{
    return sig == SIGCHLD_ || sig == SIGCONT_ || sig == SIGURG_ ||
           sig == SIGWINCH_;
}

/* =============================================================================
 * WHAT A SIGNAL CARRIES (0.388, D29: sigqueue and timer_create for Java)
 *
 * Until 0.387 a handler with SA_SIGINFO always read si_code SI_TKILL and
 * si_pid 0, whoever sent it. Now each pending signal keeps a SegDato: kill
 * says SI_USER and the sender, sigqueue SI_QUEUE and the value, a timer
 * SI_TIMER with its id, overruns and value, SIGCHLD the child and its exit
 * code, the alarm SI_KERNEL. The first send wins while the signal is
 * pending (no queue: these are not real-time signals).
 * ============================================================================= */
typedef struct SegTimer {
    uint8_t  usato;
    uint8_t  tipo;              /* TM_MURO, TM_CPU */
    uint8_t  armato;
    uint8_t  in_coda;           /* its signal is pending on coda_pid */
    int32_t  notifica, sig;
    int32_t  orologio;          /* as asked: the libc turns TIMER_ABSTIME with it */
    uint32_t tid;               /* SIGEV_THREAD_ID: that thread */
    uint32_t gruppo, filo;      /* TM_CPU: whose processor time; filo 0 = the process */
    uint32_t coda_pid;
    uint32_t attende;           /* SIGEV_ATTESA: the thread asleep in TIMER_ATTENDI */
    uint32_t scatti;            /* SIGEV_ATTESA: fired, not taken yet */
    uint64_t valore;
    uint64_t scade;             /* TM_MURO: the tempo_us it fires at */
    uint64_t resta;             /* TM_CPU: ticks of processor time still to run */
    uint64_t passo;             /* the interval, 0 = once: us (TM_MURO), ticks (TM_CPU) */
    uint32_t superi, superi_ultimo;
} SegTimer;
#define TM_MURO  0
#define TM_CPU   1
#define TM_FIATO 50u            /* us between two shots of one timer, at least */

static volatile uint32_t g_timer_cpu;        /* armed processor-time timers */

static SegTimer *timer_di(Process *capo, uint32_t id)
{
    if (capo == NULL || capo->timer == NULL || id >= capo->timer_posti) return NULL;
    return capo->timer[id].usato ? &capo->timer[id] : NULL;
}

static void dato_di(SegDato *d, int32_t codice, const Process *da)
{
    __builtin_memset(d, 0, sizeof(*d));
    d->codice = codice;
    if (da != NULL) {
        d->pid = da->tgid ? da->tgid : da->pid;
        d->uid = da->uid;
    }
}

/* the signal pending on q, with what it carries. Interrupts OFF. */
static void segna(Process *q, int sig, const SegDato *d)
{
    if (!(q->seg_pendenti & BIT(sig))) {
        if (d != NULL) q->seg_dati[sig] = *d;
        else dato_di(&q->seg_dati[sig], SI_KERNEL_, NULL);
    }
    q->seg_pendenti |= BIT(sig);
}

/* (D42) seccomp's SIGSYS, on the thread that made the call. 0 = blocked,
 * ignored or default: the caller kills, as Linux's force_sig_seccomp (the
 * default action of SIGSYS is a core dump anyway). */
int segnali_sigsys(Process *p, const SegDato *d)
{
    Process  *capo = capo_di(p);
    uint32_t  tipo = capo ? (capo->seg_flag[31] & SEG_TIPO) : SEG_PREDEFINITO;
    uintptr_t fl   = read_eflags();

    if ((p->seg_bloccati & BIT(31)) || tipo != SEG_PRESO) return 0;
    interrupts_disable();
    p->seg_pendenti &= ~BIT(31);        /* this call's data, not an older one */
    segna(p, 31, d);
    if (fl & (1u << 9)) interrupts_enable();
    return 1;
}

/* what the signal taken from q carried; a timer's overruns are counted to
 * here (timer_getoverrun reads them). Interrupts OFF. */
static void dato_preso(Process *q, int sig, SegDato *out);

/* into the siginfo the handler or sigwaitinfo reads: Linux's places */
static void info_scrivi(SegInfo *si, const SegDato *d)
{
    si->codice = d->codice;
    si->errno_ = (int32_t)d->vuoto;     /* 0 but for seccomp's SIGSYS */
#if defined(__x86_64__)
    si->indirizzo = (uint64_t)d->pid | ((uint64_t)d->uid << 32);
    si->resto[0]  = (uint32_t)d->valore;
    si->resto[1]  = (uint32_t)(d->valore >> 32);
#else
    si->indirizzo = d->pid;
    si->uid       = d->uid;
    si->resto[0]  = (uint32_t)d->valore;
#endif
}

/* =============================================================================
 * costruisci — write the frame and redirect the thread to the dispatcher
 *
 * 1 if the thread will now run the handler, 0 if it cannot (not caught, no
 * dispatcher, no room for the frame): the caller decides what dying means.
 * ============================================================================= */
/* =============================================================================
 * I REGISTRI DENTRO IL CONTESTO DI UN SEGNALE: la parte che e' del processore
 * (@EXOS-64, 10 ottobre 2026)
 *
 * Il contesto che il gestore di un segnale riceve e' l'elenco dei registri
 * del programma interrotto, nell'ordine che l'ABI di quella macchina fissa
 * (a 32 bit: quello di Linux i386, REG_GS..REG_SS). E' l'unico punto di
 * questo file che conosce i registri per nome: tutto il resto li legge con
 * le macro FR_* di idt.h.
 *
 * ! EXOS64-DAFARE: a 64 bit l'elenco e' un altro (R8..R15, RDI... come in
 * Linux x86_64) e va scritto insieme alla libc a 64 bit, che ne tiene la
 * copia per i programmi. Fino ad allora un segnale a 64 bit non si consegna:
 * il kernel si ferma e lo dice, invece di dare a un gestore dei registri
 * messi a caso.
 * ============================================================================= */
#if defined(__i386__)
static void reg_salva(const InterruptFrame *f, SegContesto *uc)
{
    uc->gregs[SEG_REG_GS]  = f->ds;
    uc->gregs[SEG_REG_FS]  = f->ds;
    uc->gregs[SEG_REG_ES]  = f->ds;
    uc->gregs[SEG_REG_DS]  = f->ds;
    uc->gregs[SEG_REG_EDI] = f->edi;
    uc->gregs[SEG_REG_ESI] = f->esi;
    uc->gregs[SEG_REG_EBP] = f->ebp;
    uc->gregs[SEG_REG_ESP] = f->user_esp;
    uc->gregs[SEG_REG_EBX] = f->ebx;
    uc->gregs[SEG_REG_EDX] = f->edx;
    uc->gregs[SEG_REG_ECX] = f->ecx;
    uc->gregs[SEG_REG_EAX] = f->eax;
    uc->gregs[SEG_REG_TRAPNO] = f->int_no;
    uc->gregs[SEG_REG_ERR] = f->err_code;
    uc->gregs[SEG_REG_EIP] = f->eip;
    uc->gregs[SEG_REG_CS]  = f->cs;
    uc->gregs[SEG_REG_EFL] = f->eflags;
    uc->gregs[SEG_REG_UESP]= f->user_esp;
    uc->gregs[SEG_REG_SS]  = f->user_ss;
}

static void reg_rimetti(InterruptFrame *frame, const SegContesto *c)
{
    frame->edi      = c->gregs[SEG_REG_EDI];
    frame->esi      = c->gregs[SEG_REG_ESI];
    frame->ebp      = c->gregs[SEG_REG_EBP];
    frame->ebx      = c->gregs[SEG_REG_EBX];
    frame->edx      = c->gregs[SEG_REG_EDX];
    frame->ecx      = c->gregs[SEG_REG_ECX];
    frame->eip      = c->gregs[SEG_REG_EIP];
    frame->user_esp = c->gregs[SEG_REG_UESP];
    frame->eflags   = (frame->eflags & ~EFL_UTENTE) |
                      (c->gregs[SEG_REG_EFL] & EFL_UTENTE);
}
#else
/* @EXOS-64: i sedici registri generali, RIP, i flag e la pila. Dei segmenti
 * conta solo CS (in long mode gli altri non hanno base ne' limite). */
static void reg_salva(const InterruptFrame *f, SegContesto *uc)
{
    uc->gregs[SEG_REG_R8]  = f->r8;   uc->gregs[SEG_REG_R9]  = f->r9;
    uc->gregs[SEG_REG_R10] = f->r10;  uc->gregs[SEG_REG_R11] = f->r11;
    uc->gregs[SEG_REG_R12] = f->r12;  uc->gregs[SEG_REG_R13] = f->r13;
    uc->gregs[SEG_REG_R14] = f->r14;  uc->gregs[SEG_REG_R15] = f->r15;
    uc->gregs[SEG_REG_RDI] = f->rdi;  uc->gregs[SEG_REG_RSI] = f->rsi;
    uc->gregs[SEG_REG_RBP] = f->rbp;  uc->gregs[SEG_REG_RBX] = f->rbx;
    uc->gregs[SEG_REG_RDX] = f->rdx;  uc->gregs[SEG_REG_RAX] = f->rax;
    uc->gregs[SEG_REG_RCX] = f->rcx;  uc->gregs[SEG_REG_RSP] = f->user_rsp;
    uc->gregs[SEG_REG_RIP] = f->rip;  uc->gregs[SEG_REG_EFL] = f->rflags;
    uc->gregs[SEG_REG_CSGSFS] = f->cs & 0xFFFF;
    uc->gregs[SEG_REG_ERR]    = f->err_code;
    uc->gregs[SEG_REG_TRAPNO] = f->int_no;
}

/* ! RAX SI RIMETTE QUI, TUTTO: a 64 bit syscall_handler non scrive il
 * risultato di seg_ritorno nel registro (vedi syscall.c), perche' un
 * risultato e' di 32 bit e il registro interrotto ne ha 64. CS e SS non si
 * toccano: restano quelli con cui il programma e' entrato nel kernel. */
static void reg_rimetti(InterruptFrame *frame, const SegContesto *c)
{
    frame->r8  = c->gregs[SEG_REG_R8];   frame->r9  = c->gregs[SEG_REG_R9];
    frame->r10 = c->gregs[SEG_REG_R10];  frame->r11 = c->gregs[SEG_REG_R11];
    frame->r12 = c->gregs[SEG_REG_R12];  frame->r13 = c->gregs[SEG_REG_R13];
    frame->r14 = c->gregs[SEG_REG_R14];  frame->r15 = c->gregs[SEG_REG_R15];
    frame->rdi = c->gregs[SEG_REG_RDI];  frame->rsi = c->gregs[SEG_REG_RSI];
    frame->rbp = c->gregs[SEG_REG_RBP];  frame->rbx = c->gregs[SEG_REG_RBX];
    frame->rdx = c->gregs[SEG_REG_RDX];  frame->rax = c->gregs[SEG_REG_RAX];
    frame->rcx = c->gregs[SEG_REG_RCX];
    frame->rip      = c->gregs[SEG_REG_RIP];
    frame->user_rsp = c->gregs[SEG_REG_RSP];
    frame->rflags   = (frame->rflags & ~(uint64_t)EFL_UTENTE) |
                      (c->gregs[SEG_REG_EFL] & EFL_UTENTE);
}
#endif

static int costruisci(Process *p, InterruptFrame *f, int sig, const SegDato *d,
                      int32_t codice, uint32_t indirizzo)
{
    Process  *capo = capo_di(p);
    uint32_t  fl, cima, dove, sulla_pila;
    SegTelaio t;

    if (capo == NULL || capo->seg_ingresso == 0) return 0;
    fl = capo->seg_flag[sig];
    if ((fl & SEG_TIPO) != SEG_PRESO) return 0;

    /* A frame can only be built for code that was running in ring 3: the
     * registers to resume are in the frame only then. */
    if ((f->cs & 3) != 3) return 0;

    sulla_pila = p->seg_pila_base != 0 &&
                 FR_SP(f) >  p->seg_pila_base &&
                 FR_SP(f) <= p->seg_pila_base + p->seg_pila_dim;

    if ((fl & SA_ONSTACK) && p->seg_pila_base != 0 && !sulla_pila)
        cima = p->seg_pila_base + p->seg_pila_dim;
    else
        cima = FR_SP(f);
#if defined(__x86_64__)
    /* ! LA ZONA ROSSA: l'ABI di x86-64 lascia a una funzione i 128 byte SOTTO
     * la pila, senza che sposti RSP. Un telaio scritto li' sopra cancellerebbe
     * le variabili locali di chi e' stato interrotto. Si salta. */
    if (cima == FR_SP(f)) cima -= 128;
#endif

    if (cima < sizeof(SegTelaio) + 16) return 0;
    dove = (cima - sizeof(SegTelaio)) & ~15u;

    /* ! BEFORE writing: see paging_utente_pronta. A stack that has run out
     * is the most common reason to be here. */
    if (!paging_utente_pronta(p, dove, sizeof(SegTelaio))) {
        klog(LOG_WARN, "SEGNALI: PID %u, nessuno spazio per il segnale %d a "
             "0x%08x", p->pid, sig, dove);
        return 0;
    }

    __builtin_memset(&t, 0, sizeof(t));
    t.sig       = (uint32_t)sig;
    t.info      = dove + (uint32_t)__builtin_offsetof(SegTelaio, si);
    t.contesto  = dove + (uint32_t)__builtin_offsetof(SegTelaio, uc);

    t.si.signo     = sig;
    t.si.codice    = codice;
    t.si.indirizzo = indirizzo;
    if (d != NULL) info_scrivi(&t.si, d);

    t.uc.pila.sp   = p->seg_pila_base;
    t.uc.pila.dim  = p->seg_pila_dim;
    t.uc.pila.flag = (p->seg_pila_base == 0) ? SS_DISABLE
                   : (sulla_pila ? SS_ONSTACK : 0);

    reg_salva(f, &t.uc);
    t.uc.cr2      = (f->int_no == 14) ? indirizzo : 0;
    t.uc.maschera = p->seg_sospeso ? p->seg_salvata : p->seg_bloccati;
    t.uc.oldmask  = t.uc.maschera;
    p->seg_sospeso = 0;

    /* The page directory is this thread's: the frame lands in its memory. */
    __builtin_memcpy((void *)(uintptr_t)dove, &t, sizeof(t));

    p->seg_bloccati |= capo->seg_maschera_az[sig];
    if (!(fl & SA_NODEFER)) p->seg_bloccati |= BIT(sig);
    p->seg_bloccati &= ~NON_BLOCCABILI;

    if (fl & SA_RESETHAND) {
        capo->seg_flag[sig]        = SEG_PREDEFINITO;
        capo->seg_maschera_az[sig] = 0;
    }

    FR_IP(f)      = capo->seg_ingresso;
    FR_SP(f) = dove;
    FR_FLAGS(f)  &= ~0x00000500u;     /* TF and DF off, as the ABI expects */
    return 1;
}

/* =============================================================================
 * segnali_fault — a CPU exception in ring 3 becomes a signal, if it can
 *
 * Called by page_fault_handler and isr_handler before they kill. 1: the
 * thread will run its handler, the caller just returns (the iret goes to the
 * dispatcher). 0: nothing caught it — or it is blocked, which for a fault
 * means it happened inside its own handler — and the caller kills as before.
 * ============================================================================= */
static void tr_esa(uint64_t v)
{
    char b[17];
    int  i = 0;

    vga_solo_seriale('0'); vga_solo_seriale('x');
    do { b[i++] = "0123456789abcdef"[v & 15]; v >>= 4; } while (v && i < 16);
    while (i) vga_solo_seriale(b[--i]);
}

/* "TRACCIA pid nome SEGNALE sig codice ip=... indirizzo=...", the serial only */
static void tr_segnale(Process *p, int sig, int32_t codice, uint64_t ip, uint32_t indirizzo)
{
    const char *s;

    for (s = "TRACCIA "; *s; s++) vga_solo_seriale(*s);
    tr_esa(p->pid);
    vga_solo_seriale(' ');
    for (s = p->name; *s; s++) vga_solo_seriale(*s);
    for (s = " SEGNALE "; *s; s++) vga_solo_seriale(*s);
    tr_esa((uint64_t)sig);
    vga_solo_seriale(' ');
    tr_esa((uint64_t)(uint32_t)codice);
    for (s = " ip="; *s; s++) vga_solo_seriale(*s);
    tr_esa(ip);
    for (s = " indirizzo="; *s; s++) vga_solo_seriale(*s);
    tr_esa(indirizzo);
    {   /* the file zone holding ip (a .so, a mapped file): where in which
         * file, as /proc/PID/maps gives it - the library without guessing
         * its base */
        Process *c = proc_spazio_capo(p);
        uint32_t k;

        if (c == NULL) c = p;
        for (k = 0; c->zone != NULL && k < c->n_zone; k++) {
            const ProcZona *z = &c->zone[k];

            if (ip < z->vstart || ip >= z->vend) continue;
            for (s = " zona="; *s; s++) vga_solo_seriale(*s);
            tr_esa(z->vstart);
            for (s = " file+"; *s; s++) vga_solo_seriale(*s);
            tr_esa((uint32_t)(ip - z->vstart + z->file_off));
            for (s = " ino="; *s; s++) vga_solo_seriale(*s);
            tr_esa(z->chiave.ident);
            break;
        }
    }
    vga_solo_seriale('\n');
}

int segnali_fault(InterruptFrame *f, int sig, int32_t codice, uint32_t indirizzo)
{
    Process *p = proc_get_current();
    uint64_t ip = (uint64_t)FR_IP(f);   /* costruisci moves it to the dispatcher */

    if (p == NULL || sig <= 0 || sig >= 32) return 0;
    if (p->seg_bloccati & BIT(sig)) return 0;

    if (!costruisci(p, f, sig, NULL, codice, indirizzo)) return 0;

    klog(LOG_DEBUG, "SEGNALI: PID %u, segnale %d a EIP=0x%08x (0x%08x)",
         p->pid, sig, FR_IP(f), indirizzo);
    /* ! UNDER traccia, A FAULT THE PROGRAM CATCHES IS SAID TOO (0.383, 5
     * December 2026): ExOffice's handler turned a SIGSEGV into "Unspecified
     * Application Error" and abort(), and nothing anywhere said where the
     * fault was. Only when traced: Firefox and Java take SIGSEGV on purpose. */
    /* ! THE FAULT'S ip, taken before costruisci: until 9 December the line
     * gave the dispatcher's address (__exos_segnale_entra) for every fault. */
    if (p->traccia) tr_segnale(p, sig, codice, ip, indirizzo);
    return 1;
}

/* =============================================================================
 * segnali_consegna — the pending signals of the current thread, on the way
 * back to ring 3 from a syscall
 *
 * One signal per call: after building a frame the thread must run it, and
 * the NEXT pending one comes out when that handler's sigreturn — itself a
 * syscall — goes back through here.
 * ============================================================================= */
void segnali_consegna(InterruptFrame *f)
{
    Process *p = proc_get_current();
    Process *capo;
    uint32_t pronti;
    int      sig;

    if (p == NULL) return;

    while ((pronti = p->seg_pendenti & ~p->seg_bloccati) != 0) {
        uint32_t tipo;

        for (sig = 1; sig < 32 && !(pronti & BIT(sig)); sig++) ;
        p->seg_pendenti &= ~BIT(sig);

        capo = capo_di(p);
        tipo = capo ? (capo->seg_flag[sig] & SEG_TIPO) : SEG_PREDEFINITO;

        if (sig == SIGKILL_) tipo = SEG_PREDEFINITO;
        if (tipo == SEG_IGNORA) continue;
        if (tipo == SEG_PREDEFINITO && predefinito_ignora(sig)) continue;

        /* what it carries: the sender, a value, a timer (0.388) */
        if (tipo == SEG_PRESO) {
            SegDato d;

            dato_preso(p, sig, &d);
            if (costruisci(p, f, sig, &d, d.codice, 0)) return;
        }

        /* Default action, or a handler that could not be reached. */
        klog(LOG_INFO, "SEGNALI: PID %u '%s' termina per il segnale %d",
             p->pid, p->name, sig);
        vfs_sync();
        proc_esci_segnale(128 + sig, sig);
    }
    /* sigsuspend woken by a signal that was ignored after all: its mask goes
     * back here, as a handler's sigreturn would have done */
    if (p->seg_sospeso) {
        p->seg_bloccati = p->seg_salvata;
        p->seg_sospeso  = 0;
    }
}

/* =============================================================================
 * The syscalls
 * ============================================================================= */
int32_t sys_seg_azione(InterruptFrame *frame)
{
    int              sig   = (int)FR_A1(frame);
    const SegAzione *nuova = (const SegAzione *)FR_A2(frame);
    SegAzione       *prima = (SegAzione *)FR_A3(frame);
    Process         *capo  = capo_di(proc_get_current());

    if (capo == NULL) return ERR(ESRCH);
    if (sig <= 0 || sig >= 32) return ERR(EINVAL);
    if (nuova != NULL && !syscall_verify_ptr(nuova, sizeof(SegAzione)))
        return ERR(EFAULT);
    if (prima != NULL && !syscall_verify_scrivi(prima, sizeof(SegAzione)))
        return ERR(EFAULT);

    if (prima != NULL) {
        prima->tipo     = capo->seg_flag[sig] & SEG_TIPO;
        prima->flag     = capo->seg_flag[sig] & ~(uint32_t)SEG_TIPO;
        prima->maschera = capo->seg_maschera_az[sig];
        prima->ingresso = capo->seg_ingresso;
    }

    if (nuova != NULL) {
        SegAzione a = *nuova;

        if (a.tipo > SEG_PRESO) return ERR(EINVAL);
        if ((sig == SIGKILL_ || sig == SIGSTOP_) && a.tipo != SEG_PREDEFINITO)
            return ERR(EINVAL);
        if (a.tipo == SEG_PRESO &&
            (a.ingresso < USER_SPACE_BASE || a.ingresso >= USER_SPACE_END))
            return ERR(EFAULT);

        if (a.tipo == SEG_PRESO) capo->seg_ingresso = a.ingresso;
        capo->seg_flag[sig]        = a.tipo | (a.flag & ~(uint32_t)SEG_TIPO);
        capo->seg_maschera_az[sig] = a.maschera & ~NON_BLOCCABILI;
    }
    return 0;
}

int32_t sys_seg_maschera(InterruptFrame *frame)
{
    uint32_t        come  = FR_A1(frame);
    const uint32_t *nuova = (const uint32_t *)FR_A2(frame);
    uint32_t       *prima = (uint32_t *)FR_A3(frame);
    Process        *p     = proc_get_current();
    uint32_t        m;

    if (p == NULL) return ERR(ESRCH);
    if (nuova != NULL && !syscall_verify_ptr(nuova, sizeof(uint32_t)))
        return ERR(EFAULT);
    if (prima != NULL && !syscall_verify_scrivi(prima, sizeof(uint32_t)))
        return ERR(EFAULT);

    /* (0.373) sigpending: the thread's pending signals and the process's
     * (sent to the group, kept by its leader). Until then the libc said none. */
    if (come == SEG_MASCHERA_PENDENTI) {
        Process *capo;

        if (prima == NULL) return ERR(EFAULT);
        interrupts_disable();
        capo = capo_di(p);
        m = p->seg_pendenti | ((capo != NULL && capo != p) ? capo->seg_pendenti : 0u);
        interrupts_enable();
        *prima = m;
        return 0;
    }

    m = p->seg_bloccati;
    if (nuova != NULL) {
        switch (come) {
            case SIG_BLOCK:   m |=  *nuova; break;
            case SIG_UNBLOCK: m &= ~*nuova; break;
            case SIG_SETMASK: m  =  *nuova; break;
            default:          return ERR(EINVAL);
        }
    }
    if (prima != NULL) *prima = p->seg_bloccati;
    p->seg_bloccati = m & ~NON_BLOCCABILI;
    return 0;
}

/* ! THE RETURN VALUE BECOMES EAX: syscall_handler writes it into the frame
 * after this returns, so returning the restored EAX is how it survives. */
int32_t sys_seg_ritorno(InterruptFrame *frame)
{
    const SegContesto *uc = (const SegContesto *)FR_A1(frame);
    Process           *p  = proc_get_current();
    SegContesto        c;

    if (p == NULL) return ERR(ESRCH);
    if (!syscall_verify_ptr(uc, sizeof(SegContesto))) {
        klog(LOG_ERROR, "SEGNALI: PID %u, sigreturn con un contesto non "
             "valido (0x%08x)", p->pid, (uint32_t)IN_NUMERO(uc));
        proc_esci_segnale(128 + 11, 11);
    }
    c = *uc;

#ifdef __x86_64__
    /* ! RIP IS THE PROGRAM'S WORD, AND IRETQ BELIEVES IT (0.407). An address
     * that is not canonical blew up inside the iretq, in ring 0: twenty lines
     * from any user and the whole machine was fucked. */
    if (c.gregs[SEG_REG_RIP] >= USER_SPACE_END) {
        klog(LOG_ERROR, "SEGNALI: PID %u, sigreturn to an address outside the "
             "program", p->pid);
        proc_esci_segnale(128 + 11, 11);
    }
#endif

    reg_rimetti(frame, &c);
    seccomp_dopo_ritorno(frame);        /* D42: a TRAP's registers, but the result */
    /* CS, SS and DS are not taken back: ring 3 has only one of each, and a
     * context that asked for another would be asking for ring 0. */

    p->seg_bloccati = c.maschera & ~NON_BLOCCABILI;
    return (int32_t)c.gregs[SEG_REG_EAX];
}

int32_t sys_seg_pila(InterruptFrame *frame)
{
    const SegPila *nuova = (const SegPila *)FR_A1(frame);
    SegPila       *prima = (SegPila *)FR_A2(frame);
    Process       *p     = proc_get_current();
    int            sopra;

    if (p == NULL) return ERR(ESRCH);
    if (nuova != NULL && !syscall_verify_ptr(nuova, sizeof(SegPila)))
        return ERR(EFAULT);
    if (prima != NULL && !syscall_verify_scrivi(prima, sizeof(SegPila)))
        return ERR(EFAULT);

    sopra = p->seg_pila_base != 0 &&
            FR_SP(frame) >  p->seg_pila_base &&
            FR_SP(frame) <= p->seg_pila_base + p->seg_pila_dim;

    if (nuova != NULL) {
        SegPila n = *nuova;

        /* The stack we are running on cannot be changed under our feet. */
        if (sopra) return ERR(EPERM);
        if (n.flag & ~(int32_t)SS_DISABLE) return ERR(EINVAL);
        if (!(n.flag & SS_DISABLE)) {
            if (n.dim < MINSIGSTKSZ) return ERR(ENOMEM);
            if (!syscall_verify_zona((void *)(uintptr_t)n.sp, n.dim)) return ERR(EFAULT);
        }
        if (prima != NULL) {
            prima->sp   = p->seg_pila_base;
            prima->dim  = p->seg_pila_dim;
            prima->flag = (p->seg_pila_base == 0) ? SS_DISABLE : 0;
        }
        if (n.flag & SS_DISABLE) {
            p->seg_pila_base = 0;
            p->seg_pila_dim  = 0;
        } else {
            p->seg_pila_base = n.sp;
            p->seg_pila_dim  = n.dim;
        }
        return 0;
    }

    if (prima != NULL) {
        prima->sp   = p->seg_pila_base;
        prima->dim  = p->seg_pila_dim;
        prima->flag = (p->seg_pila_base == 0) ? SS_DISABLE
                    : (sopra ? SS_ONSTACK : 0);
    }
    return 0;
}

static int32_t manda(Process *self, Process *p, int sig, const SegDato *d);

/* ! A CAUGHT SIGNAL INTERRUPTS A BLOCKING CALL (0.317). Up to 0.316 only
 * sigsuspend woke: a thread in read() with a handler for the signal stayed
 * asleep, and the handler ran whenever the read ended - alarm(5) around a
 * read never cut it short. Now: asleep, the signal not blocked, and the
 * handler without SA_RESTART (signal() sets it, as glibc does) - it wakes,
 * the wait loop sees proc_da_interrompere() and returns EINTR. Interrupts
 * OFF. */
static void sveglia_per(Process *p, int sig)
{
    Process *capo = capo_di(p);
    uint32_t f    = capo ? capo->seg_flag[sig] : 0;

    if (p->seg_bloccati & BIT(sig)) return;
    if (p->state != PROC_BLOCKED) return;
    if (p->seg_sospeso || (f & SEG_TIPO) == SEG_PRESO)
        sched_unblock_locked(p->pid);
}

int segnali_interrompono(const Process *p)
{
    Process *capo;
    uint32_t pend, sig;

    if (p == NULL) return 0;
    pend = p->seg_pendenti & ~p->seg_bloccati;
    if (pend == 0) return 0;
    capo = capo_di((Process *)p);
    if (capo == NULL) return 0;
    for (sig = 1; sig < 32; sig++)
        if ((pend & BIT(sig)) && (capo->seg_flag[sig] & SEG_TIPO) == SEG_PRESO)
            return 1;
    return 0;
}

/* =============================================================================
 * segnali_riavvia -- SA_RESTART: the call starts again after the handler
 *
 * A wait cut short by a caught signal returns EINTR (proc_da_interrompere),
 * whatever the handler's flags: the handler must run NOW, not when the read
 * ends -- an alarm around a read exists for exactly that. With SA_RESTART
 * (signal() in the libc sets it, as on Linux and BSD) the program must not
 * see the EINTR: here, before segnali_consegna builds the handler's frame,
 * the user IP goes back over `int 0x80` (CD 80, 2 bytes at 32 and 64 bit) and
 * the syscall number back in its register. The frame saves those registers,
 * sigreturn restores them, and the call runs again with the same arguments.
 *
 * ! ONLY CALLS THAT HAD DONE NOTHING YET: read, write, waitpid, fcntl
 * (F_SETLKW). The waits that return EINTR have moved no data (a partial
 * transfer returns its count instead). poll, sleep, sigsuspend and sigwait
 * are never restarted, as POSIX wants. Same choice of signal as
 * segnali_consegna: the first pending, not blocked, not ignored.
 * ============================================================================= */
void segnali_riavvia(InterruptFrame *f, uint32_t num)
{
    Process *p = proc_get_current();
    Process *capo;
    uint32_t pronti, tipo;
    const uint8_t *ip;
    int sig;

    if (p == NULL) return;
    if (num != SYS_READ && num != SYS_WRITE && num != SYS_WAITPID &&
        num != SYS_FCNTL && num != SYS_IPC_RECV_SEG_R &&
        num != SYS_FLOCK && num != SYS_VLEGGI && num != SYS_VSCRIVI)
        return;
    capo = capo_di(p);
    if (capo == NULL) return;
    pronti = p->seg_pendenti & ~p->seg_bloccati;
    for (sig = 1; sig < 32; sig++) {
        if (!(pronti & BIT(sig))) continue;
        if (sig == SIGKILL_) return;
        tipo = capo->seg_flag[sig] & SEG_TIPO;
        if (tipo == SEG_IGNORA) continue;
        if (tipo == SEG_PREDEFINITO && predefinito_ignora(sig)) continue;
        if (tipo != SEG_PRESO || !(capo->seg_flag[sig] & SA_RESTART)) return;
        break;
    }
    if (sig >= 32) return;
    if (FR_IP(f) < USER_SPACE_BASE + 2) return;
    ip = (const uint8_t *)(uintptr_t)(FR_IP(f) - 2);
    if (!syscall_verify_ptr(ip, 2) || ip[0] != 0xCD || ip[1] != 0x80) return;
    FR_IP(f)  -= 2;
    FR_NUM(f)  = num;
}

/* A signal from the kernel itself (the alarm, a timer): what manda does,
 * with interrupts already off and no sender to check. Default action of
 * SIGALRM: the end of the program. Returns the thread it is pending on, or
 * NULL (ignored, or the program ends). */
static Process *manda_locked(Process *p, int sig, const SegDato *d)
{
    Process *capo, *q;
    uint32_t tipo;

    if (p == NULL || p->state == PROC_ZOMBIE || p->state == PROC_UNUSED) return NULL;
    q = chi_attende(p, sig);
    if (q != NULL) {
        segna(q, sig, d);
        q->seg_attesi = 0;
        if (q->state == PROC_BLOCKED) sched_unblock_locked(q->pid);
        return q;
    }
    capo = capo_di(p);
    tipo = capo ? (capo->seg_flag[sig] & SEG_TIPO) : SEG_PREDEFINITO;
    if (tipo == SEG_IGNORA) return NULL;
    /* (0.388) a blocked one stays pending, as Linux: sigwait takes it */
    if (tipo == SEG_PREDEFINITO && predefinito_ignora(sig) && !(p->seg_bloccati & BIT(sig))) return NULL;
    if (tipo == SEG_PREDEFINITO && !(p->seg_bloccati & BIT(sig))) {
        proc_interrompi_sig_locked(p->pid, sig);
        return NULL;
    }
    segna(p, sig, d);
    sveglia_per(p, sig);
    return p;
}

void segnali_manda_locked(Process *p, int sig)
{
    (void)manda_locked(p, sig, NULL);           /* SI_KERNEL, as Linux's alarm */
}

/* the same with what it carries: SIGIO's si_fd and si_band (0.394, D67) */
void segnali_manda_con_locked(Process *p, int sig, const SegDato *d)
{
    (void)manda_locked(p, sig, d);
}

/* =============================================================================
 * THE ALARM: alarm(), setitimer(ITIMER_REAL) (kernel 0.317)
 *
 * Up to 0.316 alarm() in the libc did nothing and returned 0: Redis's
 * watchdog, `timeout`, and every "alarm(N) around a read" waited for ever.
 * Each leader keeps when its alarm fires (allarme_us) and the interval
 * (allarme_passo). tempo_guarda looks only when the nearest one is due
 * (g_allarme_prossimo): with no alarm it costs one comparison, and a scan of
 * the process table happens once per alarm that fires. In microseconds since
 * 0.409 (tempofine.c), never early.
 * ============================================================================= */
static volatile uint32_t g_allarmi_armati = 0;
static uint64_t g_allarme_prossimo = 0;

/* one more deadline. Interrupts OFF */
static void allarme_nota(uint64_t scade)
{
    if (g_allarmi_armati == 0 || scade < g_allarme_prossimo) g_allarme_prossimo = scade;
    g_allarmi_armati++;          /* an upper bound: the scan counts them again */
    tempo_avvisa(scade);
}

static int32_t manda_tanti(Process *self, int32_t pid, int sig, int32_t codice);
static void timer_scatta(Process *capo, SegTimer *t, uint32_t id);
static uint32_t giro_dopo(uint64_t *scade, uint64_t passo, uint64_t ora);

uint64_t segnali_allarmi_guarda(uint64_t ora)
{
    uint32_t k, armati = 0;
    uint64_t prossimo = 0;

    if (g_allarmi_armati == 0) return 0;
    if (ora < g_allarme_prossimo) return g_allarme_prossimo;
    for (k = 0; k < g_proc_posti; k++) {
        Process *p = PROC_POSTO(k);

        if (p->allarme_us == 0) continue;
        if (p->state == PROC_UNUSED || p->state == PROC_ZOMBIE) { p->allarme_us = 0; continue; }
        if (ora >= p->allarme_us) {
            if (p->allarme_passo) (void)giro_dopo(&p->allarme_us, p->allarme_passo, ora);
            else                  p->allarme_us = 0;
            segnali_manda_locked(p, SIGALRM_);
        }
        if (p->allarme_us != 0) {
            armati++;
            if (prossimo == 0 || p->allarme_us < prossimo) prossimo = p->allarme_us;
        }
    }
    /* the POSIX timers on the wall clocks (0.388), the same way */
    for (k = 0; k < g_proc_posti; k++) {
        Process *p = PROC_POSTO(k);
        uint32_t i;

        if (p->timer == NULL || p->state == PROC_UNUSED || p->state == PROC_ZOMBIE) continue;
        for (i = 0; i < p->timer_posti; i++) {
            SegTimer *t = &p->timer[i];

            if (!t->usato || !t->armato || t->tipo != TM_MURO) continue;
            if (ora >= t->scade) {
                uint32_t persi = 0;

                if (t->passo) persi = giro_dopo(&t->scade, t->passo, ora);
                else          t->armato = 0;
                timer_scatta(p, t, i);
                /* the laps gone by meanwhile are overruns, as POSIX counts them */
                if (t->in_coda) t->superi = persi < 0x7FFFFFFFu - t->superi ? t->superi + persi : 0x7FFFFFFFu;
            }
            if (t->usato && t->armato) {
                armati++;
                if (prossimo == 0 || t->scade < prossimo) prossimo = t->scade;
            }
        }
    }
    g_allarme_prossimo = prossimo;
    g_allarmi_armati   = armati;
    return prossimo;
}

/* SYS_ALLARME (264): ebx = ms to the first signal (0 = off), ecx = the
 * interval in ms (0 = once), edx = uint32_t[2] or 0: the ms that were left
 * and the old interval. On the leader: one alarm per process (POSIX). */
int32_t sys_allarme(InterruptFrame *frame)
{
    uint32_t  ms    = FR_A1(frame);
    uint32_t  passo = FR_A2(frame);
    uint32_t *prima = (uint32_t *)FR_A3(frame);
    Process  *self  = proc_get_current();
    Process  *capo  = self ? capo_di(self) : NULL;
    uint32_t  vecchio[2] = { 0, 0 };

    if (capo == NULL) return ERR(ESRCH);
    if (prima != NULL && !syscall_verify_scrivi(prima, sizeof(vecchio))) return ERR(EFAULT);

    interrupts_disable();
    if (capo->allarme_us != 0) {
        uint64_t ora = tempo_us();

        vecchio[0] = capo->allarme_us > ora
                   ? (uint32_t)tempo_dividi(capo->allarme_us - ora + 999u, 1000u, NULL) : 1u;
        vecchio[1] = (uint32_t)tempo_dividi(capo->allarme_passo, 1000u, NULL);
    }
    if (ms == 0) {
        capo->allarme_us    = 0;
        capo->allarme_passo = 0;
    } else {
        capo->allarme_us    = tempo_fra((uint64_t)ms * 1000u);
        capo->allarme_passo = (uint64_t)passo * 1000u;
        allarme_nota(capo->allarme_us);
    }
    interrupts_enable();

    if (prima != NULL) { prima[0] = vecchio[0]; prima[1] = vecchio[1]; }
    return 0;
}

/* =============================================================================
 * THE POSIX TIMERS: timer_create, timer_settime... (kernel 0.388, D29)
 *
 * On the leader, a table that grows (no ceiling) and is reused by id. A wall
 * clock timer (REALTIME, MONOTONIC, BOOTTIME...) is checked with the alarms
 * in microseconds; a processor-time one (PROCESS_CPUTIME, THREAD_CPUTIME, a
 * pthread_getcpuclockid id) counts down at each tick its process or thread
 * runs (segnali_cpu_tick), 10 ms at a time. A timer whose
 * signal is still pending when it fires again counts an overrun instead
 * (timer_getoverrun), as POSIX. The libc's SIGEV_THREAD is SIGEV_ATTESA: a
 * thread of the libc sleeps in TIMER_ATTENDI, no signal is used.
 * ============================================================================= */
/* The next lap of a periodic one, counted from the lap that is over and not
 * from now, or it would run slower and slower. Returns the laps skipped.
 * ! WITH TM_FIATO TO BREATHE: an interval of 1 us would fire again before the
 * handler is over, and the machine would do fuck all else. */
static uint32_t giro_dopo(uint64_t *scade, uint64_t passo, uint64_t ora)
{
    uint64_t n;

    *scade += passo;
    if (*scade >= ora + TM_FIATO) return 0;
    if (passo >> 32) {                          /* over an hour, and late: once is enough */
        while (*scade < ora + TM_FIATO) *scade += passo;
        return 1;
    }
    n = tempo_dividi(ora + TM_FIATO - *scade + passo - 1u, (uint32_t)passo, NULL);
    *scade += n * passo;
    return n > 0x7FFFFFFFu ? 0x7FFFFFFFu : (uint32_t)n;
}

/* Interrupts OFF */
static void timer_scatta(Process *capo, SegTimer *t, uint32_t id)
{
    Process *dove = capo, *c;
    SegDato  d;

    if (t->notifica == SIGEV_NONE_) return;
    if (t->notifica == SIGEV_ATTESA_) {
        if (t->scatti < 0x7FFFFFFFu) t->scatti++;
        if (t->attende) sched_unblock_locked(t->attende);
        return;
    }
    if (t->notifica == SIGEV_THREAD_ID_) {
        c = proc_get_by_pid(t->tid);
        if (c != NULL && c->state != PROC_ZOMBIE && (c->tgid ? c->tgid : c->pid) == capo->pid) dove = c;
    }
    /* its signal not taken yet: one more overrun */
    if (t->in_coda) {
        c = proc_get_by_pid(t->coda_pid);
        if (c != NULL && (c->seg_pendenti & BIT(t->sig)) &&
            c->seg_dati[t->sig].codice == SI_TIMER_ && c->seg_dati[t->sig].pid == id) {
            if (t->superi < 0x7FFFFFFFu) t->superi++;
            return;
        }
        t->in_coda = 0;                         /* taken some other way */
    }
    __builtin_memset(&d, 0, sizeof(d));
    d.codice = SI_TIMER_;
    d.pid    = id;
    d.valore = t->valore;
    c = manda_locked(dove, t->sig, &d);
    if (c != NULL && c->seg_dati[t->sig].codice == SI_TIMER_ && c->seg_dati[t->sig].pid == id) {
        t->in_coda  = 1;
        t->coda_pid = c->pid;
        t->superi   = 0;
    }
}

static void dato_preso(Process *q, int sig, SegDato *out)
{
    SegTimer *t;

    *out = q->seg_dati[sig];
    if (out->codice != SI_TIMER_) return;
    t = timer_di(capo_di(q), out->pid);
    if (t != NULL && t->in_coda && t->coda_pid == q->pid) {
        t->superi_ultimo = t->superi;
        t->superi  = 0;
        t->in_coda = 0;
    }
    out->uid = t ? t->superi_ultimo : 0;        /* si_overrun */
}

/* one tick of processor time for p (sched.c, after ticks_total++).
 * Interrupts OFF. One comparison when no such timer is armed. */
static void cpu_tabella(Process *capo, Process *p)
{
    uint32_t gruppo = p->tgid ? p->tgid : p->pid, i;

    for (i = 0; i < capo->timer_posti; i++) {
        SegTimer *t = &capo->timer[i];

        if (!t->usato || !t->armato || t->tipo != TM_CPU || t->gruppo != gruppo) continue;
        if (t->filo != 0 && t->filo != p->pid) continue;
        if (t->resta > 1) { t->resta--; continue; }
        if (t->passo) t->resta = t->passo;
        else { t->armato = 0; if (g_timer_cpu) g_timer_cpu--; }
        timer_scatta(capo, t, i);
    }
}

void segnali_cpu_tick(Process *p)
{
    uint32_t k;

    if (g_timer_cpu == 0 || p == NULL || p->pid == 0) return;
    /* the timers may sit on any program (another's clock): the leaders
     * that have a table */
    for (k = 0; k < g_proc_posti; k++) {
        Process *c = PROC_POSTO(k);

        if (c->timer == NULL || c->state == PROC_UNUSED || c->state == PROC_ZOMBIE) continue;
        cpu_tabella(c, p);
    }
}

/* s and ns into ticks (rounded up, as a timer must not fire early) */
static int32_t in_tick(int64_t s, int64_t ns, uint64_t *t)
{
    if (s < 0 || ns < 0 || ns >= 1000000000LL) return ERR(EINVAL);
    if ((uint64_t)s > 0x00FFFFFFFFFFFFFFull) s = 0x00FFFFFFFFFFFFFFLL;   /* past 2^56 s: never */
    *t = (uint64_t)s * 100u + ((uint32_t)ns + 9999999u) / 10000000u;
    return 0;
}

/* the same into microseconds, for the wall clocks */
static int32_t in_us(int64_t s, int64_t ns, uint64_t *t)
{
    if (s < 0 || ns < 0 || ns >= 1000000000LL) return ERR(EINVAL);
    if ((uint64_t)s > 0x000000FFFFFFFFFFull) s = 0x000000FFFFFFFFFFLL;   /* past 2^40 s: never */
    *t = (uint64_t)s * 1000000u + ((uint32_t)ns + 999u) / 1000u;
    return 0;
}

/* back, from what this kind of timer counts */
static void da_conto(const SegTimer *t, uint64_t n, int64_t *s, int64_t *ns)
{
    uint32_t r;

    *s  = (int64_t)tempo_dividi(n, t->tipo == TM_CPU ? 100u : 1000000u, &r);
    *ns = (int64_t)r * (t->tipo == TM_CPU ? 10000000LL : 1000LL);
}

/* what is left and the interval. Interrupts OFF */
static void timer_resta(const SegTimer *t, uint64_t *resta, uint64_t *passo)
{
    *resta = 0;
    *passo = t->passo;
    if (!t->armato) return;
    if (t->tipo == TM_CPU) { *resta = t->resta; return; }
    {
        uint64_t ora = tempo_us();

        *resta = t->scade > ora ? t->scade - ora : 1u;
    }
}

static void timer_disarma(SegTimer *t)
{
    if (t->armato && t->tipo == TM_CPU && g_timer_cpu) g_timer_cpu--;
    t->armato = 0;
    t->in_coda = 0;
}

/* the leader's table, grown to hold one more. Interrupts ON */
static int32_t timer_nuovo(Process *capo, uint32_t *id)
{
    SegTimer *v, *vecchia;
    uint32_t  i, posti;

    for (;;) {
        interrupts_disable();
        for (i = 0; capo->timer != NULL && i < capo->timer_posti; i++)
            if (!capo->timer[i].usato) {
                __builtin_memset(&capo->timer[i], 0, sizeof(SegTimer));
                capo->timer[i].usato = 1;
                interrupts_enable();
                *id = i;
                return 0;
            }
        posti = capo->timer_posti;
        interrupts_enable();
        v = (SegTimer *)kmalloc((posti ? posti * 2u : 4u) * sizeof(SegTimer));
        if (v == NULL) return ERR(EAGAIN);              /* POSIX: no room now */
        __builtin_memset(v, 0, (posti ? posti * 2u : 4u) * sizeof(SegTimer));
        interrupts_disable();
        if (capo->timer_posti != posti) {               /* grown meanwhile: again */
            interrupts_enable();
            kfree(v);
            continue;
        }
        if (posti) __builtin_memcpy(v, capo->timer, posti * sizeof(SegTimer));
        vecchia = capo->timer;
        capo->timer = v;
        capo->timer_posti = posti ? posti * 2u : 4u;
        interrupts_enable();
        if (vecchia) kfree(vecchia);
    }
}

/* CLOCK_* into the kind of timer; Linux's CPU clock ids: (~pid << 3) | 2,
 * | 6 for a thread */
static int32_t orologio_di(Process *self, int32_t o, SegTimer *t)
{
    uint32_t gruppo = self->tgid ? self->tgid : self->pid;

    switch (o) {
    case 0: case 1: case 7: case 8: case 9: case 11:    /* REALTIME, MONOTONIC, BOOTTIME, *_ALARM, TAI */
        t->tipo = TM_MURO;
        return 0;
    case 2: t->tipo = TM_CPU; t->gruppo = gruppo; t->filo = 0;         return 0;
    case 3: t->tipo = TM_CPU; t->gruppo = gruppo; t->filo = self->pid; return 0;
    default: break;
    }
    if (o < 0 && ((o & 7) == 2 || (o & 7) == 6)) {
        uint32_t pid = (uint32_t)~(o >> 3);
        Process *q   = proc_get_by_pid(pid);

        if (q == NULL || q->state == PROC_ZOMBIE) return ERR(EINVAL);
        t->tipo   = TM_CPU;
        t->gruppo = q->tgid ? q->tgid : q->pid;
        t->filo   = (o & 7) == 6 ? q->pid : 0;
        if ((o & 7) == 2 && t->gruppo != q->pid) return ERR(EINVAL);   /* a process's id */
        return 0;
    }
    return ERR(EINVAL);
}

int32_t sys_timer(InterruptFrame *frame)
{
    uint32_t      op   = FR_A1(frame);
    uint32_t      id   = FR_A2(frame);
    TimerChiesta *c    = (TimerChiesta *)FR_A3(frame);
    Process      *self = proc_get_current();
    Process      *capo = capo_di(self);
    SegTimer     *t, prova;
    TimerChiesta  k;
    uint64_t      val, inter, resta, passo;
    int32_t       r;

    if (capo == NULL) return ERR(ESRCH);
    if (op != TIMER_CANCELLA && op != TIMER_ATTENDI && !syscall_verify_scrivi(c, sizeof(TimerChiesta)))
        return ERR(EFAULT);

    switch (op) {
    case TIMER_CREA:
        k = *c;
        __builtin_memset(&prova, 0, sizeof(prova));
        r = orologio_di(self, k.orologio, &prova);
        if (r < 0) return r;
        if (k.notifica != SIGEV_SIGNAL_ && k.notifica != SIGEV_NONE_ &&
            k.notifica != SIGEV_THREAD_ID_ && k.notifica != SIGEV_ATTESA_) return ERR(EINVAL);
        if ((k.notifica == SIGEV_SIGNAL_ || k.notifica == SIGEV_THREAD_ID_) &&
            (k.sig <= 0 || k.sig >= 32)) return ERR(EINVAL);
        if (k.notifica == SIGEV_THREAD_ID_) {
            Process *q = proc_get_by_pid(k.tid);
            if (q == NULL || q->state == PROC_ZOMBIE || (q->tgid ? q->tgid : q->pid) != capo->pid)
                return ERR(EINVAL);
        }
        r = timer_nuovo(capo, &id);
        if (r < 0) return r;
        interrupts_disable();
        t = &capo->timer[id];
        t->tipo = prova.tipo; t->gruppo = prova.gruppo; t->filo = prova.filo;
        t->notifica = k.notifica;
        t->sig      = k.sig;
        t->tid      = k.tid;
        t->valore   = k.superi ? (uint64_t)id : k.valore;    /* no sigevent: the id, as Linux */
        t->orologio = k.orologio;
        interrupts_enable();
        c->id = (int32_t)id;
        return 0;

    case TIMER_IMPOSTA:
        k = *c;
        interrupts_disable();
        t = timer_di(capo, id);
        if (t == NULL) { interrupts_enable(); return ERR(EINVAL); }
        prova = *t;                 /* its kind: the unit it counts in */
        if (t->tipo == TM_CPU) {
            r = in_tick(k.val_s, k.val_ns, &val);
            if (r == 0) r = in_tick(k.int_s, k.int_ns, &inter);
        } else {
            r = in_us(k.val_s, k.val_ns, &val);
            if (r == 0) r = in_us(k.int_s, k.int_ns, &inter);
        }
        if (r < 0) { interrupts_enable(); return r; }
        timer_resta(t, &resta, &passo);
        timer_disarma(t);
        t->passo = val ? inter : 0;
        t->superi = 0;
        if (val) {
            t->armato = 1;
            if (t->tipo == TM_CPU) { t->resta = val; g_timer_cpu++; }
            else {
                t->scade = tempo_fra(val);
                allarme_nota(t->scade);
            }
        }
        interrupts_enable();
        da_conto(&prova, resta, &c->vec_val_s, &c->vec_val_ns);
        da_conto(&prova, passo, &c->vec_int_s, &c->vec_int_ns);
        return 0;

    case TIMER_LEGGI:
    case TIMER_SUPERI:
        interrupts_disable();
        t = timer_di(capo, id);
        if (t == NULL) { interrupts_enable(); return ERR(EINVAL); }
        timer_resta(t, &resta, &passo);
        r = (int32_t)t->superi_ultimo;
        k.orologio = t->orologio;
        prova = *t;
        interrupts_enable();
        if (op == TIMER_SUPERI) { c->superi = r; return 0; }
        c->orologio = k.orologio;
        da_conto(&prova, resta, &c->val_s, &c->val_ns);
        da_conto(&prova, passo, &c->int_s, &c->int_ns);
        return 0;

    case TIMER_CANCELLA:
        interrupts_disable();
        t = timer_di(capo, id);
        if (t == NULL) { interrupts_enable(); return ERR(EINVAL); }
        timer_disarma(t);
        if (t->attende) sched_unblock_locked(t->attende);
        t->usato = 0;
        interrupts_enable();
        return 0;

    case TIMER_ATTENDI:
        /* SIGEV_ATTESA: until it fires; the count since the last time.
         * Looked up again after every sleep: the table may have grown. */
        for (;;) {
            interrupts_disable();
            t = timer_di(capo, id);
            if (t == NULL || t->notifica != SIGEV_ATTESA_) {
                interrupts_enable();
                return ERR(EINVAL);                     /* deleted meanwhile */
            }
            if (t->scatti) {
                r = (int32_t)t->scatti;
                t->superi_ultimo = t->scatti - 1u;      /* timer_getoverrun */
                t->scatti  = 0;
                t->attende = 0;
                interrupts_enable();
                return r;
            }
            if (self->interrotto || (self->ferma && self->in_punto)) {
                t->attende = 0;
                interrupts_enable();
                return ERR(EINTR);
            }
            t->attende = self->pid;
            self->block_until = 0;
            sched_block(PROC_BLOCKED);                 /* turns interrupts back on */
        }

    default:
        return ERR(EINVAL);
    }
}

/* exec (0.388): the caught signals go back to their default (their handlers
 * were in the old program), the alternate stack and the timers go, as
 * POSIX. The ignored stay ignored; the mask and what is pending stay. */
void segnali_dopo_exec(Process *p)
{
    Process *capo = capo_di(p);
    int      k;

    if (capo == NULL) return;
    for (k = 1; k < 32; k++)
        if ((capo->seg_flag[k] & SEG_TIPO) == SEG_PRESO) {
            capo->seg_flag[k]        = SEG_PREDEFINITO;
            capo->seg_maschera_az[k] = 0;
        }
    capo->seg_ingresso = 0;
    p->seg_pila_base   = 0;
    p->seg_pila_dim    = 0;
    segnali_timer_libera(capo);
}

/* the slot goes (proc_reap), or exec: the table with it */
void segnali_timer_libera(Process *p)
{
    SegTimer *v;
    uint32_t  i;
    uintptr_t fl = read_eflags();

    interrupts_disable();
    v = p->timer;
    for (i = 0; v != NULL && i < p->timer_posti; i++)
        if (v[i].usato) {
            timer_disarma(&v[i]);
            if (v[i].attende) sched_unblock_locked(v[i].attende);
        }
    p->timer = NULL;
    p->timer_posti = 0;
    if (fl & (1u << 9)) interrupts_enable();
    if (v != NULL) kfree(v);
}

/* who a sender may reach: its own program, or one of its user (root: any
 * but init). 0, or the error. */
static int32_t bersaglio(Process *self, uint32_t pid, int sig, Process **out)
{
    Process *p;

    if (self == NULL) return ERR(ESRCH);
    if (sig < 0 || sig >= 32) return ERR(EINVAL);
    p = (pid == 0) ? self : proc_get_by_pid(pid);
    if (p == NULL || p->state == PROC_ZOMBIE || p->state == PROC_UNUSED)
        return ERR(ESRCH);
    if (p != self && p->tgid != self->tgid) {
        if (p->pid <= 1) return ERR(EPERM);             /* init: never */
        /* Linux's rule (0.397): the sender's real or effective id is the
         * target's real or saved one */
        if (self->uid != 0 &&
            self->ruid != p->ruid && self->ruid != p->suid &&
            self->uid  != p->ruid && self->uid  != p->suid) return ERR(EPERM);
    }
    *out = p;
    return 0;
}

/* the old call (a libc before 0.388, raise, pthread_kill): SI_TKILL inside
 * the program, SI_USER from another */
int32_t sys_seg_manda(InterruptFrame *frame)
{
    uint32_t pid  = FR_A1(frame);
    int      sig  = (int)FR_A2(frame);
    Process *self = proc_get_current();
    Process *p;
    SegDato  d;
    int32_t  r;

    if ((int32_t)pid < 0) return manda_tanti(self, (int32_t)pid, sig, SI_USER_);
    r = bersaglio(self, pid, sig, &p);
    if (r < 0) return r;
    if (sig == 0) return 0;
    dato_di(&d, p->tgid == self->tgid ? SI_TKILL_ : SI_USER_, self);
    return manda(self, p, sig, &d);
}

/* kill(-1) and kill(-group), L11: every program there the sender may reach.
 * 0 if one got it, EPERM if there were only others' programs, ESRCH if
 * nobody. (kill(0) is kill(-its group), from the libc: 0 is raise's here.)
 * ! -1 SPARES THE DRIVERS, as Linux spares its kernel threads: they are in
 * ring 3 here, and root's kill(-1) would take the disk away from under
 * everybody's arse. Itself too, as Linux. */
static int32_t manda_tanti(Process *self, int32_t pid, int sig, int32_t codice)
{
    uint32_t i, fatti = 0, negati = 0;

    if (self == NULL) return ERR(ESRCH);
    if (sig < 0 || sig >= 32) return ERR(EINVAL);
    for (i = 0; i < g_proc_posti; i++) {
        Process *p = PROC_POSTO(i), *q;
        SegDato  d;

        if (p->state == PROC_UNUSED || p->state == PROC_ZOMBIE || p->tgid != p->pid) continue;
        if (p->pid <= 1 || p->nel_kernel) continue;
        if (pid == -1 ? (p->is_driver || p->pid == self->tgid) : p->pgid != (uint32_t)-pid) continue;
        if (bersaglio(self, p->pid, sig, &q) < 0) { negati++; continue; }
        fatti++;
        if (sig == 0) continue;
        dato_di(&d, codice, self);
        (void)manda(self, p, sig, &d);
    }
    return fatti ? 0 : negati ? ERR(EPERM) : ERR(ESRCH);
}

/* SYS_SEG_CODA (0.388): kill and sigqueue with their code and value */
int32_t sys_seg_coda(InterruptFrame *frame)
{
    uint32_t      pid  = FR_A1(frame);
    int           sig  = (int)FR_A2(frame);
    const SegCoda *c   = (const SegCoda *)FR_A3(frame);
    Process      *self = proc_get_current();
    Process      *p;
    SegDato       d;
    SegCoda       k;
    int32_t       r;

    if (!syscall_verify_ptr(c, sizeof(SegCoda))) return ERR(EFAULT);
    k = *c;
    if (k.codice != SI_USER_ && k.codice != SI_QUEUE_ && k.codice != SI_TKILL_)
        return ERR(EINVAL);
    if ((int32_t)pid < 0) return manda_tanti(self, (int32_t)pid, sig, k.codice);
    r = bersaglio(self, pid, sig, &p);
    if (r < 0) return r;
    /* as Linux: SI_TKILL is tgkill's, inside the program only */
    if (k.codice == SI_TKILL_ && p->tgid != self->tgid) return ERR(EPERM);
    if (sig == 0) return 0;
    dato_di(&d, k.codice, self);
    d.valore = k.valore;
    return manda(self, p, sig, &d);
}

/* The delivery of sys_seg_manda, once the sender may send: also what the
 * shutdown uses (segnali_arresto). */
static int32_t manda(Process *self, Process *p, int sig, const SegDato *d)
{
    Process *capo;
    uint32_t tipo;

    /* a thread of that program asleep in sigwait for it: the signal is its */
    if (sig != SIGKILL_) {
        Process *q;

        interrupts_disable();
        q = chi_attende(p, sig);
        if (q != NULL) {
            segna(q, sig, d);
            q->seg_attesi = 0;
            if (q->state == PROC_BLOCKED) sched_unblock_locked(q->pid);
            interrupts_enable();
            return 0;
        }
        interrupts_enable();
    }

    capo = capo_di(p);
    tipo = (capo && sig != SIGKILL_) ? (capo->seg_flag[sig] & SEG_TIPO)
                                     : SEG_PREDEFINITO;

    if (tipo == SEG_IGNORA) return 0;
    /* (0.388) default "ignore" but blocked: pending, as Linux (sigwaitinfo
     * of SIGCHLD or SIGWINCH found nothing) */
    if (tipo == SEG_PREDEFINITO && predefinito_ignora(sig) && !(p->seg_bloccati & BIT(sig))) return 0;

    /* Another program that does not catch it: the only way to stop it
     * safely today is the Ctrl+C one. See the head of this file. */
    if (tipo == SEG_PREDEFINITO && p->tgid != self->tgid) {
        /* ...unless that thread blocks it: then it stays pending, for a
         * sigwait to take (POSIX). SIGKILL cannot be blocked. */
        if (p->seg_bloccati & BIT(sig)) {
            interrupts_disable();
            segna(p, sig, d);
            interrupts_enable();
            return 0;
        }
        interrupts_disable();
        proc_interrompi_sig_locked(p->pid, sig);
        interrupts_enable();
        return 0;
    }

    interrupts_disable();
    segna(p, sig, d);
    sveglia_per(p, sig);
    interrupts_enable();
    return 0;
}

/* =============================================================================
 * segnali_arresto — the programs are told before the machine goes off
 *
 * shutdown, reboot and halt call it (sys_reboot) before the filesystems are
 * synced: SIGTERM to every program, then up to `ms` milliseconds for them to
 * end. A program that does not catch SIGTERM ends at once, as it would have
 * anyway; one that does (MariaDB: InnoDB writes its buffers and closes its
 * log) gets the time to finish, and the disks are synced after it.
 *
 * ! NOT TO THE DRIVERS, which the sync itself needs (the disk is a driver in
 * ring 3), not to init (pid 1), not to kernel tasks, and not to the program
 * that asked to shut down, which is waiting in here. Threads are not counted
 * on their own: the signal goes to the program, the leader stands for it.
 *
 * Returns how many are still alive when the time is up; their names are
 * printed, and the shutdown goes on without them.
 * ============================================================================= */
static int arresto_bersaglio(const Process *q, const Process *self)
{
    if (q->state == PROC_UNUSED || q->state == PROC_ZOMBIE) return 0;
    if (q->tgid != q->pid || q->pid <= 1)                    return 0;
    if (q->nel_kernel || q->is_driver)                       return 0;
    return q->tgid != self->tgid;
}

int segnali_arresto(uint32_t ms)
{
    uint32_t       *pid_di;                     /* 0 = not signalled */
    uint32_t        posti = g_proc_posti;       /* slots added later: born after the signal */
    Process        *self = proc_get_current();
    uint32_t        scade = g_ticks + ms / 10 + 1;
    int             i, vivi, mandati = 0;

    if (self == NULL) return 0;
    pid_di = (uint32_t *)kmalloc(posti * sizeof(uint32_t));
    if (pid_di == NULL) return 0;
    for (i = 0; i < (int)posti; i++) {
        Process *q = PROC_POSTO(i);

        pid_di[i] = 0;
        if (!arresto_bersaglio(q, self)) continue;
        pid_di[i] = q->pid;
        mandati++;
        manda(self, q, SIGTERM_, NULL);
    }
    if (mandati == 0) { kfree(pid_di); return 0; }
    kprintf("\n  Chiudo i programmi (%d): ", mandati);
    for (;;) {
        vivi = 0;
        for (i = 0; i < (int)posti; i++) {
            Process *q = PROC_POSTO(i);

            if (pid_di[i] == 0) continue;
            /* gone, or the slot already holds another process */
            if (q->pid != pid_di[i] || q->state == PROC_UNUSED || q->state == PROC_ZOMBIE)
                pid_di[i] = 0;
            else
                vivi++;
        }
        if (vivi == 0 || (int32_t)(g_ticks - scade) >= 0) break;
        sched_sleep(100);
    }
    if (vivi == 0) { kprintf("fatto.\n"); kfree(pid_di); return 0; }

    /* ! FIRST IT ASKS, THEN IT IMPOSES: a program that ignores SIGTERM would
     * keep its files open, and its volume could not be unmounted. Three
     * seconds: SIGKILL is not a request. */
    kprintf("%d non si sono chiusi in %u s, li chiudo a forza:", vivi, ms / 1000);
    for (i = 0; i < (int)posti; i++)
        if (pid_di[i]) { kprintf(" %s", (*PROC_POSTO(i)).name); manda(self, PROC_POSTO(i), SIGKILL_, NULL); }
    kprintf("\n");
    scade = g_ticks + 300;
    for (;;) {
        vivi = 0;
        for (i = 0; i < (int)posti; i++) {
            Process *q = PROC_POSTO(i);

            if (pid_di[i] == 0) continue;
            if (q->pid != pid_di[i] || q->state == PROC_UNUSED || q->state == PROC_ZOMBIE)
                pid_di[i] = 0;
            else
                vivi++;
        }
        if (vivi == 0 || (int32_t)(g_ticks - scade) >= 0) break;
        sched_sleep(100);
    }
    if (vivi == 0) { kfree(pid_di); return 0; }
    kprintf("%d ancora vivi:", vivi);
    for (i = 0; i < (int)posti; i++)
        if (pid_di[i]) kprintf(" %s", (*PROC_POSTO(i)).name);
    kprintf("\n");
    kfree(pid_di);
    return vivi;
}

/* =============================================================================
 * sigwait — SYS_SEG_ATTENDI
 *
 * The signal is taken from this thread's pending set or from the leader's
 * (kill(pid) lands there), never delivered: that is the point of sigwait.
 * The check and the going to sleep are under one cli, so a signal sent in
 * between finds seg_attesi already set (sys_seg_manda) or is already pending.
 * ============================================================================= */
/* the signal, or the error; *d what it carried */
static int32_t attendi(const uint32_t *insieme, uint32_t ms, SegDato *d)
{
    Process        *self    = proc_get_current();
    Process        *capo;
    uint32_t        voluti, pronti;
    uint64_t        scade;
    int             sig;

    if (self == NULL) return ERR(ESRCH);
    if (!syscall_verify_ptr(insieme, sizeof(uint32_t))) return ERR(EFAULT);
    voluti = *insieme & ~NON_BLOCCABILI & ~1u;
    if (voluti == 0) return ERR(EINVAL);
    scade = (ms == 0xFFFFFFFFu) ? 0 : tempo_fra((uint64_t)ms * 1000u);

    for (;;) {
        interrupts_disable();
        capo   = capo_di(self);
        pronti = self->seg_pendenti & voluti;
        if (pronti == 0 && capo != NULL && capo != self)
            pronti = capo->seg_pendenti & voluti;
        if (pronti != 0) {
            for (sig = 1; sig < 32 && !(pronti & BIT(sig)); sig++) ;
            if (self->seg_pendenti & BIT(sig)) {
                dato_preso(self, sig, d);
                self->seg_pendenti &= ~BIT(sig);
            } else {
                dato_preso(capo, sig, d);
                capo->seg_pendenti &= ~BIT(sig);
            }
            self->seg_attesi = 0;
            interrupts_enable();
            return sig;
        }
        if (self->interrotto || (self->ferma && self->in_punto)) {   /* (0.349) a cancel */
            self->seg_attesi = 0;
            interrupts_enable();
            return ERR(EINTR);
        }
        if (ms == 0 || (scade != 0 && tempo_us() >= scade)) {
            self->seg_attesi = 0;
            interrupts_enable();
            return ERR(EAGAIN);
        }
        self->seg_attesi  = voluti;
        self->block_until = 0;
        self->scade_us    = scade;
        sched_block(PROC_BLOCKED);          /* turns interrupts back on */
        self->seg_attesi  = 0;
    }
}

int32_t sys_seg_attendi(InterruptFrame *frame)
{
    int32_t *preso = (int32_t *)FR_A3(frame);
    SegDato  d;
    int32_t  r;

    if (preso != NULL && !syscall_verify_scrivi(preso, sizeof(int32_t))) return ERR(EFAULT);
    r = attendi((const uint32_t *)FR_A1(frame), FR_A2(frame), &d);
    if (r < 0) return r;
    if (preso != NULL) *preso = r;
    return 0;
}

/* SYS_SEG_ATTENDI_INFO (0.388): sigwaitinfo, sigtimedwait with the siginfo */
int32_t sys_seg_attendi_info(InterruptFrame *frame)
{
    SegInfo *info = (SegInfo *)FR_A3(frame);
    SegInfo  k;
    SegDato  d;
    int32_t  r;

    if (info != NULL && !syscall_verify_scrivi(info, sizeof(SegInfo))) return ERR(EFAULT);
    r = attendi((const uint32_t *)FR_A1(frame), FR_A2(frame), &d);
    if (r < 0 || info == NULL) return r;
    __builtin_memset(&k, 0, sizeof(k));
    k.signo = r;
    info_scrivi(&k, &d);
    *info = k;
    return r;
}

/* =============================================================================
 * sigsuspend — SYS_SEG_SOSPENDI
 *
 * Sleeps with the given mask until a signal it lets through is pending, then
 * returns -EINTR; on the way out segnali_consegna runs the handler with the
 * old mask in its context (seg_salvata), or puts the old mask back itself.
 * ============================================================================= */
int32_t sys_seg_sospendi(InterruptFrame *frame)
{
    const uint32_t *m    = (const uint32_t *)FR_A1(frame);
    Process        *self = proc_get_current();
    uint32_t        nuova;

    if (self == NULL) return ERR(ESRCH);
    if (!syscall_verify_ptr(m, sizeof(uint32_t))) return ERR(EFAULT);
    nuova = *m & ~NON_BLOCCABILI;

    interrupts_disable();
    self->seg_salvata = self->seg_bloccati;
    self->seg_bloccati = nuova;
    self->seg_sospeso = 1;
    /* (0.349) and pthread_cancel: sigsuspend and pause are cancellation points */
    while ((self->seg_pendenti & ~self->seg_bloccati) == 0 && !self->interrotto &&
           !(self->ferma && self->in_punto)) {
        self->block_until = 0;
        sched_block(PROC_BLOCKED);
        interrupts_disable();
    }
    /* ! NO SIGNAL CAME, SO NOBODY PUTS THE MASK BACK (the delivery does it):
     * left out by a cancel, it would be the suspend's mask for good */
    if ((self->seg_pendenti & ~self->seg_bloccati) == 0) {
        self->seg_bloccati = self->seg_salvata;
        self->seg_sospeso  = 0;
    }
    interrupts_enable();
    return ERR(EINTR);
}

/* =============================================================================
 * The mask of one wait (0.373, ppoll): set as sigsuspend sets it, so a
 * signal it lets through either is pending already (metti says so: no
 * sleeping then) or wakes the wait; the delivery puts the old mask back
 * after the handler (seg_salvata). togli puts it back when no signal came.
 * ============================================================================= */
int segnali_maschera_metti(Process *self, uint32_t maschera)
{
    int pendente;

    interrupts_disable();
    self->seg_salvata  = self->seg_bloccati;
    self->seg_bloccati = maschera & ~NON_BLOCCABILI;
    self->seg_sospeso  = 1;
    pendente = (self->seg_pendenti & ~self->seg_bloccati) != 0;
    interrupts_enable();
    return pendente;
}

void segnali_maschera_togli(Process *self)
{
    interrupts_disable();
    if (self->seg_sospeso && (self->seg_pendenti & ~self->seg_bloccati) == 0) {
        self->seg_bloccati = self->seg_salvata;
        self->seg_sospeso  = 0;
    }
    interrupts_enable();
}

/* =============================================================================
 * segnali_figlio_finito — SIGCHLD to the parent of a process that ended
 * (0.313, voce 33)
 *
 * Called by proc_esci with interrupts OFF (so not manda(), which turns them
 * on): only the pending bit and the wake-ups manda would do. Ignored by
 * default (predefinito_ignora), so nobody who never asked for it notices;
 * a server that forks its workers installs a handler and collects them
 * there with waitpid(WNOHANG). A thread asleep in sigwait for it gets it
 * first, as in manda.
 * ============================================================================= */
void segnali_figlio_finito(uint32_t ppid)
{
    Process *p = proc_get_by_pid(ppid), *capo, *q;
    Process *io = proc_get_current(), *suo = capo_di(io);
    uint32_t tipo;
    SegDato  d;

    if (p == NULL || p->state == PROC_ZOMBIE || p->state == PROC_UNUSED) return;
    /* (0.388) the child and its exit code, as waitid says: CLD_EXITED */
    dato_di(&d, CLD_EXITED_, io);
    if (suo != NULL) d.valore = (uint32_t)suo->exit_code;
    /* (D44) a death by signal says so: CLD_KILLED and the signal, as Linux */
    if (suo != NULL && suo->stato_unix != 0 && (suo->stato_unix & 0x7F) != 0) {
        dato_di(&d, CLD_KILLED_, io);
        d.valore = (uint32_t)(suo->stato_unix & 0x7F);
    }
    q = chi_attende(p, SIGCHLD_);
    if (q != NULL) {
        segna(q, SIGCHLD_, &d);
        q->seg_attesi = 0;
        if (q->state == PROC_BLOCKED) sched_unblock_locked(q->pid);
        return;
    }
    capo = capo_di(p);
    tipo = capo ? (capo->seg_flag[SIGCHLD_] & SEG_TIPO) : SEG_PREDEFINITO;
    if (tipo == SEG_IGNORA) return;
    /* the default is to ignore it, unless blocked: then pending (0.388) */
    if (tipo == SEG_PREDEFINITO && !(p->seg_bloccati & BIT(SIGCHLD_))) return;
    segna(p, SIGCHLD_, &d);
    if (p->seg_sospeso && !(p->seg_bloccati & BIT(SIGCHLD_)) && p->state == PROC_BLOCKED)
        sched_unblock_locked(p->pid);
}
