/* =============================================================================
 * kernel/fs/procfs.c — /proc
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ! NOT A FOLDER ON THE DISK. Nothing is stored: a file is written the moment
 * it is read, from the kernel's own tables, in the format of Linux, because
 * the programs that read these files are ported and parse that text.
 *
 * What exists is what was found to be asked for (voce 45, the strings of the
 * 64-bit binaries): Firefox self/exe, status, fd/N; MariaDB self/limits,
 * self/cwd; gcc self/exe; plus what a person or a monitor wants: a CPU counter
 * for each thread in task/<tid>/stat, meminfo, cpuinfo, stat, uptime, mounts.
 *
 *     /proc/{meminfo,cpuinfo,stat,uptime,mounts,version,loadavg}
 *     /proc/self -> the caller's own group, /proc/<pid>/
 *     /proc/<pid>/{stat,status,cmdline,exe,cwd,limits,fd/N,task/<tid>/{stat,status}}
 *
 * ! NO BUFFER AND NO LIMIT ON A FILE. The text is generated from its beginning
 * at each read and only the bytes of the window asked for are copied: a file
 * as long as the process table needs no memory, and a read in small pieces
 * costs a few passes. As on Linux, a file that changes between two reads may
 * show the seam.
 *
 * ! exe, cwd AND fd/N ARE NOT LINKS: EX-OS has no symlinks. They are small
 * files holding the target, and readlink() in the libc reads them.
 *
 * ! THE DATA OF A PROCESS IS ITS USER'S: 0400 and 0500 under /proc/<pid>, 0444
 * for what is about the machine. The environment is deliberately not here.
 *
 * The tables are read without a lock, as sys_procinfo does: PROC_POSTO is valid
 * for every slot (sched.h), and one number may be a moment old.
 * ============================================================================= */
#include "fpu.h"
#include "kernel.h"
#include "vfs.h"
#include "procfs.h"
#include "sched.h"
#include "tempofine.h"   /* smp_fine_scatti */
#include "discoirq.h"
#include "gruppi.h"
#include "sessioni.h"
#include "syscall.h"
#include "pmm.h"
#include "swap.h"
#include "smp.h"
#include "tsc.h"
#include "version.h"
#include "ext2.h"
#include "blk.h"
#include "isr.h"
#include "zone.h"
#include "paging.h"
#include "kmalloc.h"

/* In vfs.c: a mount slot, with the lock the caller has */
const VfsMount *vfs_mount_nl_di(int i);

/* --- the window ---------------------------------------------------------- */
typedef struct {
    uint8_t  *buf;
    uint32_t  size;         /* room in buf */
    uint32_t  salta;        /* bytes still to skip */
    uint32_t  scritti;
} Usc;

static void metti(Usc *u, char c)
{
    if (u->salta) { u->salta--; return; }
    if (u->scritti < u->size) u->buf[u->scritti++] = (uint8_t)c;
}

static void testo(Usc *u, const char *s) { while (*s) metti(u, *s++); }

/* ! BY HAND: a 32-bit kernel has no __udivdi3 */
static uint64_t dividi(uint64_t v, uint32_t d, uint32_t *resto)
{
    uint64_t q = 0, r = 0;
    int      k;

    for (k = 63; k >= 0; k--) {
        r = (r << 1) | ((v >> k) & 1u);
        if (r >= d) { r -= d; q |= (uint64_t)1 << k; }
    }
    if (resto) *resto = (uint32_t)r;
    return q;
}

static void num(Usc *u, uint64_t v)
{
    char     b[24];
    int      n = 0;
    uint32_t r;

    do { v = dividi(v, 10u, &r); b[n++] = (char)('0' + (int)r); } while (v);
    while (n > 0) metti(u, b[--n]);
}

/* A label, its number, what follows: most lines of /proc are this */
static void voce(Usc *u, const char *a, uint64_t v, const char *b)
{
    testo(u, a); num(u, v); testo(u, b);
}

/* --- the path ------------------------------------------------------------ */
enum {
    Q_RADICE, Q_MEMINFO, Q_CPUINFO, Q_STAT, Q_UPTIME, Q_MOUNTS, Q_VERSION, Q_DISCO,
    Q_INTERRUPTS, Q_PILE, Q_LOADAVG, Q_UEFI,
    Q_PID, Q_P_STAT, Q_P_STATUS, Q_P_CMDLINE, Q_P_EXE, Q_P_CWD, Q_P_LIMITS, Q_P_MAPS,
    Q_P_FD, Q_P_FD_N, Q_P_TASK, Q_T, Q_T_STAT, Q_T_STATUS, Q_T_SYSCALL, Q_T_WCHAN
};

typedef struct {
    int       cosa;
    Process  *p;        /* the group's leader */
    Process  *t;        /* the thread, for Q_T* */
    uint32_t  fd;
} Dove;

static const struct { const char *nome; int cosa; } g_cima[] = {
    { "meminfo", Q_MEMINFO }, { "cpuinfo", Q_CPUINFO }, { "stat", Q_STAT },
    { "uptime", Q_UPTIME }, { "mounts", Q_MOUNTS }, { "version", Q_VERSION },
    { "disco", Q_DISCO },
    { "interrupts", Q_INTERRUPTS },
    { "pile", Q_PILE },
    { "loadavg", Q_LOADAVG },
    { "uefi", Q_UEFI },      /* there only on a machine UEFI started: g_cima_n() */
};
/* "uefi" is the last, and only there if UEFI started us: programs test for the file */
#define N_CIMA  (sizeof(g_cima) / sizeof(g_cima[0]) - (g_uefi ? 0 : 1))

