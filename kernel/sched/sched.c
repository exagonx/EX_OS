/* =============================================================================
 * kernel/sched/sched.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * ============================================================================= */

#include "kernel.h"
#include "zone.h"
#include "sched.h"
#include "gruppi.h"
#include "sessioni.h"   /* groups, sessions, terminals (L11) */
#include "seccomp.h"
#include "fat12.h"   /* fat12_motor_tick: il motore del floppy si ferma dal tick */
#include "vga.h"   /* VGA_N_CONSOLE: una tabella di primo piano per console */
#include "pmm.h"
#include "ipc.h"
#include "blkr3.h"
#include "shm.h"
#include "pipe.h"
#include "pty.h"
#include "shmfd.h"     /* FD_SHM at exit (0.358) */
#include "inotify.h"   /* FD_INOTIFY at exit (0.373) */
#include "eventfd.h"   /* FD_EVENTFD at exit (0.386) */
#include "unixnome.h"  /* FD_UNIX_PRESA at exit (0.382) */
#include "paging.h"
#include "kmalloc.h"
#include "gdt.h"
#include "tsc.h"   /* g_tick_tsc (voce 182) */
#include "tempofine.h" /* deadlines in us (0.409) */
#include "testo.h" /* testo_tick (0.393) */
#include "smp.h"   /* cpu_n, il lucchetto del kernel: la tappa 3 */
#include "cpufreq.h" /* cpufreq_battito: the frequency follows the load (0.311) */
#include "idt.h"
#include "isr.h"
#include "vfs.h"   /* vfs_close: l'eseguibile aperto per il caricamento su richiesta */
#include "cfg.h"     /* fdmax: the descriptors a program may hold (0.281) */
#include "syscall.h" /* FD_IPC, EMFILE, ENOMEM */
#include "power.h"   /* guardia_controlla: the countdown of `guardia` */
#include "asincrono.h" /* asinc_tabella_via (0.394) */

/* =============================================================================
 * Variabili globali scheduler
 * ============================================================================= */

/* Tick counter globale (100Hz → 1 tick ogni 10ms) */
volatile uint32_t g_ticks = 0;
volatile uint32_t g_ticks_giri = 0;
volatile uint64_t g_tick_tsc;

/* =============================================================================
 * ! IL PROCESSO CORRENTE E L'OZIO SONO UNO PER PROCESSORE (0.246)
 *
 * g_current e g_idle_task restano i nomi che tutto questo file usa, e
 * diventano «quello del processore su cui sto girando». Con un processore
 * solo cpu_n() rende 0 senza toccare niente (un confronto), e non cambia
 * nulla: e' la condizione che sta scritta in smp.h.
 * ========================================================================== */
/* As many as there are processors (0.319): one slot until smp_init has
 * counted them, then sched_posti makes the tables as long as needed. */
static Process  *g_corrente_1[1], *g_ozio_1[1];
static Process **g_corrente = g_corrente_1;
static Process **g_ozio     = g_ozio_1;
static uint32_t  g_cpu_posti = 1;
/* the tgid each processor is reserved to, 0 = nobody (0.319, voce 92) */
static uint32_t  g_riserva_1[1];
static uint32_t *g_riserva   = g_riserva_1;
/* ! THE PROCESSOR NUMBER AND THE SLOT ARE READ WITH INTERRUPTS OFF (kernel
 * 0.322, voce 5). Kernel code runs with interrupts on (a system call enters
 * through a trap gate), a tick can switch to another process in the middle
 * of it, and the process can come back on the OTHER processor. Between
 * cpu_n() and g_corrente[n] that gave the process running on the processor
 * just left: ata_lascia, called by pid 33 that had taken the disk lock on
 * processor 1, read pid 15 (e1000.drv) and gave nothing back; the lock stayed
 * taken for ever and every file of the system waited behind it. Seen with
 * tools/prova-letture at 2 processors, 8 November 2026. Once read, the
 * pointer is the process itself, wherever it goes on running. */
static inline Process *per_cpu_leggi(Process *const *tab)
{
    uintptr_t fl;
    Process  *p;

    __asm__ volatile ("pushf; pop %0; cli" : "=r"(fl) :: "memory");
    p = tab[cpu_n()];
    if (fl & 0x200u) __asm__ volatile ("sti" ::: "memory");
    return p;
}
#define g_current    (per_cpu_leggi(g_corrente))
#define g_idle_task  (per_cpu_leggi(g_ozio))
Process        *g_init_task = NULL;   /* reaper kernel task, adotta gli orfani */

/* =============================================================================
 * IL POOL DEI PCB — allocato da sched_init, non nel BSS (kernel 0.232)
 *
 * ! IL KERNEL NON DEVE ARRIVARE A 0x3FF000. L'ultima pagina dei primi 4 MB e'
 * la finestra di paging_azzera_fisica (e delle sue sorelle): ci si mappa per
 * un istante una pagina fisica qualunque e poi la si toglie. Con 192 processi
 * e 128 descrittori il pool statico ci arrivava sopra, e la prima finestra
 * chiusa smappava un pezzo del kernel stesso: page fault in ring0 all'avvio,
 * su un PCB. Da qui il pool sta in pagine contigue della fascia kernel, e
 * kernel.ld controlla che _kernel_end resti sotto la finestra.
 * ============================================================================= */
/* Since kernel 0.282 the pool grows in blocks (sched.h, PROC_BLOCCO). Every
 * block still comes from pmm_alloc_pages_kernel, for the same reason. */
struct Process **g_proc_blocchi;
uint32_t         g_proc_posti;
uint32_t         g_proc_max;

/* =============================================================================
 * VOCE 22 (kernel 0.334): TWO HASHES INSTEAD OF A SCAN OF EVERY SLOT
 *
 * g_pid_posto: pid -> slot + 1. Only a hint: checked against the PCB, and a
 * miss falls back to the scan, so an entry gone stale or overwritten by
 * another pid costs one scan and nothing else.
 * g_attesa / g_attesa_coda: the threads asleep in SYS_ATTESA_DORMI, one FIFO
 * list per bucket of (tgid, address). Every unlock of a contended mutex used
 * to look at every PCB, each one on its own cache line.
 * Both sized from g_proc_max in sched_init; without memory the old scans
 * stay. Touched with interrupts off and the kernel lock, like the table.
 * ============================================================================= */
static uint32_t *g_pid_posto;
static uint32_t  g_pid_maschera;
static Process **g_attesa, **g_attesa_coda;
static uint32_t  g_attesa_maschera;

static uint32_t potenza_di_due(uint32_t n)
{
    uint32_t p = 64;

    while (p < n && p < 0x10000000u) p <<= 1;
    return p;
}

static uint32_t attesa_secchio_di(uint32_t tgid, uint32_t dove)
{
    uint32_t h = (dove >> 2) ^ (tgid * 0x9E3779B1u);

    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    return h & g_attesa_maschera;
}

/* the deepest kernel stack of the processes that ended (sched.h) */
static uint32_t g_pila_max, g_pila_max_pid;
static char     g_pila_max_nome[PROCESS_NAME_LEN];

/* =============================================================================
 * THE STACKS IN THE WINDOW (kernel 0.315, voce 33 f; paging.h)
 *
 * The window is cut into slots of KERNEL_STACK_SIZE plus one page left
 * unmapped below, so an overflow faults instead of writing over the stack
 * next door. A slot is taken in order the first time; a freed one goes to a
 * list (g_pile_libere, which doubles) and is the next to be given.
 *
 * ! WITH MORE THAN ONE PROCESSOR AT WORK THE PAGES STAY (PILA_TIENI). Another
 * processor may still hold the translation of a dead stack in its TLB, and
 * EX-OS has no way yet to make it forget (no TLB shootdown): if the pages went
 * back to the PMM and became somebody's data, a stale translation would write
 * there. So under smp = 2 a freed stack keeps its pages, mapped, ready for the
 * next process - the memory of the largest number of processes alive at once
 * stays with the stacks. With one processor (the default) the pages go back
 * at once: invlpg on this processor is all it takes.
 * ============================================================================= */
#define PILA_TIENI      0x80000000u     /* in g_pile_libere: the pages are there */
#define PILA_PASSO      ((vaddr_t)KERNEL_STACK_SIZE + PAGE_SIZE)
static uint32_t  g_pile_prossimo;       /* slots taken so far, in order */
static uint32_t *g_pile_libere;
static uint32_t  g_pile_libere_n, g_pile_libere_posti;

static vaddr_t pila_virt(uint32_t slot)
{
    return paging_pile_base() + (vaddr_t)slot * PILA_PASSO + PAGE_SIZE;
}

/* The stack's pages from slot's first page on, `n` of them, go back. */
static void pila_smappa(uint32_t slot, uint32_t n)
{
    uint32_t i;

    for (i = 0; i < n; i++) {
        paddr_t f = paging_pila_smappa(pila_virt(slot) + (vaddr_t)i * PAGE_SIZE);

        if (f) pmm_free_page(f);
    }
}

/* A slot back in the list; 0, or -1 if the list could not grow (the slot is
 * then lost, its pages already gone or kept). */
static int pila_in_lista(uint32_t voce)
{
    if (g_pile_libere_n == g_pile_libere_posti) {
        uint32_t  posti = g_pile_libere_posti ? g_pile_libere_posti * 2u : 64u;
        uint32_t *v = (uint32_t *)kmalloc(posti * sizeof(uint32_t)), i;

        if (v == NULL) return -1;
        for (i = 0; i < g_pile_libere_n; i++) v[i] = g_pile_libere[i];
        if (g_pile_libere) kfree(g_pile_libere);
        g_pile_libere = v;
        g_pile_libere_posti = posti;
    }
    g_pile_libere[g_pile_libere_n++] = voce;
    return 0;
}

static vaddr_t pila_nuova(void)
{
    uint32_t slot, i, n = KERNEL_STACK_SIZE / PAGE_SIZE;

    if (g_pile_libere_n > 0) {
        uint32_t voce = g_pile_libere[--g_pile_libere_n];

        slot = voce & ~PILA_TIENI;
        if (voce & PILA_TIENI) return pila_virt(slot);
    } else {
        if (g_pile_prossimo >= paging_pile_posti()) return 0;
        slot = g_pile_prossimo++;
    }
    for (i = 0; i < n; i++) {
        paddr_t f = pmm_alloc_page_utente();

        if (f == 0 || paging_pila_mappa(pila_virt(slot) + (vaddr_t)i * PAGE_SIZE, f) != 0) {
            if (f) pmm_free_page(f);
            pila_smappa(slot, i);
            (void)pila_in_lista(slot);
            return 0;
        }
    }
    return pila_virt(slot);
}

static void pila_libera(vaddr_t base)
{
    uint32_t slot;

    if (base == 0) return;
    if (paging_pile_base() == 0 || base < paging_pile_base()) {   /* the kernel zone */
        for (uint32_t pj = 0; pj < KERNEL_STACK_SIZE / PAGE_SIZE; pj++)
            pmm_free_page((paddr_t)(base + (vaddr_t)pj * PAGE_SIZE));
        return;
    }
    slot = (uint32_t)((base - paging_pile_base() - PAGE_SIZE) / PILA_PASSO);
    if (g_smp_lavora) {
        if (pila_in_lista(slot | PILA_TIENI) != 0)
            klog(LOG_WARN, "SCHED: una pila del kernel persa (niente memoria per l'elenco)");
        return;
    }
    pila_smappa(slot, KERNEL_STACK_SIZE / PAGE_SIZE);
    (void)pila_in_lista(slot);
}

uint32_t proc_pila_usata(const Process *p)
{
    const uint32_t *w;
    uint32_t        i = 0, n = KERNEL_STACK_SIZE / 4u;

    if (p == NULL || p->kernel_stack_base == 0) return 0;
    w = (const uint32_t *)(uintptr_t)p->kernel_stack_base;
    while (i < n && w[i] == PILA_SEGNO) i++;
    return KERNEL_STACK_SIZE - i * 4u;
}

uint32_t proc_pila_massimo(uint32_t *pid, const char **nome)
{
    if (pid)  *pid  = g_pila_max_pid;
    if (nome) *nome = g_pila_max_nome;
    return g_pila_max;
}

uint32_t proc_tetto(void)
{
    KernelConfig *cfg = cfg_get();

    if (cfg != NULL && cfg->proc_max != 0 && cfg->proc_max < g_proc_max)
        return cfg->proc_max;
    return g_proc_max;
}

/* One more block of PCBs, outside pcb_alloc's critical section (with
 * interrupts on at 32 bit, off at 64 inside a system call). ! The block is zeroed - every slot PROC_UNUSED - before it
 * is published, and g_proc_posti grows only after the directory entry is
 * written: a scan sees the old table or the new one, never a half block.
 * Two callers racing for the same entry: the loser gives its pages back. */
static int proc_blocco_in_piu(void)
{
    uint32_t byte   = (uint32_t)sizeof(Process) * PROC_BLOCCO;
    uint32_t pagine = (byte + PAGE_SIZE - 1) / PAGE_SIZE;
    uint32_t posti  = g_proc_posti;
    paddr_t  fis;
    uint8_t *q;

    if (posti + PROC_BLOCCO > proc_tetto()) return -1;
#if defined(__x86_64__)
    /* with the direct map (0.316) from all of RAM, the band only if nothing
     * else fits (pmm_alloc_pages) */
    fis = g_mappa_diretta ? pmm_alloc_pages(pagine) : pmm_alloc_pages_kernel(pagine);
#else
    fis = pmm_alloc_pages_kernel(pagine);
#endif
    if (fis == 0) {
        klog(LOG_WARN, "SCHED: niente memoria nella fascia kernel per altri "
             "%u processi (%u in tutto)", (unsigned)PROC_BLOCCO, (unsigned)posti);
        return -1;
    }
    q = (uint8_t *)DA_FISICO(fis);
    for (uint32_t n = pagine * PAGE_SIZE; n; n--) *q++ = 0;
    if (!__sync_bool_compare_and_swap(&g_proc_blocchi[posti / PROC_BLOCCO],
                                      (struct Process *)0, (struct Process *)DA_FISICO(fis))) {
        pmm_free_pages(fis, pagine);
        return 0;                    /* somebody else grew it: look again */
    }
    __sync_synchronize();
    g_proc_posti = posti + PROC_BLOCCO;
    return 0;
}

/* PID counter */
static uint32_t g_next_pid = 1;

/* Run queues: una per livello di priorità */
static Process *g_run_queue[PRIO_MAX + 1];

/* Contatori */
static uint32_t g_proc_count   = 0;    /* Processi attivi */
static uint32_t g_switch_count = 0;    /* Context switch eseguiti */

/* Quantum per livello di priorità */
static const uint32_t quantum_table[PRIO_MAX + 1] = {
    QUANTUM_IDLE,
    QUANTUM_LOW,
    QUANTUM_NORMAL,
    QUANTUM_HIGH,
    QUANTUM_RT,
};

/* =============================================================================
 * Funzioni helper interne
 * ============================================================================= */

/* Alloca un PCB libero dal pool */
/* =============================================================================
 * ! GLI ULTIMI SLOT SONO DI root, dal 17 agosto 2026.
 *
 * I processi sono 64 in tutto e non c'era nessun limite per utente: un utente
 * normale poteva riempirli tutti — un ciclo che fa spawn di se' stesso ci mette
 * un istante — e da quel momento NESSUNO puo' piu' avviare niente,
 * l'amministratore compreso. Non e' un fastidio: e' un sistema in cui il
 * rimedio diventa impossibile proprio quando serve.
 *
 * ! LA RISERVA E' PER root, NON PER IL SISTEMA, e la differenza conta: un
 * numero di slot tenuti liberi «per sicurezza» si riempirebbero comunque al
 * primo processo di sistema che parte. Riservarli a chi puo' spegnere e
 * riparare e' l'unica regola che garantisce il rimedio.
 *
 * Otto su 64: bastano una shell, un `id`, un `kill` e qualche margine.
 * ============================================================================= */
#define SLOT_RISERVATI_ROOT   8

/* =============================================================================
 * pcb_alloc — LO SLOT SI PRENDE, NON SI GUARDA E BASTA
 *
 * ! QUI STAVA @DIF-DRIVER, il fault che dal 24 agosto 2026 tornava «tre volte
 * su una cinquantina di avvii da CD». Questa funzione cercava uno slot
 * PROC_UNUSED, lo azzerava e lo restituiva — SENZA MARCARLO e con gli
 * interrupt aperti. Lo slot restava dichiarato libero per tutto il resto di
 * proc_create(): l'assegnazione del PID, il nome, lo stato x87, e soprattutto
 * l'allocazione dei 128 KB di stack kernel, che sono trentadue pagine da
 * cercare, mappare, e un ricaricamento di CR3.
 *
 * Un tick del timer li' in mezzo, e un altro processo che chiama spawn,
 * ricevevano LO STESSO PCB. Il secondo lo azzerava da capo — sopra il PID, il
 * nome e il contesto iniziale gia' scritti dal primo — e i due proseguivano
 * credendosi ognuno padrone di quella struttura. Ne usciva un task con il
 * contesto azzerato DOPO proc_set_entry: EIP=0, ESP=0, e nel dump del fault lo
 * heap e le VMA dell'ALTRO programma. E' esattamente la firma che
 * in_lavorazione.txt registrava.
 *
 * Torna tutto: capitava dal CD (le letture lente allargano la finestra),
 * capitava piu' facilmente con poca memoria (la ricerca di pagine contigue
 * dura di piu'), capitava sul primo comando di /boot/avvio.sh (la shell lancia
 * un driver mentre l'avvio sta ancora lavorando) e mai con loglevel=4 (ogni
 * klog e' seriale, e cambia i tempi di tutto).
 *
 * ! LA CURA E' DI DUE RIGHE E NON SI PUO' SCRIVERE ALTROVE: si chiude la
 * finestra con cli/sti e si SCRIVE LO STATO PRIMA DI RESTITUIRE lo slot.
 * PROC_NASCENTE e' lo stato giusto — «creato, non ancora caricato» — ed e' gia'
 * quello che proc_create assegnera' fra poco: nessuna via di risveglio lo
 * conosce, e sched_pick_next non lo guarda nemmeno.
 * ============================================================================= */
static Process *pcb_alloc(void)
{
    uint32_t i, liberi = 0;
    Process *self = g_current;
    Process *preso = NULL;
    uintptr_t eflags;       /* largo come la pila: vale a 32 e a 64 bit */

    /* Si preserva IF invece di riabilitarlo a forza: proc_create la chiamano
     * anche l'avvio e sys_spawn, e uno dei due potrebbe un giorno arrivare
     * gia' dentro una sezione critica. */
    __asm__ volatile ("pushf; pop %0" : "=r"(eflags));
riprova:
    liberi = 0;
    interrupts_disable();

    if (self != NULL && self->uid != 0) {
        uint32_t tetto = proc_tetto();

        for (i = 0; i < g_proc_posti; i++)
            if ((*PROC_POSTO(i)).state == PROC_UNUSED) liberi++;
        /* the slots not allocated yet count as free (kernel 0.282) */
        if (tetto > g_proc_posti) liberi += tetto - g_proc_posti;

        if (liberi <= SLOT_RISERVATI_ROOT) {
            if (eflags & (1u << 9)) interrupts_enable();
            klog(LOG_WARN, "SCHED: PID %u (uid %u) rifiutato: restano %u slot, "
                 "riservati a root", self->pid, self->uid, liberi);
            return NULL;
        }
    }

    for (i = 0; i < g_proc_posti; i++) {
        if ((*PROC_POSTO(i)).state == PROC_UNUSED) {
            /* Azzera il PCB */
            uint8_t *p = (uint8_t *)PROC_POSTO(i);
            uint32_t n = sizeof(Process);
            while (n--) *p++ = 0;

            /* E LO PRENDE, prima di lasciare andare gli interrupt. */
            (*PROC_POSTO(i)).state = PROC_NASCENTE;
            preso = PROC_POSTO(i);

            /* ! THE PID HERE TOO (analisi voce 18): "g_next_pid++" in
             * proc_create ran with interrupts on, and two creations at once
             * could get the same number; after 4 billion it came back to 0
             * without looking at the live ones. 0 and numbers in use are
             * skipped; after the wrap it starts again from 2. */
            {
                uint32_t pid;

                do {
                    pid = g_next_pid++;
                    if (g_next_pid == 0) g_next_pid = 2;
                } while (pid == 0 || proc_get_by_pid(pid) != NULL);
                preso->pid = pid;
                if (g_pid_posto != NULL) g_pid_posto[pid & g_pid_maschera] = i + 1u;
            }
            break;
        }
    }

    if (eflags & (1u << 9)) interrupts_enable();
    /* every slot taken: one block more, if the ceiling and the memory allow
     * (kernel 0.282). ! ALSO WITH INTERRUPTS OFF: at 64 bit a system call
     * enters that way (SYSCALL masks IF), and the first version, which grew
     * only with IF on, stopped a 64-bit program at 51 threads. The page
     * allocator does not sleep. */
    if (preso == NULL && proc_blocco_in_piu() == 0)
        goto riprova;
    return preso;
}

/* =============================================================================
 * VOCE 21 (kernel 0.335): THE NEAREST DEADLINE
 *
 * The timer looked at every slot at every tick for the sleepers and the
 * timed waits. Every one of them goes through sched_block, which notes its
 * deadline here; the timer scans only once the nearest has come, and the
 * scan notes the next. A wait that ends earlier leaves a deadline already
 * passed: one scan for nothing, never a sleeper left behind. Kernel lock
 * and interrupts off, as the table.
 * ============================================================================= */
static uint32_t g_scadenza;
static int      g_scadenza_c_e;

static void scadenza_nota(uint32_t t)
{
    if (!g_scadenza_c_e || (int32_t)(t - g_scadenza) < 0) {
        g_scadenza     = t;
        g_scadenza_c_e = 1;
    }
}
/* Impostato da sched_stop(): il tick continua a contare ma non si
 * cambia più processo. Vedi sched_stop() per il perché. */
static volatile int g_sched_stopped = 0;

/* ! THE QUEUE IS TOUCHED WITH INTERRUPTS OFF, AND IT SEES TO IT BY ITSELF
 * (0.408). proc_set_ready comes here after the program has been read from the
 * disk, and whoever slept for the disk comes back with interrupts on: a tick
 * between `tail = head->prev` and the last link woke somebody else, two of them
 * hung on the same tail and the chain was fucked. Some removals later a next
 * was NULL, sched_pick_next walked into "the process at address 0" - at 64 bit
 * the loader's leftovers at 0x500 - and that was a #GP at boot. Seen once in
 * some hundred boots; with the window made wide on purpose, every time. */
static inline uintptr_t coda_chiudi(void)
{
    uintptr_t fl = read_eflags();

    interrupts_disable();
    return fl;
}
static inline void coda_riapri(uintptr_t fl)
{
    if (fl & (1u << 9)) interrupts_enable();
}

/* Aggiunge un processo alla run queue del suo livello di priorità */
static void runq_add(Process *proc)
{
    uintptr_t fl = coda_chiudi();
    uint32_t prio = proc->priority;

    proc->pronto_dal = g_ticks;     /* 0.386: see sched_pick_next */

    if (g_run_queue[prio] == NULL) {
        /* Lista vuota: processo punta a se stesso */
        proc->next = proc;
        proc->prev = proc;
        g_run_queue[prio] = proc;
    } else {
        /* Inserisci prima del primo elemento (coda circolare) */
        Process *head = g_run_queue[prio];
        Process *tail = head->prev;
        tail->next  = proc;
        proc->prev  = tail;
        proc->next  = head;
        head->prev  = proc;
    }
    coda_riapri(fl);
}

/* Rimuove un processo dalla run queue */
static void runq_remove(Process *proc)
{
    uintptr_t fl = coda_chiudi();
    uint32_t prio = proc->priority;

    /* Un processo BLOCKED creato con entry=0 non viene mai aggiunto
     * alla run queue (next/prev restano NULL): evita la dereferenza. */
    if (proc->next == NULL) { coda_riapri(fl); return; }

    if (proc->next == proc) {
        /* Era l'unico elemento */
        g_run_queue[prio] = NULL;
    } else {
        proc->prev->next = proc->next;
        proc->next->prev = proc->prev;
        if (g_run_queue[prio] == proc) {
            g_run_queue[prio] = proc->next;
        }
    }
    proc->next = NULL;
    proc->prev = NULL;
    coda_riapri(fl);
}

/* =============================================================================
 * proc_chiudi_fd — rilascia i descrittori di un processo che sta morendo
 *
 * ! SI CHIAMA QUANDO IL PROCESSO MUORE, NON QUANDO IL PADRE LO RACCOGLIE,
 * e la differenza non e' teorica.
 *
 * Fino alla 0.158 i descrittori si chiudevano in proc_reap_zombie(), cioe'
 * quando il genitore faceva waitpid(). Con i soli file passava
 * inosservato: uno zombie che tiene aperto un file per qualche
 * millisecondo non da' fastidio a nessuno.
 *
 * Con le pipe e' uno STALLO. Il caso e' esattamente `cmd1 | cmd2`:
 *
 *     il figlio scrive, poi esce            -> ZOMBIE
 *     i suoi fd restano contati              -> la pipe crede di avere
 *                                               ancora uno scrittore
 *     il padre e' bloccato nella read        -> non arrivera' mai a
 *                                               waitpid()
 *     nessuno chiama proc_reap_zombie()      -> nessuno decrementa
 *
 * Due processi fermi ad aspettarsi a vicenda, senza nessun errore. E' il
 * motivo per cui su Unix i descrittori si chiudono in do_exit() e non in
 * wait(): uno zombie non deve trattenere risorse di I/O, solo il proprio
 * codice di uscita.
 *
 * ! PRESUPPONE `cli`: la chiamano proc_exit() e proc_kill(), che girano
 * entrambe in sezione critica. Da qui le varianti _locked delle chiusure
 * di pipe — vedi kernel/include/pipe.h.
 *
 * ! E' IDEMPOTENTE (rimette FD_UNUSED), cosi' la spazzata di sicurezza
 * che resta in proc_reap_zombie() non chiude niente due volte.
 * ============================================================================= */