static const struct { const char *nome; int cosa; } g_pid[] = {
    { "stat", Q_P_STAT }, { "status", Q_P_STATUS }, { "cmdline", Q_P_CMDLINE },
    { "exe", Q_P_EXE }, { "cwd", Q_P_CWD }, { "limits", Q_P_LIMITS }, { "maps", Q_P_MAPS },
    { "fd", Q_P_FD }, { "task", Q_P_TASK },
};
#define N_PID   (sizeof(g_pid) / sizeof(g_pid[0]))

/* One component of the path: its length, 0 at the end */
static uint32_t pezzo(const char **p)
{
    uint32_t l = 0;

    while (**p == '/') (*p)++;
    while ((*p)[l] && (*p)[l] != '/') l++;
    return l;
}

static int uguale(const char *a, uint32_t l, const char *b)
{
    uint32_t k;

    for (k = 0; k < l; k++) if (b[k] == '\0' || a[k] != b[k]) return 0;
    return b[l] == '\0';
}

static int numero(const char *a, uint32_t l, uint32_t *v)
{
    uint32_t k, n = 0;

    if (l == 0 || l > 9) return 0;
    for (k = 0; k < l; k++) {
        if (a[k] < '0' || a[k] > '9') return 0;
        n = n * 10u + (uint32_t)(a[k] - '0');
    }
    *v = n;
    return 1;
}

static Process *vivo(uint32_t pid)
{
    Process *p = pid ? proc_get_by_pid(pid) : 0;

    return (p && p->state != PROC_UNUSED) ? p : 0;
}

static int fd_aperto(const Process *p, uint32_t fd)
{
    if (!p->fdt || (int)fd >= FD_N(p)) return 0;
    return FDV(p, fd).type != FD_UNUSED;
}

static int capisci(const char *s, Dove *d)
{
    uint32_t l, v, k;

    d->p = 0; d->t = 0; d->fd = 0;
    l = pezzo(&s);
    if (l == 0) { d->cosa = Q_RADICE; return 0; }

    for (k = 0; k < N_CIMA; k++)
        if (uguale(s, l, g_cima[k].nome)) {
            s += l;
            if (pezzo(&s)) return ERR(ENOTDIR);
            d->cosa = g_cima[k].cosa;
            return 0;
        }

    if (uguale(s, l, "self")) {
        Process *c = proc_get_current();

        d->p = c ? vivo(c->tgid) : 0;
    } else if (numero(s, l, &v)) {
        d->p = vivo(v);
        if (d->p && d->p->tgid != d->p->pid) d->p = 0;  /* a thread is under task/ */
    }
    if (!d->p) return ERR(ENOENT);
    s += l;

    l = pezzo(&s);
    if (l == 0) { d->cosa = Q_PID; return 0; }
    for (k = 0; k < N_PID; k++) if (uguale(s, l, g_pid[k].nome)) break;
    if (k == N_PID) return ERR(ENOENT);
    d->cosa = g_pid[k].cosa;
    s += l;
    l = pezzo(&s);
    if (d->cosa == Q_P_FD && l) {
        if (!numero(s, l, &d->fd) || !fd_aperto(d->p, d->fd)) return ERR(ENOENT);
        d->cosa = Q_P_FD_N;
        s += l;
        return pezzo(&s) ? ERR(ENOTDIR) : 0;
    }
    if (d->cosa == Q_P_TASK && l) {
        if (!numero(s, l, &v)) return ERR(ENOENT);
        d->t = vivo(v);
        if (!d->t || d->t->tgid != d->p->pid) return ERR(ENOENT);
        s += l;
        l = pezzo(&s);
        d->cosa = Q_T;
        if (l == 0) return 0;
        if (uguale(s, l, "stat"))        d->cosa = Q_T_STAT;
        else if (uguale(s, l, "status")) d->cosa = Q_T_STATUS;
        else if (uguale(s, l, "syscall")) d->cosa = Q_T_SYSCALL;
        else if (uguale(s, l, "wchan"))   d->cosa = Q_T_WCHAN;
        else return ERR(ENOENT);
        s += l;
        return pezzo(&s) ? ERR(ENOTDIR) : 0;
    }
    return l ? ERR(ENOTDIR) : 0;
}

/* --- the machine --------------------------------------------------------- */
static void memoria(uint64_t *tot_kb, uint64_t *lib_kb)
{
    uint64_t tot = pmm_get_total_pages(), lib = pmm_get_free_pages();

#if defined(__x86_64__)
    tot += pmm_alta_totali();
    lib += pmm_alta_libere();
#endif
    *tot_kb = tot * (PAGE_SIZE / 1024u);
    *lib_kb = lib * (PAGE_SIZE / 1024u);
}

static void f_meminfo(Usc *u)
{
    uint64_t tot, lib;
    uint32_t st = 0, su = 0;

    memoria(&tot, &lib);
    if (swap_attivo()) swap_conta(&st, &su);
    voce(u, "MemTotal:       ", tot, " kB\n");
    voce(u, "MemFree:        ", lib, " kB\n");
    voce(u, "MemAvailable:   ", lib, " kB\n");
    voce(u, "Buffers:        ", 0, " kB\n");
    voce(u, "Cached:         ", 0, " kB\n");
    voce(u, "SwapTotal:      ", (uint64_t)st * (PAGE_SIZE / 1024u), " kB\n");
    voce(u, "SwapFree:       ", (uint64_t)(st - su) * (PAGE_SIZE / 1024u), " kB\n");
}

/* The processors running programs: the boot one and those at work (0.319;
 * up to 0.318 the ones that answered, parked or not, and 1 at 64 bit). */
static uint32_t n_cpu(void)
{
    const SmpInfo *si = smp_info();
    uint32_t       i, n = 0;

    for (i = 0; i < si->n; i++)
        if (si->cpu[i].stato == SMP_CPU_AVVIO || si->cpu[i].stato == SMP_CPU_LAVORA) n++;
    return n ? n : 1u;
}

static void f_cpuinfo(Usc *u)
{
    uint32_t a, b, c, d, i, k, regs[12], edx1 = 0, ecx1 = 0, fam = 0, mod = 0;
    char     ven[13], marca[49];
    static const struct { const char *n; int bit; } fd[] = {
        { "fpu", 0 }, { "tsc", 4 }, { "msr", 5 }, { "pae", 6 }, { "cmov", 15 },
        { "mmx", 23 }, { "fxsr", 24 }, { "sse", 25 }, { "sse2", 26 }, { "ht", 28 },
    };
    static const struct { const char *n; int bit; } fc[] = {
        { "pni", 0 }, { "ssse3", 9 }, { "sse4_1", 19 }, { "sse4_2", 20 },
        { "popcnt", 23 }, { "aes", 25 }, { "xsave", 26 }, { "avx", 28 },
    };

    ven[0] = 0; marca[0] = 0;
    if (cpuid_disponibile()) {
        cpuid(0, &a, &b, &c, &d);
        ((uint32_t *)ven)[0] = b; ((uint32_t *)ven)[1] = d; ((uint32_t *)ven)[2] = c;
        ven[12] = 0;
        edx1 = cpuid_edx1();
        ecx1 = cpuid_ecx1();
        cpuid(1, &a, &b, &c, &d);
        fam = (a >> 8) & 15u;
        mod = (a >> 4) & 15u;
        cpuid(0x80000000u, &a, &b, &c, &d);
        if (a >= 0x80000004u) {
            for (k = 0; k < 3; k++)
                cpuid(0x80000002u + k, &regs[k * 4], &regs[k * 4 + 1],
                      &regs[k * 4 + 2], &regs[k * 4 + 3]);
            for (k = 0; k < 48; k++) marca[k] = ((char *)regs)[k];
            marca[48] = 0;
        }
    }
    for (i = 0; i < n_cpu(); i++) {
        voce(u, "processor\t: ", i, "\n");
        testo(u, "vendor_id\t: "); testo(u, ven); metti(u, '\n');
        voce(u, "cpu family\t: ", fam, "\n");
        voce(u, "model\t\t: ", mod, "\n");
        testo(u, "model name\t: "); testo(u, marca); metti(u, '\n');
        voce(u, "cpu MHz\t\t: ", tsc_c_e() ? tsc_hz() / 1000000u : 0, ".000\n");
        testo(u, "flags\t\t:");
        for (k = 0; k < sizeof(fd) / sizeof(fd[0]); k++)
            if (edx1 >> fd[k].bit & 1u) { metti(u, ' '); testo(u, fd[k].n); }
        for (k = 0; k < sizeof(fc) / sizeof(fc[0]); k++)
            if (ecx1 >> fc[k].bit & 1u) { metti(u, ' '); testo(u, fc[k].n); }
        if (cpu_capacita()->smep) testo(u, " smep");
        if (cpu_capacita()->smap) testo(u, " smap");
        if (cpu_capacita()->umip) testo(u, " umip");
        testo(u, "\n\n");
    }
}

/* The idle tasks' ticks are the CPU nobody wanted */
static uint64_t ozio(void)
{
    uint64_t t = 0;
    uint32_t i;

    for (i = 0; i < g_proc_posti; i++) {
        const Process *p = PROC_POSTO(i);

        if (p->state != PROC_UNUSED && p->priority == PRIO_IDLE) t += p->ticks_total;
    }
    return t;
}

/* The idle time of processor k: its idle task (the one pinned there; for 0
 * the boot one and the other idle-priority kernel tasks). 0.319: up to 0.318
 * /proc/stat split the total evenly, so a processor at 100% next to an idle
 * one read 50% both. */
static uint64_t ozio_di(uint32_t k)
{
    uint64_t t = 0;
    uint32_t i;

    for (i = 0; i < g_proc_posti; i++) {
        const Process *p = PROC_POSTO(i);

        if (p->state == PROC_UNUSED || p->priority != PRIO_IDLE) continue;
        if ((p->cpu_fissa ? (uint32_t)(p->cpu_fissa - 1) : 0u) == k) t += p->ticks_total;
    }
    return t;
}

static void f_stat(Usc *u)
{
    uint64_t tot = (uint64_t)g_ticks * n_cpu(), id = ozio(), n = 0, usati;
    uint32_t i;

    usati = tot > id ? tot - id : 0;
    voce(u, "cpu  ", usati, " 0 0 ");
    voce(u, "", id, " 0 0 0 0 0 0\n");
    for (i = 0; i < n_cpu(); i++) {
        uint64_t idk = ozio_di(i), uk = (uint64_t)g_ticks > idk ? (uint64_t)g_ticks - idk : 0;

        voce(u, "cpu", i, " ");
        voce(u, "", uk, " 0 0 ");
        voce(u, "", idk, " 0 0 0 0 0 0\n");
    }
    for (i = 0; i < g_proc_posti; i++) if (PROC_POSTO(i)->state != PROC_UNUSED) n++;
    voce(u, "procs_running ", n, "\n");
}

/* /proc/disco, one line per disk that has done something (0.303): the name
 * and the fields of BlkConti in order. Read by `disk -stat`. */
/* How many times each line reached its driver: a key that moves line 1
 * reached the kernel, one that does not never left the keyboard. */
static void f_interrupts(Usc *u)
{
    uint32_t i;

    for (i = 0; i < 16u; i++) {
        uint32_t n = irq_notifiche_di((uint8_t)i) + disco_irq_conto((uint8_t)i);
        uint32_t c = irq_cadute_di((uint8_t)i);

        if (n == 0 && c == 0) continue;
        voce(u, "", i, ": ");
        if (c == 0) voce(u, "", n, "\n");
        else { voce(u, "", n, " cadute "); voce(u, "", c, "\n"); }   /* 0.341 */
    }
    if (smp_fine_scatti() != 0) voce(u, "fine: ", smp_fine_scatti(), "\n");   /* 0.409 */
}