/* =============================================================================
 * THE DESCRIPTOR TABLE THAT GROWS (kernel 0.281) - see FdTabella in sched.h
 * ============================================================================= */

/* The hard limit every program starts with: fdmax in kernel.cfg, or one per
 * 2 KB of RAM (1048576 on 2 GB, like Linux's nr_open), never below 1024. */
uint32_t fd_limite_sistema(void)
{
    KernelConfig *cfg = cfg_get();
    uint32_t      n;

    if (cfg != NULL && cfg->fd_max != 0) return cfg->fd_max;
    n = (uint32_t)(((uint64_t)pmm_get_total_pages() * PAGE_SIZE) / 2048u);
    return n < 1024u ? 1024u : n;
}

static FdIndice *fd_indice_nuovo(uint32_t posti)
{
    FdIndice *ind = (FdIndice *)kmalloc(sizeof(FdIndice) + posti * sizeof(FileDescriptor *));
    uint32_t  i;

    if (ind == NULL) return NULL;
    ind->prima = NULL;
    ind->posti = posti;
    for (i = 0; i < posti; i++) ind->blocco[i] = NULL;
    return ind;
}

/* One more block at the end. ! The new block is fully written (all
 * FD_UNUSED) BEFORE n_blocchi says it exists, and a bigger directory is
 * complete before `ind` points to it: a thread that reads the table between
 * two of these steps sees either the old table or the new, never half. */
static int fd_blocco_in_piu(FdTabella *t)
{
    FileDescriptor *b;
    uint32_t        i;

    if (t->ind == NULL || t->n_blocchi == t->ind->posti) {
        uint32_t  posti = t->ind ? t->ind->posti * 2u : 4u;
        FdIndice *nuovo = fd_indice_nuovo(posti);

        if (nuovo == NULL) return -ENOMEM;
        for (i = 0; i < t->n_blocchi; i++) nuovo->blocco[i] = t->ind->blocco[i];
        nuovo->prima = t->ind;             /* kept until the process ends */
        t->ind = nuovo;
    }
    b = (FileDescriptor *)kmalloc(FD_BLOCCO * sizeof(FileDescriptor));
    if (b == NULL) return -ENOMEM;
    {
        uint8_t *z = (uint8_t *)b;
        for (i = 0; i < FD_BLOCCO * sizeof(FileDescriptor); i++) z[i] = 0;
    }
    t->ind->blocco[t->n_blocchi] = b;
    t->n_blocchi++;
    return 0;
}

int fd_tabella_crea(FdTabella *t)
{
    t->ind        = NULL;
    t->n_blocchi  = 0;
    t->libero_da  = 0;
    t->limite_max = fd_limite_sistema();
    t->limite     = t->limite_max;
    t->fsize      = t->fsize_max = ~(uint64_t)0;
    return fd_blocco_in_piu(t);
}

void fd_tabella_libera(FdTabella *t)
{
    FdIndice *ind = t->ind, *prima;
    uint32_t  i;

    asinc_tabella_via(t);               /* SIGIO's owners of its descriptors (0.394) */
    if (ind != NULL)
        for (i = 0; i < t->n_blocchi; i++) kfree(ind->blocco[i]);
    while (ind != NULL) {
        prima = ind->prima;
        kfree(ind);
        ind = prima;
    }
    t->ind       = NULL;
    t->n_blocchi = 0;
}

/* ! THE KERNEL IS PREEMPTIBLE AND THE TABLE IS THE WHOLE PROCESS'S (22
 * November 2026). The timer can hand the processor to another thread of the
 * same program between "this slot is free" and "this slot is mine": both got
 * the same number. tools/prova_sqlite_io.sh, 4 threads, six runs out of six
 * with EBADF at 32 and 64 bit: one thread opened its -wal as 10 while another
 * still held 10, and the failed open of a third put 10 back to FD_UNUSED under
 * the first one's feet. The 0.294 fix (take the slot before vfs_open) closed
 * only the window that sleeps, not this one. Now the look and the take go
 * together with interrupts off: one processor in the kernel (the big lock)
 * and nobody switched in between. kmalloc stays with interrupts as they were. */
static uint32_t fd_spegni(void)
{
    uint32_t f = read_eflags();

    interrupts_disable();
    return f;
}

static void fd_riaccendi(uint32_t f)
{
    if (f & 0x200u) interrupts_enable();        /* IF was on */
}

int fd_assicura(Process *p, int fd)
{
    FdTabella *t = p->fdt;

    if (fd < 0 || (uint32_t)fd >= t->limite) return -EMFILE;
    while (fd >= FD_N(p)) {
        /* the memory first, interrupts as they are; then a check that
         * nobody grew the table meanwhile, and the swap with them off */
        FileDescriptor *b = (FileDescriptor *)kmalloc(FD_BLOCCO * sizeof(FileDescriptor));
        FdIndice       *nuovo = NULL;
        uint32_t        f, i, serve;

        if (b == NULL) return -ENOMEM;
        {
            uint8_t *z = (uint8_t *)b;
            for (i = 0; i < FD_BLOCCO * sizeof(FileDescriptor); i++) z[i] = 0;
        }
        serve = t->ind ? t->ind->posti : 0u;
        if (t->ind == NULL || t->n_blocchi >= serve) {
            nuovo = fd_indice_nuovo(serve ? serve * 2u : 4u);
            if (nuovo == NULL) { kfree(b); return -ENOMEM; }
        }
        f = fd_spegni();
        if (fd < FD_N(p)) {                     /* another thread did it */
            fd_riaccendi(f);
            kfree(b);
            if (nuovo) kfree(nuovo);
            break;
        }
        if (t->ind == NULL || t->n_blocchi == t->ind->posti) {
            if (nuovo == NULL || nuovo->posti <= t->n_blocchi) {
                fd_riaccendi(f);                /* the directory grew under us: again */
                kfree(b);
                if (nuovo) kfree(nuovo);
                continue;
            }
            for (i = 0; i < t->n_blocchi; i++) nuovo->blocco[i] = t->ind->blocco[i];
            nuovo->prima = t->ind;              /* kept until the process ends */
            t->ind = nuovo;
            nuovo  = NULL;
        }
        t->ind->blocco[t->n_blocchi] = b;
        t->n_blocchi++;
        fd_riaccendi(f);
        if (nuovo) kfree(nuovo);                /* not needed after all */
    }
    return 0;
}

/* The lowest free number from `da` up, ALREADY TAKEN: FD_SERVIZIO, flags 0,
 * until the caller writes what it is. A caller that then fails gives it back
 * with FD_UNUSED and fd_rilasciato, as before. */
int fd_libero(Process *p, int da)
{
    FdTabella *t = p->fdt;
    int        i, inizio;
    uint32_t   f;

    if (da < 0) da = 0;
    for (;;) {
        int cresci = -1;

        f = fd_spegni();
        inizio = ((uint32_t)da < t->libero_da) ? (int)t->libero_da : da;
        for (i = inizio; ; i++) {
            /* ! the limit holds inside the blocks already there too: a limit
             * of 40 lowered by setrlimit is under the first block of 128 */
            if ((uint32_t)i >= t->limite) { fd_riaccendi(f); return -EMFILE; }
            if (i == FD_IPC) continue;          /* the mailbox's number, see MAX_FD */
            if (i >= FD_N(p)) { cresci = i; break; }
            if (FDV(p, i).type == FD_UNUSED) {
                FDV(p, i).type        = FD_SERVIZIO;
                FDV(p, i).flags       = 0;
                FDV(p, i).offset      = 0;
                FDV(p, i).inode       = 0;
                FDV(p, i).driver_data = NULL;
                if (inizio == (int)t->libero_da) t->libero_da = (uint32_t)i;
                fd_riaccendi(f);
                return i;
            }
        }
        fd_riaccendi(f);
        {
            int r = fd_assicura(p, cresci);    /* kmalloc: not with interrupts off */
            if (r < 0) return r;
        }
    }
}

void fd_rilasciato(Process *p, int fd)
{
    if (fd >= 0 && (uint32_t)fd < p->fdt->libero_da) p->fdt->libero_da = (uint32_t)fd;
}

static void proc_chiudi_fd(Process *p)
{
    int fd;

    for (fd = 0; fd < FD_N(p); fd++) {
        switch (FDV(p, fd).type) {
            case FD_FILE:
                vfs_close_di((int)FDV(p, fd).inode, p->fdt);
                break;
            case FD_PIPE_R:
                pipe_chiudi_lettore_locked((int)FDV(p, fd).inode);
                break;
            case FD_PIPE_W:
                pipe_chiudi_scrittore_locked((int)FDV(p, fd).inode);
                break;

            /* ! I PTY MANCAVANO, ED E' LA CORREZIONE DEL 14 SETTEMBRE 2026.
             * Il `default` qui sotto diceva «stdin/stdout/stderr e i driver:
             * niente da fare», e per la console e' vero — non c'e' niente da
             * rilasciare. Ma i tre descrittori di una shell che gira dentro
             * una sessione remota NON sono la console: SONO UN PTY, e un pty
             * e' una risorsa contata, quattro in tutto su questa macchina.
             *
             * ! IL PROCESSO NON PUO' CHIUDERLI DA SOLO: sys_close rifiuta i
             * descrittori 0, 1 e 2 apposta. Se non li rilascia chi lo smonta,
             * non li rilascia nessuno.
             *
             * ! E IL SINTOMO NON NOMINAVA I PTY. telnetd apriva una sessione,
             * la shell usciva regolarmente con codice 0, telnetd scriveva
             * «sessione chiusa» — tutto in ordine. Alla QUINTA connessione:
             * «niente pty libero», e da li' in poi la macchina accettava le
             * connessioni senza servirle. Da fuori sembrava che la rete si
             * fosse piantata. */
            case FD_PTY_M:
                pty_chiudi_locked((int)FDV(p, fd).inode, 1);
                break;
            case FD_PTY_S:
                pty_chiudi_locked((int)FDV(p, fd).inode, 0);
                break;
            case FD_SHM:            /* memory that is a descriptor (0.358) */
                shmfd_chiudi_locked((int)FDV(p, fd).inode);
                break;
            case FD_INOTIFY:        /* 0.373 */
                inotify_chiudi_locked((int)FDV(p, fd).inode);
                break;
            case FD_EVENTFD:        /* 0.386 */
                eventfd_chiudi_locked((int)FDV(p, fd).inode);
                break;
            case FD_UNIX_PRESA:     /* 0.382 */
                unixn_chiudi_locked((int)FDV(p, fd).inode);
                break;
            case FD_UNIX:           /* its two pipes (0.358) */
                pipe_chiudi_lettore_locked((int)FDV(p, fd).inode);
                pipe_chiudi_scrittore_locked((int)FDV(p, fd).inode2);
                break;

            default:
                continue;   /* stdin/stdout/stderr e i driver: niente da fare */
        }
        FDV(p, fd).type        = FD_UNUSED;
        FDV(p, fd).inode       = 0;
        FDV(p, fd).driver_data = NULL;
    }
}