/* /proc/pile (0.314): the kernel stacks, measured (sched.h). First line the
 * deepest of the processes that ended, then one line per live stack:
 *   massimo <bytes> <pid> <name>
 *   <pid> <bytes> <name>
 * and the size of every stack at the end. */
static void f_pile(Usc *u)
{
    const char *nome;
    uint32_t    pid, m = proc_pila_massimo(&pid, &nome), k;

    voce(u, "massimo ", m, " ");
    voce(u, "", pid, " ");
    testo(u, nome[0] ? nome : "-");
    metti(u, '\n');
    for (k = 0; k < g_proc_posti; k++) {
        Process *p = PROC_POSTO(k);

        if (p->state == PROC_UNUSED || p->kernel_stack_base == 0) continue;
        voce(u, "", p->pid, " ");
        voce(u, "", proc_pila_usata(p), " ");
        testo(u, p->name);
        metti(u, '\n');
    }
    voce(u, "dimensione ", KERNEL_STACK_SIZE, "\n");
}

static void f_disco(Usc *u)
{
    int      d;
    BlkConti c;

    for (d = 0; blk_conti(d, &c) == 0; d++) {
        if (c.letture == 0 && c.scritture == 0 && c.flush == 0) continue;
        voce(u, "hd", (uint64_t)d, " ");
        voce(u, "", c.letture, " ");     voce(u, "", c.sett_letti, " ");
        voce(u, "", c.ms_letture, " ");  voce(u, "", c.max_lettura, " ");
        voce(u, "", c.scritture, " ");   voce(u, "", c.sett_scritti, " ");
        voce(u, "", c.ms_scritture, " "); voce(u, "", c.max_scrittura, " ");
        voce(u, "", c.flush, " ");       voce(u, "", c.ms_flush, " ");
        voce(u, "", c.max_flush, " ");   voce(u, "", c.sett_cache, " ");
        voce(u, "", c.sett_finestra, " "); voce(u, "", c.ms_attesa, " ");
        voce(u, "", c.max_attesa, "\n");
    }
}

static void f_uptime(Usc *u)
{
    uint32_t r;
    uint64_t q, id = dividi(ozio(), n_cpu(), 0);

    q = dividi(g_ticks, 100u, &r);
    voce(u, "", q, "."); voce(u, r < 10u ? "0" : "", r, " ");
    q = dividi(id, 100u, &r);
    voce(u, "", q, "."); voce(u, r < 10u ? "0" : "", r, "\n");
}

/* "0.52 0.58 0.59 2/123 4567": Linux's format (0.388) */
static void f_loadavg(Usc *u)
{
    uint32_t c[3], pronti, tutti, ultimo, k;

    sched_carico(c, &pronti, &tutti, &ultimo);
    for (k = 0; k < 3; k++) {
        uint32_t cent = ((c[k] & 2047u) * 100u + 1024u) >> 11, intero = c[k] >> 11;

        if (cent >= 100u) { intero++; cent -= 100u; }
        voce(u, "", intero, "."); voce(u, cent < 10u ? "0" : "", cent, " ");
    }
    voce(u, "", pronti, "/"); voce(u, "", tutti, " "); voce(u, "", ultimo, "\n");
}

static void f_mounts(Usc *u)
{
    int i;

    for (i = 0; i < vfs_posti(); i++) {
        const VfsMount *m = vfs_mount_nl_di(i);

        if (!m || !m->usato) continue;
        testo(u, m->dev[0] ? m->dev : "none"); metti(u, ' ');
        testo(u, m->punto); metti(u, ' ');
        if (m->tipo == VFS_FS_EXT2) {
            testo(u, "ext");
            metti(u, (char)('0' + ext2_generazione(m->mnt)));
        } else {
            testo(u, m->tipo == VFS_FS_ISO ? "iso9660" :
                     m->tipo == VFS_FS_PROC ? "proc" : "vfat");
        }
        testo(u, m->sola_lettura ? " ro 0 0\n" : " rw 0 0\n");
    }
}

/* --- a process ----------------------------------------------------------- */
static char stato_lettera(const Process *p)
{
    switch (p->state) {
    case PROC_RUNNING:
    case PROC_READY:    return 'R';
    case PROC_ZOMBIE:   return 'Z';
    case PROC_SLEEPING:
    case PROC_BLOCKED:  return 'S';
    default:            return 'X';
    }
}

/* The name without the folders, as Linux's comm */
static const char *breve(const char *n)
{
    const char *b = n;

    for (; *n; n++) if (*n == '/') b = n + 1;
    return b;
}

static uint32_t n_fili(uint32_t tgid)
{
    uint32_t i, n = 0;

    for (i = 0; i < g_proc_posti; i++) {
        const Process *p = PROC_POSTO(i);

        if (p->state != PROC_UNUSED && p->tgid == tgid) n++;
    }
    return n;
}

/* The group's CPU is the sum of its threads; a thread's is its own */
static uint64_t tempo(const Process *p, int gruppo)
{
    uint64_t t = 0;
    uint32_t i;

    if (!gruppo) return p->ticks_total;
    t = p->ticks_fili_finiti;           /* the threads that ended (0.388) */
    for (i = 0; i < g_proc_posti; i++) {
        const Process *q = PROC_POSTO(i);

        if (q->state == PROC_UNUSED || q->tgid != p->pid) continue;
        if (q->pid != p->pid && q->state == PROC_ZOMBIE) continue;    /* in t already */
        t += q->ticks_total;
    }
    return t;
}

/* (D47) tty_nr as Linux encodes it: pts/N when fd 0 is a pty's slave end
 * (major 136), else tty1 for console 0, tty2 for console 1... (major 4,
 * Linux's first VT is tty1): every process here has a console. getutxent
 * names a session's line from it. */
static uint32_t tty_di(const Process *p)
{
    uint32_t tty = tty_di_controllo(p);         /* L11: 0 for a daemon */

    if (TTY_E_PTY(tty)) {
        uint32_t n = tty - 0x10000u;

        return (n & 0xFFu) | (136u << 8) | ((n & ~0xFFu) << 12);
    }
    return tty ? (4u << 8) | (tty & 0xFFu) : 0u;
}

/* The 52 fields of proc(5). ! THE ORDER IS THE FORMAT: what EX-OS does not keep
 * is a 0 in its place, never a shorter line. There is no user/system split:
 * all the ticks are in utime. */
static void f_p_stat(Usc *u, const Process *p, int gruppo)
{
    int k;

    voce(u, "", p->pid, " (");
    testo(u, breve(p->name));
    testo(u, ") ");
    metti(u, stato_lettera(p));
    voce(u, " ", p->ppid, " ");
    voce(u, "", gruppo_di(p), " ");                 /* the real ones since L11 */
    voce(u, "", sessione_di(p), " ");
    voce(u, "", tty_di(p), " ");                    /* tty_nr (D47) */
    if (tty_di_controllo(p)) voce(u, "", tty_primo_piano(tty_di_controllo(p)), "");
    else                     testo(u, "-1");        /* tpgid */
    testo(u, " 0 0 0 0 0 ");                        /* flags .. cmajflt */
    voce(u, "", tempo(p, gruppo), " 0 0 0 ");       /* utime stime cutime cstime */
    {   /* priority nice (0.377): 20 + nice as Linux, nice -20 .. 19 */
        int n = p->priority == PRIO_IDLE ? 19 : p->priority == PRIO_LOW ? 10 :
                p->priority == PRIO_HIGH ? -10 : p->priority == PRIO_RT ? -20 : 0;

        voce(u, "", (uint64_t)(20 + n), " ");
        if (n < 0) { metti(u, '-'); n = -n; }
        voce(u, "", (uint64_t)n, " ");
    }
    voce(u, "", n_fili(p->tgid), " 0 ");            /* num_threads itrealvalue */
    {   /* starttime vsize rss (0.385: the pages in RAM, voce 143) */
        uint32_t ram = 0;
        PDE *pd = (p->state != PROC_ZOMBIE && p->state != PROC_UNUSED) ? spazio_tieni_di(p) : 0;

        if (pd) { paging_conta_utente(pd, &ram, 0); spazio_lascia(pd); }
        voce(u, "", p->created_tick, " 0 ");
        voce(u, "", ram, "");
    }
    {   /* rsslim, then startcode endcode startstack (0.388, D29: HotSpot
         * looks for the main thread's stack from startstack, where argc is) */
        Process *c = proc_spazio_capo((Process *)p);
        uint32_t cod_da = 0, cod_a = 0, pila = 0;

        if (!c) c = (Process *)p;
        if (c->n_vma) { cod_da = c->vma[0].vstart; cod_a = c->vma[0].vend; }
        if (c->user_stack_top) pila = c->user_stack_top - 4u * (uint32_t)sizeof(uintptr_t);
        voce(u, " ", 0, "");
        voce(u, " ", cod_da, "");
        voce(u, " ", cod_a, "");
        voce(u, " ", pila, "");
    }
    for (k = 29; k <= 38; k++) testo(u, " 0");
    voce(u, " ", p->cpu, "");                       /* processor (0.319) */
    for (k = 40; k <= 52; k++) testo(u, " 0");
    metti(u, '\n');
}

static void f_p_status(Usc *u, const Process *p)
{
    testo(u, "Name:\t"); testo(u, breve(p->name)); metti(u, '\n');
    testo(u, "State:\t"); metti(u, stato_lettera(p)); metti(u, '\n');
    voce(u, "Tgid:\t", p->tgid, "\n");
    voce(u, "Pid:\t", p->pid, "\n");
    voce(u, "PPid:\t", p->ppid, "\n");
    /* real, effective, saved, filesystem (= effective), as Linux (0.397) */
    voce(u, "Uid:\t", p->ruid, "\t"); voce(u, "", p->uid, "\t");
    voce(u, "", p->suid, "\t"); voce(u, "", p->uid, "\n");
    voce(u, "Gid:\t", p->rgid, "\t"); voce(u, "", p->gid, "\t");
    voce(u, "", p->sgid, "\t"); voce(u, "", p->gid, "\n");
    voce(u, "FDSize:\t", p->fdt ? (uint32_t)FD_N(p) : 0u, "\n");
    {   /* 0.404 */
        uint32_t i, g;

        testo(u, "Groups:\t");
        for (i = 0; gruppi_n(p, i, &g); i++) voce(u, "", g, " ");
        metti(u, '\n');
    }
    voce(u, "Threads:\t", n_fili(p->tgid), "\n");
    {   /* 0.385 (voce 143): as Linux, in kB */
        uint32_t ram = 0, disco = 0;
        PDE *pd = (p->state != PROC_ZOMBIE && p->state != PROC_UNUSED) ? spazio_tieni_di(p) : 0;

        if (pd) { paging_conta_utente(pd, &ram, &disco); spazio_lascia(pd); }
        voce(u, "VmRSS:\t", (uint64_t)ram * (PAGE_SIZE / 1024u), " kB\n");
        voce(u, "VmSwap:\t", (uint64_t)disco * (PAGE_SIZE / 1024u), " kB\n");
    }
    {   /* where it may run (0.319, voce 92), as Linux writes it: 0-2,5 */
        uint32_t n = smp_al_lavoro(), c, primo = 1;

        testo(u, "Cpus_allowed_list:\t");
        for (c = 0; c < n; c++) {
            uint32_t f = c;

            if (!sched_puo_su(p, c)) continue;
            while (f + 1 < n && sched_puo_su(p, f + 1)) f++;
            voce(u, primo ? "" : ",", c, "");
            if (f > c) voce(u, "-", f, "");
            primo = 0;
            c = f;
        }
        metti(u, '\n');
    }
}