/* Copia stringa (no libc) */
static void str_copy(char *dst, const char *src, uint32_t max)
{
    uint32_t i = 0;
    while (i < max - 1 && src[i]) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

/* =============================================================================
 * idle_task_fn — Funzione del task idle
 * Eseguita solo quando nessun altro processo è READY.
 * ============================================================================= */
/* ! WHO IS WOKEN WHILE NOBODY RUNS STARTS NOW (0.406). The interrupt that wakes
 * a process leaves `cambia` to the one running, which looks at it on its way
 * to ring 3 - and the idle task never goes there. So it went back to hlt with
 * a READY process in the queue until the next tick: on an idle machine every
 * disk read, packet and key could sit on its ass for up to 10 ms, and the
 * busier the machine the faster it answered. Interrupts off, and off they stay
 * until hlt: no wake falls in between. */
static int ozio_cede(void)
{
    if (g_current == NULL || !g_current->cambia || sched_fermo()) return 0;
    g_current->cambia = 0;
    sched_yield();
    return 1;
}

static void idle_task_fn(void)
{
    for (;;) {
        /* Chi non ha niente da fare non tiene il kernel: con piu' processori
         * il lucchetto si lascia PRIMA di fermarsi, o gli altri restano
         * fuori finche' questo dorme. Con uno solo non fa niente. */
        /* ! LET GO WITH INTERRUPTS OFF, THEN sti; hlt (0.362, voce 117). With
         * "bkl_ozio(); hlt" an interrupt in between took the lock in its
         * handler, went back to ring 0 still holding it (bkl_esci lets go only
         * towards ring 3), and the processor slept on it until the next tick:
         * 10-60 ms, 40 times a second with four idle CPUs, while processor 0
         * waited for it deaf. sti holds interrupts off one more instruction. */
        __asm__ volatile ("cli" ::: "memory");
        /* ! NOT BEFORE g_smp_lavora: the extra processors are already in here
         * while cpu_n() still says 0 to everybody. g_current is then processor
         * 0's, and yielding for it switched on somebody else's stack: 6 boots
         * out of 8 dead with four processors, none with two (0.406). */
        if (g_smp_lavora && ozio_cede()) continue;
        bkl_ozio();
        __asm__ volatile ("sti; hlt" ::: "memory"); /* Risparmia CPU */
    }
}

/* =============================================================================
 * init_reaper_task — Kernel task "init" (PID 2)
 *
 * Scopo: raccogliere i processi ZOMBIE il cui genitore (ppid) e' gia'
 * morto o non chiamera' mai waitpid() — gli "orfani". Senza questo, ogni
 * processo terminato il cui genitore non esegue waitpid() (es. un servizio
 * in background, un driver che si schianta, o la shell che muore prima di
 * un figlio) occupa per sempre uno slot nel pool PCB,
 * fino al blocco totale del sistema.
 *
 * Meccanismo:
 * 1. proc_exit() re-parenta gli orfani a g_init_task->pid prima di
 *    passare allo stato ZOMBIE: se il padre originale e' gia' UNUSED/
 *    ZOMBIE, il nuovo ppid diventa quello di init.
 * 2. Questo task gira a PRIO_IDLE (uguale a idle, ma schedulato per
 *    primo tra i due): scansiona il pool, raccoglie tutti gli zombie con
 *    ppid == proprio PID, poi chiama sched_sleep per cedere la CPU e
 *    svegliarsi al prossimo tick (100ms). Non usa sched_block/unblock per
 *    semplicita': il reaper deve girare periodicamente comunque (per i
 *    casi in cui proc_exit e' gia' avvenuto prima che init fosse in
 *    esecuzione), non solo su segnale.
 * ============================================================================= */
/* 1 if a process with this pid exists and has not exited */
static int padre_vivo(uint32_t pid)
{
    Process *p = proc_get_by_pid(pid);     /* pids are unique (pcb_alloc) */

    return p != NULL && p->state != PROC_ZOMBIE;
}

static void init_reaper_task(void)
{
    uint32_t i;
    uint32_t giri = 0;      /* per la guardia dello heap, ogni 50 giri */

    for (;;) {
        for (i = 0; i < g_proc_posti; i++) {
            Process *p = PROC_POSTO(i);

            if (p->state != PROC_ZOMBIE) continue;

            /* ! A ZOMBIE NO LONGER NEEDS ITS PROGRAM (23 October 2026). The
             * executable stays open for loading on demand (exe_handle), and
             * proc_reap_zombie closed it only when the parent collected the
             * child - a shell does that at its next prompt, a service maybe
             * never. Meanwhile the program held its mount busy: `system
             * -unload` found a program that had exited, and the disk would
             * not come off. A zombie never runs again, so it never faults
             * again; once no thread of its group is alive either, the file
             * goes now. proc_reap_zombie finds exe_handle = -1 and skips it. */
            /* ! vfs_close SLEEPS ON THE VFS LOCK, and meanwhile the parent may
             * reap this zombie and its slot go to a new process (15/12/2026,
             * the .253: grep and pm lost their zones of libc.so). After each
             * sleep, the same pid still a zombie, or hands off. */
            {
                uint32_t chi = p->pid;

                if (p->exe_handle >= 0 && p->tgid == p->pid && proc_gruppo_vivi(p->tgid) == 0) {
                    int h = PROC_EXE_PRENDI(p);

                    p->n_vma = 0;
                    if (h >= 0) vfs_close(h);
                    if (p->pid != chi || p->state != PROC_ZOMBIE) continue;
                }
                if (p->n_zone && p->tgid == p->pid && proc_gruppo_vivi(p->tgid) == 0) {
                    zone_tutte_via(p);          /* the same, for its zones (0.371) */
                    if (p->pid != chi || p->state != PROC_ZOMBIE) continue;
                }
            }

            /* ! E ANCHE I FILI DI UN GRUPPO CHE NON C'E' PIU'. Un filo non e'
             * figlio di nessuno fuori dal suo gruppo (vedi proc_thread_crea e
             * sys_waitpid): se nessuno lo ha aspettato con thread_attendi, il
             * suo PCB non lo raccoglie nessuno. Finche' il gruppo e' vivo va
             * bene cosi' — e' un filo che si puo' ancora aspettare, ed e' quel
             * che fa anche Linux con un thread joinable — ma quando del gruppo
             * non resta nessun vivo, aspettare vuol dire aspettare per sempre,
             * e sono slot del pool persi uno per volta. */
            if (p->ppid == g_init_task->pid) {
                klog(LOG_DEBUG, "INIT: riassorbo orfano PID %u ('%s')",
                     p->pid, p->name);
                proc_reap_zombie(p);
            } else if (p->tgid == p->pid && p->ppid != 0 && !padre_vivo(p->ppid)) {
                /* ! THE PARENT DIED AFTER THE CHILD (23 October 2026). proc_exit
                 * hands a child to init only if its parent is ALREADY dead when
                 * the child exits; a zombie whose parent dies later kept a ppid
                 * nobody answers to, forever - and a zombie keeps its program
                 * open, so `umount /` (system -unload) could never succeed. The
                 * CQ60 had two: telnetd and sis.drv, children of the "sistema"
                 * task that had exited. */
                klog(LOG_DEBUG, "INIT: riassorbo PID %u ('%s'), il padre %u non c'e' piu'",
                     p->pid, p->name, p->ppid);
                proc_reap_zombie(p);
            } else if (p->tgid != p->pid && proc_gruppo_vivi(p->tgid) == 0) {
                klog(LOG_DEBUG, "INIT: riassorbo il filo %u di '%s', gruppo %u "
                     "esaurito", p->pid, p->name, p->tgid);
                proc_reap_zombie(p);
            }
        }
        /* ! E OGNI CINQUE SECONDI SI GUARDA LO HEAP DEL KERNEL, che e' la rete
         * che @DIF-PANIC chiedeva. kmalloc_verifica() cammina tutte le regioni
         * e controlla firma, misura e canarino di ogni blocco: se qualcuno ha
         * scritto oltre il proprio, si sa entro cinque secondi da quando l'ha
         * fatto — e si sa CHI l'aveva allocato — invece di scoprirlo mesi dopo
         * da un panic dentro kfree, dove del colpevole non c'e' piu' traccia.
         *
         * ! QUI E NON ALTROVE PERCHE' QUI SI PAGA MENO: init dorme il resto
         * del tempo e gira a priorita' idle, quindi la passata non toglie
         * niente a nessuno. Tace se va tutto bene (klog di DEBUG).
         *
         * ! E CHE init GIRI DAVVERO E' STATO MISURATO, non dato per buono:
         * 2200 giri in 2900 tick con la rete accesa (8 settembre 2026). La
         * prima misura diceva il contrario — «init si ferma al tick 26» — ed
         * era sbagliata: la sonda stampava a LOG_INFO, che dopo l'avvio non si
         * vede piu'. La riga spariva, non il processo. */
        if (++giri >= 50) {
            giri = 0;
            kmalloc_verifica();
        }

        sched_sleep(10);   /* cedi la CPU per ~100ms (10 tick a 100Hz) */
    }
}

/* =============================================================================
 * proc_create — Crea un nuovo processo
 *
 * name:           nome del processo
 * entry_point:    indirizzo virtuale della funzione entry
 * priority:       livello di priorità (PRIO_*)
 * is_kernel_task: 1 = task kernel (ring0), 0 = processo utente (ring3)
 *
 * Ritorna: puntatore al PCB, NULL se fallito
 * ============================================================================= */
/* Offset (in uint32_t, a partire da kernel_esp) dei campi EAX/ECX nello
 * stack iniziale costruito da proc_create — vedi il commento dettagliato
 * lì per la derivazione completa dell'ordine. */
#define PROC_STACK_OFF_EAX  11
#define PROC_STACK_OFF_ECX  10
#define PROC_STACK_OFF_EDI  4       /* a 64 bit: RDI, il primo argomento */

void proc_set_entry(Process *proc, vaddr_t entry_point, vaddr_t user_stack_top)
{
    /* Lo stack costruito da proc_create ha, a partire da kernel_esp,
     * l'ordine: GS, FS, ES, DS, EDI, ESI, EBP, ESP(dummy), EBX, EDX,
     * ECX, EAX, EFLAGS, ret_addr — quindi EAX e' a sp[11] e ECX a
     * sp[10] a partire da kernel_esp. */
    uintptr_t *sp = (uintptr_t *)proc->kernel_esp;
    sp[PROC_STACK_OFF_EAX] = entry_point;
    sp[PROC_STACK_OFF_ECX] = user_stack_top;

    /* NON si sovrascrive proc->user_stack_top (kernel 0.125).
     *
     * I due valori sembrano la stessa cosa e non lo sono:
     *   - l'argomento qui e' l'ESP INIZIALE, cioe' il top meno
     *     l'allineamento a 16 byte e meno l'eventuale argv gia' impilato
     *     da sys_spawn;
     *   - proc->user_stack_top e' il TOP della regione di stack, che
     *     elf_load ha gia' scritto ed e' il riferimento da cui si
     *     calcolano quanto stack e' impegnato e quanto riservato.
     *
     * Sovrascrivendolo, quei calcoli sbagliavano di 16 byte e /bin/stack
     * riportava 7K impegnati e 255K riservati invece di 8K e 256K: un
     * errore piccolo ma che rendeva i numeri incoerenti con le costanti
     * dichiarate in sched.h, cioe' esattamente cio' che quel programma
     * serve a verificare. L'ESP iniziale vive gia' nello slot ECX del
     * contesto salvato qui sopra e non ha bisogno di un secondo posto. */
}

/* =============================================================================
 * proc_prepara_fork — the kernel stack of a child of fork (0.313, voce 33)
 *
 * The child does not start at an entry point: it comes back from the same
 * int 0x80 as its parent, with the same registers, and 0 in EAX/RAX. So the
 * top of its kernel stack is a copy of the parent's InterruptFrame, and
 * under it the frame context_switch wants (the same shape proc_create builds:
 * see there), whose return address is proc_entry_stub_fork and whose EAX is
 * the address of that copy. The stub lets go of the kernel lock, as the
 * other stub does, and leaves through the copy as the syscall would have.
 * ============================================================================= */
void proc_prepara_fork(Process *figlio, const InterruptFrame *f)
{
    extern void proc_entry_stub_fork(void);
    uintptr_t      *sp;
    InterruptFrame *copia;

    copia  = (InterruptFrame *)(uintptr_t)(figlio->kernel_stack_top - sizeof(InterruptFrame));
    *copia = *f;
    FR_RET(copia) = 0;                      /* fork() is 0 in the child */

    sp = (uintptr_t *)copia;
    *(--sp) = IN_NUMERO(proc_entry_stub_fork);  /* ret of context_switch */
    *(--sp) = 0x00000002;                   /* EFLAGS: IF off, the stub irets */
    *(--sp) = IN_NUMERO(copia);             /* EAX: where the stub finds the frame */
    *(--sp) = 0;                            /* ECX */
    *(--sp) = 0;                            /* EDX */
    *(--sp) = 0;                            /* EBX */
    *(--sp) = 0;                            /* ESP (popad skips it) */
    *(--sp) = 0;                            /* EBP */
    *(--sp) = 0;                            /* ESI */
    *(--sp) = 0;                            /* EDI */
    *(--sp) = GDT_KERNEL_DATA_SEL;          /* DS */
    *(--sp) = GDT_KERNEL_DATA_SEL;          /* ES */
    *(--sp) = 0;                            /* FS */
    *(--sp) = 0;                            /* GS */
    figlio->kernel_esp = IN_NUMERO(sp);
}

Process *proc_create(const char *name, vaddr_t entry_point,
                     uint32_t priority, int is_kernel_task)
{
    Process  *proc;
    vaddr_t   kstack;

    /* Alloca PCB */
    proc = pcb_alloc();
    if (proc == NULL) {
        klog(LOG_ERROR, "SCHED: PCB pool esaurito!");
        return NULL;
    }

    /* PID: given by pcb_alloc, with interrupts off */
    proc->ppid = g_current ? g_current->pid : 0;

    /* ! OGNI PROCESSO E' CAPOGRUPPO DI SE STESSO, e i descrittori sono i suoi.
     * Con queste due righe tutto il kernel che non sa niente di fili continua
     * a funzionare: `fdt` punta a `fds`, `tgid` vale `pid`, e le condizioni
     * «sono un filo?» sono false dappertutto senza un solo caso speciale. */
    proc->tgid       = proc->pid;
    proc->pgid       = proc->sid = proc->pid;   /* fork and spawn copy the parent's */
    proc->tty        = 0;
    proc->exec_fatta = proc->gruppo_ultimo = 0;
    proc->fdt        = &proc->fdt_mia;
    proc->cwdt       = proc->cwd;
    proc->radice[0]  = '\0';
    proc->radicet    = proc->radice;
    proc->filo_posto = 0;
    proc->umask = 022u;                 /* the first process's; fork and spawn copy */

    /* The first block of descriptors (0.281): 0, 1 and 2 must exist before
     * anyone writes them. */
    if (fd_tabella_crea(&proc->fdt_mia) < 0) {
        klog(LOG_ERROR, "SCHED: niente memoria per i descrittori del PID %u", proc->pid);
        fd_tabella_libera(&proc->fdt_mia);
        proc->state = PROC_UNUSED;
        return NULL;
    }

    /* Nome */
    str_copy(proc->name, name, PROCESS_NAME_LEN);
    proc->nel_kernel = is_kernel_task ? 1 : 0;

    /* Nessuna immagine su file finche' non ne carica una elf_load: -1 e
     * non 0, perche' 0 e' un handle VFS legittimo e chiuderlo per errore
     * chiuderebbe il file di qualcun altro. */
    proc->exe_handle = -1;
    proc->exe_chiave_ok = 0;
    proc->n_vma      = 0;

    /* Stato x87 di partenza. pcb_alloc ha azzerato il PCB, e zero NON e'
     * uno stato valido per FRSTOR: la parola di controllo a zero smaschera
     * tutte le eccezioni di virgola mobile e i tag dicono che tutti gli
     * otto registri contengono un valore buono. Il primo processo a
     * toccare la FPU prenderebbe un'eccezione senza aver fatto niente. */
    fpu_init_state(proc->fpu_state);

    /* Priorità e quantum */
    if (priority > PRIO_MAX) priority = PRIO_NORMAL;
    proc->priority      = priority;
    proc->quantum       = quantum_table[priority];
    proc->quantum_total = quantum_table[priority];

    /* Allocazione stack kernel: 128KB = 32 pagine PMM contigue, mappate
     * con identity mapping nella page directory del kernel.
     *
     * ! DALLA FASCIA KERNEL, e questo e' il caso in cui sbagliare costa
     * di piu' di tutti. Lo stack kernel di un processo viene usato dalla
     * CPU al suo indirizzo fisico (e' quello che finisce in TSS.ESP0)
     * nell'istante esatto in cui arriva un interrupt mentre gira QUEL
     * processo, cioe' con la SUA page directory caricata. Uno stack
     * allocato sopra USER_SPACE_BASE non sarebbe mappato li' dentro: il
     * page fault avverrebbe durante la commutazione di stack, prima che
     * una sola istruzione del kernel possa dire cosa e' successo — e il
     * fault handler, per gestirlo, avrebbe bisogno dello stesso stack.
     * Triplo fault, macchina che si riavvia, nessuna diagnostica.
     *
     * pmm_alloc_pages_kernel fa in un colpo la ricerca di pagine contigue
     * che prima si faceva a mano allocando e ributtando. */

    /* 0.315: programs and their threads in the window (see «THE STACKS IN
     * THE WINDOW»); the kernel's own tasks - a dozen - stay in the kernel
     * zone: the idle task of another processor gets its stack top through
     * the 32-bit start-up (sched_cpu_prepara), before long mode */
    if (paging_pile_base() != 0 && !is_kernel_task) {
        kstack = pila_nuova();
    } else {
        uint32_t npages = KERNEL_STACK_SIZE / PAGE_SIZE;

        kstack = pmm_alloc_pages_kernel(npages);

if (kstack) {
            PDE *kpd = paging_get_kernel_directory();

for (uint32_t pi = 0; pi < npages; pi++) {
                uint32_t pa = kstack + pi * PAGE_SIZE;
                paging_map_page(kpd, pa, pa, PG_PRESENT | PG_WRITABLE);
            }

/* Invalida il TLB: le nuove entry di page table potrebbero
             * non essere visibili senza un reload di CR3. */
            write_cr3(read_cr3());

}
    }
    if (kstack == 0) {
        klog(LOG_ERROR, "SCHED: impossibile allocare stack kernel per PID %u", proc->pid);
        fd_tabella_libera(&proc->fdt_mia);
        proc->state = PROC_UNUSED;
        return NULL;
    }
    proc->kernel_stack_base = kstack;
    proc->kernel_stack_top  = kstack + KERNEL_STACK_SIZE;
    {   /* the measure (sched.h, «THE KERNEL STACKS ARE MEASURED») */
        uint32_t *w = (uint32_t *)(uintptr_t)kstack, i;

        for (i = 0; i < KERNEL_STACK_SIZE / 4u; i++) w[i] = PILA_SEGNO;
    }

    /* Page Directory */
    if (is_kernel_task) {
        /* I task kernel condividono la PD del kernel */
        proc->page_directory = paging_get_kernel_directory();
    } else {
        /* I processi utente hanno la loro PD (con kernel mappato) */
        proc->page_directory = paging_create_directory();
        if (proc->page_directory != NULL && spazio_registra(proc->page_directory) != 0) {
            paging_destroy_directory(proc->page_directory);
            proc->page_directory = NULL;
        }
        if (proc->page_directory == NULL) {
            pila_libera(kstack);
            fd_tabella_libera(&proc->fdt_mia);
            proc->state = PROC_UNUSED;
            return NULL;
        }

        /* NOTA: non allochiamo qui uno stack utente "placeholder" via
         * kmalloc(). elf_load() (chiamato subito dopo da chi crea questo
         * processo: kernel_main.c per la shell iniziale, sys_spawn() per
         * tutti gli altri) alloca SEMPRE il vero stack utente con
         * pmm_alloc_page()+paging_map_page() a un indirizzo virtuale
         * fisso (USER_SPACE_END - PAGE_SIZE - USER_STACK_SIZE) e
         * sovrascrive proc->user_stack_base/top con quei valori — un
         * eventuale kmalloc qui verrebbe scartato subito, perso per
         * sempre (64KB leak ad ogni processo creato). Restano a 0 finche'
         * elf_load() (o equivalente) non li imposta. */
        proc->user_stack_base  = 0;
        proc->user_stack_top   = 0;
        proc->user_stack_limit = 0;   /* 0 = nessuna riserva: niente crescita */
    }

    /* ==========================================================================
     * Costruisce lo stack iniziale del processo in modo che context_switch()
     * possa "riprendere" il processo come se avesse già salvato il contesto.
     *
     * Layout stack kernel iniziale (dal basso = ESP più alto):
     *
     *   kernel_stack_top - 4  : EFLAGS (IF=1)
     *   kernel_stack_top - 8  : entry_point (EIP)
     *   kernel_stack_top - 12 : CS
     *   kernel_stack_top - 16 : SS (se ring3)
     *   kernel_stack_top - 20 : user_esp (se ring3)
     *   ... pushad, pushfd (simulato da context_switch)
     *
     * Più semplice: costruiamo lo stack come lo lascerebbe context_switch
     * dopo aver salvato il contesto. Così quando faremo context_switch verso
     * questo processo, lui eseguirà il "ret" e tornerà a proc_entry_stub().
     * ========================================================================== */

    /* ! @EXOS-64: LA FORMA DI QUESTA PILA VALE PER I DUE KERNEL. Sono
     * quattordici parole larghe quanto un puntatore. A 32 bit le legge
     * context_switch.asm (i quattro segmenti, popad, eflags, il ritorno); a
     * 64 bit kernel/arch/x86_64/cambio64.asm le legge nello stesso ordine,
     * con R12..R15 al posto dei quattro segmenti. Chi cambia una riga qui
     * sotto la cambia per tutti e due: guardare quel file. */
    uintptr_t *sp = (uintptr_t *)proc->kernel_stack_top;

    /* Uno dei due trampolini (vedi context_switch.asm) riceve l'entry
     * point in EAX e, per i processi utente, lo user_esp in ECX —
     * valori ripristinati da popad subito prima del "ret" che salta
     * allo stub. Lo stub gestisce poi correttamente il primo avvio:
     * jmp diretto in ring0 per i task kernel, iret verso ring3 (con i
     * giusti selettori CS/SS/DS) per i processi utente. Senza questo
     * trampolino, il semplice "ret" verso entry_point eseguiva il
     * codice utente ancora in ring0, con CPL/selettori/stack sbagliati. */
    extern void proc_entry_stub_user(void);
    extern void proc_entry_stub_kernel(void);
    uintptr_t stub_addr = is_kernel_task
                        ? IN_NUMERO(proc_entry_stub_kernel)
                        : IN_NUMERO(proc_entry_stub_user);

    /* Stack iniziale compatibile con context_switch:
     * context_switch fa: pop gs, pop fs, pop es, pop ds, popad, popfd, ret
     * Quindi dobbiamo pushare nell'ordine inverso: */

    *(--sp) = stub_addr;                 /* ret address di context_switch */
    *(--sp) = 0x00000200;               /* EFLAGS: IF=1 */
    /* pushad va scritto nell'ordine EAX,ECX,EDX,EBX,ESP,EBP,ESI,EDI
     * (EAX per primo, EDI per ultimo): un vero pushad pusha
     * cronologicamente EAX,ECX,EDX,EBX,ESP,EBP,ESI,EDI, quindi EDI e'
     * l'ultimo pushato (il piu' vicino allo sp finale) e popad lo legge
     * per primo. Scrivendo a mano con *(--sp)=X, il primo assegnamento
     * finisce piu' in ALTO in memoria: per ottenere EDI il piu' basso
     * (cioe' l'ultimo letto da popad... ATTENZIONE: popad legge EDI per
     * PRIMO, quindi EDI deve essere il piu' BASSO, cioe' l'ULTIMO scritto
     * con *(--sp)=X). */
    *(--sp) = entry_point;              /* EAX: entry point (letto dallo
                                            stub appena dopo il ret) */
    *(--sp) = is_kernel_task ? 0 : proc->user_stack_top;  /* ECX: user esp
                                            (usato solo dallo stub utente) */
    *(--sp) = 0;                        /* EDX */
    *(--sp) = 0;                        /* EBX */
    *(--sp) = 0;                        /* ESP (dummy, popad lo ignora) */
    *(--sp) = proc->kernel_stack_top;   /* EBP */
    *(--sp) = 0;                        /* ESI */
    *(--sp) = 0;                        /* EDI */
    /* DS/ES/FS/GS: il restore fa "pop gs, pop fs, pop es, pop ds" (in
     * quest'ordine), quindi GS deve essere l'ultimo pushato (il piu'
     * vicino a kernel_esp, il primo letto). */
    *(--sp) = GDT_KERNEL_DATA_SEL;       /* DS (pushato per primo, letto
                                            per ultimo da "pop ds") */
    *(--sp) = GDT_KERNEL_DATA_SEL;       /* ES */
    *(--sp) = 0x00000000;               /* FS */
    *(--sp) = 0x00000000;               /* GS (pushato per ultimo, letto
                                            per primo da "pop gs") */

    proc->kernel_esp = IN_NUMERO(sp);

    /* File descriptors: 0=stdin, 1=stdout, 2=stderr vuoti per ora */
    FDV(proc, 0).type = FD_STDIN;
    FDV(proc, 1).type = FD_STDOUT;
    FDV(proc, 2).type = FD_STDERR;

    /* Timing */
    proc->created_tick = g_ticks;

    /* Stato iniziale:
     * - kernel task (is_kernel_task=1): READY subito, entry point reale passato.
     * - processo utente con entry=0: BLOCKED — il chiamante deve fare elf_load()
     *   e proc_set_entry() prima di chiamare proc_set_ready(). In questo modo
     *   il loader ELF può girare con interrupt abilitati (necessario per il
     *   driver FDC e per i delay basati su g_ticks) senza rischiare che lo
     *   scheduler salti al processo prima che entry point e stack siano pronti.
     * - processo utente con entry!=0 (es. sys_spawn dopo elf_load): READY subito. */
    /* where it may run: the creator's set (0.319, voce 92) */
    if (!is_kernel_task) sched_aff_eredita(proc, g_current, 0);

    if (is_kernel_task || entry_point != 0) {
        uintptr_t fl = coda_chiudi();

        proc->state = PROC_READY;
        runq_add(proc);
        coda_riapri(fl);
    } else {
        /* ! NASCENTE, NON BLOCCATO: vedi ProcState in sched.h. Un bloccato lo
         * sveglia chiunque conosca il suo PID, e qui il PID c'e' gia' mentre
         * entry point e stack ancora no. */
        proc->state  = PROC_NASCENTE;
        proc->next   = NULL;   /* non in run queue: runq_remove deve sapere */
        proc->prev   = NULL;
    }
    g_proc_count++;   /* incrementato UNA sola volta */

    klog(LOG_INFO, "SCHED: processo creato PID=%u '%s' entry=0x%08x prio=%u %s",
         proc->pid, proc->name, entry_point, priority,
         is_kernel_task ? "(kernel)" : "(user)");

    return proc;
}

/* =============================================================================
 * proc_set_ready — Porta un processo dallo stato BLOCKED/creato a READY
 *
 * Permette di creare un processo "sospeso" e avviarlo solo quando e'
 * completamente inizializzato (entry point impostato, ELF caricato, ecc.)
 * senza dover tenere gli interrupt disabilitati durante la preparazione.
 *
 * Uso tipico in kernel_main.c:
 *   proc = proc_create(..., entry=0, ...);   // crea BLOCKED
 *   elf_load(...);                           // carica con IRQ attivi
 *   proc_set_entry(proc, ...);              // imposta entry point reale
 *   proc_set_ready(proc);                   // ora schedulabile
 * ============================================================================= */
/* =============================================================================
 * THE PRIORITY CHANGED WHILE A PROCESS LIVES (0.377, voce 143 D8; the user:
 * yes to the setpriority syscall, for the "Priorita'" of Gestione risorse)
 *
 * The run queues are one per class, and runq_remove reads the class from
 * the process: so a thread in a queue (next != NULL, the running one too)
 * leaves its queue with the OLD class and goes into the new one. Every
 * thread of the group, as Windows' task manager does for a program.
 * ============================================================================= */
void proc_priorita_gruppo(Process *p, uint32_t prio)
{
    uint32_t i, tgid;

    if (p == NULL || prio > PRIO_HIGH) return;
    tgid = p->tgid;
    interrupts_disable();
    for (i = 0; i < g_proc_posti; i++) {
        Process *q = PROC_POSTO(i);
        int      in_coda;

        if (q->state == PROC_UNUSED || q->state == PROC_ZOMBIE || q->tgid != tgid) continue;
        if (q->priority == prio) continue;
        in_coda = q->next != NULL;
        if (in_coda) runq_remove(q);
        q->priority      = prio;
        q->quantum_total = quantum_table[prio];
        if (q->quantum > q->quantum_total) q->quantum = q->quantum_total;
        if (in_coda) runq_add(q);
    }
    interrupts_enable();
}

void proc_set_ready(Process *proc)
{
    uintptr_t fl;

    if (proc == NULL) return;
    /* the look at the state, its change and the queue are one thing: a wake
     * in between would queue the same process twice (0.408) */
    fl = coda_chiudi();
    if (proc->state == PROC_READY) { coda_riapri(fl); return; }
    /* ! A DRIVER STARTED BY A PROGRAM GETS PRIO_HIGH TOO (0.280, 26 October
     * 2026), as those of the boot do (kernel_main.c). netdetect starts
     * e1000.drv with spawn, and it got PRIO_NORMAL: under the MariaDB stress
     * test it took turns with seventy server threads, and the card's receive
     * ring overflowed (42 thousand frames lost in ten minutes). Only here,
     * at the first start: the process is in no run queue yet, so the
     * priority can change without moving it (runq_remove reads it). Its
     * threads inherit it (proc_thread_crea). */
    /* 0.377: < HIGH, not == NORMAL - a driver started from a shell under
     * nice inherits LOW or IDLE (sys_spawn), and a driver must not starve */
    if (proc->state == PROC_NASCENTE && proc->is_driver && proc->priority < PRIO_HIGH) {
        proc->priority      = PRIO_HIGH;
        proc->quantum       = quantum_table[PRIO_HIGH];
        proc->quantum_total = quantum_table[PRIO_HIGH];
    }
    proc->state = PROC_READY;
    runq_add(proc);
    coda_riapri(fl);
    klog(LOG_DEBUG, "SCHED: PID %u '%s' -> READY", proc->pid, proc->name);
}

/* =============================================================================
 * sched_pick_next — Sceglie il prossimo processo da eseguire
 *
 * Algoritmo:
 *   1. Scorre le run queue dall'alta alla bassa priorità
 *   2. Prende il primo processo READY nella coda più alta
 *   3. Avanza il puntatore della coda (round-robin)
 *   4. Se nessuno è READY, usa idle_task
 * ============================================================================= */
/* =============================================================================
 * Chi puo' girare su QUESTO processore (tappa 3 dell'SMP, 0.246)
 *
 * Con un processore solo: tutti, e la funzione e' un confronto. Con piu':
 *
 *   - l'ozio di un processore gira solo li' (cpu_fissa): e' la sua pila;
 *   - i compiti del kernel girano solo sul processore d'avvio. Non escono mai
 *     verso un programma, quindi terrebbero il lucchetto del kernel per tutto
 *     il loro tempo: su un secondo processore non darebbero niente;
 *   - two threads of the same address space run together since 0.321
 *     (voce 92 b, stage 4): whoever takes away or changes a page (munmap,
 *     mprotect, copy-on-write, the swap) sends a message to every processor
 *     running that space, which drops its TLB, and waits until all of them
 *     have (smp_tlb_spazio in smp.c). Up to 0.320 a program with several
 *     threads used one processor at a time.
 * ========================================================================== */
/* =============================================================================
 * AFFINITY AND RESERVATIONS (0.319, voce 92: the user, 7/11/2026: the kernel
 * "must be able to send given processes to a given core, and multithreaded
 * software must use all the cores available except those given or reserved
 * to a given process")
 *
 *   affinity     per thread, Process.aff: the processor numbers it may run
 *                on (NULL = all). sched_setaffinity, pthread_setaffinity_np,
 *                the `cpu` command.
 *   reservation  per processor, g_riserva: the tgid it belongs to. Nobody
 *                else runs there, and the owner's threads are sent there
 *                (their affinity becomes its reserved processors). Root
 *                only. Processor 0 cannot be reserved: it is the one that
 *                runs the kernel's own tasks and the devices' interrupts.
 *
 * Numbers are cpu_n()'s: 0 the boot processor, then in the order they began
 * to work (hwinfo shows each one's). Everything below runs inside the
 * kernel, with its lock: the scheduler of another processor reads these
 * tables only holding it too.
 * ========================================================================== */
static int sched_riservata_a(uint32_t tgid);

static int aff_ha(const Process *p, uint32_t c)
{
    if (p->aff == NULL) return 1;
    if (c / 32u >= p->aff_parole) return 0;
    return (int)((p->aff[c / 32u] >> (c % 32u)) & 1u);
}

/* A processor this thread could use: at work, and not reserved to another
 * group. */
static int aff_utile(uint32_t tgid, uint32_t c)
{
    return c < smp_al_lavoro() && (c >= g_cpu_posti || g_riserva[c] == 0 || g_riserva[c] == tgid);
}

static void aff_togli(Process *p)
{
    if (p->aff) kfree(p->aff);
    p->aff = NULL;
    p->aff_parole = 0;
}

/* Sets p's affinity to `src` (parole words), keeping only the usable
 * processors. 0 = done; -EINVAL if none would be left (as Linux does), the
 * old affinity untouched; -ENOMEM. A set covering every usable processor
 * becomes NULL. */
static int32_t aff_metti(Process *p, const uint32_t *src, uint32_t parole)
{
    uint32_t  n = smp_al_lavoro(), w = (n + 31u) / 32u, c, usate = 0, tutte = 1;
    uint32_t *nuova;

    nuova = (uint32_t *)kmalloc(w * sizeof(uint32_t));
    if (nuova == NULL) return -ENOMEM;
    for (c = 0; c < w; c++) nuova[c] = 0;
    for (c = 0; c < n; c++) {
        int vuole = c / 32u < parole && ((src[c / 32u] >> (c % 32u)) & 1u);

        if (!aff_utile(p->tgid, c)) continue;
        if (vuole) { nuova[c / 32u] |= 1u << (c % 32u); usate++; }
        else tutte = 0;
    }
    if (usate == 0) { kfree(nuova); return -EINVAL; }
    aff_togli(p);
    if (tutte && !sched_riservata_a(p->tgid)) { kfree(nuova); return 0; }
    p->aff = nuova;
    p->aff_parole = w;
    return 0;
}

/* Does this group own a reserved processor? */
static int sched_riservata_a(uint32_t tgid)
{
    uint32_t c;

    for (c = 0; c < g_cpu_posti; c++) if (g_riserva[c] == tgid) return 1;
    return 0;
}

/* Called by proc_create for every new process (`intera` = 0: the creator's
 * set less the processors reserved to someone else; none left = anywhere)
 * and by the thread code once the thread has its tgid (`intera` = 1: the
 * creating thread's set, whole). */
void sched_aff_eredita(Process *figlio, const Process *da, int intera)
{
    aff_togli(figlio);
    if (da == NULL || da->aff == NULL) return;
    if (intera) {
        uint32_t *c = (uint32_t *)kmalloc(da->aff_parole * sizeof(uint32_t)), i;

        if (c == NULL) return;
        for (i = 0; i < da->aff_parole; i++) c[i] = da->aff[i];
        figlio->aff = c;
        figlio->aff_parole = da->aff_parole;
        return;
    }
    (void)aff_metti(figlio, da->aff, da->aff_parole);  /* -EINVAL: stays anywhere */
}

/* The process to act on: 0 = the caller; another only if the same user
 * or root. NULL with *err set otherwise. */
static Process *aff_bersaglio(uint32_t pid, int32_t *err)
{
    Process *io = g_current, *p = pid ? proc_get_by_pid(pid) : io;

    if (p == NULL || p->state == PROC_UNUSED || p->state == PROC_ZOMBIE) { *err = -ESRCH; return NULL; }
    if (io && io->uid != 0 && p->uid != io->uid) { *err = -EPERM; return NULL; }
    return p;
}

/* sched_getaffinity: fills dst (parole words) with where pid may run (the
 * usable processors when it has no set). Returns the words a full answer
 * needs, or -errno. */
int32_t sched_aff_leggi(uint32_t pid, uint32_t *dst, uint32_t parole)
{
    int32_t  err = 0;
    Process *p = aff_bersaglio(pid, &err);
    uint32_t n = smp_al_lavoro(), c;

    if (p == NULL) return err;
    for (c = 0; c < parole; c++) dst[c] = 0;
    for (c = 0; c < n && c / 32u < parole; c++)
        if (aff_utile(p->tgid, c) && aff_ha(p, c)) dst[c / 32u] |= 1u << (c % 32u);
    return (int32_t)((n + 31u) / 32u);
}

int32_t sched_aff_scrivi(uint32_t pid, const uint32_t *src, uint32_t parole)
{
    int32_t  err = 0;
    Process *p = aff_bersaglio(pid, &err);

    if (p == NULL) return err;
    return aff_metti(p, src, parole);
}

/* Every thread of group `tgid` to the processors reserved to it (or, with
 * none left, anywhere). */
static void riserva_applica(uint32_t tgid)
{
    uint32_t n = smp_al_lavoro(), w = (n + 31u) / 32u, c, i;
    uint32_t *m = (uint32_t *)kmalloc(w * sizeof(uint32_t));
    int       qualcuna = 0;

    if (m == NULL) return;
    for (c = 0; c < w; c++) m[c] = 0;
    for (c = 0; c < n && c < g_cpu_posti; c++)
        if (g_riserva[c] == tgid) { m[c / 32u] |= 1u << (c % 32u); qualcuna = 1; }
    for (i = 0; i < g_proc_posti; i++) {
        Process *p = PROC_POSTO(i);

        if (p->state == PROC_UNUSED || p->state == PROC_ZOMBIE || p->tgid != tgid) continue;
        if (qualcuna) (void)aff_metti(p, m, w);
        else aff_togli(p);
    }
    kfree(m);
}

/* Reserves processor `cpu` to the group of `pid` (root). */
int32_t sched_riserva(uint32_t pid, uint32_t cpu)
{
    Process *io = g_current, *p;

    if (io && io->uid != 0) return -EPERM;
    if (cpu == 0 || cpu >= smp_al_lavoro() || cpu >= g_cpu_posti) return -EINVAL;
    p = pid ? proc_get_by_pid(pid) : io;
    if (p == NULL || p->state == PROC_UNUSED || p->state == PROC_ZOMBIE) return -ESRCH;
    if (p->nel_kernel) return -EINVAL;
    if (g_riserva[cpu] != 0 && g_riserva[cpu] != p->tgid) return -EBUSY;
    g_riserva[cpu] = p->tgid;
    riserva_applica(p->tgid);
    klog(LOG_INFO, "SCHED: processore %u riservato a PID %u (%s)", cpu, p->tgid, p->name);
    return 0;
}

/* Gives processor `cpu` back to everybody (root). Its owner's threads go
 * back to its other reserved processors, or anywhere. */
int32_t sched_libera(uint32_t cpu)
{
    Process *io = g_current;
    uint32_t chi;

    if (io && io->uid != 0) return -EPERM;
    if (cpu >= g_cpu_posti) return -EINVAL;
    chi = g_riserva[cpu];
    if (chi == 0) return 0;
    g_riserva[cpu] = 0;
    riserva_applica(chi);
    klog(LOG_INFO, "SCHED: processore %u di nuovo di tutti (era di PID %u)", cpu, chi);
    return 0;
}

/* The owner of each working processor, 0 = nobody: up to `quanti`.
 * Returns how many processors work. */
uint32_t sched_riserve(uint32_t *dst, uint32_t quanti)
{
    uint32_t n = smp_al_lavoro(), c;

    for (c = 0; c < quanti; c++) dst[c] = (c < n && c < g_cpu_posti) ? g_riserva[c] : 0;
    return n;
}

uint32_t sched_cpu_qui(void) { return cpu_n(); }

int sched_puo_su(const Process *p, uint32_t c)
{
    return aff_utile(p->tgid, c) && aff_ha(p, c);
}

/* A group that ends gives its processors back (proc_reap_zombie). */
static void riserve_del_gruppo_finito(uint32_t tgid)
{
    uint32_t c;

    for (c = 0; c < g_cpu_posti; c++)
        if (g_riserva[c] == tgid) {
            g_riserva[c] = 0;
            klog(LOG_INFO, "SCHED: processore %u di nuovo di tutti (PID %u finito)", c, tgid);
        }
}

/* Sta eseguendo, adesso, su un processore che non e' questo? */
static int sched_gira_altrove(const Process *p)
{
    return g_smp_lavora && p->state == PROC_RUNNING && p->cpu != cpu_n() &&
           g_corrente[p->cpu] == p;
}

static int sched_puo_qui(const Process *p)
{
    uint32_t me;

    if (!g_smp_lavora) return 1;
    me = cpu_n();
    if (p->cpu_fissa) return (uint32_t)(p->cpu_fissa - 1) == me;
    if (p->nel_kernel) return me == 0;
    /* 0.319, voce 92: a processor reserved to a process runs only its
     * threads; a thread runs only where its affinity says */
    if (g_riserva[me] != 0 && g_riserva[me] != p->tgid) return 0;
    if (!aff_ha(p, me)) return 0;
    /* ! TWO THREADS OF ONE SPACE MAY RUN TOGETHER (0.321, voce 92 b). Up to
     * 0.320 a thread did not start here while another thread of its
     * directory ran elsewhere: a page taken away on one processor stayed in
     * the other's TLB. Now whoever changes a translation of a space tells
     * every processor running it to drop its TLB, and waits (smp_tlb_spazio,
     * called by paging.c, paging64.c and pagine64.c). */
    return 1;
}

int sched_spazio_su(uint32_t c, const void *pd)
{
    const Process *q;

    if (c >= g_cpu_posti) return 0;
    q = g_corrente[c];
    return q != NULL && (const void *)q->page_directory == pd;
}

/* Lo spazio di indirizzamento `pd` e' in uso, adesso, su un ALTRO processore?
 * Lo chiede chi vorrebbe togliergli una pagina da fuori (lo scambio). */
int sched_spazio_altrove(const void *pd)
{
    uint32_t me, c;

    if (!g_smp_lavora) return 0;
    me = cpu_n();
    for (c = 0; c < g_cpu_posti; c++) {
        const Process *q = g_corrente[c];

        if (c != me && q != NULL && q->state == PROC_RUNNING &&
            (const void *)q->page_directory == pd) return 1;
    }
    return 0;
}

/* =============================================================================
 * WHO WAITS FOR THE USER GOES FIRST (0.386, the user 7 December 2026: "quando
 * avvio una applicazione o questa e' sotto carico tutto il resto
 * dell'interfaccia compreso il mouse inizia a muoversi a scatti" - QEMU,
 * VirtualBox and the .253 alike)
 *
 * The mouse goes IRQ12 -> kbd.drv (PRIO_HIGH) -> ipc_send -> wserver
 * (PRIO_NORMAL, a program like the others since August) -> the pointer,
 * drawn by wserver. Up to 0.385 a woken process only went into its queue:
 * the processor changed hands when the one running had used its whole
 * quantum (4 ticks, 40 ms) - kbd.drv too, high priority and all - and
 * wserver then waited its turn behind every thread of the program loading,
 * 40 ms each. Measured with tools/prova_latenza.sh (4 processors, 4
 * programs computing): from kbd.drv's message to wserver 15 ms typical,
 * 40 ms at worst; 5 us with nothing running.
 *
 *   - a READY process BEATS the running one with a higher priority, or with
 *     the same one and `spinta` against none (batte);
 *   - spinta: woken having used at most half its quantum (it was waiting,
 *     not computing); a whole quantum used takes it away. One that sleeps a
 *     moment after 40 ms of work gets none: no cheating with short sleeps;
 *   - who wakes a process that beats the one running HERE leaves `cambia`
 *     to it, and the change happens on the way back to ring 3
 *     (sched_uscita_ring3): at once, not at the end of the quantum;
 *   - every tick each processor looks whether one that beats its own is
 *     ready (c_e_migliore): a process woken on another processor gets one
 *     within 10 ms, not 40;
 *   - ! NOBODY STARVES: one READY for PRONTO_MAX ticks goes before all of
 *     its level, spinta included. Without it (prova_latenza.sh, one
 *     processor) three programs that read the disk woke with spinta at
 *     every turn and the fourth, which had not run yet, stood READY for
 *     ever - a SIGKILL could not end it in 15 s.
 * ========================================================================== */
#define PRONTO_MAX 10u      /* ticks: 100 ms */
static int batte(const Process *p, const Process *cur)
{
    if (p->priority != cur->priority) return p->priority > cur->priority;
    return p->spinta && !cur->spinta;
}

static int c_e_migliore(const Process *cur)
{
    int32_t prio;

    for (prio = PRIO_MAX; prio >= (int32_t)cur->priority; prio--) {
        Process *head = g_run_queue[prio];
        Process *p;

        if (head == NULL) continue;
        p = head;
        do {
            if (p->state == PROC_READY && batte(p, cur) && sched_puo_qui(p)) return 1;
            p = p->next;
        } while (p != head);
    }
    return 0;
}

/* a process just made READY by a wake: spinta, and `cambia` to the one
 * running here if it beats it. Interrupts off. */
static void sveglia_nota(Process *p)
{
    p->spinta = (uint8_t)(p->quantum * 2u >= p->quantum_total);
    if (g_current != NULL && g_current != p && batte(p, g_current) && sched_puo_qui(p))
        g_current->cambia = 1;
}

static Process *sched_pick_next(void)
{
    int32_t prio;

    for (prio = PRIO_MAX; prio >= PRIO_IDLE; prio--) {
        Process *head = g_run_queue[prio];
        if (head == NULL) continue;

        /* 0.386: who has been ready too long first, then who waited for
         * something (spinta); the queue's turn does not move for them */
        Process *p = head;
        do {
            if (p->state == PROC_READY && g_ticks - p->pronto_dal >= PRONTO_MAX &&
                sched_puo_qui(p)) return p;
            p = p->next;
        } while (p != head);
        do {
            if (p->state == PROC_READY && p->spinta && sched_puo_qui(p)) return p;
            p = p->next;
        } while (p != head);

        /* Scansiona la coda circolare cercando un processo READY */
        p = head;
        do {
            if (p->state == PROC_READY && sched_puo_qui(p)) {
                /* Avanza la testa della coda (round-robin) */
                g_run_queue[prio] = p->next;
                return p;
            }
            p = p->next;
        } while (p != head);
    }

    /* Nessun processo READY: usa idle */
    return g_idle_task;
}

/* =============================================================================
 * sched_switch_to — Esegue il context switch verso un processo
 * ============================================================================= */
static void sched_switch_to(Process *next)
{
    Process *prev = g_current;

    if (next == prev) return;   /* Stesso processo, nessun switch */

    /* CR0.WP goes with no process (0.313): a kernel write that turned it off
     * for the one leaving must not cover the writes of the one coming */
    paging_wp_rimetti();

    /* Aggiorna stato */
    if (prev->state == PROC_RUNNING) {
        prev->state = PROC_READY;
        prev->pronto_dal = g_ticks;
    }
    next->state   = PROC_RUNNING;
    next->quantum = next->quantum_total;    /* Ricarica quantum */
    next->cpu     = (uint8_t)cpu_n();

    g_corrente[cpu_n()] = next;     /* interrupts off here */
    g_switch_count++;

    /* Aggiorna ESP0 nel TSS (stack kernel per ring3→ring0 transition) */
    gdt_set_kernel_stack(next->kernel_stack_top);

    /* E il thread pointer: il descrittore che i processi tengono in GS
     * punta al blocco TLS di CHI sta per girare. Zero per chi non ne ha —
     * vedi Process.tls_tp e gdt_set_tls_base(). Va fatto qui, accanto
     * all'ESP0, perche' sono le due sole cose che dipendono dal processo e
     * non viaggiano nei registri salvati da context_switch. */
    gdt_set_tls_base(next->tls_tp);

    /* The I/O bitmap (0.324): the ports of the one leaving closed, those of
     * the one coming open if it asked (SYS_IOPORT_DIRETTO). One comparison
     * when neither has any. */
    ioport_mappa_per(next);

    klog(LOG_DEBUG, "SCHED: switch PID %u -> PID %u (tick=%u)",
         prev->pid, next->pid, g_ticks);

    /* Coprocessore x87: lo stato NON e' nei registri che salva
     * context_switch, quindi va spostato qui, in C, prima di cambiare
     * stack. Salvare sempre invece di usare lo switch pigro (CR0.TS piu'
     * un handler di #NM che ripristina solo a chi la FPU la usa davvero)
     * e' una scelta: a 100 tick al secondo sono ~200 cicli ogni 10 ms,
     * cioe' niente, e in cambio non c'e' un proprietario della FPU da
     * tenere aggiornato quando un processo muore — che e' il modo in cui
     * lo switch pigro si sbaglia.
     *
     * L'ordine conta: FNSAVE azzera la FPU dopo aver salvato, quindi il
     * ripristino del prossimo deve venire dopo il salvataggio del
     * precedente. Chi torna qui piu' tardi trova il proprio stato gia'
     * ricaricato da chi lo ha risvegliato. */
    fpu_save(prev->fpu_state);
    fpu_restore(next->fpu_state);

    /* Context switch ASM: salva ESP di prev, carica ESP di next */
    context_switch(&prev->kernel_esp,
                    next->kernel_esp,
                    (uintptr_t)VERSO_FISICO(next->page_directory));
}

/* =============================================================================
 * sched_tick — Handler IRQ0 (chiamato ogni 10ms a 100Hz)
 *
 * Registrato come handler per IRQ0 in sched_init().
 * ============================================================================= */
/* g_sched_stopped: above, next to g_scadenza */

/* La parte del battito che vale per ogni processore: chi viene dopo. Sul
 * processore d'avvio la chiama l'IRQ0 qui sotto, sugli altri il loro timer
 * (sched_battito_cpu). */
static void sched_battito_comune(void)
{
    if (g_console_scrive) return;   /* a character half drawn (vga.c): at the next tick */
    bkl_dici_lungo();       /* 0.360: a long hold of the kernel's lock. It writes too: after the line above */
    /* Preemption: quantum esaurito o processo non più running.
     * L'idle task non ha mai un vero "quantum" da rispettare: se e' in
     * esecuzione, ad ogni tick verifichiamo se esiste un processo READY
     * migliore e cediamo immediatamente. Senza questo, una volta che il
     * quantum iniziale dell'idle si esauriva, la condizione
     * "g_current != g_idle_task" bloccava per sempre qualunque ulteriore
     * tentativo di scheduling, impedendo l'esecuzione di qualsiasi
     * processo READY creato dopo l'avvio (es. la shell). */
    if (g_current == g_idle_task) {
        Process *next = sched_pick_next();
        if (next != g_current) {
            sched_switch_to(next);
        }
    } else if (g_current->quantum == 0) {
        Process *next;

        g_current->spinta = 0;      /* a whole quantum used: it computes (0.386) */
        next = sched_pick_next();
        /* ! NOBODY ELSE READY: THE ONE RUNNING GOES ON (0.319). sched_pick_next
         * looks only at READY processes, so with nobody else waiting it
         * answered the idle task, and a process working alone handed the
         * processor to idle for one tick at the end of every quantum: 1 tick
         * in 5 lost (QUANTUM_NORMAL 4), 20% of any program that computes.
         * Found measuring voce 92: two programs sharing one processor did
         * 1.25 times the work of one alone, each exactly 0.63. It keeps
         * running only if it may still run here (affinity, reservation). */
        if (next == g_idle_task && g_current->state == PROC_RUNNING &&
            sched_puo_qui(g_current))
            next = g_current;
        if (next != g_current) {
            sched_switch_to(next);
        } else {
            /* Stesso processo: ricarica quantum e continua */
            g_current->quantum = g_current->quantum_total;
        }
    } else if (c_e_migliore(g_current)) {
        /* 0.386: one that beats it is ready - woken here by an interrupt,
         * or on another processor. Not at the end of the quantum. */
        g_current->cambia = 0;
        sched_switch_to(sched_pick_next());
    }
}

/* =============================================================================
 * Il battito di un processore IN PIU' (tappa 3 dell'SMP)
 *
 * Arriva dal timer del suo APIC, cento volte al secondo, col lucchetto del
 * kernel gia' preso. Non conta il tempo (g_ticks e' del processore d'avvio,
 * che ha il PIT) e non sveglia chi dorme: quello lo fa una volta sola l'IRQ0.
 * Qui si consuma il quanto di chi gira su questo processore e si sceglie.
 * ========================================================================== */
/* =============================================================================
 * THE LOAD AVERAGE (0.388, D29: getloadavg, sysinfo, /proc/loadavg)
 *
 * As Linux: every 5 s the threads ready or running (the idle tasks out), and
 * three exponential averages over 1, 5 and 15 minutes in fixed point with 11
 * bits after the point (EXP_1 = 2048 / e^(5/60)...). Blocked threads are not
 * counted: Linux counts the ones waiting for the disk too, EX-OS cannot tell
 * them from the ones waiting for a key.
 * ========================================================================== */
#define CARICO_OGNI   500u              /* 5 s of 10 ms ticks */
#define CARICO_UNO    (1u << 11)
static uint32_t g_carico[3];
static uint32_t g_carico_pronti, g_carico_tutti;

static void carico_calcola(void)
{
    static const uint32_t esp[3] = { 1884u, 2014u, 2037u };
    uint32_t i, pronti = 0, tutti = 0, k;

    for (i = 0; i < g_proc_posti; i++) {
        const Process *q = PROC_POSTO(i);

        if (q->state == PROC_UNUSED || q->priority == PRIO_IDLE) continue;
        tutti++;
        if (q->state == PROC_READY || q->state == PROC_RUNNING) pronti++;
    }
    for (k = 0; k < 3; k++)
        g_carico[k] = (uint32_t)(((uint64_t)g_carico[k] * esp[k] +
                                  (uint64_t)pronti * CARICO_UNO * (CARICO_UNO - esp[k])) >> 11);
    g_carico_pronti = pronti;
    g_carico_tutti  = tutti;
}

void sched_carico(uint32_t carico[3], uint32_t *pronti, uint32_t *tutti, uint32_t *ultimo_pid)
{
    carico[0] = g_carico[0]; carico[1] = g_carico[1]; carico[2] = g_carico[2];
    if (pronti)     *pronti     = g_carico_pronti;
    if (tutti)      *tutti      = g_carico_tutti;
    if (ultimo_pid) *ultimo_pid = g_next_pid - 1u;
}

void sched_battito_cpu(void)
{
    if (g_sched_stopped || !g_smp_lavora || g_current == NULL) return;

    g_current->ticks_total++;
    segnali_cpu_tick(g_current);            /* timers on processor time (0.388) */
    cpufreq_battito(cpu_n(), g_current == g_idle_task);
    if (g_current->quantum > 0) g_current->quantum--;
    sched_battito_comune();
}

/* =============================================================================
 * Un processo ucciso mentre girava su un altro processore finisce da se'
 *
 * ! NON LO SI PUO' SMONTARE DA FUORI: sta eseguendo, in ring 3, su un altro
 * processore, con le sue pagine e la sua pila. proc_kill e proc_gruppo_termina
 * gli lasciano scritto «da_finire»; lui lo legge qui, alla prima uscita dal
 * kernel (bkl_esci: al piu' tardi il suo prossimo battito, dieci millisecondi
 * dopo), e fa a se stesso quel che loro avrebbero fatto. Non torna.
 * ========================================================================== */
void sched_fine_chiesta(void)
{
    Process *io = g_current;
    uint8_t  come;

    /* ! WITH ONE PROCESSOR TOO (voce 6, 0.338): proc_gruppo_termina leaves
     * da_finire to every thread of the group, not only to those running
     * elsewhere. */
    if (io == NULL || !io->da_finire) return;
    come = io->da_finire;
    io->da_finire = 0;

    interrupts_disable();
    klog(LOG_DEBUG, "SCHED: PID %u finisce (da_finire %u)", io->pid, (unsigned)come);
    proc_attesa_togli(io);
    if (come == 1) proc_chiudi_fd(io);
    g_proc_count--;                 /* case 2 too (voce 18) */
    ipc_processo_finito(io);
    io->state     = PROC_ZOMBIE;
    io->exit_code = 0;
    io->stato_unix = 0;
    runq_remove(io);
    sched_switch_to(sched_pick_next());
    for (;;) __asm__ volatile ("hlt");      /* uno zombie non viene piu' scelto */
}

/* =============================================================================
 * sched_uscita_ring3 - the last look before going back to ring 3 (bkl_esci,
 * interrupts off, after every interrupt, exception and system call)
 *
 * 1. da_finire: sched_fine_chiesta, as before.
 * 2. ! A KILL REACHES A PROGRAM THAT ONLY COMPUTES (0.386). kill, Ctrl+C,
 *    Termina of Gestione risorse raise `interrotto`, and only the end of a
 *    system call read it (syscall.c): a loop that never called the kernel
 *    ran on for ever. Found by tools/prova_latenza.sh on the .253: four
 *    programs computing outlived SIGKILL, the machine stopped answering
 *    telnet. Here it is the same safe point: the thread was in ring 3, it
 *    holds no lock and no half-done structure of the kernel; it ends as the
 *    system call path ends it (the disks synced, code 130).
 * 3. cambia: a process that beats this one was woken here (sveglia_nota):
 *    it gets the processor now.
 * ========================================================================== */
void sched_uscita_ring3(void)
{
    Process *io = g_current;

    sched_fine_chiesta();
    if (io == NULL || io == g_idle_task || io->nel_kernel) return;
    if (io->interrotto) {
        klog(LOG_INFO, "SCHED: PID %u interrotto fuori da una chiamata, esce", io->pid);
        interrupts_enable();
        vfs_sync();
        proc_esci_segnale(128 + (int32_t)io->interrotto, (int)io->interrotto);  /* as syscall.c */
    }
    if (io->cambia) {
        io->cambia = 0;
        if (io->state == PROC_RUNNING && c_e_migliore(io))
            sched_switch_to(sched_pick_next());
    }
}

/* =============================================================================
 * L'ozio dei processori in piu': si prepara qui, lo abita chi arriva
 *
 * sched_cpu_prepara(n) la chiama il processore d'avvio prima di svegliare il
 * numero n: crea il suo compito d'ozio, legato a quel processore, e ne rende
 * la cima della pila. Poi quel processore, gia' su quella pila e con la sua
 * GDT, chiama sched_cpu_entra(): da li' e' lui «l'ozio n», e non torna.
 * ========================================================================== */
/* The two tables to `posti` slots (smp.h): called by smp_init with one
 * processor running, so slot 0 moves without a lock. */
int sched_posti(uint32_t posti)
{
    Process **cor, **ozi;
    uint32_t *ris;
    uint32_t  i;
    uintptr_t flag;

    if (posti <= g_cpu_posti) return 0;
    cor = (Process **)kmalloc(posti * sizeof(Process *));
    ozi = (Process **)kmalloc(posti * sizeof(Process *));
    ris = (uint32_t *)kmalloc(posti * sizeof(uint32_t));
    if (cor == NULL || ozi == NULL || ris == NULL) {
        if (cor) kfree(cor);
        if (ozi) kfree(ozi);
        if (ris) kfree(ris);
        return -1;
    }
    for (i = 0; i < posti; i++) { cor[i] = ozi[i] = NULL; ris[i] = 0; }
    flag = read_eflags();
    interrupts_disable();
    cor[0] = g_corrente[0];
    ozi[0] = g_ozio[0];
    g_corrente  = cor;
    g_ozio      = ozi;
    g_riserva   = ris;
    g_cpu_posti = posti;
    if (flag & 0x200u) interrupts_enable();
    return 0;
}

uint32_t sched_cpu_prepara(uint32_t n)
{
    Process *o;

    if (n == 0 || n >= g_cpu_posti) return 0;
    o = proc_create("ozio", IN_NUMERO(idle_task_fn), PRIO_IDLE, 1);
    if (o == NULL) return 0;
    interrupts_disable();
    o->cpu_fissa = (uint8_t)(n + 1);
    o->cpu       = (uint8_t)n;
    o->state     = PROC_RUNNING;            /* sara' il corrente di quel processore */
    g_ozio[n]     = o;
    g_corrente[n] = o;
    interrupts_enable();
    return o->kernel_stack_top;
}

void sched_cpu_entra(void)
{
    /* ! GLI INTERRUPT SI ACCENDONO QUI: il processore arriva dal trampolino
     * con gli interrupt spenti, e l'ozio e' un `hlt` che aspetta il battito.
     * Senza questa riga si fermava per sempre al primo hlt - acceso, contato
     * come «LAVORA», e senza mai prendere un processo. L'ha detto smpprova:
     * due programmi insieme facevano il lavoro di uno. */
    interrupts_enable();
    idle_task_fn();
}

static void sched_irq0_handler(InterruptFrame *frame)
{
    (void)frame;    /* Non usiamo il frame direttamente */

    if (++g_ticks == 0) g_ticks_giri++;
    tempo_battito();            /* the clock's base, g_tick_tsc (voce 182) */
    testo_tick();               /* a few pieces of the kernel's code (0.393) */
    guardia_controlla();
    tempo_guarda();             /* the deadlines in us, SIGALRM and the timers (0.409) */

    /* ! IL MOTORE DEL FLOPPY SI SPEGNE DA QUI, e non da dentro il driver.
     * Il driver, quando servirebbe, e' fermo in attesa o ha appena rinunciato
     * per errore: l'unica cosa che continua a girare e' questo tick. Costa tre
     * confronti e, due secondi dopo l'ultimo accesso, una out. Il perche' per
     * esteso sta accanto a FDC_INATTIVITA_TICK in kernel/fs/fat12.c.
     *
     * ! PRIMA DEL RITORNO PER g_sched_stopped, apposta: durante lo spegnimento
     * il disco si sincronizza e poi resta fermo, e non c'e' motivo di lasciarlo
     * girare fino al taglio dell'alimentazione. */
    fat12_motor_tick();

    /* Sistema in arresto: g_ticks deve continuare ad avanzare (serve al
     * conto alla rovescia dello spegnimento e ai delay del driver FDC
     * durante la sincronizzazione finale), ma nessuno deve più essere
     * schedulato — il processo che ha chiesto l'arresto deve poter
     * portare a termine la procedura senza essere preemptato. */
    if (g_sched_stopped) return;

    if (g_current == NULL) return;

    /* =====================================================================
     * Sveglia i processi in sleep
     *
     * BUG CORRETTO (agosto 2026): qui c'era la sola assegnazione
     *     p->state = PROC_READY;
     * senza runq_add(). Ma sched_block() toglie il processo dalla run
     * queue con runq_remove(), che azzera next/prev, e sched_pick_next()
     * scandisce SOLO la run queue: un processo marcato READY ma non
     * reinserito non viene più scelto da nessuno.
     *
     * L'effetto era che sleep(), usleep() e sched_sleep() non tornavano
     * MAI. E non moriva solo il chiamante: la shell lo attende in
     * waitpid(), quindi un programma che dormiva un istante si portava
     * dietro tutta la console, che restava a ecoare i tasti senza
     * eseguire più niente.
     *
     * Non se n'era accorto nessuno perché in pratica nessuno dormiva:
     * le attese del driver tastiera erano già state riscritte su
     * sched_yield() a giugno (vedi il commento sulle attese a scadenza
     * reale in drivers/kbd/kbd.c), e l'unica sched_sleep() rimasta —
     * quella di tty_read_ipc() mentre cerca il servizio 'kbd' — sta in
     * un ciclo che alla prima iterazione trova già il PID e non arriva
     * mai a dormire.
     *
     * Tutte le ALTRE transizioni a PROC_READY di questo file
     * (proc_create, proc_set_ready, sched_unblock_locked) chiamano già
     * runq_add: questa era l'unica a non farlo.
     * ===================================================================== */
    /* voce 21 (0.335): the table is looked at only when the nearest
     * deadline has come (g_scadenza, from sched_block); the scan then notes
     * the next one among those still waiting. */
    if (g_scadenza_c_e && (int32_t)(g_ticks - g_scadenza) >= 0) {
        uint32_t i;

        g_scadenza_c_e = 0;
        for (i = 0; i < g_proc_posti; i++) {
            Process *p = PROC_POSTO(i);
            if (p->state == PROC_SLEEPING &&
                (int32_t)(g_ticks - p->sleep_until) >= 0) {   /* voce 26 */
                p->state = PROC_READY;
                runq_add(p);
                sveglia_nota(p);
                klog(LOG_DEBUG, "SCHED: PID %u svegliato dal sleep", p->pid);
            }

            /* Attesa con scadenza: il processo aspetta un evento, non il
             * tempo. Qui non gli si consegna niente — lo si rimette solo
             * in condizione di girare, così ricontrolla la propria
             * condizione, la trova ancora falsa e decide da sé di
             * rinunciare. Chi lo sveglia davvero (ipc_send) azzera
             * block_until, quindi una scadenza rimasta indietro non può
             * far scattare un risveglio spurio su un'attesa successiva. */
            if (p->state == PROC_BLOCKED && p->block_until != 0 &&
                (int32_t)(g_ticks - p->block_until) >= 0) {
                p->block_until = 0;
                p->state       = PROC_READY;
                runq_add(p);
                sveglia_nota(p);
                klog(LOG_DEBUG, "SCHED: PID %u svegliato per scadenza", p->pid);
            }
            if (p->state == PROC_SLEEPING) scadenza_nota(p->sleep_until);
            else if (p->state == PROC_BLOCKED && p->block_until != 0)
                scadenza_nota(p->block_until);
        }
    }

    if (g_ticks % CARICO_OGNI == 0) carico_calcola();

    /* Aggiorna contatori processo corrente */
    g_current->ticks_total++;
    segnali_cpu_tick(g_current);            /* timers on processor time (0.388) */
    cpufreq_battito(cpu_n(), g_current == g_idle_task);

    /* Decrementa quantum */
    if (g_current->quantum > 0) {
        g_current->quantum--;
    }

    sched_battito_comune();
}

/* =============================================================================
 * Funzioni pubbliche scheduler
 * ============================================================================= */

void sched_yield(void)
{
    Process *next;

    interrupts_disable();
    g_current->quantum = 0;     /* Forza preemption */
    /* ! CHI CEDE LASCIA PASSARE GLI ALTRI PROCESSORI (tappa 3 dell'SMP).
     * Un'attesa fatta di sched_yield() - «finche' il driver non ha
     * risposto, cedo» - con un processore solo funziona perche' cedere fa
     * girare il driver. Con due il driver puo' star girando sull'altro, e
     * per rispondere deve entrare nel kernel, tenuto da chi lo aspetta. Si
     * lascia il lucchetto e lo si riprende: e' a numeri, quindi chi
     * aspettava passa prima. Con un processore non fa niente.
     * ! ALWAYS, NOT ONLY WITH NOBODY TO YIELD TO (0.371). Two Firefox
     * threads spinning in fd_posizione_prendi on processor 1 yielded to
     * each other for ever with the lock in hand: processor 0, where the
     * disk's interrupt and the clock land, sat in bkl_entra, so the holder
     * of the position was never woken. 3 rounds out of 8 dead in QEMU. */
    bkl_lascia();
    bkl_entra();
    next = sched_pick_next();
    if (next != g_current) sched_switch_to(next);
    interrupts_enable();
}

/* =============================================================================
 * sched_sul_primo - the calling process goes to processor 0, and stays there
 * (0.320)
 *
 * ! THE CLOCK AND THE DEVICES ARE ON PROCESSOR 0. g_ticks rises in the PIT's
 * interrupt, which the PIC sends to the boot processor only, and its handler
 * takes the kernel's lock like any other. Kernel code that waits for the
 * clock while holding that lock - the shutdown's "Spegnimento fra 3...",
 * which counts g_ticks with hlt - waits forever on any other processor:
 * processor 0 waits for the lock, and the lock waits for processor 0. Seen on
 * the laptop with kernel 0.319 (smp = 2 the default): shutdown from ExWin and
 * from the shell stopped at "Spegnimento fra 3..." whenever the program
 * asking for it was on processor 1; in QEMU with two processors `cpu -x 1
 * shutdown` stopped there, `cpu -x 0 shutdown` turned the machine off.
 * Who must end on processor 0 (SYS_REBOOT) calls this first.
 * ============================================================================= */
void sched_sul_primo(void)
{
    if (!g_smp_lavora || g_current == NULL) return;
    g_current->cpu_fissa = 1;           /* processor 0 only (0 = anywhere) */
    while (cpu_n() != 0) sched_yield(); /* another processor takes it from the queue */
}

void sched_block(ProcState reason)
{
    interrupts_disable();

    if (reason == PROC_BLOCKED || reason == PROC_SLEEPING) {
        g_current->state = reason;
        runq_remove(g_current);
        /* voce 21: every timed wait comes this way */
        if (reason == PROC_SLEEPING)          scadenza_nota(g_current->sleep_until);
        else if (g_current->block_until != 0) scadenza_nota(g_current->block_until);
        if (g_current->scade_us != 0)         tempo_attende(g_current);
    }

    Process *io   = g_current;          /* back here it may be on another processor */
    Process *next = sched_pick_next();
    sched_switch_to(next);
    tempo_togli(io);

    interrupts_enable();
}

/* Its deadline came (tempo_guarda): READY, as the scan of the tick does. It
 * finds out by itself what it was waiting for did not come. Interrupts off. */
void sched_scaduto_locked(Process *p)
{
    if (p->state != PROC_BLOCKED && p->state != PROC_SLEEPING) return;
    p->block_until = 0;
    p->state       = PROC_READY;
    runq_add(p);
    sveglia_nota(p);
}

/* sched_unblock_locked — versione interna di sched_unblock().
 *
 * Presuppone che il chiamante abbia GIA' disabilitato le interrupt
 * (cli). interrupts_disable()/interrupts_enable() in questo kernel sono
 * cli/sti grezzi, senza contatore di annidamento: chiamare la versione
 * pubblica sched_unblock() da un punto che e' gia' dentro una sezione
 * cli (es. proc_exit()) farebbe sti() troppo presto, riattivando le
 * interrupt a meta' di un'operazione non atomica. Questa versione
 * "_locked" evita il problema: usata sia dal wrapper pubblico sia da
 * proc_exit(). */
void sched_unblock_locked(uint32_t pid)
{
    /* voce 22: one lookup instead of the scan; pids are unique among the
     * slots in use (pcb_alloc), so it is the same slot the scan found */
    Process  *p = proc_get_by_pid(pid);
    uintptr_t fl;

    if (p == NULL) return;
    /* ! IL TESTIMONE DI UN RISVEGLIO SBAGLIATO, ed e' l'unico posto dove
     * metterlo: qui passano IPC, il VFS e i pty, tutti a svegliare PER
     * PID. Un PID appena riciclato puo' appartenere a un processo che sta
     * ancora nascendo — e farlo partire vorrebbe dire ring 3 con EIP=0 e
     * senza stack. Non si sveglia, e si dice a chi legge il log che
     * qualcuno tiene in mano un PID che non e' piu' quello di prima. */
    if (p->state == PROC_NASCENTE) {
        klog(LOG_WARN, "SCHED: risveglio del PID %u '%s' ignorato: sta "
             "ancora nascendo (PID riciclato?)", pid, p->name);
        return;
    }
    fl = coda_chiudi();     /* "locked", and yet the blk drivers' calls came with IF on */
    if (p->state == PROC_BLOCKED) {
        /* L'evento è arrivato: la scadenza non serve più. Lasciarla
         * armata farebbe scattare il risveglio per timeout sulla
         * PROSSIMA attesa di questo processo, che scadrebbe subito
         * per un ritardo appartenuto a quella precedente. */
        p->block_until = 0;
        p->state = PROC_READY;
        runq_add(p);
        sveglia_nota(p);
        klog(LOG_DEBUG, "SCHED: PID %u sbloccato", pid);
    }
    coda_riapri(fl);
}

/* =============================================================================
 * Primo piano per console — vedi il commento in sched.h
 * ============================================================================= */
static int32_t g_console_fg[VGA_N_CONSOLE];

int32_t sched_console_fg(uint32_t console)
{
    if (console >= VGA_N_CONSOLE) return 0;
    return g_console_fg[console];
}

void sched_set_console_fg(uint32_t console, int32_t fg)
{
    if (console >= VGA_N_CONSOLE) return;
    g_console_fg[console] = fg;
}

/* Who Ctrl+C stops, per console: see sched.h. */
static int32_t g_console_ctrlc[VGA_N_CONSOLE];

int32_t sched_console_ctrlc(uint32_t console)
{
    if (console >= VGA_N_CONSOLE) return 0;
    return g_console_ctrlc[console];
}

void sched_set_console_ctrlc(uint32_t console, int32_t fg)
{
    if (console >= VGA_N_CONSOLE) return;
    g_console_ctrlc[console] = fg;
}

void sched_unblock(uint32_t pid)
{
    interrupts_disable();
    sched_unblock_locked(pid);
    interrupts_enable();
}

/* Alza il flag e sveglia. Non fa controlli di permesso: quelli stanno in
 * sys_interrompi, perche' chi chiama da dentro il kernel — la disciplina di
 * linea di un pty davanti a un Ctrl+C — non ha un uid con cui confrontarsi. */
int proc_interrompi_locked(uint32_t pid) { return proc_interrompi_sig_locked(pid, 2); }

/* ! THE SIGNAL GOES WITH THE FLAG (0.409): every program killed by default
 * came out dead of SIGINT, kill -TERM and an alarm too. The first one wins,
 * SIGKILL wins on all. */
int proc_interrompi_sig_locked(uint32_t pid, int sig)
{
    Process *p = proc_get_by_pid(pid);

    if (p == NULL) return -1;

    if (p->interrotto == 0 || sig == 9) p->interrotto = (uint32_t)sig;
    if (p->state == PROC_BLOCKED) sched_unblock_locked(pid);
    /* Un nascente non e' in nessuna coda e non si sveglia: proc_kill lo
     * trovera' comunque, perche' guarda lo stato e non la coda. */
    return 0;
}

/* ! LA VERSIONE CON IL LUCCHETTO ESISTE PERCHE' CHI CHIAMA DA DENTRO IL KERNEL
 * LO HA GIA' PRESO. La disciplina di linea di un pty gira a interrupt
 * disabilitati: chiamando la variante che li riabilita alla fine, aprirebbe
 * una sezione critica a meta' — e il resto della funzione continuerebbe
 * credendo di averla ancora. E' un difetto che non da' nessun sintomo finche'
 * un interrupt non capita esattamente li'. */
int proc_interrompi(uint32_t pid)
{
    int r;

    interrupts_disable();
    r = proc_interrompi_locked(pid);
    interrupts_enable();
    return r;
}

int proc_interrotto(void)
{
    Process *p = proc_get_current();

    return (p && p->interrotto) ? 1 : 0;
}

int proc_da_interrompere(void)
{
    Process *p = proc_get_current();

    /* da_finire (voce 6 step 3): the waits that can be cut end now; and
     * (0.349) a thread asked to stop, inside a cancellation point */
    return (p && (p->interrotto || p->da_finire || segnali_interrompono(p) ||
                  (p->ferma && p->in_punto))) ? 1 : 0;
}

/* Sleep until tick `fino` (signed comparison, voce 26). */
void sched_dormi_fino(uint32_t fino)
{
    /* No cli/sti here: sched_block does it, and sleep_until belongs to
     * g_current alone. */
    g_current->sleep_until = fino;
    sched_block(PROC_SLEEPING);
}

void sched_sleep(uint32_t ms)
{
    /* ! +1 (voce 27): the current tick is already partly gone, so
     * (ms + 9) / 10 ticks alone could end almost at once when asked just
     * before the beat. POSIX wants AT LEAST the time asked. */
    sched_dormi_fino(g_ticks + (ms + 9) / 10 + 1);
}

/* =============================================================================
 * I FILI
 *
 * ! PER LO SCHEDULER UN FILO E' UN TASK, e non c'e' una riga qui sotto che lo
 * cambi: stessa run queue, stesso quanto, stesso context_switch. L'unica cosa
 * che si fa diversamente e' NON allocare una page directory nuova — si copia
 * quella del capogruppo, e da quel momento i due task vedono la stessa
 * memoria. context_switch riceve gia' il CR3 come parametro, quindi passare
 * due volte lo stesso valore e' esattamente cio' che serve e non costa niente:
 * su x86 ricaricare CR3 con lo stesso valore non svuota nemmeno il TLB.
 *
 * ! LO STACK DEL FILO STA IN UNA PIAZZOLA SUA, dentro la banda riservata da
 * elf_load. Non si cerca «un posto libero qualunque» nello spazio di
 * indirizzamento: si numerano le piazzole, e il numero e' anche il modo di
 * sapere quale e' occupata — basta guardare i membri del gruppo.
 * ============================================================================= */

/* Quanti membri vivi (non zombie, non liberi) ha il gruppo. */
/* How many processes alive (not zombie) run space `pd`, `tranne` apart.
 * ! THE SPACE GOES WITH ITS LAST USER, NOT WITH ITS GROUP (0.321): after an
 * exec from a thread the thread has a new space and the same tgid, while its
 * brothers are still finishing on the old one (sys_exec). */
int proc_spazio_vivi(const void *pd, const Process *tranne)
{
    uint32_t i;
    int      n = 0;

    for (i = 0; i < g_proc_posti; i++) {
        const Process *q = PROC_POSTO(i);

        if (q != tranne && q->state != PROC_UNUSED && q->state != PROC_ZOMBIE &&
            (const void *)q->page_directory == pd)
            n++;
    }
    return n;
}

/* Every PCB that still points at `pd` forgets it: the space is about to be
 * destroyed, and a zombie reaped later must not destroy it again.
 * ! NOT ONE BEING REAPED (0.391, D59): its reaper holds a reference
 * (spazio_tieni_di) and walks p->page_directory - nulling it under its feet
 * was the panic: voce_pd with a NULL directory in the middle of a thread's
 * stack, 2 runs in 41 of tools/prova_forkfili.sh 64, the shell's waitpid
 * against init's reaper. That reaper nulls its own pointer at the end. */
void proc_spazio_scorda(const void *pd)
{
    uint32_t i;

    for (i = 0; i < g_proc_posti; i++)
        if ((const void *)(*PROC_POSTO(i)).page_directory == pd &&
            !(*PROC_POSTO(i)).in_raccolta)
            (*PROC_POSTO(i)).page_directory = NULL;
}

/* =============================================================================
 * ! THE REFERENCES OF AN ADDRESS SPACE (0.391, D59)
 *
 * A space was destroyed by whoever saw no live member left, while somebody
 * else could be walking it: a second reaper unmapping a thread's stack (it
 * gives the processor away - TLB rounds, preemption), /proc reading it, the
 * swap writing one of its pages to the disk. Now each registered directory
 * has ONE existence reference, given back once (spazio_uccidi, idempotent:
 * two reapers may both see "nobody alive"), plus one per walker
 * (spazio_tieni_di, spazio_tieni / spazio_lascia); the last one out destroys
 * it. When it dies is the same as before - the last live member gone - only
 * the destruction waits for the walkers. PCBs hold no reference: a PCB's
 * non-NULL pointer is a live space because proc_spazio_scorda nulls them
 * before the existence reference goes.
 *
 * The table grows (no ceiling); a slot is free when pd is NULL. Changed with
 * interrupts off, as the rest of the process table: with several processors
 * the kernel's lock keeps the others out.
 * ============================================================================= */
typedef struct {
    PDE      *pd;
    uint32_t  n;        /* existence (unless morto) + walkers */
    uint32_t  morto;    /* existence reference already given back */
} SpazioRif;

static SpazioRif *g_spazi;
static uint32_t   g_spazi_posti;

static SpazioRif *spazio_trova(const PDE *pd)
{
    uint32_t i;

    if (pd == NULL) return NULL;
    for (i = 0; i < g_spazi_posti; i++)
        if (g_spazi[i].pd == pd) return &g_spazi[i];
    return NULL;
}

/* 0, or -1 with no memory for the table: then the caller destroys pd itself */
int spazio_registra(PDE *pd)
{
    for (;;) {
        uintptr_t  fl = read_eflags();
        SpazioRif *nuovo, *vecchio;
        uint32_t   i, posti;

        interrupts_disable();
        for (i = 0; i < g_spazi_posti; i++)
            if (g_spazi[i].pd == NULL) {
                g_spazi[i].pd = pd; g_spazi[i].n = 1; g_spazi[i].morto = 0;
                if (fl & (1u << 9)) interrupts_enable();
                return 0;
            }
        posti = g_spazi_posti;
        if (fl & (1u << 9)) interrupts_enable();

        /* full: a bigger copy made outside, swapped in only if nobody grew it */
        nuovo = (SpazioRif *)kmalloc((posti * 2u + 32u) * sizeof(SpazioRif));
        if (nuovo == NULL) return -1;
        fl = read_eflags();
        interrupts_disable();
        if (g_spazi_posti != posti) {
            if (fl & (1u << 9)) interrupts_enable();
            kfree(nuovo);
            continue;
        }
        for (i = 0; i < posti; i++) nuovo[i] = g_spazi[i];
        for (; i < posti * 2u + 32u; i++) { nuovo[i].pd = NULL; nuovo[i].n = 0; nuovo[i].morto = 0; }
        vecchio = g_spazi;
        g_spazi = nuovo;
        g_spazi_posti = posti * 2u + 32u;
        if (fl & (1u << 9)) interrupts_enable();
        if (vecchio) kfree(vecchio);
    }
}

/* with interrupts already off; NULL for a space not registered (the kernel's) */
static PDE *spazio_tieni_qui(PDE *pd)
{
    SpazioRif *r = spazio_trova(pd);

    if (r == NULL || r->n == 0) return NULL;
    r->n++;
    return pd;
}

PDE *spazio_tieni(PDE *pd)
{
    uintptr_t fl = read_eflags();
    PDE      *q;

    interrupts_disable();
    q = spazio_tieni_qui(pd);
    if (fl & (1u << 9)) interrupts_enable();
    return q;
}

/* p's space, read and held in one step: NULL if it has none (or the kernel's) */
PDE *spazio_tieni_di(const Process *p)
{
    uintptr_t fl = read_eflags();
    PDE      *q;

    interrupts_disable();
    q = spazio_tieni_qui(p->page_directory);
    if (fl & (1u << 9)) interrupts_enable();
    return q;
}

static void spazio_giu(PDE *pd, int esistenza)
{
    uintptr_t  fl = read_eflags();
    SpazioRif *r;
    int        via = 0;

    interrupts_disable();
    r = spazio_trova(pd);
    if (r != NULL && r->n > 0 && (!esistenza || !r->morto)) {
        if (esistenza) r->morto = 1;
        if (--r->n == 0) { r->pd = NULL; r->morto = 0; via = 1; }
    }
    if (fl & (1u << 9)) interrupts_enable();
    if (via) paging_destroy_directory(pd);
}

void spazio_lascia(PDE *pd)  { spazio_giu(pd, 0); }

PDE *spazio_tieni_da(uint32_t *i)
{
    uintptr_t fl = read_eflags();
    PDE      *q = NULL;

    interrupts_disable();
    for (; *i < g_spazi_posti && q == NULL; (*i)++)
        if (g_spazi[*i].pd != NULL && g_spazi[*i].n > 0 && !g_spazi[*i].morto)
            q = spazio_tieni_qui(g_spazi[*i].pd);
    if (fl & (1u << 9)) interrupts_enable();
    return q;
}
void spazio_uccidi(PDE *pd)  { spazio_giu(pd, 1); }

int proc_gruppo_vivi(uint32_t tgid)
{
    uint32_t i;
    int      n = 0;

    for (i = 0; i < g_proc_posti; i++)
        if ((*PROC_POSTO(i)).state != PROC_UNUSED &&
            (*PROC_POSTO(i)).state != PROC_ZOMBIE &&
            (*PROC_POSTO(i)).tgid  == tgid)
            n++;
    return n;
}

/* La prima piazzola libera. Since kernel 0.282 there is always one: the
 * slots past the reserved band are checked by filo_banda_allarga. */
static uint32_t filo_posto_libero(uint32_t tgid)
{
    uint32_t posto, i;

    for (posto = 1; ; posto++) {
        int preso = 0;

        for (i = 0; i < g_proc_posti; i++)
            if ((*PROC_POSTO(i)).state != PROC_UNUSED &&
                (*PROC_POSTO(i)).tgid       == tgid &&
                (*PROC_POSTO(i)).filo_posto == posto) { preso = 1; break; }
        if (!preso) return posto;
    }
}

/* The band of the thread stacks grows down to `fondo` (kernel 0.282): the
 * heap's ceiling of the whole group becomes `fondo`. Only if the heap is
 * still below it and nothing is mapped between `fondo` and the old ceiling
 * (a MAP_FIXED, a shm zone: they may stand above heap_end). Called with the
 * group's address-space lock held (sys_thread_crea), like sbrk and mmap,
 * so the heap cannot grow meanwhile. */
static int filo_banda_allarga(Process *capo, uint32_t fondo)
{
    uint32_t v, i;

    if (fondo < ALIGN_UP(capo->heap_end, PAGE_SIZE) || fondo < USER_SPACE_BASE)
        return -1;
    for (v = fondo; v < capo->heap_max; v += PAGE_SIZE)
        if (paging_pte_leggi(capo->page_directory, v) != 0) return -1;
    for (i = 0; i < g_proc_posti; i++) {
        Process *m = PROC_POSTO(i);

        if (m->state != PROC_UNUSED && m->tgid == capo->tgid) m->heap_max = fondo;
    }
    return 0;
}

/* =============================================================================
 * proc_filo_dello_stack — di CHI e' questa pagina mancante?
 *
 * La domanda se la fa page_fault_handler quando un fault cade dentro la banda
 * degli stack dei fili e non appartiene al PCB corrente. Succede davvero, e
 * non e' un caso storto: i fili condividono la memoria, quindi un filo puo'
 * passare a un altro — o a una chiamata di sistema — un puntatore al PROPRIO
 * stack, in una parte che non ha ancora toccato. Chi fa il fault e' allora
 * qualcun altro, e l'ESP di chi fa il fault non c'entra niente.
 *
 * Finche' la piazzola era impegnata tutta la domanda non si poneva: quelle
 * pagine c'erano comunque. Da quando cresce su richiesta, non rispondere
 * vorrebbe dire uccidere un programma corretto.
 *
 * Si guarda solo fra i VIVI: la piazzola di uno zombie e' ancora mappata ma
 * non e' piu' di nessuno, e proc_reap_zombie sta per smontarla.
 * ============================================================================= */
Process *proc_filo_dello_stack(uint32_t tgid, uint32_t indirizzo)
{
    uint32_t i;

    for (i = 0; i < g_proc_posti; i++) {
        Process *m = PROC_POSTO(i);

        if (m->state == PROC_UNUSED || m->state == PROC_ZOMBIE) continue;
        if (m->tgid != tgid || m->filo_posto == 0)              continue;
        if (m->user_stack_limit == 0 || m->user_stack_base == 0) continue;

        if (indirizzo >= m->user_stack_limit &&
            indirizzo <  m->user_stack_base)
            return m;
    }
    return NULL;
}

/* Il buffer dell'immagine TLS. Statico perche' TLS_MAX e' 64 KB e sullo stack
 * del kernel non ci starebbero.
 * ! "ONE, BECAUSE IT ENDS BEFORE ANOTHER STARTS" WAS FALSE (analisi voce 8):
 * vfs_read sleeps and the kernel is preemptible, and the lock in
 * sys_thread_crea is the GROUP's. Program A read its image, slept on the
 * disk, B wrote its own over it, and A's new thread started with B's
 * __thread values. Now the buffer has its own lock, from the read to the
 * last copy; a dead holder is taken over. */
static uint8_t g_tls_buf[TLS_MAX];
static volatile uint32_t g_tls_chi = 0;     /* pid holding g_tls_buf, 0 = free */

static void tls_buf_prendi(void)
{
    uint32_t io = g_current ? g_current->pid : 0xFFFFFFFFu;

    for (;;) {
        uint32_t fl = read_eflags(), chi;
        Process *d;

        interrupts_disable();
        chi = g_tls_chi;
        if (chi == 0 || ((d = proc_get_by_pid(chi)) == NULL || d->state == PROC_ZOMBIE)) {
            g_tls_chi = io;
            if (fl & 0x200u) interrupts_enable();
            return;
        }
        if (fl & 0x200u) interrupts_enable();
        sched_yield();
    }
}

static void tls_buf_lascia(void) { g_tls_chi = 0; }

int proc_thread_crea(uint32_t entry, uint32_t arg)
{
    Process *capo, *filo;
    uint32_t posto, cima, base, pg;
    uint32_t tls_tot, impegno, prima, mappate = 0;
    uint32_t esp;
    int      err;

    if (g_current == NULL) return ERR(ESRCH);

    capo = proc_get_by_pid(g_current->tgid);
    if (capo == NULL) return ERR(ESRCH);

    /* ! LA BANDA LA PREPARA elf_load, e se non c'e' non si inventa: un
     * processo il cui spazio di indirizzamento non e' stato preparato da li'
     * (un task kernel, o qualcosa costruito a mano) non ha una banda, e
     * mettere uno stack «da qualche parte» vorrebbe dire sovrascrivere lo
     * heap di qualcun altro. */
    if (capo->fili_banda == 0) return ERR(ENOSYS);

    posto = filo_posto_libero(capo->tgid);
    if (posto - 1 >= capo->fili_banda / (FILO_STACK_SIZE + PAGE_SIZE))
        return ERR(EAGAIN);                 /* past the bottom of the space */

    cima = capo->fili_banda - (posto - 1) * (FILO_STACK_SIZE + PAGE_SIZE);
    base = cima - FILO_STACK_SIZE;
    if (cima < FILO_STACK_SIZE || base < USER_SPACE_BASE + 2 * PAGE_SIZE)
        return ERR(EAGAIN);

    /* past the reserved band: a guard page below the slot, then the heap */
    if (base - 2 * PAGE_SIZE < capo->heap_max &&
        filo_banda_allarga(capo, base - 2 * PAGE_SIZE) != 0) {
        klog(LOG_WARN, "SCHED: PID %u: niente spazio per il filo %u (lo heap "
             "arriva a 0x%08x)", capo->pid, posto, capo->heap_end);
        return ERR(EAGAIN);
    }

    /* Quanto grande sara' il blocco TLS: serve saperlo ADESSO perche' sta in
     * cima alla piazzola ed e' parte di cio' che si impegna subito. Il
     * controllo del tetto si fa qui e non piu' avanti, cosi' un blocco
     * assurdo si rifiuta prima di aver allocato una pagina. */
    tls_tot = (capo->tls_tp != 0)
                ? ALIGN_UP(capo->tls_dim + TLS_TCB_SIZE, 16) : 0;
    if (tls_tot > FILO_STACK_SIZE / 4) {
        klog(LOG_ERROR, "SCHED: blocco TLS di %u byte: troppo per lo "
                        "stack di un filo", tls_tot);
        return ERR(ENOMEM);
    }

    /* =====================================================================
     * ! ANCHE LO STACK DI UN FILO SI IMPEGNA A POCO A POCO (4 settembre
     * 2026). Prima si allocavano tutti i 64 KB della piazzola — RAM vera,
     * azzerata pagina per pagina — e il motivo era che page_fault_handler
     * sapeva far crescere UNO stack solo, quello del PCB corrente, e davanti
     * a una pagina mancante dentro la banda non sapeva DI CHI fosse.
     *
     * Adesso lo sa: la piazzola di ogni filo e' scritta nel suo PCB
     * (user_stack_limit e' il fondo, user_stack_base la parte gia'
     * impegnata), e proc_filo_dello_stack la ritrova partendo
     * dall'indirizzo. Qui restano il blocco TLS — che si scrive subito,
     * quindi le sue pagine servono comunque — e le prime USER_STACK_INIT
     * di stack; il resto arriva quando il filo scende davvero.
     *
     * Sette fili passano cosi' da 448 KB di RAM impegnata a una trentina.
     * ===================================================================== */
    impegno = ALIGN_UP(tls_tot + USER_STACK_INIT, PAGE_SIZE);
    if (impegno > FILO_STACK_SIZE) impegno = FILO_STACK_SIZE;
    prima = cima - impegno;

    for (pg = 0; pg < impegno / PAGE_SIZE; pg++) {
        uint32_t fis = pmm_alloc_page();

        if (fis == 0) {
            klog(LOG_ERROR, "SCHED: memoria finita creando lo stack del filo");
            err = ERR(ENOMEM);
            goto via;
        }
        paging_azzera_fisica(fis);
        if (paging_map_page(capo->page_directory, prima + pg * PAGE_SIZE, fis,
                            PG_PRESENT | PG_WRITABLE | PG_USER |
                            (capo->pila_esegue ? 0u : PG_NOEXEC)) != 0) {
            pmm_free_page(fis);
            err = ERR(ENOMEM);
            goto via;
        }
        mappate = pg + 1;
    }

    tls_buf_prendi();           /* from the read to the last copy: voce 8 */

    /* =====================================================================
     * ! L'IMMAGINE TLS SI LEGGE PRIMA DI CREARE IL TASK, e non e' un
     * riordino estetico: e' la correzione di un difetto che si vedeva una
     * volta su tre.
     *
     * vfs_read PUO' BLOCCARE. Leggendola dopo proc_create, il filo esisteva
     * gia' — con il contesto che proc_create gli aveva costruito, cioe' con
     * ESP a zero perche' user_stack_top non era ancora stato scritto — e in
     * quella finestra lo scheduler poteva metterlo in esecuzione. Il sintomo
     * era un page fault a 0xfffffffc all'ingresso della funzione del filo:
     * la prima `push` con lo stack a zero. Intermittente, perche' dipendeva
     * da dove il disco decideva di far aspettare chi leggeva.
     *
     * ! LA REGOLA CHE NE ESCE: fra la creazione di un task e il momento in
     * cui e' pronto non ci deve stare NIENTE che possa bloccare. Tutto quel
     * che vuole aspettare si fa prima, quando un task a meta' non esiste
     * ancora.
     * ===================================================================== */
    if (capo->tls_tp != 0 && capo->tls_filesz > 0 && capo->exe_handle >= 0) {
        uint32_t fatti = 0;

        while (fatti < capo->tls_filesz && fatti < TLS_MAX) {
            uint32_t quanti = capo->tls_filesz - fatti;
            int      letti;

            if (quanti > PAGE_SIZE) quanti = PAGE_SIZE;
            letti = vfs_read(capo->exe_handle, g_tls_buf + fatti, quanti,
                             capo->tls_off + fatti);
            if (letti <= 0) {
                klog(LOG_ERROR, "SCHED: non riesco a leggere l'immagine TLS "
                                "per il filo");
                tls_buf_lascia();
                err = ERR(EIO);
                goto via;
            }
            fatti += (uint32_t)letti;
        }
    }

    /* ! L'ENTRY SI PASSA ZERO, E NON E' UNA SVISTA CORRETTA: e' il contratto
     * di proc_create, che con entry != 0 mette il task in coda di esecuzione
     * SUBITO. Il commento di proc_create lo dice da sempre — «processo utente
     * con entry=0: NASCENTE, il chiamante deve fare elf_load() e
     * proc_set_entry() prima di proc_set_ready(), cosi' lo scheduler non salta
     * al processo prima che entry point e stack siano pronti» — e sys_spawn lo
     * rispetta. Questa funzione no, e per questo un filo poteva partire con
     *
     *     ESP = 0
     *
     * Il perche' e' in proc_create: nel contesto iniziale ECX riceve
     * `proc->user_stack_top`, che di questo PCB e' ancora ZERO — la piazzola
     * del filo la costruisce questa funzione, cento righe piu' sotto. EAX
     * invece riceve l'entry, che e' giusta. Quindi il filo partiva con l'EIP
     * BUONO e la pila a zero: scendeva sotto zero, l'indirizzo girava intorno,
     * e moriva a 0xfffffff0 — mentre nel PCB user_stack_limit e top erano
     * ancora 0x0 e 0x0, che e' la firma con cui il difetto era stato
     * registrato senza spiegazione.
     *
     * L'entry vera e l'ESP vero li mette proc_set_entry(), in fondo, subito
     * prima di proc_set_ready(): li' c'erano gia', ed erano gia' nell'ordine
     * giusto. Mancava solo che nessuno potesse eseguire il filo prima.
     *
     * ! LA CORSA SI RIPRODUCE A COMANDO mettendo una sched_yield() qui in
     * mezzo: senza questa riga a zero il filo muore ogni volta, con
     * «stack 0x00000000..0x00000000»; con questa riga a zero la stessa
     * sched_yield() non cambia niente. Misurato il 7 settembre 2026. */
    filo = proc_create(capo->name, 0, capo->priority, 0);
    if (filo == NULL) {                     /* pool dei PCB esaurito */
        tls_buf_lascia();
        err = ERR(EAGAIN);
        goto via;
    }

    /* ! LA PAGE DIRECTORY NUOVA CHE proc_create HA APPENA FATTO SI BUTTA, e
     * non e' uno spreco da correggere: chiedergli di non farla vorrebbe dire
     * un parametro in piu' su una funzione usata da mezzo kernel. Una pagina
     * allocata e liberata subito costa una manciata di istruzioni; un
     * parametro in piu' costa a chi legge, per sempre. */
    {   /* registered by proc_create; the pointer moves first, then it dies */
        PDE *suo = filo->page_directory;

        filo->page_directory = capo->page_directory;
        if (suo && suo != paging_get_kernel_directory()) spazio_uccidi(suo);
    }
    filo->tgid           = capo->tgid;
    sched_aff_eredita(filo, g_current, 1);     /* the creating thread's set, whole (0.319) */
    fd_tabella_libera(&filo->fdt_mia);         /* its own is not used (0.281) */
    filo->fdt            = capo->fdt;          /* i descrittori sono in comune */
    filo->filo_posto     = posto;
    filo->fili_banda     = 0;                  /* la banda e' del capogruppo */

    /* ! IL PADRE DI UN FILO E' IL CAPOGRUPPO, e fino al 7 settembre 2026 era
     * il padre del capogruppo — cioe' la shell che ha lanciato il programma.
     * Detto cosi' sembra innocuo; quel che voleva dire e' che un filo era un
     * FIGLIO DELLA SHELL. Se moriva senza che nessuno lo aspettasse con
     * thread_attendi, la waitpid della shell lo raccoglieva, la shell tornava
     * al prompt convinta che il programma fosse finito, e il comando
     * successivo partiva sopra un programma ancora vivo.
     *
     * Adesso il ppid resta dentro il gruppo, e sys_waitpid salta i fili in
     * ogni caso (un filo non e' un figlio: si aspetta con thread_attendi).
     * Chi raccoglie il PCB di un filo che nessuno ha aspettato e' il reaper
     * di init, quando del gruppo non resta piu' nessuno vivo. */
    filo->ppid           = capo->pid;
    filo->console        = capo->console;
    filo->sottofondo     = capo->sottofondo;
    filo->uid            = capo->uid;
    filo->traccia        = capo->traccia;          /* SYS_TRACCIA (0.382) */
    seccomp_eredita(filo, g_current);              /* D42: the creating thread's filters */
    ioport_eredita(filo, g_current);               /* ioperm's ports (0.389) */
    filo->gid            = capo->gid;
    filo->ruid = capo->ruid; filo->suid = capo->suid;   /* POSIX ids (0.397) */
    filo->rgid = capo->rgid; filo->sgid = capo->sgid;
    gruppi_eredita(filo, capo);
    filo->heap_start     = capo->heap_start;
    filo->heap_end       = capo->heap_end;
    filo->heap_max       = capo->heap_max;

    /* =====================================================================
     * IL BLOCCO TLS DEL FILO — in cima al suo stack
     *
     * ! OGNI FILO HA IL SUO, e non e' un lusso: `__thread` vuol dire «una
     * copia per flusso», e condividerne una sola fra piu' fili e' proprio la
     * cosa che quella parola promette di non fare. Il codice di terzi la usa
     * senza chiedere il permesso — bfd dichiara `static TLS bfd_error_type
     * bfd_error` — e la std di Rust ci costruisce sopra i suoi thread-local.
     *
     * ! E L'IMMAGINE INIZIALE SI RILEGGE DAL FILE, non si copia da quella del
     * capogruppo. Copiare la sua vorrebbe dire far partire il filo con i
     * VALORI DI ADESSO di un altro flusso — un contatore a meta', un
     * puntatore a un oggetto che il capogruppo sta usando. Quel che serve e'
     * lo stato iniziale, e lo stato iniziale sta nell'eseguibile, che e'
     * ancora aperto (exe_handle) per il caricamento su richiesta.
     *
     * ! STA IN CIMA ALLO STACK DEL FILO, ed e' il posto che non costa niente:
     * quelle pagine sono gia' mappate, lo spazio e' gia' suo, e nessun altro
     * puo' arrivarci. E' anche dove lo mette glibc. Lo stack comincia sotto
     * il blocco, quindi crescendo si allontana invece di avvicinarsi.
     * ===================================================================== */
    /* Anche quando il programma non ha variabili __thread il blocco si fa: sono
     * i byte del TCB (TLS_TCB_SIZE), e servono alla libc per trovare errno (vedi
     * elf_load, dove per la stessa ragione lo si fa a tutti i processi). */
    if (capo->tls_tp != 0) {
        uint32_t tot  = tls_tot;    /* misurato e controllato piu' sopra */
        uint32_t tbase, tp;

        tbase = (cima - tot) & ~15u;
        tp    = tbase + capo->tls_dim;

        /* La parte inizializzata, copiata dal buffer letto PRIMA di creare il
         * task; il resto resta a zero, perche' le pagine dello stack sono
         * state azzerate quando le abbiamo mappate. Qui non si blocca piu'
         * niente: si scrive e basta. */
        {
            uint32_t k;

            for (k = 0; k < capo->tls_filesz && k < TLS_MAX; k++) {
                uint32_t va  = tbase + k;
                paddr_t fis = paging_get_physical(capo->page_directory,
                                                   va & ~(PAGE_SIZE - 1));
                uint8_t *dst;

                if (fis == 0) { tls_buf_lascia(); proc_kill(filo->pid); return ERR(EFAULT); }
                dst = (uint8_t *)paging_finestra_apri(fis);
                dst[va % PAGE_SIZE] = g_tls_buf[k];
                paging_finestra_chiudi();
            }
        }
        tls_buf_lascia();

        /* Il puntatore a se stesso in testa al TCB: %gs:0 legge questo. */
        {
            paddr_t fis = paging_get_physical(capo->page_directory,
                                               tp & ~(PAGE_SIZE - 1));
            uint32_t *tcb;

            if (fis == 0) { proc_kill(filo->pid); return ERR(EFAULT); }
            tcb = (uint32_t *)paging_finestra_apri(fis);
            tcb[(tp % PAGE_SIZE) / 4] = tp;
            paging_finestra_chiudi();
        }

        filo->tls_base = tbase;
        filo->tls_tp   = tp;
        cima           = tbase;     /* lo stack del filo comincia sotto */
    } else {
        tls_buf_lascia();
        filo->tls_tp   = 0;
        filo->tls_base = 0;
    }

    /* ! LA DIRECTORY NON SI COPIA PIU', SI CONDIVIDE (4 settembre 2026): due
     * fili sono un programma solo, e un `cd` che gli altri non vedono e' una
     * sorpresa che si paga dentro una funzione qualunque. Come per `fdt`, e' il
     * PUNTATORE a dire dov'e' quella vera. */
    filo->cwdt = capo->cwdt;
    filo->radicet = capo->radicet;      /* chroot: the program's, as cwdt */

    /* Le tre coordinate della piazzola, che sono anche quel che il gestore
     * dei fault legge per farla crescere:
     *   limit  il fondo, cioe' dove finisce la riserva e comincia la guardia
     *   base   la pagina piu' bassa gia' impegnata (scende a ogni crescita)
     *   top    la cima utile, cioe' sotto il blocco TLS
     * ! `limit` NON E' PIU' ZERO: era il modo di dire «impegnato tutto,
     * niente crescita», e adesso dice dove la crescita si deve fermare. */
    filo->user_stack_base  = prima;
    filo->user_stack_top   = cima;
    filo->user_stack_limit = base;

    /* L'argomento sullo stack, come lo vuole una funzione C: alla partenza
     * ESP punta all'indirizzo di ritorno, e l'argomento sta subito sopra.
     * L'indirizzo di ritorno e' zero apposta — un filo che torna dalla sua
     * funzione invece di chiamare thread_esci() salta a 0 e si prende un
     * fault che si vede, invece di proseguire dentro memoria a caso. */
    esp = (cima - 16) & ~15u;
    {
        paddr_t fis  = paging_get_physical(capo->page_directory, esp - PAGE_SIZE);
        uint32_t *pila;
        uint32_t off;

        esp -= 8;
        fis = paging_get_physical(capo->page_directory, esp & ~(PAGE_SIZE - 1));
        if (fis == 0) { proc_kill(filo->pid); return ERR(ENOMEM); }
        off  = esp % PAGE_SIZE;
        pila = (uint32_t *)paging_finestra_apri(fis);
        pila[off / 4]     = 0;      /* indirizzo di ritorno: nessuno */
        pila[off / 4 + 1] = arg;    /* il primo argomento */
        paging_finestra_chiudi();
    }

    proc_set_entry(filo, entry, esp);
#if defined(__x86_64__)
    /* @EXOS-64: a 64 bit il primo argomento di una funzione non sta sulla pila
     * ma in RDI. La pila salvata del filo ha un posto per lui (quello di EDI:
     * vedi cambio64.asm), e il trampolino del primo avvio lo lascia com'e'. */
    ((uintptr_t *)filo->kernel_esp)[PROC_STACK_OFF_EDI] = arg;
#endif
    proc_set_ready(filo);

    klog(LOG_INFO, "SCHED: filo %u del gruppo %u, posto %u, stack 0x%08x-0x%08x "
                   "(%u KB impegnati su %u), tls 0x%08x",
         filo->pid, filo->tgid, posto, base, cima,
         impegno / 1024, (unsigned)(FILO_STACK_SIZE / 1024), filo->tls_tp);
    return (int)filo->pid;

    /* ! ONE WAY OUT BEFORE THE THREAD EXISTS (analisi voce 9): the stack
     * pages were mapped first and the error returns left them there; the
     * next try got the same slot and paging_map_page wrote over the PTEs,
     * and those pages were lost for good - 2-3 per EAGAIN under load. */
via:
    for (pg = 0; pg < mappate; pg++) {
        uint32_t v = prima + pg * PAGE_SIZE;
        paddr_t  f = paging_get_physical(capo->page_directory, v);

        paging_unmap_page(capo->page_directory, v);
        if (f) pmm_free_page(f & ~(paddr_t)0xFFFu);
    }
    return err;
}

/* =============================================================================
 * L'ATTESA CHE DORME
 *
 * ! CHI ASPETTA NON CONSUMA NIENTE, ed e' tutta la differenza con il lucchetto
 * che gira cedendo la CPU: quello resta READY e lo scheduler continua a
 * sceglierlo per scoprire ogni volta che non puo' fare niente. Qui il filo
 * esce dalla coda e non ci torna finche' qualcuno non lo chiama per nome —
 * cioe' per l'indirizzo su cui si e' fermato.
 *
 * ! E CHI SVEGLIA NON SA CHI STA SVEGLIANDO: cerca l'indirizzo, non il pid.
 * E' cio' che permette a un lucchetto di essere un intero e basta, senza
 * doversi ricordare chi c'e' in coda.
 * ============================================================================= */
void proc_attesa_metti(Process *p, uint32_t dove)
{
    uint32_t s;

    p->attesa_dove = dove;
    if (g_attesa == NULL) return;
    proc_attesa_togli(p);
    s = attesa_secchio_di(p->tgid, dove);
    p->attesa_succ = NULL;
    p->attesa_prec = g_attesa_coda[s];
    if (p->attesa_prec != NULL) p->attesa_prec->attesa_succ = p;
    else                        g_attesa[s] = p;
    g_attesa_coda[s]  = p;
    p->attesa_secchio = s + 1u;
}

void proc_attesa_togli(Process *p)
{
    uint32_t s;

    tempo_togli(p);             /* who dies asleep leaves this list too (0.409) */
    if (p->attesa_secchio == 0) return;
    s = p->attesa_secchio - 1u;
    if (p->attesa_prec != NULL) p->attesa_prec->attesa_succ = p->attesa_succ;
    else                        g_attesa[s] = p->attesa_succ;
    if (p->attesa_succ != NULL) p->attesa_succ->attesa_prec = p->attesa_prec;
    else                        g_attesa_coda[s] = p->attesa_prec;
    p->attesa_succ = p->attesa_prec = NULL;
    p->attesa_secchio = 0;
}

/* (0.373) the waits between processes: one more "group", ATTESA_COMUNE in
 * place of a tgid, and the physical address folded into the bucket's key */
static uint32_t attesa_secchio_fis(paddr_t fis)
{
    return attesa_secchio_di(0xFFFFFFFFu, (uint32_t)fis ^ (uint32_t)((uint64_t)fis >> 32));
}

void proc_attesa_metti_comune(Process *p, paddr_t fis)
{
    uint32_t s;

    p->attesa_dove = ATTESA_COMUNE;
    p->attesa_fis  = fis;
    if (g_attesa == NULL) return;
    proc_attesa_togli(p);
    s = attesa_secchio_fis(fis);
    p->attesa_succ = NULL;
    p->attesa_prec = g_attesa_coda[s];
    if (p->attesa_prec != NULL) p->attesa_prec->attesa_succ = p;
    else                        g_attesa[s] = p;
    g_attesa_coda[s]  = p;
    p->attesa_secchio = s + 1u;
}

int proc_attesa_sveglia_comune(paddr_t fis, int quanti)
{
    uint32_t i;
    int      svegliati = 0;

    if (g_attesa != NULL) {
        Process *p = g_attesa[attesa_secchio_fis(fis)], *dopo;

        for (; p != NULL; p = dopo) {
            dopo = p->attesa_succ;
            if (quanti > 0 && svegliati >= quanti) break;
            if (p->attesa_dove != ATTESA_COMUNE || p->attesa_fis != fis) continue;
            if (p->state != PROC_BLOCKED) continue;
            proc_attesa_togli(p);
            p->attesa_dove = 0;
            p->block_until = 0;
            sched_unblock_locked(p->pid);
            svegliati++;
        }
        return svegliati;
    }
    for (i = 0; i < g_proc_posti; i++) {
        Process *p = PROC_POSTO(i);

        if (quanti > 0 && svegliati >= quanti) break;
        if (p->state != PROC_BLOCKED || p->attesa_dove != ATTESA_COMUNE) continue;
        if (p->attesa_fis != fis) continue;
        p->attesa_dove = 0;
        p->block_until = 0;
        sched_unblock_locked(p->pid);
        svegliati++;
    }
    return svegliati;
}

int proc_attesa_sveglia(uint32_t dove, int quanti)
{
    uint32_t i, tgid = g_current ? g_current->tgid : 0;
    int      svegliati = 0;

    /* voce 22: only the bucket, oldest sleeper first. A zombie or a thread
     * woken by its deadline may still sit there: not BLOCKED, skipped. */
    if (g_attesa != NULL) {
        Process *p = g_attesa[attesa_secchio_di(tgid, dove)], *dopo;

        for (; p != NULL; p = dopo) {
            dopo = p->attesa_succ;
            if (quanti > 0 && svegliati >= quanti) break;
            if (p->attesa_dove != dove || p->tgid != tgid) continue;
            if (p->state != PROC_BLOCKED) continue;
            proc_attesa_togli(p);
            p->attesa_dove = 0;
            p->block_until = 0;
            sched_unblock_locked(p->pid);
            svegliati++;
        }
        return svegliati;
    }

    for (i = 0; i < g_proc_posti; i++) {
        Process *p = PROC_POSTO(i);

        if (quanti > 0 && svegliati >= quanti) break;
        if (p->state != PROC_BLOCKED) continue;
        if (p->attesa_dove != dove)   continue;
        if (p->tgid != tgid)          continue;   /* l'indirizzo vale nel gruppo */

        p->attesa_dove = 0;
        p->block_until = 0;
        sched_unblock_locked(p->pid);
        svegliati++;
    }
    return svegliati;
}

/* =============================================================================
 * LA CANCELLAZIONE ORDINATA — si CHIEDE, non si impone
 *
 * ! UCCIDERE UN FILO SI POTEVA GIA': il tid e' un pid, e `kill` funziona. Il
 * punto e' che non si DEVE — un filo ucciso lascia i lucchetti presi, i file
 * aperti a meta' e la memoria che stava sistemando com'era. Dentro un processo
 * solo, dove tutti vedono le stesse pagine, quello non e' un processo che muore
 * male: e' un programma che continua a girare su strutture rotte.
 *
 * ! PERCIO' QUI NON SI FERMA NIENTE: si lascia un messaggio, e il filo lo
 * legge dove gli fa comodo. Il kernel fa due cose sole, e sono quelle che dal
 * di fuori non si possono fare: mettere il messaggio dove il filo lo trovera',
 * e SCROLLARE chi sta dormendo — perche' un filo addormentato non guarda
 * niente, e senza una scrollata la richiesta arriverebbe solo il giorno che
 * qualcun altro lo sveglia per un altro motivo.
 * ============================================================================= */
int proc_filo_ferma(uint32_t tid)
{
    Process *self = g_current;
    uint32_t i;

    if (self == NULL) return ERR(ESRCH);

    for (i = 0; i < g_proc_posti; i++) {
        Process *p = PROC_POSTO(i);

        if (p->state == PROC_UNUSED || p->state == PROC_ZOMBIE) continue;
        if (p->pid != tid) continue;

        /* ! DEVE ESSERE DEL NOSTRO GRUPPO, come per thread_attendi: chiedere a
         * un task altrui di fermarsi sarebbe un modo per disturbare un
         * programma che non e' nostro. */
        if (p->tgid != self->tgid) return ERR(ESRCH);

        p->ferma = 1;

        if (p->state == PROC_BLOCKED && p->attesa_dove != 0) {
            /* Dorme su un'attesa: lo si sveglia adesso, e la scrollata e'
             * questa. Al risveglio ricontrollera' la sua condizione — e chi
             * vuole potersi fermare guarda `ferma` nella stessa occhiata. */
            proc_attesa_togli(p);
            p->attesa_dove = 0;
            p->block_until = 0;
            sched_unblock_locked(p->pid);
        } else if (p->state == PROC_BLOCKED && p->in_punto) {
            /* ! ASLEEP IN A CANCELLATION POINT (0.349): read, poll, recv,
             * nanosleep. Woken as a caught signal wakes it; its wait loop
             * sees proc_da_interrompere() and returns EINTR, and the libc
             * ends the thread. Before, pthread_cancel left it there until
             * the data came - VLC's threads in poll, for ever. */
            sched_unblock_locked(p->pid);
        } else {
            /* ! NON DORME ANCORA, ED E' IL CASO PERICOLOSO: puo' aver appena
             * guardato `ferma` e stare per addormentarsi. La scrollata si
             * lascia scritta, e la raccogliera' la sua prossima attesa —
             * altrimenti dormirebbe dopo aver guardato, e la richiesta
             * resterebbe li' senza nessuno che la legga. */
            p->scuoti = 1;
        }
        return 0;
    }
    return ERR(ESRCH);
}

/* The old way, now only the last resort of proc_gruppo_aspetta: the threads
 * become zombies where they are. One asleep inside the kernel with a lock in
 * hand keeps it (the takeover in fs_prendi_n and ata_prendi, voce 6 step 1,
 * is what is left). */
static void proc_gruppo_forza(uint32_t tgid, uint32_t risparmia_pid)
{
    uint32_t i;

    for (i = 0; i < g_proc_posti; i++) {
        Process *p = PROC_POSTO(i);

        if (p->state == PROC_UNUSED || p->state == PROC_ZOMBIE) continue;
        if (p->tgid != tgid || p->pid == risparmia_pid) continue;

        if (sched_gira_altrove(p)) { p->da_finire = 2; continue; }
        klog(LOG_WARN, "SCHED: filo %u fermato dove si trovava (stato %u)",
             p->pid, (unsigned)p->state);
        proc_attesa_togli(p);
        ipc_processo_finito(p);
        p->state     = PROC_ZOMBIE;
        p->exit_code = 0;
        p->stato_unix = 0;
        p->da_finire = 0;
        runq_remove(p);
        g_proc_count--;             /* voce 18: sched_dump climbed forever */
    }
}

/* ! NOBODY DIES WHERE HE IS (voce 6, 0.338). A thread of the group may be
 * asleep inside the kernel holding the file or disk lock: made a zombie
 * there, it never gives it back and every file of every process stops. So
 * each one gets da_finire = 2, a thread asleep on a wait is woken as Ctrl+C
 * does (every wait already takes a spurious wake: it looks again), and it
 * ends itself in sched_fine_chiesta at its next return to ring 3, when its
 * locks are back. Interrupts off. Those who call this then wait for them:
 * proc_gruppo_aspetta. */
void proc_gruppo_termina(uint32_t tgid, uint32_t risparmia_pid)
{
    uint32_t i;

    for (i = 0; i < g_proc_posti; i++) {
        Process *p = PROC_POSTO(i);

        if (p->state == PROC_UNUSED || p->state == PROC_ZOMBIE) continue;
        if (p->tgid != tgid || p->pid == risparmia_pid) continue;

        /* ! NOT ITS DESCRIPTORS: they are the group's. The leader closes them. */
        p->da_finire = 2;
        if (p->state == PROC_BLOCKED) {
            proc_attesa_togli(p);
            p->attesa_dove = 0;
            p->block_until = 0;
            sched_unblock_locked(p->pid);
        }
        klog(LOG_DEBUG, "SCHED: filo %u finisce col suo gruppo", p->pid);
    }
}

static int proc_gruppo_altri_vivi(uint32_t tgid, const Process *io)
{
    uint32_t i;
    int      n = 0;

    for (i = 0; i < g_proc_posti; i++) {
        const Process *q = PROC_POSTO(i);

        if (q != io && q->tgid == tgid && q->state != PROC_UNUSED &&
            q->state != PROC_ZOMBIE)
            n++;
    }
    return n;
}

/* Waits for the others of the group to end by themselves (step 4 of voce
 * 6), 2 s at most, then the old way. Sleeps, so it turns interrupts on; it
 * returns with them OFF, as proc_esci wants. */
void proc_gruppo_aspetta(uint32_t tgid)
{
    uint32_t fino = g_ticks + 200u;

    interrupts_disable();
    while (proc_gruppo_altri_vivi(tgid, g_current) > 0) {
        if ((int32_t)(g_ticks - fino) >= 0) {
            klog(LOG_WARN, "SCHED: il gruppo %u non finisce da solo in 2 s", tgid);
            proc_gruppo_forza(tgid, g_current->pid);
            break;
        }
        sched_dormi_fino(g_ticks + 1u);     /* turns interrupts on */
        interrupts_disable();
    }
}

/* The process that asked to stop the machine never returns from sys_reboot,
 * and a file it holds (`reboot > /log`) would keep the volume busy. */
void proc_chiudi_miei_fd(void)
{
    Process *capo = proc_get_by_pid(g_current->tgid);

    interrupts_disable();
    proc_chiudi_fd(g_current);
    interrupts_enable();

    /* ! AND ITS PROGRAM: pm and wserver live on the system disk, and it is
     * always one of them that stops the machine from the desktop (0.302,
     * tools/prova_smonta.sh: "/ occupato, aperto /exwin/bin/pm"). This process
     * never goes back to ring 3, so it will not fault on a page of that file;
     * a thread of it that does has no VMA left and ends. */
    if (capo != NULL && capo->exe_handle >= 0) {
        int h = PROC_EXE_PRENDI(capo);

        capo->n_vma = 0;
        if (h >= 0) vfs_close(h);
    }
    if (capo != NULL) zone_tutte_via(capo);     /* its mapped files too (0.371) */
}

/* Il corpo di proc_exit() e di proc_esci_fatale(): la differenza e' una sola
 * domanda — questa uscita e' un GUASTO? — e sta scritta qui sotto, dov'e' la
 * riga che la usa.
 *
 * ! «CHI ESCE» E «PERCHE' ESCE» SONO DUE COSE DIVERSE, e fino al 7 settembre
 * 2026 questa funzione ne guardava una sola. Decideva se portare via il gruppo
 * in base a CHI stava uscendo — capogruppo si', filo no — e per un'uscita
 * volontaria e' giusto: thread_esci() e' un filo che ha finito il suo lavoro.
 * Ma un page fault non e' un'uscita volontaria, e per un guasto la risposta
 * dipende dal PERCHE': muore uno e restano gli altri, magari con un lucchetto
 * in mano preso da chi non c'e' piu' — che e' esattamente la situazione per
 * cui la cancellazione qui e' cooperativa e non si puo' fare altrimenti. Su
 * Linux un segnale fatale porta via tutto il thread group, per la stessa
 * ragione. */
/* The threads of the process of `ppid` asleep in waitpid (0.313): a child of
 * fork names the process as parent, and the thread that waits may be another
 * one. Interrupts off, as in proc_esci. */
static void sveglia_chi_aspetta_figli(uint32_t ppid)
{
    Process *pa = proc_get_by_pid(ppid);
    uint32_t i, g;

    if (pa == NULL) return;
    g = pa->tgid ? pa->tgid : pa->pid;
    for (i = 0; i < g_proc_posti; i++) {
        Process *q = PROC_POSTO(i);

        if (q->state == PROC_BLOCKED && q->aspetta_figli && q->pid != ppid &&
            (q->tgid ? q->tgid : q->pid) == g)
            sched_unblock_locked(q->pid);
    }
}

static void proc_esci(int32_t exit_code, int fatale, int32_t stato_unix)
{
    uint32_t ppid_erede = 0;    /* chi aspetta il gruppo, se a morire e' un filo */

    interrupts_disable();
    /* ! ALREADY ASKED TO END (voce 6): somebody else is ending the group and
     * waits for this one; waiting for him in turn would hold both for 2 s.
     * It ends as asked, and does not come back. */
    if (g_current->da_finire) sched_fine_chiesta();

    /* voce 6: the others end by themselves first, with their locks given
     * back; the proc_gruppo_termina calls below then find nobody left. */
    if (g_current->pid == g_current->tgid || fatale) {
        proc_gruppo_termina(g_current->tgid, g_current->pid);
        proc_gruppo_aspetta(g_current->tgid);
    }

    klog(LOG_INFO, "SCHED: PID %u '%s' terminato con codice %d",
         g_current->pid, g_current->name, exit_code);

    g_current->exit_code = exit_code;
    g_current->stato_unix = stato_unix;
    /* Se se ne va il processo in primo piano della sua console, il posto
     * torna libero. Senza, un programma terminato per un fault
     * lascerebbe la console con un primo piano che non esiste piu': la
     * shell tornerebbe al prompt e leggerebbe la fine dell'input a ogni
     * tentativo, cioe' un prompt vivo che non accetta piu' un comando. */
    if (sched_console_fg(g_current->console) == (int32_t)g_current->pid ||
        (fatale && sched_console_fg(g_current->console) == (int32_t)g_current->tgid)) {
        /* ! E SE A MORIRE E' UN FILO, IL PRIMO PIANO E' DEL CAPOGRUPPO. Il
         * confronto col proprio pid non lo troverebbe mai, e la console
         * resterebbe con in primo piano un programma che sta per non esserci
         * piu': la shell tornerebbe al prompt e leggerebbe la fine
         * dell'input a ogni tentativo. */
        sched_set_console_fg(g_current->console, 0);
    }

    /* ! CHI ESCE PORTA CON SE' TUTTO IL GRUPPO, ed e' l'unica semantica
     * sicura: gli altri fili vivono nella MEMORIA DI QUESTO PROCESSO, e
     * lasciarli correre mentre lo spazio di indirizzamento se ne va vuol dire
     * codice che gira sopra pagine liberate. E' la stessa scelta di exit_group
     * su Linux, presa per la stessa ragione.
     *
     * Un FILO che esce invece non porta via nessuno: e' il caso normale di
     * thread_esci(), e da qui in poi questa funzione non deve fare quasi
     * niente — i descrittori sono del gruppo, la memoria e' del gruppo. */
    if (g_current->pid == g_current->tgid) {
        proc_gruppo_termina(g_current->tgid, g_current->pid);
    } else if (fatale) {
        /* ! UN FILO CHE MUORE DI GUASTO PORTA VIA IL GRUPPO, e il codice di
         * uscita si scrive sul CAPOGRUPPO: e' il suo pid che il padre sta
         * aspettando con waitpid, non quello del filo (un filo non e' figlio
         * di nessuno fuori dal gruppo — vedi proc_thread_crea). Senza questa
         * riga il padre leggerebbe zero da un programma morto di page fault.
         *
         * ! E IL PADRE DA SVEGLIARE E' QUELLO DEL CAPOGRUPPO. Il `ppid` di un
         * filo sta dentro il gruppo e punta a un task che fra due righe sara'
         * zombie anche lui: svegliare quello vorrebbe dire non svegliare
         * nessuno, e la shell resterebbe ferma in waitpid con tutto il gruppo
         * gia' morto. */
        Process *capo = proc_get_by_pid(g_current->tgid);

        if (capo != NULL) ppid_erede = capo->ppid;

        klog(LOG_ERROR, "SCHED: il filo %u e' morto di guasto (%d): porta via "
             "il gruppo %u", g_current->pid, exit_code, g_current->tgid);

        /* Da qui in poi si prosegue come se a uscire fosse il capogruppo: i
         * descrittori del gruppo si chiudono, e il padre si sveglia. */
        proc_gruppo_termina(g_current->tgid, g_current->pid);

        /* ! IL CODICE SI SCRIVE DOPO, e la prima volta era scritto prima —
         * con l'effetto che la shell leggeva «codice 0» da un programma morto
         * di page fault. proc_gruppo_termina AZZERA l'exit_code di ogni membro
         * che porta via, capogruppo compreso: e' giusto per i fili, che non
         * sono morti di niente, ma il capogruppo qui e' il portavoce del
         * guasto — e' il suo pid che il padre aspetta, ed e' il suo exit_code
         * che il padre legge. */
        if (capo != NULL) { capo->exit_code = exit_code; capo->stato_unix = stato_unix; }
    } else {
        /* its processor time stays in the process's (clock_gettime of a
         * process counts the threads that ended, as Linux) */
        Process *capo = proc_get_by_pid(g_current->tgid);

        if (capo != NULL && capo != g_current) capo->ticks_fili_finiti += g_current->ticks_total;
        ipc_processo_finito(g_current);
        g_current->state = PROC_ZOMBIE;
        g_proc_count--;
        runq_remove(g_current);
        /* ! STACCATO: nessuno lo aspettera', il PCB va al reaper di init
         * (lo raccoglie entro un giro, cento millisecondi). */
        if (g_current->staccato && g_init_task != NULL)
            g_current->ppid = g_init_task->pid;
        /* Sveglia chi lo stesse aspettando con thread_attendi(). */
        else if (g_current->ppid != 0) sched_unblock_locked(g_current->ppid);
        {
            Process *dopo = sched_pick_next();
            sched_switch_to(dopo);
        }
        return;                     /* non si torna */
    }

    /* I descrittori vanno via ADESSO, non al waitpid del padre: vedi
     * proc_chiudi_fd(). Con una pipe aperta, ritardarlo e' uno stallo. */
    proc_chiudi_fd(g_current);

    {   /* the program is over: its session, its terminal (L11) */
        Process *capo = proc_get_by_pid(g_current->tgid);

        sessione_fine_locked(capo ? capo : g_current);
    }
    ipc_processo_finito(g_current);
    g_current->state     = PROC_ZOMBIE;
    g_proc_count--;

    /* NON liberiamo qui page_directory / user_stack / kernel_stack:
     * la page_directory di g_current e' ANCORA quella attiva in CR3 in
     * questo preciso istante (lo switch avviene sotto, dopo). Distruggerla
     * ora significherebbe liberare le pagine fisiche dello spazio
     * d'indirizzamento che la CPU sta ancora usando per eseguire QUESTO
     * stesso codice — pericoloso anche se nella pratica con il bitmap
     * allocator attuale spesso "regge" per puro caso. Lo stesso vale per
     * lo stack kernel: stiamo girando su di esso proprio ora.
     *
     * Tutte le risorse del processo vengono liberate piu' avanti, in
     * sys_waitpid(), quando il genitore raccoglie lo zombie: a quel punto
     * il processo terminato non e' "current" da molto tempo (CR3 e stack
     * sono gia' cambiati piu' volte), quindi liberarle e' sicuro. */

    /* Sveglia il genitore se e' bloccato in waitpid() in attesa di noi.
     * Prima verifica che il genitore sia ancora vivo: se e' gia' UNUSED o
     * ZOMBIE non chiamera' mai waitpid(), e questo processo rimarrebbe
     * zombie per sempre consumando uno slot PCB. In quel caso lo re-parenta
     * a g_init_task (il reaper kernel task), che lo raccogliera' al prossimo
     * ciclo. Se g_init_task non e' ancora inizializzato (avvio molto precoce),
     * lo lascia con ppid=0 — verra' gestito non appena init sara' attivo.
     *
     * Nota: usiamo sched_unblock_locked() perche' siamo gia' dentro una
     * sezione cli (vedi interrupts_disable() in cima a questa funzione): la
     * sched_unblock() pubblica farebbe sti() troppo presto. */
    if (ppid_erede != 0 || g_current->ppid != 0) {
        uint32_t ppid = ppid_erede ? ppid_erede : g_current->ppid;
        int parent_alive = 0;
        uint32_t j;
        for (j = 0; j < g_proc_posti; j++) {
            if ((*PROC_POSTO(j)).pid   == ppid &&
                (*PROC_POSTO(j)).state != PROC_UNUSED &&
                (*PROC_POSTO(j)).state != PROC_ZOMBIE) {
                parent_alive = 1;
                break;
            }
        }
        if (!parent_alive && g_init_task != NULL && ppid_erede == 0) {
            klog(LOG_DEBUG, "SCHED: PID %u orfano, adottato da init (PID %u)",
                 g_current->pid, g_init_task->pid);
            g_current->ppid = g_init_task->pid;
            /* Niente unblock: init scansiona periodicamente, non serve svegliarlo */
        } else {
            sched_unblock_locked(ppid);
            sveglia_chi_aspetta_figli(ppid);
            segnali_figlio_finito(ppid);         /* SIGCHLD, 0.313: the process ended */
        }
    }

    runq_remove(g_current);

    Process *next = sched_pick_next();
    sched_switch_to(next);

    /* Non ritorna */
    for (;;) __asm__ volatile ("hlt");
}

/* Uscita VOLONTARIA. Il capogruppo porta via il gruppo (e' exit_group), un
 * filo se ne va da solo (e' thread_esci). */
void proc_exit(int32_t exit_code)
{
    proc_esci(exit_code, 0, (exit_code & 0xFF) << 8);
}

/* Uscita per GUASTO: page fault, eccezione, interruzione da tastiera. Porta
 * via il gruppo chiunque sia a morire — vedi il commento in testa a
 * proc_esci(). */
void proc_esci_fatale(int32_t exit_code)
{
    proc_esci(exit_code, 1, (exit_code & 0xFF) << 8);
}

/* (D44) A death by signal: SYS_WAITPID still reads exit_code as before
 * (128 + sig, or -11 for a fault - what the programs built until now
 * expect), SYS_ATTENDI_UNIX reads the signal number, as Linux's wait. */
void proc_esci_segnale(int32_t exit_code, int sig)
{
    proc_esci(exit_code, 1, sig & 0x7F);
}

/* =============================================================================
 * proc_reap_zombie — Libera le risorse di un ZOMBIE e segna lo slot UNUSED
 *
 * Chiamata da sys_waitpid() (genitore esplicito) e da init_reaper_task()
 * (orfani adottati). Precondizione: p non deve essere g_current (non si
 * libera lo stack su cui si sta girando) e le interrupt possono essere
 * attive (kfree/paging_destroy_directory non richiedono cli).
 * ============================================================================= */
void proc_reap_zombie(Process *p)
{
    uint32_t  child_pid  = p->pid;
    int32_t   child_code = p->exit_code;
    PDE      *spazio;           /* held for the whole reap (0.391, D59) */
    uintptr_t fl_presa;

    /* ! ONE REAPER PER ZOMBIE, AND THE OTHERS GO AWAY (0.288). A zombie can
     * be wanted by two reapers at once: its parent in sys_waitpid and
     * init_reaper_task, which runs at idle priority and is preempted
     * anywhere. init had seen PROC_ZOMBIE, lost the CPU, and meanwhile the
     * shell collected the child: the slot came back PROC_UNUSED with pid 0,
     * init resumed and took it for an orphan thread (tgid 9 != pid 0, no
     * live member in group 9) and reaped it AGAIN. With pid 0,
     * irq_unbind_process matched every free owner slot and masked IRQ 0-7:
     * no more timer, every process asleep forever, the boot stopped after
     * "libc.so caricata" (prova_mariadb_svc, about one start in two with
     * the host busy; caught with a trace of the PIC writes). It also freed
     * the same pages twice.
     *
     * So the reaper first takes the PCB with a compare-and-swap (there is
     * SMP: a cli would not be enough), and only on a PCB that is still a
     * zombie once taken. Whoever comes second finds it taken or no longer
     * a zombie and does nothing. */
    /* the PCB taken and its space held in one step, interrupts off: between
     * the two another reaper could otherwise destroy the space and a new
     * process get the same page as its directory */
    fl_presa = read_eflags();
    interrupts_disable();
    if (p->state != PROC_ZOMBIE ||
        !__sync_bool_compare_and_swap(&p->in_raccolta, 0u, 1u)) {
        if (fl_presa & (1u << 9)) interrupts_enable();
        klog(LOG_DEBUG, "SCHED: PCB 0x%x (PID %u) gia' raccolto da un altro",
             (unsigned)(uintptr_t)p, child_pid);
        return;
    }
    if (p->state != PROC_ZOMBIE || p->pid != child_pid) {
        p->in_raccolta = 0;
        if (fl_presa & (1u << 9)) interrupts_enable();
        klog(LOG_DEBUG, "SCHED: PCB 0x%x (PID %u) gia' raccolto da un altro",
             (unsigned)(uintptr_t)p, child_pid);
        return;
    }
    spazio = spazio_tieni_di(p);
    if (fl_presa & (1u << 9)) interrupts_enable();

    /* L'eseguibile tenuto aperto per il caricamento su richiesta. Va
     * chiuso qui e non prima: finche' il processo esiste puo' faultare su
     * una pagina che non ha ancora toccato, e la sorgente e' quella. Un
     * handle non chiuso e' uno slot del VFS perso per sempre — dopo
     * VFS_MAX_OPEN processi terminati non si aprirebbe piu' niente. */
    {
        int h = PROC_EXE_PRENDI(p);

        p->n_vma = 0;
        if (h >= 0) vfs_close(h);
    }
    zone_libera(p);                     /* its zones of files, and the list (0.371) */

    /* E i file che il processo aveva ancora aperti.
     *
     * Non lo faceva nessuno: chi usciva senza chiudere — un programma che
     * termina per un errore, o semplicemente uno che si fida dell'uscita —
     * lasciava lo slot VFS occupato per sempre. Il conto arriva dopo
     * VFS_MAX_OPEN volte, con un `open()` che risponde EMFILE senza che
     * nessuno stia tenendo aperto niente, e non e' un guasto su cui sia
     * facile risalire alla causa.
     *
     * Si vedeva poco finche' i programmi aprivano un file per volta e lo
     * chiudevano; un compilatore ne tiene aperti sei o sette, e ogni
     * invocazione che finisce male ne perde altrettanti.
     *
     * Qui e non in sys_exit: un processo terminato da un fault non passa
     * da sys_exit, e sono proprio quelli che i file li lasciano aperti. */
    /* ! UN FILO NON CHIUDE LA TABELLA DEI DESCRITTORI: non e' sua, e chi resta
     * nel gruppo la sta ancora usando. Si riporta il puntatore sulla propria —
     * che e' vuota, perche' il PCB nasce azzerato — cosi' la spazzata qui
     * sotto passa a vuoto invece di chiudere i file dei fratelli. */
    if (p->fdt != &p->fdt_mia) p->fdt = &p->fdt_mia;

    /* ! SPAZZATA DI SICUREZZA, non la chiusura vera. I descrittori li
     * rilascia proc_chiudi_fd() nel momento in cui il processo muore
     * (proc_exit / proc_kill), perche' con una pipe aperta aspettare il
     * waitpid del padre e' uno stallo — vedi il commento su
     * proc_chiudi_fd(). Qui resta il giro di controllo per un processo
     * arrivato a ZOMBIE per una strada che un giorno dimenticasse di
     * chiamarla: proc_chiudi_fd e' idempotente, quindi non costa niente
     * e non chiude niente due volte. */
    proc_chiudi_fd(p);
    /* and the table itself (0.281): blocks and directories go back to
     * kmalloc. A thread's own is empty (ind NULL), nothing to give back. */
    fd_tabella_libera(&p->fdt_mia);

    /* =========================================================================
     * ! LA PIAZZOLA DI UN FILO SI SMONTA QUANDO IL FILO MUORE, e non basta
     * aspettare che muoia il gruppo.
     *
     * Le piazzole SI RIUSANO: filo_posto_libero guarda chi e' vivo, quindi
     * appena questo PCB torna UNUSED il posto e' di chi lo chiede dopo. Se le
     * pagine di adesso restassero mappate, il filo nuovo se le troverebbe
     * sotto — con dentro i dati di questo — e proc_thread_crea ne mapperebbe
     * altre sopra: paging_map_page sovrascrive la voce senza dire niente, e
     * quelle di prima sarebbero perse per sempre. Sedici pagine per filo, a
     * ogni giro.
     *
     * Si passa tutta la piazzola e non solo la parte impegnata: sono 512
     * giri (2 MB, dal 28 settembre 2026), e cosi' non dipende da quanto lo
     * stack fosse cresciuto.
     * ========================================================================= */
    /* on the space held at the start (0.391): never re-read from the PCB */
    if (p->filo_posto != 0 && spazio != NULL &&
        p->user_stack_limit != 0) {
        uint32_t v;
        /* its brothers may be running on other processors: one TLB round,
         * the frames after it (0.321, paging.h) */
        int lotto = paging_lotto_apri(spazio);

        for (v = p->user_stack_limit;
             v < p->user_stack_limit + FILO_STACK_SIZE; v += PAGE_SIZE) {
            paddr_t f = paging_get_physical(spazio, v);

            if (f == 0) continue;
            paging_unmap_page(spazio, v);
            paging_lotto_libera(f);
        }
        paging_lotto_chiudi(lotto);
    }

    /* ! LO SPAZIO DI INDIRIZZAMENTO E' DEL GRUPPO, non del PCB, e si libera
     * quando non resta nessuno a usarlo. Un filo che finisce non deve portarsi
     * via la memoria dei suoi fratelli; e il capogruppo, che quando esce li
     * termina tutti, potrebbe comunque essere raccolto PRIMA che i loro PCB
     * siano stati raccolti. Contare i vivi e' l'unico modo di sapere se questa
     * page directory serve ancora a qualcuno. */
    /* ! THE LAST LIVE MEMBER GONE: THE SPACE DIES (0.391, D59). Its existence
     * reference goes (once: two reapers can both see nobody alive), every
     * other PCB not being reaped forgets it so no later reap finds it, and
     * the destruction itself is done by whoever lets go last - this reaper
     * at the spazio_lascia below, or another still walking it. Up to 0.390
     * the first to see nobody alive destroyed it at once, under the feet of
     * a reaper unmapping a thread's stack in it. */
    if (spazio != NULL) {
        uintptr_t fl = read_eflags();
        int       muore;

        interrupts_disable();
        muore = proc_spazio_vivi(spazio, p) == 0;
        if (muore) proc_spazio_scorda(spazio);
        if (fl & (1u << 9)) interrupts_enable();
        if (muore) spazio_uccidi(spazio);
    }
    p->page_directory = NULL;
    if (spazio != NULL) spazio_lascia(spazio);
    if (p->kernel_stack_base) {
        uint32_t usata = proc_pila_usata(p);

        if (usata > g_pila_max) {
            uint32_t i;

            g_pila_max     = usata;
            g_pila_max_pid = p->pid;
            for (i = 0; i + 1u < PROCESS_NAME_LEN && p->name[i]; i++)
                g_pila_max_nome[i] = p->name[i];
            g_pila_max_nome[i] = 0;
        }
        pila_libera(p->kernel_stack_base);
    }

    /* Deregistra eventuale nome servizio e scarta la mailbox: senza
     * questo, un driver che crasha e viene riassorbito lascerebbe il suo
     * nome "fantasma" nel registro, bloccando per sempre ipc_register()
     * per chiunque tenti di ripartire con lo stesso nome (es. restart
     * automatico del driver). */
    ipc_cleanup_process(child_pid);

    /* ! E I DISCHI CHE SERVIVA. Un driver USB che muore lascia dietro di se'
     * un dispositivo a blocchi che nessuno serve piu' e, se qualcuno stava
     * leggendo, un processo addormentato in attesa di una risposta che non
     * puo' arrivare. Vedi kernel/include/blkr3.h. */
    blkr3_processo_morto(child_pid);

    /* Chiude le zone di memoria condivisa che teneva aperte.
     *
     * ! LE PAGINE SONO GIA' A POSTO: paging_destroy_directory qui sopra le ha
     * smontate passando dal PMM, che ha tolto questo processo dal conteggio
     * dei proprietari. Quello che manca e' il NOME — una zona il cui ultimo
     * utente e' morto deve sparire, o il nome resta occupato da nessuno e chi
     * riparte non puo' piu' usarlo. E' lo stesso guasto che il commento qui
     * sopra descrive per i servizi IPC. */
    shm_cleanup_process(p);

    /* Rilascia eventuale IRQ hardware rivendicato: senza questo, un
     * driver che crasha lascerebbe l'IRQ orfano, permanentemente
     * mascherato o instradato a un PID ormai riciclato. */
    irq_unbind_process(child_pid);
    /* and the ports and MMIO windows of its group, if it was the last */
    if (proc_gruppo_vivi(p->tgid ? p->tgid : child_pid) == 0)
        hw_risorse_rilascia(p->tgid ? p->tgid : child_pid);
    /* its list of port windows (a kmalloc since 30/11/2026) */
    if (p->io_finestre) {
        IoFinestra *v = p->io_finestre;
        uintptr_t   fl = read_eflags();

        interrupts_disable();
        p->io_finestre = NULL; p->io_finestre_n = 0; p->io_finestre_posti = 0;
        if (fl & (1u << 9)) interrupts_enable();
        kfree(v);
    }

    /* its affinity, and the processors reserved to its group (0.319) */
    aff_togli(p);
    if (p->pid == p->tgid) riserve_del_gruppo_finito(p->tgid);

    {   /* voce 22: out of its bucket before the slot is free */
        uintptr_t fl = read_eflags();

        interrupts_disable();
        proc_attesa_togli(p);
        if (fl & (1u << 9)) interrupts_enable();
    }
    segnali_timer_libera(p);            /* its POSIX timers (0.388) */
    seccomp_libera(p);                  /* D42: its filters */
    gruppi_libera(p);                   /* its supplementary groups (0.404) */
    p->state             = PROC_UNUSED;
    p->pid               = 0;
    p->ppid              = 0;
    p->page_directory    = NULL;
    p->user_stack_base   = 0;
    p->user_stack_limit  = 0;
    p->kernel_stack_base = 0;
    __sync_synchronize();
    p->in_raccolta       = 0;

    klog(LOG_DEBUG, "SCHED: riassorbito PID %u (code=%d)", child_pid, child_code);
}

void proc_kill(uint32_t pid)
{
    uint32_t i;
    for (i = 0; i < g_proc_posti; i++) {
        if ((*PROC_POSTO(i)).pid == pid &&
            (*PROC_POSTO(i)).state != PROC_UNUSED &&
            (*PROC_POSTO(i)).state != PROC_ZOMBIE) {

            klog(LOG_INFO, "SCHED: kill PID %u", pid);
            /* Anche qui, e per lo stesso motivo di proc_exit(): un
             * processo ucciso da un fault non passa da sys_exit, ed e'
             * proprio quello che lascerebbe una pipe aperta per sempre. */
            if (sched_gira_altrove(PROC_POSTO(i))) {
                (*PROC_POSTO(i)).da_finire = 1;    /* vedi sched_fine_chiesta */
                return;
            }
            proc_chiudi_fd(PROC_POSTO(i));
            ipc_processo_finito(PROC_POSTO(i));
            (*PROC_POSTO(i)).state = PROC_ZOMBIE;
            runq_remove(PROC_POSTO(i));
            g_proc_count--;
            return;
        }
    }
    klog(LOG_WARN, "SCHED: kill PID %u non trovato", pid);
}

Process *proc_get_current(void)
{
    return g_current;
}

/* =============================================================================
 * proc_filo_stacca — nessuno aspettera' questo filo (pthread_detach)
 *
 * Da chiamare a interruzioni spente. Se il filo e' gia' zombie lo si da'
 * subito a init; se e' vivo lo fara' proc_esci quando esce. Il capogruppo non
 * si stacca: e' lui che il padre aspetta con waitpid.
 * ============================================================================= */
int proc_filo_stacca(uint32_t tid)
{
    Process *p = proc_get_by_pid(tid);

    if (g_current == NULL || p == NULL)  return ERR(ESRCH);
    if (p->tgid != g_current->tgid)     return ERR(ESRCH);
    if (p->pid == p->tgid)              return ERR(EINVAL);
    if (p->staccato)                    return ERR(EINVAL);
    p->staccato = 1;
    if (p->state == PROC_ZOMBIE && g_init_task != NULL)
        p->ppid = g_init_task->pid;
    return 0;
}

Process *proc_get_by_pid(uint32_t pid)
{
    uint32_t i;

    if (g_pid_posto != NULL) {          /* voce 22: the hint first */
        uint32_t s = g_pid_posto[pid & g_pid_maschera];

        if (s != 0 && s - 1u < g_proc_posti) {
            Process *p = PROC_POSTO(s - 1u);

            if (p->pid == pid && p->state != PROC_UNUSED) return p;
        }
    }
    for (i = 0; i < g_proc_posti; i++) {
        if ((*PROC_POSTO(i)).pid == pid &&
            (*PROC_POSTO(i)).state != PROC_UNUSED) {
            if (g_pid_posto != NULL) g_pid_posto[pid & g_pid_maschera] = i + 1u;
            return PROC_POSTO(i);
        }
    }
    return NULL;
}

/* =============================================================================
 * LO SPAZIO DEGLI INDIRIZZI E' DEL GRUPPO (kernel 0.230, 2 ottobre 2026)
 *
 * I fili di un processo hanno la stessa page directory, quindi lo stesso
 * spazio degli indirizzi; ma heap_start/heap_end/heap_max stanno nel PCB, e
 * proc_filo_crea li COPIAVA. Da li' ogni filo aveva il suo heap_end, fermo al
 * momento della nascita. Il primo filo che chiamava sbrk (la malloc) o mmap
 * riceveva indirizzi che un altro filo aveva gia' avuto, e paging_map_page vi
 * metteva sopra pagine nuove AZZERATE: i dati della malloc sparivano. Gecko
 * cadeva dentro malloc seguendo un `succ` fatto di testo, o trovava zeri in
 * mezzo a un blocco.
 *
 * Adesso chi tocca lo spazio (sbrk, mmap, munmap, shm, dma, fb, mmio: gli
 * involucri *_gruppo in syscall_impl.c) prende il lucchetto del capogruppo,
 * lavora sul heap_end del capogruppo e lo riporta li'. Il lucchetto, e non
 * le interruzioni spente, perche' quelle syscall allocano e azzerano pagine
 * e possono chiedere spazio allo swap: lavoro lungo che deve poter essere
 * interrotto. Chi lo trova occupato cede la CPU e riprova.
 * ============================================================================= */
Process *proc_spazio_capo(Process *p)
{
    Process *capo;

    if (p == NULL || p->tgid == 0 || p->tgid == p->pid) return p;
    capo = proc_get_by_pid(p->tgid);
    /* Il capogruppo e' sparito (non dovrebbe: il gruppo muore con lui): si
     * resta sul filo, come prima di questa correzione. */
    return capo ? capo : p;
}

/* spazio_occupato holds the pid of the thread inside (0xFFFFFFFF with no
 * current process): a thread made zombie in there no longer spins its
 * brothers forever (analisi_kernel voce 6, step 1). */
void proc_spazio_prendi(Process *capo)
{
    Process *me = proc_get_current();
    uint32_t io = me ? me->pid : 0xFFFFFFFFu;

    for (;;) {
        uint32_t flag = read_eflags(), chi;
        Process *d;

        interrupts_disable();
        chi = capo->spazio_occupato;
        if (!chi) {
            capo->spazio_occupato = io;
            if (flag & 0x200u) interrupts_enable();
            return;
        }
        if (chi != 0xFFFFFFFFu && ((d = proc_get_by_pid(chi)) == NULL || d->state == PROC_ZOMBIE)) {
            capo->spazio_occupato = io;
            if (flag & 0x200u) interrupts_enable();
            klog(LOG_ERROR, "SCHED: address space lock of pid %u held by dead pid %u: taken over",
                 capo->pid, chi);
            return;
        }
        if (flag & 0x200u) interrupts_enable();
        sched_yield();
    }
}

void proc_spazio_lascia(Process *capo)
{
    capo->spazio_occupato = 0;
}

/* =============================================================================
 * sched_dump — Stampa stato scheduler (debug)
 * ============================================================================= */
void sched_dump(void)
{
    uint32_t i;
    static const char *state_names[] = {
        "UNUSED", "READY", "RUNNING", "BLOCKED", "ZOMBIE", "SLEEPING"
    };

    klog(LOG_INFO, "SCHED dump (tick=%u, switch=%u, procs=%u):",
         g_ticks, g_switch_count, g_proc_count);

    for (i = 0; i < g_proc_posti; i++) {
        Process *p = PROC_POSTO(i);
        if (p->state == PROC_UNUSED) continue;

        const char *sname = (p->state <= PROC_SLEEPING)
                            ? state_names[p->state] : "?";
        klog(LOG_INFO, "  PID=%3u %-20s %-8s prio=%u tick=%u",
             p->pid, p->name, sname, p->priority, p->ticks_total);
    }
}

/* =============================================================================
 * sched_init — Inizializza lo scheduler
 *
 * Deve essere chiamata DOPO: gdt_install, idt_install, isr_install,
 * pmm_init, paging_init, kmalloc_init.
 * ============================================================================= */
void sched_init(void)
{
    uint32_t i;

klog(LOG_INFO, "SCHED: inizializzazione scheduler preemptive...");

    {
        /* the hardware ceiling (sched.h): the kernel stacks must fit both in
         * the RAM and in the kernel zone */
        uint64_t ram    = (uint64_t)pmm_get_total_pages() * PAGE_SIZE;
        uint32_t da_ram = (uint32_t)(ram / KERNEL_STACK_SIZE);
        uint32_t zona   = USER_SPACE_BASE / KERNEL_STACK_SIZE;
        uint32_t voci;

        /* 0.315: with the stacks' window (paging.h) the kernel zone no
         * longer bounds them - only the RAM, and the window's slots */
        if (paging_pile_init() != 0)
            klog(LOG_WARN, "SCHED: niente finestra per le pile, restano nei primi 64 MB");
        if (paging_pile_base() != 0) {
            zona = paging_pile_posti();
            klog(LOG_INFO, "SCHED: pile del kernel nella finestra 0x%08x%08x, da tutta la RAM",
                 (uint32_t)((uint64_t)paging_pile_base() >> 32), (uint32_t)paging_pile_base());
        }

        g_proc_max = da_ram < zona ? da_ram : zona;
        g_proc_max -= g_proc_max % PROC_BLOCCO;
        voci = g_proc_max / PROC_BLOCCO;
        g_proc_blocchi = (struct Process **)kmalloc(voci * sizeof(struct Process *));
        if (g_proc_blocchi == NULL) kpanic("SCHED: niente memoria per la tabella dei processi");
        for (i = 0; i < voci; i++) g_proc_blocchi[i] = NULL;
        g_proc_posti = 0;
        {   /* voce 22: the two hashes; without them, the scans */
            uint32_t np = potenza_di_due(g_proc_max), na = potenza_di_due(g_proc_max / 4u);

            g_pid_posto = (uint32_t *)kmalloc(np * sizeof(uint32_t));
            g_attesa      = (Process **)kmalloc(na * sizeof(Process *));
            g_attesa_coda = (Process **)kmalloc(na * sizeof(Process *));
            if (g_pid_posto != NULL) {
                for (i = 0; i < np; i++) g_pid_posto[i] = 0;
                g_pid_maschera = np - 1u;
            }
            if (g_attesa == NULL || g_attesa_coda == NULL) {
                if (g_attesa)      kfree(g_attesa);
                if (g_attesa_coda) kfree(g_attesa_coda);
                g_attesa = g_attesa_coda = NULL;
            } else {
                for (i = 0; i < na; i++) g_attesa[i] = g_attesa_coda[i] = NULL;
                g_attesa_maschera = na - 1u;
            }
            klog(LOG_INFO, "SCHED: tabelle dei PID %u e delle attese %u%s", (unsigned)np,
                 (unsigned)na, (g_pid_posto && g_attesa) ? "" : " (in parte senza memoria)");
        }
        /* the first blocks now: the boot starts a few dozen tasks */
        for (i = 0; i < 64 / PROC_BLOCCO; i++)
            if (proc_blocco_in_piu() != 0) kpanic("SCHED: niente memoria per il pool dei processi");
        klog(LOG_INFO, "SCHED: %u posti per processi e fili, fino a %u",
             (unsigned)g_proc_posti, (unsigned)g_proc_max);
    }

    /* Azzera strutture */
    for (i = 0; i < g_proc_posti; i++) {
        (*PROC_POSTO(i)).state = PROC_UNUSED;
    }
    for (i = 0; i <= PRIO_MAX; i++) {
        g_run_queue[i] = NULL;
    }
g_ticks        = 0;
    g_next_pid     = 1;
    g_proc_count   = 0;
    g_switch_count = 0;

    /* -------------------------------------------------------------------------
     * PIT già configurato in entry.asm (100Hz) prima che la paginazione
     * fosse attiva. Qui registriamo solo l'handler — NON sblocchiamo
     * ancora IRQ0: farlo ora, prima che g_current sia impostato, causa
     * un crash quando il primo tick arriva e sched_irq0_handler tenta
     * di operare su g_current == NULL.
     * ------------------------------------------------------------------------- */
    irq_register_handler(0, sched_irq0_handler);

/* -------------------------------------------------------------------------
     * Crea il task idle (PID 0, priorità minima)
     * Eseguito quando nessun altro processo è READY.
     * ------------------------------------------------------------------------- */
    g_ozio[cpu_n()] = proc_create("idle", IN_NUMERO(idle_task_fn), PRIO_IDLE, 1);

if (g_idle_task == NULL) {
        kpanic("SCHED: impossibile creare idle task!");
    }
    klog(LOG_INFO, "SCHED: idle task creato (PID %u)", g_idle_task->pid);

    /* -------------------------------------------------------------------------
     * Crea il task init/reaper (kernel task, priorita' IDLE)
     * Adotta gli orfani e raccoglie i loro ZOMBIE, evitando che slot PCB
     * vengano persi per sempre. Gira a PRIO_IDLE per non interferire con
     * processi utente, ma ha priorita' maggiore di idle (viene schedulato
     * prima quando entrambi sono READY) grazie all'ordine di inserimento
     * nella run queue (init viene aggiunto dopo idle, ma stesso livello).
     * Anche se avesse stessa priorita' di idle, basta che giri comunque
     * ogni pochi tick — basta PRIO_IDLE per i nostri scopi.
     * ------------------------------------------------------------------------- */
    g_init_task = proc_create("init", IN_NUMERO(init_reaper_task), PRIO_IDLE, 1);

if (g_init_task == NULL) {
        kpanic("SCHED: impossibile creare init task!");
    }
    klog(LOG_INFO, "SCHED: init/reaper task creato (PID %u)", g_init_task->pid);

    /* -------------------------------------------------------------------------
     * Imposta il processo corrente al task idle per avviare lo scheduler.
     * Il primo context switch avverrà al prossimo IRQ0.
     * -------------------------------------------------------------------------
     * NOTA: A questo punto NON c'è ancora un "processo kernel principale" nel
     * sistema scheduler. kernel_main() gira fuori dallo scheduler finché
     * non chiama sched_start() che fa il salto al primo processo.
     * ------------------------------------------------------------------------- */
    g_idle_task->state = PROC_RUNNING;
    g_corrente[cpu_n()] = g_idle_task;

    /* Sblocca IRQ0 a livello PIC ORA (g_current è valido, safe per il primo
     * tick). Il CPU IF resta 0 finché kernel_main non chiama
     * interrupts_enable() al PASSO 12 — quindi nessun tick può ancora
     * arrivare qui. Ma il PIC deve essere già smascherato PRIMA di quel
     * punto perché fat12_init() (PASSO 13, subito dopo) usa fdc_delay_ms()
     * che attende g_ticks avanzare: se IRQ0 restasse mascherato fino a
     * sched_start() (fine boot), g_ticks non avanzerebbe mai durante il
     * caricamento del filesystem/driver, bloccando fat12_init in un hlt
     * infinito. */
    pic_unmask_irq(0);

/* FIX BUG #1: rimosso reset g_next_pid = 1.
     * Il reset causava una PID collision: idle ottiene PID 1 (g_next_pid parte
     * da 1 e viene incrementato da proc_create), init ottiene PID 2, poi il
     * reset a 1 faceva sì che il prossimo processo (la shell) ricevesse di nuovo
     * PID 1 — identico all'idle. proc_get_by_pid(1), sched_unblock_locked(ppid)
     * e il reaper puntavano all'idle invece della shell, causando hang in
     * waitpid e zombie leak. g_next_pid continua normalmente da 3 in poi. */

    klog(LOG_INFO, "SCHED: scheduler inizializzato, idle task attivo");

    /* NOTA: IRQ0 resta mascherato e sched_init() ritorna normalmente.
     * kernel_main() continua l'avvio (syscall, fat12, driver, shell) con
     * interrupt abilitati ma timer fermo — nessun tick prematuro può
     * arrivare durante il caricamento. Solo sched_start(), chiamata a
     * fine boot, sblocca IRQ0 e cede definitivamente il controllo. */
}

/* =============================================================================
 * sched_start — sblocca IRQ0 e cede il controllo allo scheduler. Non ritorna.
 * Va chiamata come ultimo passo di kernel_main(), dopo che driver, servizi
 * e shell sono stati caricati e resi READY.
 * ============================================================================= */
/* =============================================================================
 * sched_stop — congela lo scheduling senza fermare il tempo
 *
 * Usata dalla procedura di arresto (kernel/arch/x86/power.c). Da questo
 * momento sched_irq0_handler continua a incrementare g_ticks ma non
 * esegue più context switch: il processo che ha chiamato l'arresto
 * prosegue indisturbato fino allo spegnimento.
 *
 * NON maschera IRQ0, di proposito. Mascherarlo fermerebbe g_ticks, e
 * tutto ciò che serve ancora — il conto alla rovescia e i delay del
 * driver FDC durante la sincronizzazione del filesystem — è basato
 * proprio su g_ticks: si bloccherebbe per sempre. È lo stesso errore che
 * causò il deadlock del PIC a luglio 2026, in forma diversa.
 *
 * Non c'è una sched_resume(): l'arresto è definitivo per costruzione.
 * ============================================================================= */
void sched_stop(void)
{
    g_sched_stopped = 1;
    klog(LOG_INFO, "SCHED: scheduling fermato (tick ancora attivo)");
}

int sched_fermo(void) { return g_sched_stopped; }

void sched_start(void)
{
    klog(LOG_INFO, "SCHED: avvio - sblocco IRQ0, %u processi pronti",
         g_proc_count);

pic_unmask_irq(0);

interrupts_enable();

/* Da qui il kernel è guidato interamente dagli interrupt: IRQ0 (timer)
     * esegue i context switch, il syscall gate gestisce le richieste ring3.
     * kernel_main() non riprende mai il controllo. */
    for (;;) {
        /* ! QUESTO E' L'OZIO VERO DEL PROCESSORE D'AVVIO: chi ha chiamato
         * sched_start() e' il compito «idle» stesso, e ci resta. Come in
         * idle_task_fn, prima di fermarsi lascia il kernel agli altri
         * processori: senza, lo teneva finche' non girava un programma, e un
         * programma solo sul secondo processore restava fermo al suo battito
         * ad aspettarlo (misurato: andava a un quinto). */
        __asm__ volatile ("cli" ::: "memory");     /* as in idle_task_fn (0.362) */
        if (ozio_cede()) continue;
        bkl_ozio();
        __asm__ volatile ("sti; hlt" ::: "memory");
    }
}


/* =============================================================================
 * sched_sonda: who holds what, written to the log by the countdown of guardia
 * (voce 58). At two cores the laptop stops answering with no disk error, and
 * by then no program can be loaded to ask. Reads only, without locks: it may
 * run in the wait for the kernel lock itself. Stack words inside the kernel
 * are candidates for where a process waits: addr2line on kernel-intero.elf.
 * ============================================================================= */
extern char _kernel_start[], _kernel_end[];
extern uint32_t vfs_stato_lucchetto(void);
extern void ata_stato_lucchetto(uint32_t *chi, uint32_t *livelli, uint32_t *attesa);
extern void ata_sonda_lucchetto(void);

void sched_sonda(void)
{
    uint32_t coda, turno, chi, dd, dl, da, i, c;

    bkl_stato(&coda, &turno, &chi);
    ata_stato_lucchetto(&dd, &dl, &da);
    klog(LOG_WARN, "SONDA: tick %u cpu %u, kernel coda %u turno %u tiene cpu+1 %u, "
         "disco pid %u livelli %u attesa %u, vfs pid %u", g_ticks, cpu_n(), coda,
         turno, chi, dd, dl, da, vfs_stato_lucchetto());
    if (dd != 0) ata_sonda_lucchetto();
    for (c = 0; c < g_cpu_posti; c++) {
        const Process *q = g_corrente[c];

        if (q != NULL)
            klog(LOG_WARN, "SONDA: cpu %u gira pid %u %s stato %u", c, q->pid,
                 q->name, (uint32_t)q->state);
    }
    for (i = 0; i < g_proc_posti; i++) {
        const Process *p = PROC_POSTO(i);
        uintptr_t v[6];
        uint32_t  n = 0, k;

        if (p->state == PROC_UNUSED) continue;
        for (k = 0; k < 6; k++) v[k] = 0;
        if (p->kernel_esp != 0 && p->state != PROC_RUNNING) {
            const uintptr_t *s = (const uintptr_t *)p->kernel_esp;

            /* ! NOT PAST THE TOP OF ITS STACK (kernel 0.322): 128 words from
             * a kernel_esp near the top read the unmapped page after it, and
             * the probe itself ended in a kernel page fault - at 64 bit, on
             * the first dump asked of it in QEMU (8 November 2026) */
            for (k = 0; k < 128 && n < 6; k++) {
                if (p->kernel_stack_top != 0 &&
                    (uintptr_t)&s[k] + sizeof(uintptr_t) > (uintptr_t)p->kernel_stack_top) break;
                if (s[k] >= (uintptr_t)_kernel_start && s[k] < (uintptr_t)_kernel_end)
                    v[n++] = s[k];
            }
        }
        klog(LOG_WARN, "SONDA: pid %u %s st %u cpu %u blk %u pila %x %x %x %x %x %x",
             p->pid, p->name, (uint32_t)p->state, (uint32_t)p->cpu, p->block_until,
             (uint32_t)v[0], (uint32_t)v[1], (uint32_t)v[2], (uint32_t)v[3],
             (uint32_t)v[4], (uint32_t)v[5]);
    }
}