/* =============================================================================
 * WHERE A THREAD STANDS (voce 144 D17, 3 December 2026; the user: the
 * procfs way, if the kernel does not grow too much)
 *
 * LibreOffice said "pronto" and stood still, and nothing said where its
 * threads were. syscall is Linux's file: "nr a1 a2 a3 a4 a5 0 sp pc" while
 * the thread is inside a system call, "-1 sp pc" when it entered the kernel
 * for something else (a timer, a fault), "running" on a processor now. All
 * from the frame its last entry left at the top of its kernel stack. wchan
 * is the address the thread sleeps on (attesa_dove: a futex, a lock), 0 if
 * none - Linux writes a function's name there, here there is no name to
 * give. Only for the thread's owner and root, as the rest of /proc/PID.
 * ============================================================================= */
static void esa(Usc *u, uint64_t v)
{
    char b[20];
    int  n = 0;

    testo(u, "0x");
    do { b[n++] = "0123456789abcdef"[v & 15u]; v >>= 4; } while (v);
    while (n > 0) metti(u, b[--n]);
}

/* =============================================================================
 * /proc/PID/maps (0.388, D29): HotSpot finds the main thread's stack in it,
 * NMT and the crash reports list it. The program's segments and the file
 * zones whole (pages not touched yet too), then what the page table holds
 * outside them: anonymous mmaps, [heap], [stack], the threads' stacks.
 * dev is 00:00, the inode the file's identity; the program has its path,
 * a zone none (the kernel keeps no name for a descriptor's file, as in
 * /proc/PID/fd). Every page is executable: x86 without NX.
 * ============================================================================= */
typedef struct { uint32_t da, a, tipo, ino; uint64_t off; const char *nome; } MapsVoce;
typedef struct { MapsVoce *v; uint32_t n, posti; } MapsLista;

static int maps_metti(MapsLista *l, MapsVoce x)
{
    if (l->n == l->posti) {
        uint32_t  posti = l->posti ? l->posti * 2u : 32u;
        MapsVoce *nv = (MapsVoce *)kmalloc(posti * sizeof(MapsVoce));
        uint32_t  i;

        if (!nv) return -1;
        for (i = 0; i < l->n; i++) nv[i] = l->v[i];
        if (l->v) kfree(l->v);
        l->v = nv; l->posti = posti;
    }
    l->v[l->n++] = x;
    return 0;
}

static void maps_ordina(MapsLista *l)
{
    uint32_t i, j;

    for (i = 1; i < l->n; i++) {
        MapsVoce x = l->v[i];

        for (j = i; j > 0 && l->v[j - 1].da > x.da; j--) l->v[j] = l->v[j - 1];
        l->v[j] = x;
    }
}

static void esa8(Usc *u, uint32_t v)
{
    int k;

    for (k = 28; k >= 0; k -= 4) metti(u, "0123456789abcdef"[(v >> k) & 15u]);
}

/* an anonymous piece, cut where the heap and the stack begin and end */
static int maps_anonimo(MapsLista *l, uint32_t da, uint32_t a, uint32_t tipo, const Process *c)
{
    uint32_t tagli[4] = { c->heap_start, c->heap_end, c->user_stack_base, c->user_stack_top };

    while (da < a) {
        uint32_t fine = a, k;
        MapsVoce x;

        for (k = 0; k < 4; k++) if (tagli[k] > da && tagli[k] < fine) fine = tagli[k];
        x.da = da; x.a = fine; x.tipo = tipo; x.off = 0; x.ino = 0; x.nome = 0;
        if (da >= c->heap_start && da < c->heap_end) x.nome = "[heap]";
        else if (da >= c->user_stack_base && da < c->user_stack_top) x.nome = "[stack]";
        if (maps_metti(l, x) < 0) return -1;
        da = fine;
    }
    return 0;
}

static void f_p_maps(Usc *u, Process *p)
{
    Process   *c = proc_spazio_capo(p);
    MapsLista  l = { 0, 0, 0 }, coperti;
    PagTratto *t = 0;
    uint32_t   nt = 0, posti = 0, i, k;
    PDE       *pd;

    if (!c) c = p;
    if (p->state == PROC_ZOMBIE || p->state == PROC_UNUSED) return;
    /* held while read (0.391, D59): kmalloc between the walks may give the
     * processor away, and the program may end meanwhile */
    pd = spazio_tieni_di(p);
    if (!pd) return;
    /* the runs: counted, then read with room (again if they grew meanwhile) */
    for (;;) {
        nt = paging_tratti_utente(pd, t, posti);
        if (nt <= posti) break;
        if (t) kfree(t);
        posti = nt + 16u;
        t = (PagTratto *)kmalloc(posti * sizeof(PagTratto));
        if (!t) { spazio_lascia(pd); return; }
    }
    spazio_lascia(pd);
    for (k = 0; k < c->n_vma; k++) {
        MapsVoce x;

        x.da = c->vma[k].vstart; x.a = c->vma[k].vend; x.off = c->vma[k].file_off;
        x.tipo = 1u | ((c->vma[k].pg_flags & (PG_WRITABLE | PG_COW)) ? PAG_TRATTO_W : 0u);
        x.ino = 0; x.nome = c->name;
        if (x.a > x.da && maps_metti(&l, x) < 0) goto fine;
    }
    for (k = 0; k < c->n_zone; k++) {
        const ProcZona *z = &c->zone[k];
        MapsVoce x;

        x.da = z->vstart; x.a = z->vend; x.off = z->file_off;
        x.tipo = 1u | ((z->pg_flags & (PG_WRITABLE | PG_COW)) ? PAG_TRATTO_W : 0u) |
                 (z->fm ? PAG_TRATTO_S : 0u);
        x.ino = z->chiave.ident; x.nome = 0;
        if (x.a > x.da && maps_metti(&l, x) < 0) goto fine;
    }
    maps_ordina(&l);
    coperti = l;            /* the whole ones, sorted; pieces go after them */
    for (i = 0; i < nt; i++) {
        uint32_t x = t[i].da;

        for (k = 0; k < coperti.n && x < t[i].a; k++) {
            const MapsVoce *v = &l.v[k];        /* l.v may move: read it each time */

            if (v->a <= x) continue;
            if (v->da >= t[i].a) break;
            if (v->da > x && maps_anonimo(&l, x, v->da, t[i].tipo, c) < 0) goto fine;
            x = v->a;
        }
        if (x < t[i].a && maps_anonimo(&l, x, t[i].a, t[i].tipo, c) < 0) goto fine;
    }
    maps_ordina(&l);
    for (i = 0; i < l.n; i++) {
        const MapsVoce *v = &l.v[i];
        uint32_t        col, n;

        esa8(u, v->da); metti(u, '-'); esa8(u, v->a); metti(u, ' ');
        metti(u, 'r');
        metti(u, (v->tipo & PAG_TRATTO_W) ? 'w' : '-');
        metti(u, 'x');
        metti(u, (v->tipo & PAG_TRATTO_S) ? 's' : 'p');
        metti(u, ' ');
        if (v->off >> 32) esa8(u, (uint32_t)(v->off >> 32));    /* past 4 GB */
        esa8(u, (uint32_t)v->off); testo(u, " 00:00 ");
        num(u, v->ino);
        if (v->nome) {
            /* the name from column 73, as Linux pads it: 38 characters
             * before the inode, then its digits */
            for (col = 39, n = v->ino; n >= 10; n /= 10) col++;
            do metti(u, ' '); while (++col < 73u);
            testo(u, v->nome);
        }
        metti(u, '\n');
    }
fine:
    if (l.v) kfree(l.v);
    if (t) kfree(t);
}

static void f_t_syscall(Usc *u, const Process *t)
{
    const InterruptFrame *f;

    if (t->state == PROC_RUNNING) { testo(u, "running\n"); return; }
    if (!t->kernel_stack_top || t->state == PROC_ZOMBIE) { testo(u, "-1 0x0 0x0\n"); return; }
    f = (const InterruptFrame *)(uintptr_t)(t->kernel_stack_top - sizeof(InterruptFrame));
    /* ! ONLY A FRAME THAT CAME FROM RING 3: a kernel task (PID 1 at 64 bit)
     * has none at the top of its stack, and its bytes read as sp 0x200 */
    if ((f->cs & 3) != 3) { testo(u, "-1 0x0 0x0\n"); return; }
    if (f->int_no == 0x80) {
        num(u, (uint64_t)FR_NUM(f));
        metti(u, ' '); esa(u, FR_A1(f));
        metti(u, ' '); esa(u, FR_A2(f));
        metti(u, ' '); esa(u, FR_A3(f));
        metti(u, ' '); esa(u, FR_A4(f));
        metti(u, ' '); esa(u, FR_A5(f));
        testo(u, " 0x0");
    } else {
        testo(u, "-1");
    }
    metti(u, ' '); esa(u, FR_SP(f));
    metti(u, ' '); esa(u, FR_IP(f));
    metti(u, '\n');
}

static void riga_limite(Usc *u, const char *nome, const char *cifre, const char *unita)
{
    uint32_t l = 0, k;

    testo(u, nome);
    while (nome[l]) l++;
    for (k = l; k < 26; k++) metti(u, ' ');
    testo(u, cifre);
    testo(u, unita);
    metti(u, '\n');
}

/* The header and the columns are parsed by name (MariaDB wants "Max open
 * files"). Only that limit exists here: the others are honestly unlimited. */
static void f_p_limits(Usc *u, const Process *p)
{
    static const char *const altri[] = {
        "Max cpu time", "Max file size", "Max data size", "Max stack size",
        "Max core file size", "Max resident set", "Max processes",
    };
    uint32_t k;

    testo(u, "Limit                     Soft Limit           Hard Limit           Units     \n");
    for (k = 0; k < sizeof(altri) / sizeof(altri[0]); k++)
        riga_limite(u, altri[k], "unlimited            unlimited            ",
                    k == 6 ? "processes" : "");
    testo(u, "Max open files            ");
    voce(u, "", p->fdt ? p->fdt->limite : 0u, "                 ");
    voce(u, "", p->fdt ? p->fdt->limite_max : 0u, "                 files     \n");
}

/* --- the interface -------------------------------------------------------- */
int procfs_stat(const char *interno, VfsStat *st)
{
    Dove d;
    int  r = capisci(interno, &d);

    if (r < 0) return r;
    st->dimensione = 0;
    st->sola_lettura = 1;
    st->ident = (uint32_t)d.cosa + 1u + (d.p ? d.p->pid * 32u : 0u);
    switch (d.cosa) {
    case Q_RADICE:
    case Q_PID:     st->is_dir = 1; st->modo = 0555; break;
    case Q_P_FD:
    case Q_P_TASK:
    case Q_T:       st->is_dir = 1; st->modo = 0500; break;
    case Q_MEMINFO: case Q_CPUINFO: case Q_STAT: case Q_UPTIME:
    case Q_INTERRUPTS: case Q_PILE: case Q_LOADAVG: case Q_UEFI:
    case Q_MOUNTS:  case Q_VERSION: case Q_DISCO: st->is_dir = 0; st->modo = 0444; break;
    default:        st->is_dir = 0; st->modo = 0400; break;
    }
    if (d.p) { st->uid = (uint16_t)d.p->uid; st->gid = (uint16_t)d.p->gid; }
    return 0;
}

int procfs_read(const char *interno, void *buf, uint32_t size, uint32_t offset)
{
    Dove d;
    Usc  u;
    int  r = capisci(interno, &d);

    if (r < 0) return r;
    u.buf = buf; u.size = size; u.salta = offset; u.scritti = 0;
    switch (d.cosa) {
    case Q_MEMINFO:   f_meminfo(&u); break;
    case Q_CPUINFO:   f_cpuinfo(&u); break;
    case Q_STAT:      f_stat(&u); break;
    case Q_UPTIME:    f_uptime(&u); break;
    case Q_MOUNTS:    f_mounts(&u); break;
    case Q_DISCO:     f_disco(&u); break;
    case Q_INTERRUPTS: f_interrupts(&u); break;
    case Q_PILE:      f_pile(&u); break;
    case Q_LOADAVG:   f_loadavg(&u); break;
    case Q_UEFI:      testo(&u, "1\n"); break;
    case Q_VERSION:   testo(&u, "EX-OS version " EXOS_VERSION "\n"); break;
    case Q_P_STAT:    f_p_stat(&u, d.p, 1); break;
    case Q_P_STATUS:  f_p_status(&u, d.p); break;
    case Q_P_CMDLINE: testo(&u, d.p->name); metti(&u, '\0'); break;
    case Q_P_EXE:     testo(&u, d.p->name); break;
    case Q_P_CWD:     testo(&u, d.p->cwd[0] ? d.p->cwd : "/"); break;
    case Q_P_LIMITS:  f_p_limits(&u, d.p); break;
    case Q_P_MAPS:    f_p_maps(&u, d.p); break;
    case Q_P_FD_N:    voce(&u, "fd:", FDV(d.p, d.fd).type, ""); break;
    case Q_T_STAT:    f_p_stat(&u, d.t, 0); break;
    case Q_T_STATUS:  f_p_status(&u, d.t); break;
    case Q_T_SYSCALL: f_t_syscall(&u, d.t); break;
    case Q_T_WCHAN:   esa(&u, d.t->attesa_dove); metti(&u, '\n'); break;
    default:          return ERR(EISDIR);
    }
    return (int)u.scritti;
}

static void nome_num(char *o, uint32_t v)
{
    char b[12];
    int  n = 0, k = 0;

    do { b[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n > 0) o[k++] = b[--n];
    o[k] = '\0';
}

static void nome_txt(char *o, const char *s)
{
    while ((*o++ = *s++) != '\0') ;
}

/* One entry at a time, counted by position: a table with holes has no other
 * stable way to page through it. */
static int voce_dir(uint32_t *visti, uint32_t da, uint32_t cap, VfsDirEntry *out,
                    uint32_t *n, const char *testo_n, uint32_t num_n, int dir)
{
    if ((*visti)++ < da || *n >= cap) return *n >= cap;
    if (testo_n) nome_txt(out[*n].nome, testo_n);
    else         nome_num(out[*n].nome, num_n);
    out[*n].dimensione = 0;
    out[*n].ident = *visti + 1000000u;
    out[*n].is_dir = (uint8_t)dir;
    (*n)++;
    return 0;
}

int procfs_readdir(const char *interno, VfsDirEntry *out, uint32_t cap, uint32_t da)
{
    Dove     d;
    uint32_t visti = 0, n = 0, i;
    int      r = capisci(interno, &d);

    if (r < 0) return r;
    switch (d.cosa) {
    case Q_RADICE:
        for (i = 0; i < N_CIMA; i++)
            if (voce_dir(&visti, da, cap, out, &n, g_cima[i].nome, 0, 0)) return (int)n;
        if (voce_dir(&visti, da, cap, out, &n, "self", 0, 1)) return (int)n;
        for (i = 0; i < g_proc_posti; i++) {
            const Process *p = PROC_POSTO(i);

            if (p->state == PROC_UNUSED || p->pid == 0 || p->tgid != p->pid) continue;
            if (voce_dir(&visti, da, cap, out, &n, 0, p->pid, 1)) return (int)n;
        }
        return (int)n;
    case Q_PID:
        for (i = 0; i < N_PID; i++)
            if (voce_dir(&visti, da, cap, out, &n, g_pid[i].nome, 0,
                         g_pid[i].cosa == Q_P_FD || g_pid[i].cosa == Q_P_TASK)) return (int)n;
        return (int)n;
    case Q_P_FD:
        if (!d.p->fdt) return 0;
        for (i = 0; i < (uint32_t)FD_N(d.p); i++) {
            if (!fd_aperto(d.p, i)) continue;
            if (voce_dir(&visti, da, cap, out, &n, 0, i, 0)) return (int)n;
        }
        return (int)n;
    case Q_P_TASK:
        for (i = 0; i < g_proc_posti; i++) {
            const Process *p = PROC_POSTO(i);

            if (p->state == PROC_UNUSED || p->tgid != d.p->pid) continue;
            if (voce_dir(&visti, da, cap, out, &n, 0, p->pid, 1)) return (int)n;
        }
        return (int)n;
    case Q_T:
        if (voce_dir(&visti, da, cap, out, &n, "stat", 0, 0)) return (int)n;
        if (voce_dir(&visti, da, cap, out, &n, "status", 0, 0)) return (int)n;
        if (voce_dir(&visti, da, cap, out, &n, "syscall", 0, 0)) return (int)n;
        voce_dir(&visti, da, cap, out, &n, "wchan", 0, 0);
        return (int)n;
    default:
        return ERR(ENOTDIR);
    }
}
