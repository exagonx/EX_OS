/* =============================================================================
 * kernel/arch/x86_64/paging64.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * LA PAGINAZIONE A 64 BIT (@EXOS-64, tappa 3c — 10 ottobre 2026)
 *
 * E' la stessa interfaccia di kernel/include/paging.h: chi chiama
 * paging_map_page o paging_create_directory non sa quale dei due file c'e'
 * sotto. Cambia solo cio' che il processore impone: le tabelle sono a QUATTRO
 * livelli (PML4, PDPT, PD, PT) con voci di otto byte e 512 voci per tabella,
 * dove a 32 bit erano due livelli da 1024 voci di quattro byte.
 *
 * ! LA DISPOSIZIONE DELLA MEMORIA E' QUELLA DEL KERNEL A 32 BIT, ed e' una
 * scelta: sched, exec, mmap, lo scambio su disco la danno per buona, e
 * cambiarla insieme alla larghezza dei registri vorrebbe dire non sapere mai
 * quale delle due cose ha rotto.
 *   - la FASCIA KERNEL: i primi 64 MB (0 -> USER_SPACE_BASE) mappati su se
 *     stessi, uguali in ogni processo. Le tabelle delle pagine nascono li'
 *     (pmm_alloc_page_kernel), e per questo si leggono col loro indirizzo
 *     fisico da qualunque spazio;
 *   - i programmi da USER_SPACE_BASE in su;
 *   - la directory del KERNEL mappa su se stessa tutta la RAM (sotto i 4 GB);
 *     quella di un processo solo la fascia, e una pagina fuori dalla fascia
 *     si raggiunge dalla FINESTRA (paging_finestra_apri).
 *
 * ! «PDE *» RESTA IL NOME DI UNO SPAZIO DI INDIRIZZI. A 32 bit e' la page
 * directory, qui e' la PML4: per gli altri file e' una maniglia opaca, e
 * nessuno fuori da qui ci guarda dentro.
 *
 * COME LA FASCIA E' CONDIVISA. Sta tutta nella prima PD (il primo gigabyte):
 * le sue prime 32 voci, 2 MB l'una. Ogni processo ha PML4, PDPT e prima PD
 * sue, e in quelle 32 voci una COPIA di quelle del kernel. I primi 4 MB sono
 * a pagine da 4 KB (due tabelle, k_pt_bassa): dentro ci sono la finestra e
 * l'APIC, che si cambiano una pagina alla volta - e siccome le tabelle sono
 * le stesse per tutti, chi le cambia le cambia per tutti. Il resto della
 * fascia e' a pagine da 2 MB.
 *
 * ! QUI C'E' SOLO LA MECCANICA: tabelle, finestra, spazi di indirizzi. La
 * POLITICA - il gestore degli errori di pagina, lo stack che cresce, le
 * pagine caricate dal file, lo scambio, mprotect - parla di processi e non
 * dipende dal processore: e' la seconda meta' di kernel/mm/paging.c, lo
 * STESSO file per i due kernel. Guarda nelle tabelle solo attraverso le macro
 * TAB_*, che qui arrivano a paging64_voce_pd() e paging64_spezza(). Le due
 * funzioni che scorrono le tabelle per intero (la scelta della pagina da
 * mandare sullo scambio) hanno la loro versione in pagine64.c.
 * ============================================================================= */
#include "kernel.h"
#include "pmm.h"
#include "swap.h"
#include "paging.h"
#include "k64.h"
#include "sched.h"   /* KERNEL_STACK_SIZE: the slots of the stacks' window */

#define PG_HUGE         (1 << 7)                    /* nella PD: pagina da 2 MB */
#define PG_ADDR(v)      ((v) & 0x000FFFFFFFFFF000ull)
#define PG_ADDR_2MB(v)  ((v) & 0x000FFFFFFFE00000ull)

#define MB2             0x200000ull
#define GB1             0x40000000ull
#define GB4             0x100000000ull
#define VOCI            512u

#define I4(v)   (((uint64_t)(v) >> 39) & 511)       /* nella PML4 */
#define I3(v)   (((uint64_t)(v) >> 30) & 511)       /* nella PDPT */
#define I2(v)   (((uint64_t)(v) >> 21) & 511)       /* nella PD   */
#define I1(v)   (((uint64_t)(v) >> 12) & 511)       /* nella PT   */

/* quante voci della prima PD sono la fascia kernel: 64 MB / 2 MB */
#define FASCIA_VOCI     ((uint32_t)(USER_SPACE_BASE / MB2))

/* Una tabella, dal valore di una voce che la indica: sta nella fascia, il suo
 * indirizzo fisico e' anche quello a cui si legge. */
#define TAB(voce)       ((uint64_t *)DA_FISICO(PG_ADDR(voce)))

/* -----------------------------------------------------------------------------
 * Lo spazio del kernel
 * --------------------------------------------------------------------------- */
static uint64_t k_pml4[VOCI]        ALIGNED(4096);
static uint64_t k_pdpt[VOCI]        ALIGNED(4096);
static uint64_t k_pd[4][VOCI]       ALIGNED(4096);  /* i primi 4 GB */
static uint64_t k_pt_bassa[2][VOCI] ALIGNED(4096);  /* i primi 4 MB, a 4 KB */

/* le quattro PD in fila: la voce n governa i 2 MB che cominciano a n * 2 MB */
#define K_PD(n)         (((uint64_t *)k_pd)[n])

static PDE *g_corrente = NULL;

/* =============================================================================
 * THE KERNEL'S OWN W^X (0.402, voce 193 point 3)
 *
 * Every page of the kernel was writable AND executable: one wild pointer and
 * the code was toast, one overflow and the shit in the heap ran in ring 0.
 * Now (with NX; without it only the read-only half):
 *
 *   code                   read, run
 *   constants              read
 *   everything else        read, write: data, heap, stacks, the direct map,
 *                          the framebuffer, device registers
 *   page 0x8000            runs only while the other processors start (smp.c)
 *   modules                in a window of their own (codice_*), segment by
 *                          segment
 *
 * The direct map shows the same frames a second time: its copy of the code
 * and the constants is read-only too, or the lock would be on one door of two.
 * CR0.WP makes read-only true for ring 0, from paging_wp_accendi on.
 * ============================================================================= */
extern char _kernel_start[], _testo_fine[], _rodata_inizio[], _dati_inizio[];
#define NX_K            (g_nx ? PTE_NX : 0ull)
#define TRAMPOLINO      0x8000ull       /* TRAMP_BASE in smp.c */

/* the rights of a frame of the first 4 MB */
static uint64_t diritti_bassi(uint64_t f)
{
    if (f >= (uint64_t)(uintptr_t)_kernel_start && f < (uint64_t)(uintptr_t)_testo_fine)
        return PG_PRESENT;
    if (f >= (uint64_t)(uintptr_t)_rodata_inizio && f < (uint64_t)(uintptr_t)_dati_inizio)
        return PG_PRESENT | NX_K;
    return PG_PRESENT | PG_WRITABLE | NX_K;
}

/* EFER.NXE (0.400): the other processors copy this EFER in the trampoline */
int g_nx = 0;

void nx_accendi(void)
{
    uint32_t a, d, basso, alto;

    cpuid(0x80000000u, &a, NULL, NULL, NULL);
    if (a < 0x80000001u) return;
    cpuid(0x80000001u, &a, NULL, NULL, &d);
    if (!(d & (1u << 20))) {
        klog(LOG_WARN, "PAGING: la CPU non ha NX (o e' spento nel BIOS)");
        return;
    }
    __asm__ volatile ("rdmsr" : "=a"(basso), "=d"(alto) : "c"(0xC0000080u));
    __asm__ volatile ("wrmsr" : : "a"(basso | (1u << 11)), "d"(alto), "c"(0xC0000080u));
    g_nx = 1;
    klog(LOG_INFO, "PAGING: NX acceso, pila e dati non si eseguono");
}

/* @EXOS64-SPAZIO: the kernel sees the framebuffer from FB_ALIAS + its
 * physical address - the second PML4 entry (512 GB up), kernel-only, whose
 * tables every process space shares by pointer, as it shares the fascia.
 * Before, the framebuffer was copied into every process at its physical
 * address, between 3 and 4 GB, which kept that gigabyte from the programs. */
#define FB_SLOT         1u
#define FB_ALIAS        ((uint64_t)FB_SLOT << 39)
static int g_fb_alias;

/* The kernel stacks (paging.h, «THE KERNEL STACKS OUT OF THE FIRST 64 MB"):
 * the third PML4 entry, 1 TB up, kernel-only, its tables shared by pointer
 * by every process space exactly as FB_SLOT's. 512 GB of window: the RAM
 * runs out long before the slots do. */
#define PILE_SLOT       2u
#define PILE_BASE       ((uint64_t)PILE_SLOT << 39)

/* The direct map (0.316, see kernel.h): slot 3, all of RAM with 2 MB pages,
 * kernel only. Its tables are the kernel's, built once in paging_init and
 * shared by pointer by every process space, like PILE_SLOT's. */
#define DM_SLOT         3u
uint64_t g_mappa_diretta = 0;

/* A program's address: above the fascia and inside PML4 slot 0. The kernel's
 * windows above (framebuffer alias, stacks, direct map) are kernel only at
 * every level: until 0.315 mapping a kernel stack set PG_USER on the upper
 * entries of the window (the PTE without it kept programs out). */
#define E_UTENTE(v)     ((v) >= USER_SPACE_BASE && (uint64_t)(v) < ((uint64_t)1 << 39))
#define PILE_BYTE       ((uint64_t)1 << 38)     /* half: the modules have the rest */
#define CODICE_BASE     (PILE_BASE + PILE_BYTE)

static inline uint64_t cr3_leggi(void)
{
    uint64_t v;

    __asm__ volatile("mov %%cr3, %0" : "=r"(v));
    return v;
}

static inline void cr3_scrivi(uint64_t v) { __asm__ volatile("mov %0, %%cr3" : : "r"(v) : "memory"); }
static inline void tlb_via(vaddr_t v)     { __asm__ volatile("invlpg (%0)" : : "r"(v) : "memory"); }
static inline void tlb_tutto(void)        { cr3_scrivi(cr3_leggi()); }

static inline uint64_t flag_leggi(void)
{
    uint64_t f;

    __asm__ volatile("pushfq; pop %0" : "=r"(f));
    return f;
}

/* la voce dei primi 4 MB che governa `virt` */
static inline uint64_t *voce_bassa(vaddr_t virt)
{
    return &((uint64_t *)k_pt_bassa)[(I2(virt) & 1) * VOCI + I1(virt)];
}

/* -----------------------------------------------------------------------------
 * La finestra, l'APIC, l'MMIO basso: pagine singole dentro i primi 4 MB
 * --------------------------------------------------------------------------- */
static int      g_finestra_aperta = 0;
static uint64_t g_finestra_flag   = 0;

void *paging_finestra_apri(paddr_t phys)
{
    uint64_t flag = flag_leggi();

    __asm__ volatile("cli");
    if (g_finestra_aperta) {
        kpanic("PAGING: finestra di rimappatura aperta due volte");
    }
    g_finestra_aperta = 1;
    g_finestra_flag   = flag;

    *voce_bassa(PAGING_FINESTRA_VIRT) = PG_ADDR(phys) | PG_PRESENT | PG_WRITABLE | NX_K;
    tlb_via(PAGING_FINESTRA_VIRT);

    return (void *)(uintptr_t)(PAGING_FINESTRA_VIRT + (phys & 0xFFF));
}

void paging_finestra_chiudi(void)
{
    if (!g_finestra_aperta) return;

    *voce_bassa(PAGING_FINESTRA_VIRT) = 0;
    tlb_via(PAGING_FINESTRA_VIRT);
    g_finestra_aperta = 0;

    if (g_finestra_flag & (1u << 9)) __asm__ volatile("sti");
}

void *paging_mappa_apic(paddr_t phys)
{
    *voce_bassa(PAGING_APIC_VIRT) =
        PG_ADDR(phys) | PG_PRESENT | PG_WRITABLE | PG_CACHE_DIS | PG_WRITE_THRU | NX_K;
    tlb_via(PAGING_APIC_VIRT);
    return (void *)(uintptr_t)(PAGING_APIC_VIRT + (phys & 0xFFF));
}

void *paging_mappa_mmio_basso(vaddr_t virt, paddr_t phys, uint32_t pagine)
{
    uint32_t i;

    for (i = 0; i < pagine; i++) {
        vaddr_t v = virt + (vaddr_t)i * PAGE_SIZE;

        if (v >= 2 * MB2) return NULL;          /* «basso» vuol dire nei primi 4 MB */
        *voce_bassa(v) = PG_ADDR(phys + (paddr_t)i * PAGE_SIZE) | PG_PRESENT |
                         PG_WRITABLE | PG_CACHE_DIS | PG_WRITE_THRU | NX_K;
        tlb_via(v);
    }
    return (void *)(uintptr_t)(virt + (phys & 0xFFF));
}

void paging_azzera_fisica(paddr_t phys)
{
    uint64_t *p = (uint64_t *)paging_finestra_apri(PG_ADDR(phys));
    uint32_t  n = PAGE_SIZE / 8;

    while (n--) *p++ = 0;
    paging_finestra_chiudi();
}

/* -----------------------------------------------------------------------------
 * Scendere per le tabelle
 * --------------------------------------------------------------------------- */

/* Una tabella nuova, azzerata. 0 se la memoria e' finita anche dopo aver
 * mandato via qualche pagina.
 *
 * ! FROM ALL OF RAM SINCE 0.316: through the direct map the kernel writes a
 * table wherever it is, from any process space. Before the direct map
 * exists (paging_init itself) a table must be in the first 64 MB. */
static paddr_t tabella_prendi(void)
{
    return g_mappa_diretta ? pmm_alloc_page_utente() : pmm_alloc_page_kernel();
}

static paddr_t tabella_nuova(void)
{
    paddr_t   t = tabella_prendi();
    uint64_t *p;
    uint32_t  n;
    int       giri;

    for (giri = 0; giri < 64 && t == 0; giri++) {
        if (!swap_sfratta()) break;
        t = tabella_prendi();
    }
    if (t == 0) return 0;

    p = (uint64_t *)DA_FISICO(t);
    for (n = 0; n < VOCI; n++) p[n] = 0;
    return t;
}

/* Fa in modo che `voce` indichi una tabella, creandola se manca; `utente`
 * (PG_USER o 0) si aggiunge alla voce, anche se c'era gia'.
 *
 * ! LA TABELLA SI PRENDE PRIMA, E SI ATTACCA A INTERRUPT SPENTI ricontrollando
 * la voce: prenderla puo' voler dire mandare una pagina sullo scambio, cioe'
 * dormire, e intanto un altro puo' aver fatto la stessa strada. E' la stessa
 * cura di paging_map_page a 32 bit. */
static int tabella_sotto(uint64_t *voce, uint64_t utente)
{
    paddr_t  t;
    uint64_t flag;
    int      doppia = 0;

    if (!(*voce & PG_PRESENT)) {
        t = tabella_nuova();
        if (t == 0) return -1;

        flag = flag_leggi();
        __asm__ volatile("cli");
        if (*voce & PG_PRESENT) doppia = 1;
        else                    *voce = t | PG_PRESENT | PG_WRITABLE | utente;
        if (flag & 0x200u) __asm__ volatile("sti");
        if (doppia) pmm_free_page(t);
    }
    if (utente && !(*voce & PG_USER)) {
        *voce |= PG_USER;
        tlb_tutto();
    }
    return 0;
}

/* La voce della PD che governa `virt` nello spazio `pml4`. Con `crea` fa
 * nascere PDPT e PD che mancano; senza, rende NULL se non ci sono. */
static uint64_t *voce_pd(PDE *pml4, vaddr_t virt, int crea)
{
    uint64_t *v4 = &pml4[I4(virt)], *v3;
    uint64_t  utente = E_UTENTE(virt) ? PG_USER : 0;

    if (crea) { if (tabella_sotto(v4, utente) != 0) return NULL; }
    else if (!(*v4 & PG_PRESENT)) return NULL;

    v3 = &TAB(*v4)[I3(virt)];
    if (crea) { if (tabella_sotto(v3, utente) != 0) return NULL; }
    else if (!(*v3 & PG_PRESENT)) return NULL;

    return &TAB(*v3)[I2(virt)];
}

/* Una pagina da 2 MB diventa una tabella di 512 pagine da 4 KB che dicono la
 * stessa cosa: serve quando di quei 2 MB se ne vuole cambiare una sola. */
static int spezza_2mb(uint64_t *v2)
{
    uint64_t  base = PG_ADDR_2MB(*v2);
    uint64_t  flag = (*v2 & (0xFFFu | PTE_NX)) & ~(uint64_t)PG_HUGE;
    paddr_t   t    = tabella_prendi();
    uint64_t *pt;
    uint32_t  i;

    if (t == 0) {
        klog(LOG_ERROR, "PAGING: OOM spezzando una pagina da 2 MB (0x%08x)", (uint32_t)base);
        return -1;
    }
    pt = (uint64_t *)DA_FISICO(t);
    for (i = 0; i < VOCI; i++) pt[i] = (base + (uint64_t)i * PAGE_SIZE) | flag;

    *v2 = t | (flag & (PG_PRESENT | PG_WRITABLE | PG_USER));
    tlb_tutto();
    return 0;
}

/* La PTE di `virt` nello spazio `pd`, o NULL se la sua tabella non c'e' (o se
 * li' c'e' una pagina da 2 MB). Non crea niente. E' la porta da cui passera'
 * la politica delle pagine (vedi in testa al file). */
PTE *paging64_pte(PDE *pd, vaddr_t virt)
{
    uint64_t *v2;

    if (pd == NULL) return NULL;
    v2 = voce_pd(pd, virt, 0);
    if (v2 == NULL || !(*v2 & PG_PRESENT) || (*v2 & PG_HUGE)) return NULL;
    return &TAB(*v2)[I1(virt)];
}

/* Le due porte per la POLITICA delle pagine, che sta in kernel/mm/paging.c ed
 * e' la stessa dei due kernel (le macro TAB_* la' in mezzo): il valore della
 * voce di PD che governa `virt` (0 se sopra non c'e' niente), e spezzare la
 * pagina da 2 MB che c'e' li'. */
uint64_t paging64_voce_pd(PDE *pd, vaddr_t virt)
{
    uint64_t *v2 = (pd != NULL) ? voce_pd(pd, virt, 0) : NULL;

    return (v2 != NULL) ? *v2 : 0;
}

int paging64_spezza(PDE *pd, vaddr_t virt)
{
    uint64_t *v2 = (pd != NULL) ? voce_pd(pd, virt, 0) : NULL;

    if (v2 == NULL || !(*v2 & PG_PRESENT)) return -1;
    if (!(*v2 & PG_HUGE)) return 0;
    return spezza_2mb(v2);
}

/* -----------------------------------------------------------------------------
 * Mappare, togliere, tradurre
 * --------------------------------------------------------------------------- */
int paging_map_page(PDE *pd, vaddr_t virt, paddr_t phys, uint32_t flags)
{
    uint64_t *v2;

    /* a user page inside the kernel's zone (analisi voce 61): never */
    if ((flags & PG_USER) && virt < USER_SPACE_BASE) {
        klog(LOG_ERROR, "PAGING: user page at 0x%08x, inside the kernel's zone: refused",
             (uint32_t)virt);
        return -1;
    }
    v2 = voce_pd(pd, virt, 1);

    if (v2 == NULL) {
        klog(LOG_ERROR, "PAGING: OOM durante map_page virt=0x%08x%08x",
             (uint32_t)((uint64_t)virt >> 32), (uint32_t)virt);
        return -1;
    }
    if ((*v2 & PG_PRESENT) && (*v2 & PG_HUGE)) {
        if (spezza_2mb(v2) != 0) return -1;
    }
    /* sopra la fascia la voce e' di un programma, e a dire chi puo' toccare
     * la pagina e' la PTE; nella fascia e' del kernel, a meno che la tabella
     * nasca adesso per chi la chiede sua (come a 32 bit) */
    if (tabella_sotto(v2, (E_UTENTE(virt) ||
                           (!(*v2 & PG_PRESENT) && (flags & PG_USER))) ? PG_USER : 0) != 0) {
        klog(LOG_ERROR, "PAGING: OOM durante map_page virt=0x%08x%08x",
             (uint32_t)((uint64_t)virt >> 32), (uint32_t)virt);
        return -1;
    }

    {
        uint64_t prima = TAB(*v2)[I1(virt)];

        TAB(*v2)[I1(virt)] = PG_ADDR(phys) | (flags & 0xFFF) | PG_PRESENT |
                             ((flags & PG_USER) ? NX_DI(flags) : NX_K);   /* the kernel maps no code here */
        tlb_via(virt & ~(vaddr_t)0xFFF);
        /* over a page that was there: the other processors too (0.321) */
        if (prima & PG_PRESENT) paging_tlb_altrove(pd);
    }
    return 0;
}

void paging_unmap_page(PDE *pd, vaddr_t virt)
{
    uint64_t *v2 = voce_pd(pd, virt, 0);

    if (v2 == NULL || !(*v2 & PG_PRESENT)) return;
    if (*v2 & PG_HUGE) {
        if (spezza_2mb(v2) != 0) return;
    }
    {
        uint64_t prima = TAB(*v2)[I1(virt)];

        TAB(*v2)[I1(virt)] = 0;
        tlb_via(virt & ~(vaddr_t)0xFFF);
        if (prima & PG_PRESENT) paging_tlb_altrove(pd);   /* 0.321 */
    }
}

paddr_t paging_get_physical(PDE *pd, vaddr_t virt)
{
    uint64_t *v2 = voce_pd(pd, virt, 0);
    uint64_t  pte;

    if (v2 == NULL || !(*v2 & PG_PRESENT)) return 0;
    if (*v2 & PG_HUGE) return PG_ADDR_2MB(*v2) | (virt & (MB2 - 1));

    pte = TAB(*v2)[I1(virt)];
    if (!(pte & PG_PRESENT)) return 0;
    return PG_ADDR(pte) | (virt & 0xFFF);
}

/* Una voce NON presente con un segno: la pagina e' del processo ma la memoria
 * non c'e' (vedi PG_RISERVA e PG_PIGRA in paging.h). La tabella deve esserci:
 * la si fa nascere mappando e poi si riscrive la voce. */
static int segna(PDE *pd, vaddr_t virt, uint64_t segno)
{
    PTE *pte;

    virt &= ~(vaddr_t)0xFFF;
    if (paging_map_page(pd, virt, 0, 0) != 0) return -1;
    pte = paging64_pte(pd, virt);
    if (pte == NULL) return -1;
    *pte = segno;
    tlb_via(virt);
    return 0;
}

int paging_riserva(PDE *pd, vaddr_t virt)
{
    return segna(pd, virt, PG_RISERVA);
}

int paging_pigra(PDE *pd, vaddr_t virt, uint32_t flags)
{
    return segna(pd, virt, PG_PIGRA | (flags & (PG_USER | PG_WRITABLE)) | NX_DI(flags));
}

/* -----------------------------------------------------------------------------
 * L'avvio
 * --------------------------------------------------------------------------- */

/* In long mode le pagine da 2 MB ci sono sempre: non e' una capacita' da
 * chiedere al processore, come il PSE a 32 bit. */
int paging_pse_attivo(void) { return 1; }

/* La prova che spezzare non cambia le traduzioni, fatta una volta all'avvio
 * su un blocco vero e poi disfatta: come a 32 bit, perche' un errore qui si
 * vedrebbe solo il giorno che qualcuno mappa una pagina dentro un blocco. */
static void prova_spezzamento(vaddr_t base)
{
    vaddr_t   campione[4];
    paddr_t   prima[4];
    uint64_t *v2 = voce_pd(k_pml4, base, 0), salvata;
    uint32_t  i;

    if (v2 == NULL || !(*v2 & PG_HUGE)) return;
    salvata = *v2;

    campione[0] = base;
    campione[1] = base + PAGE_SIZE + 0x123;
    campione[2] = base + MB2 / 2;
    campione[3] = base + MB2 - 1;
    for (i = 0; i < 4; i++) prima[i] = paging_get_physical(k_pml4, campione[i]);

    if (spezza_2mb(v2) != 0) {
        klog(LOG_WARN, "PAGING: prova dello spezzamento saltata (niente memoria)");
        return;
    }
    for (i = 0; i < 4; i++) {
        if (paging_get_physical(k_pml4, campione[i]) != prima[i]) {
            kpanic("PAGING: spezzando un blocco da 2 MB la traduzione cambia");
        }
    }
    pmm_free_page(PG_ADDR(*v2));
    *v2 = salvata;
    tlb_tutto();

    klog(LOG_INFO, "PAGING: spezzamento provato su 0x%08x - le traduzioni coincidono",
         (uint32_t)base);
}

/* The direct map: [0, fine_bassa) and the RAM above 4 GB, 2 MB pages, in
 * slot 3 of the kernel's PML4. Its PDPT and PDs come from the first 64 MB
 * (the map does not exist yet to reach anything else): one page per GB. If
 * a table is missing the map stays off and the kernel works as before. */
static void mappa_diretta_crea(uint64_t fine_bassa)
{
    uint64_t  fine_alta = pmm_alta_fine();
    uint64_t  top = fine_alta ? fine_alta : fine_bassa, a;
    uint64_t *pdpt, *pd = NULL;
    paddr_t   t;
    uint32_t  gb = 0, blocchi = 0;

    if (top > MAPPA_DIRETTA_BYTE) top = MAPPA_DIRETTA_BYTE;
    t = pmm_alloc_page_kernel();
    if (t == 0) { klog(LOG_ERROR, "PAGING: mappa diretta: niente PDPT"); return; }
    pdpt = (uint64_t *)DA_FISICO(t);
    for (a = 0; a < VOCI; a++) pdpt[a] = 0;

    for (a = 0; a < top; a += MB2) {
        if (a >= fine_bassa && a < GB4) { a = GB4 - MB2; continue; }   /* the hole */
        if (!(pdpt[a >> 30] & PG_PRESENT)) {
            paddr_t p = pmm_alloc_page_kernel();
            uint32_t k;

            if (p == 0) {
                klog(LOG_ERROR, "PAGING: mappa diretta: niente PD per il GB %u, "
                     "resta spenta", (uint32_t)(a >> 30));
                return;     /* the pages taken stay used: a few, at boot */
            }
            pd = (uint64_t *)DA_FISICO(p);
            for (k = 0; k < VOCI; k++) pd[k] = 0;
            pdpt[a >> 30] = p | PG_PRESENT | PG_WRITABLE;
            gb++;
        }
        pd = TAB(pdpt[a >> 30]);
        pd[(a >> 21) & 511] = a | PG_PRESENT | PG_WRITABLE | PG_HUGE | NX_K;
        blocchi++;
    }
    k_pml4[DM_SLOT] = t | PG_PRESENT | PG_WRITABLE;
    tlb_tutto();
    /* the kernel's image, seen from here: read-only, and never code */
    pd = TAB(pdpt[0]);
    for (a = 0; a < 2; a++) {
        uint32_t k;

        if (!(pd[a] & PG_HUGE) || spezza_2mb(&pd[a]) != 0) continue;
        for (k = 0; k < VOCI; k++) {
            uint64_t f = a * MB2 + (uint64_t)k * PAGE_SIZE;

            if (!(diritti_bassi(f) & PG_WRITABLE))
                TAB(pd[a])[k] = f | PG_PRESENT | NX_K;
        }
    }
    tlb_tutto();
    g_mappa_diretta = MAPPA_DIRETTA_BASE;

    /* the proof: a page above the first 64 MB, written through the map and
     * read through the kernel's identity (both are the kernel's tables) */
    {
        paddr_t g = pmm_alloc_page_utente();
        int     bene = 0;

        if (g >= USER_SPACE_BASE && g < GB4 && g < fine_bassa) {
            volatile uint32_t *v = (volatile uint32_t *)DA_FISICO(g);
            volatile uint32_t *i = (volatile uint32_t *)(uintptr_t)g;

            v[5] = 0x0D1E770Au;
            bene = (i[5] == 0x0D1E770Au) && (VERSO_FISICO(v) == g);
            v[5] = 0;
        } else if (g != 0) {
            volatile uint32_t *v = (volatile uint32_t *)DA_FISICO(g);

            v[5] = 0x0D1E770Au;
            bene = (v[5] == 0x0D1E770Au) && (VERSO_FISICO(v) == g);
            v[5] = 0;
        }
        if (g) pmm_free_page(g);
        if (!bene) {
            k_pml4[DM_SLOT] = 0;
            g_mappa_diretta = 0;
            tlb_tutto();
            klog(LOG_ERROR, "PAGING: mappa diretta SBAGLIATA alla prova, spenta");
            return;
        }
    }
    klog(LOG_INFO, "PAGING: mappa diretta a 0x%x%08x: %u MB di RAM in %u blocchi da 2 MB "
         "(%u PD); tabelle delle pagine da tutta la RAM",
         (uint32_t)(MAPPA_DIRETTA_BASE >> 32), (uint32_t)MAPPA_DIRETTA_BASE,
         (uint32_t)(blocchi * 2), blocchi, gb);
}

void paging_init(void)
{
    uint64_t ram = (uint64_t)pmm_get_total_pages() * PAGE_SIZE;
    uint64_t fine, a;
    uint32_t i, blocchi = 0;

    klog(LOG_INFO, "PAGING: inizializzazione (quattro livelli)...");
    nx_accendi();

    for (i = 0; i < VOCI; i++) { k_pml4[i] = 0; k_pdpt[i] = 0; }
    for (i = 0; i < 4 * VOCI; i++) K_PD(i) = 0;

    k_pml4[0] = IN_NUMERO(k_pdpt) | PG_PRESENT | PG_WRITABLE;
    for (i = 0; i < 4; i++) k_pdpt[i] = IN_NUMERO(k_pd[i]) | PG_PRESENT | PG_WRITABLE;

    /* i primi 4 MB, una pagina alla volta */
    for (i = 0; i < 2 * VOCI; i++) {
        ((uint64_t *)k_pt_bassa)[i] = ((uint64_t)i * PAGE_SIZE) |
                                      diritti_bassi((uint64_t)i * PAGE_SIZE);
    }
    k_pd[0][0] = IN_NUMERO(k_pt_bassa[0]) | PG_PRESENT | PG_WRITABLE;
    k_pd[0][1] = IN_NUMERO(k_pt_bassa[1]) | PG_PRESENT | PG_WRITABLE;

    /* ! IL SISTEMA NASCE SOTTO I 4 GB: la RAM oltre non e' usata (pmm non la
     * conta), e quattro PD bastano. Almeno la fascia intera, anche su una
     * macchina che ha meno di 64 MB: le tabelle di ogni processo ne copiano
     * le voci, e una voce vuota non fa danno. */
    fine = ALIGN_UP(ram, MB2);
    if (fine < USER_SPACE_BASE) fine = USER_SPACE_BASE;
    if (fine > GB4)             fine = GB4;

    for (a = 2 * MB2; a < fine; a += MB2) {
        K_PD(a / MB2) = a | PG_PRESENT | PG_WRITABLE | PG_HUGE | NX_K;
        blocchi++;
    }

    klog(LOG_INFO, "PAGING: RAM 0x0 - 0x%08x su se stessa (%u MB): 4 MB a pagine "
         "da 4 KB, %u blocchi da 2 MB", (uint32_t)(fine - 1), (uint32_t)(fine >> 20), blocchi);

    g_corrente = k_pml4;
    cr3_scrivi(IN_NUMERO(k_pml4));
    klog(LOG_INFO, "PAGING: CR3 = 0x%08x, tabelle del kernel in uso", (uint32_t)IN_NUMERO(k_pml4));

    if (blocchi) prova_spezzamento((vaddr_t)(fine - MB2));

    mappa_diretta_crea(fine);
}

int paging_mappa_framebuffer(paddr_t phys, uint32_t byte)
{
    uint64_t a;

    if (phys == 0 || byte == 0) return -1;
    if (phys + byte > FB_ALIAS) {
        /* the alias window is one PML4 entry: 512 GB of physical space */
        klog(LOG_ERROR, "PAGING: framebuffer oltre i 512 GB, non mappato");
        return -1;
    }
    /* identity in the kernel's own space (as before), and the alias that
     * every space shares */
    for (a = 0; a < byte; a += PAGE_SIZE) {
        /* above 4 GB (UEFI, a 64-bit BAR) the alias alone: nobody has an
         * identity up there to lean on */
        if (phys + byte <= GB4 &&
            paging_map_page(k_pml4, (vaddr_t)(phys + a), phys + a,
                            PG_PRESENT | PG_WRITABLE | pat_flag_wc()) != 0) return -1;
        if (paging_map_page(k_pml4, (vaddr_t)(FB_ALIAS + phys + a), phys + a,
                            PG_PRESENT | PG_WRITABLE | pat_flag_wc()) != 0) return -1;
    }
    g_fb_alias = 1;
    /* ! AND THE PROCESSES THAT ARE ALREADY THERE (0.380, 3 December 2026).
     * A space copies FB_SLOT when it is born (paging_create_directory); a
     * machine booted in TEXT has none, and the first framebuffer comes later,
     * from a driver's video_cambia (nv50.drv). The kernel then drew the
     * console from that driver's syscall on an alias its space did not have:
     * page fault in disegna_cella, the fault handler writing to the same
     * screen, fault on fault, triple fault - the .253 (GT218) dead after
     * nv50.drv -avvio, reproduced in QEMU with tools/prove/fbprova.c. As at
     * 32 bit since 0.272: every space gets the entry. Its tables are shared by
     * pointer, so later framebuffers need nothing more. */
    if (g_proc_blocchi) {
        uint32_t p;

        for (p = 0; p < g_proc_posti; p++) {
            Process  *pr = PROC_POSTO(p);
            uint64_t *q;

            if (pr->state == PROC_UNUSED || pr->page_directory == NULL ||
                (uint64_t *)pr->page_directory == k_pml4) continue;
            q = (uint64_t *)pr->page_directory;
            if (!(q[FB_SLOT] & PG_PRESENT)) q[FB_SLOT] = k_pml4[FB_SLOT];
        }
    }
    return 0;
}

int paging_pile_init(void)
{
    paddr_t t;

    if (k_pml4[PILE_SLOT] & PG_PRESENT) return 0;
    t = tabella_nuova();
    if (t == 0) return -1;
    k_pml4[PILE_SLOT] = t | PG_PRESENT | PG_WRITABLE;
    return 0;
}

vaddr_t paging_pile_base(void)
{
    return (k_pml4[PILE_SLOT] & PG_PRESENT) ? (vaddr_t)PILE_BASE : 0;
}

uint32_t paging_pile_posti(void)
{
    uint64_t n = PILE_BYTE / (KERNEL_STACK_SIZE + PAGE_SIZE);

    return n > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)n;
}

/* Memory for a module: whole pages, zeroed, writable, not executable, in the
 * upper half of the stacks' window (every space shares it). codice_diritti
 * gives each segment its own rights once the relocations are done. Addresses
 * are not used twice: 256 GB of them, and a module is loaded once. */
static uint64_t g_codice_prossimo = CODICE_BASE;

void codice_rendi(void *base, uint32_t byte)
{
    vaddr_t v = (vaddr_t)(uintptr_t)base, a;

    for (a = v; a < v + byte; a += PAGE_SIZE) {
        paddr_t f = paging_pila_smappa(a);

        if (f) pmm_free_page(f);
    }
}

void *codice_prendi(uint32_t byte)
{
    vaddr_t  v = (vaddr_t)g_codice_prossimo;
    uint32_t n = ALIGN_UP(byte, PAGE_SIZE) / PAGE_SIZE, i;

    if (!(k_pml4[PILE_SLOT] & PG_PRESENT)) return NULL;
    g_codice_prossimo += ((uint64_t)n + 1u) * PAGE_SIZE;        /* and a guard page */
    for (i = 0; i < n; i++) {
        paddr_t f = pmm_alloc_page_utente();

        if (f != 0) paging_azzera_fisica(f);
        if (f == 0 || paging_pila_mappa(v + (vaddr_t)i * PAGE_SIZE, f) != 0) {
            if (f) pmm_free_page(f);
            codice_rendi((void *)(uintptr_t)v, i * PAGE_SIZE);
            return NULL;
        }
    }
    return (void *)(uintptr_t)v;
}

void codice_diritti(void *base, uint32_t byte, int scrive, int esegue)
{
    vaddr_t a = (vaddr_t)(uintptr_t)base & ~(vaddr_t)0xFFF, z = (vaddr_t)(uintptr_t)base + byte;

    for (; a < z; a += PAGE_SIZE) {
        PTE *p = paging64_pte(k_pml4, a);

        if (p == NULL) continue;
        *p = PG_ADDR(*p) | PG_PRESENT | (scrive ? PG_WRITABLE : 0) | (esegue ? 0 : NX_K);
        tlb_via(a);
    }
    paging_tlb_altrove(k_pml4);
}

/* smp.c opens the page before waking the others and shuts it after */
void paging_trampolino(int esegue)
{
    ((uint64_t *)k_pt_bassa)[TRAMPOLINO / PAGE_SIZE] =
        TRAMPOLINO | PG_PRESENT | PG_WRITABLE | (esegue ? 0 : NX_K);
    tlb_tutto();
}

/* In the kernel's own tables, which every space shares under PILE_SLOT. */
int paging_pila_mappa(vaddr_t virt, paddr_t phys)
{
    return paging_map_page(k_pml4, virt, phys, PG_PRESENT | PG_WRITABLE);
}

paddr_t paging_pila_smappa(vaddr_t virt)
{
    paddr_t f = paging_get_physical(k_pml4, virt);

    paging_unmap_page(k_pml4, virt);
    return f & ~(paddr_t)0xFFF;
}

void *paging_framebuffer_virt(paddr_t phys)
{
    return (void *)(uintptr_t)(FB_ALIAS + phys);
}

/* -----------------------------------------------------------------------------
 * Gli spazi dei processi
 * --------------------------------------------------------------------------- */
PDE *paging_create_directory(void)
{
    paddr_t   f4 = tabella_nuova(), f3 = tabella_nuova(), f2 = tabella_nuova();
    uint64_t *pml4, *pdpt, *pd;
    uint32_t  i;

    if (f4 == 0 || f3 == 0 || f2 == 0) {
        if (f4) pmm_free_page(f4);
        if (f3) pmm_free_page(f3);
        if (f2) pmm_free_page(f2);
        klog(LOG_ERROR, "PAGING: OOM creando lo spazio di un processo");
        return NULL;
    }
    pml4 = (uint64_t *)DA_FISICO(f4);
    pdpt = (uint64_t *)DA_FISICO(f3);
    pd   = (uint64_t *)DA_FISICO(f2);

    /* ! PG_USER SUI DUE LIVELLI ALTI: sotto la stessa voce stanno la fascia e
     * il programma. Il permesso vero lo danno le voci piu' in basso - quelle
     * della fascia non lo hanno, e un programma li' non arriva. */
    pml4[0] = f3 | PG_PRESENT | PG_WRITABLE | PG_USER;
    pdpt[0] = f2 | PG_PRESENT | PG_WRITABLE | PG_USER;

    for (i = 0; i < FASCIA_VOCI; i++) pd[i] = K_PD(i);

    /* the framebuffer's alias, if there is one: the kernel's own tables,
     * shared by pointer (paging_destroy_directory leaves them alone) */
    if (g_fb_alias && (k_pml4[FB_SLOT] & PG_PRESENT)) pml4[FB_SLOT] = k_pml4[FB_SLOT];
    /* the kernel stacks, the same way (0.315) */
    if (k_pml4[PILE_SLOT] & PG_PRESENT) pml4[PILE_SLOT] = k_pml4[PILE_SLOT];
    /* and the direct map (0.316) */
    if (k_pml4[DM_SLOT] & PG_PRESENT) pml4[DM_SLOT] = k_pml4[DM_SLOT];

    klog(LOG_DEBUG, "PAGING: nuovo spazio di processo, PML4 a 0x%08x", (uint32_t)f4);
    return pml4;
}


/* one page for paging_tratti_utente: 0 = nothing there */
static uint32_t tratto_tipo(uint64_t pte)
{
    if (pte == 0) return 0;
    if (SWAP_PTE_E_SWAP(pte)) return 1u | ((pte & PG_WRITABLE) ? PAG_TRATTO_W : 0u);
    if (pte & PG_PRESENT) {
        if (!(pte & PG_USER)) return 0;
        return 1u | ((pte & (PG_WRITABLE | PG_COW)) ? PAG_TRATTO_W : 0u) |
               ((pte & PG_CONDIVISA) ? PAG_TRATTO_S : 0u);
    }
    if (pte & PG_PIGRA) return 1u | ((pte & PG_WRITABLE) ? PAG_TRATTO_W : 0u);
    return 0;
}

typedef struct { PagTratto *v; uint32_t posti, n; PagTratto ora; } TrattiGiro;

static void tratto_pagina(TrattiGiro *g, uint32_t va, uint32_t tipo)
{
    if (g->ora.tipo && (tipo != g->ora.tipo || va != g->ora.a)) {
        if (g->n < g->posti) g->v[g->n] = g->ora;
        g->n++;
        g->ora.tipo = 0;
    }
    if (!tipo) return;
    if (!g->ora.tipo) { g->ora.da = va; g->ora.tipo = tipo; }
    g->ora.a = va + PAGE_SIZE;
}

/* user addresses live below 4 GB (uint32_t everywhere in the kernel) */
uint32_t paging_tratti_utente(PDE *pml4, PagTratto *v, uint32_t posti)
{
    TrattiGiro g;
    uint32_t   i3, i2, i1;
    uint64_t   fl, *pdpt;

    g.v = v; g.posti = posti; g.n = 0; g.ora.tipo = 0;
    if (pml4 == NULL || pml4 == k_pml4) return 0;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(fl) : : "memory");
    if ((pml4[0] & PG_PRESENT) && pmm_e_ram(PG_ADDR(pml4[0]))) {
        pdpt = TAB(pml4[0]);
        for (i3 = 0; i3 < 4; i3++) {
            uint64_t *pd;

            if (!(pdpt[i3] & PG_PRESENT) || !pmm_e_ram(PG_ADDR(pdpt[i3]))) continue;
            pd = TAB(pdpt[i3]);
            for (i2 = 0; i2 < VOCI; i2++) {
                uint64_t *pt;

                if (i3 == 0 && i2 < FASCIA_VOCI) continue;      /* the kernel's band */
                if (!(pd[i2] & PG_PRESENT) || (pd[i2] & PG_HUGE)) continue;
                if (!pmm_e_ram(PG_ADDR(pd[i2]))) continue;
                pt = TAB(pd[i2]);
                for (i1 = 0; i1 < VOCI; i1++)
                    tratto_pagina(&g, (i3 << 30) | (i2 << 21) | (i1 << 12), tratto_tipo(pt[i1]));
            }
        }
    }
    tratto_pagina(&g, 0, 0);
    if (fl & 0x200u) __asm__ volatile ("sti" : : : "memory");
    return g.n;
}

void paging_conta_utente(PDE *pml4, uint32_t *presenti, uint32_t *su_disco)
{
    uint32_t i4, i3, i2, i1, n = 0, s = 0;
    uint64_t fl;

    if (pml4 != NULL && pml4 != k_pml4) {
        __asm__ volatile ("pushfq; popq %0; cli" : "=r"(fl) : : "memory");
        for (i4 = 0; i4 < VOCI; i4++) {
            uint64_t *pdpt;

            if (!(pml4[i4] & PG_PRESENT)) continue;
            if ((i4 == FB_SLOT && g_fb_alias) || i4 == PILE_SLOT || i4 == DM_SLOT) continue;
            if (!pmm_e_ram(PG_ADDR(pml4[i4]))) continue;
            pdpt = TAB(pml4[i4]);
            for (i3 = 0; i3 < VOCI; i3++) {
                uint64_t *pd;

                if (!(pdpt[i3] & PG_PRESENT) || !pmm_e_ram(PG_ADDR(pdpt[i3]))) continue;
                pd = TAB(pdpt[i3]);
                for (i2 = 0; i2 < VOCI; i2++) {
                    uint64_t *pt;

                    if (i4 == 0 && i3 == 0 && i2 < FASCIA_VOCI) continue;  /* the kernel's band */
                    if (!(pd[i2] & PG_PRESENT) || (pd[i2] & PG_HUGE)) continue;
                    if (!pmm_e_ram(PG_ADDR(pd[i2]))) continue;
                    pt = TAB(pd[i2]);
                    for (i1 = 0; i1 < VOCI; i1++) {
                        uint64_t pte = pt[i1];

                        if (SWAP_PTE_E_SWAP(pte)) { s++; continue; }
                        if ((pte & (PG_PRESENT | PG_USER)) != (PG_PRESENT | PG_USER)) continue;
                        if (!pmm_e_ram(PG_ADDR(pte))) continue;    /* MMIO, framebuffer */
                        n++;
                    }
                }
            }
        }
        if (fl & 0x200u) __asm__ volatile ("sti" : : : "memory");
    }
    if (presenti) *presenti = n;
    if (su_disco) *su_disco = s;
}

void paging_destroy_directory(PDE *pml4)
{
    uint32_t i4, i3, i2, i1, dma_tenute = 0;

    if (pml4 == NULL || pml4 == k_pml4) return;

    for (i4 = 0; i4 < VOCI; i4++) {
        uint64_t *pdpt;

        if (!(pml4[i4] & PG_PRESENT)) continue;
        if (i4 == FB_SLOT && g_fb_alias) continue;      /* the kernel's, shared */
        if (i4 == PILE_SLOT) continue;                  /* the kernel stacks, shared */
        if (i4 == DM_SLOT) continue;                    /* the direct map, shared */
        pdpt = TAB(pml4[i4]);

        for (i3 = 0; i3 < VOCI; i3++) {
            uint64_t *pd;

            if (!(pdpt[i3] & PG_PRESENT)) continue;
            pd = TAB(pdpt[i3]);

            for (i2 = 0; i2 < VOCI; i2++) {
                uint64_t *pt;

                /* la fascia e' fatta di tabelle del kernel: la copia della
                 * voce se ne va con la PD, la tabella resta */
                if (i4 == 0 && i3 == 0 && i2 < FASCIA_VOCI) continue;
                if (!(pd[i2] & PG_PRESENT) || (pd[i2] & PG_HUGE)) continue;
                pt = TAB(pd[i2]);

                for (i1 = 0; i1 < VOCI; i1++) {
                    if (SWAP_PTE_E_SWAP(pt[i1])) {
                        swap_slot_molla((uint32_t)SWAP_PTE_SLOT(pt[i1]));
                        continue;
                    }
                    if (pt[i1] & PG_PRESENT) {
                        uint64_t frame = PG_ADDR(pt[i1]);

                        /* fuori dalla RAM e' un dispositivo (MMIO), non
                         * una pagina da rendere; la RAM oltre i 4 GB lo e' */
                        if (!pmm_e_ram(frame)) continue;
                        /* ! DMA MEMORY OF A DEAD DRIVER STAYS OUT OF USE: see
                         * paging.h, PG_FISSA */
                        if (pt[i1] & PG_FISSA) { dma_tenute++; continue; }
                        pmm_free_page(frame);
                    }
                }
                pmm_free_page(PG_ADDR(pd[i2]));
            }
            pmm_free_page(PG_ADDR(pdpt[i3]));
        }
        pmm_free_page(PG_ADDR(pml4[i4]));
    }
    if (dma_tenute)
        klog(LOG_WARN, "PAGING: %u pagine DMA di un driver finito restano fuori "
             "uso fino al riavvio", dma_tenute);

    pmm_free_page(VERSO_FISICO(pml4));

    klog(LOG_DEBUG, "PAGING: spazio di processo 0x%08x distrutto (dati utente inclusi)",
         (uint32_t)VERSO_FISICO(pml4));
}

void paging_switch(PDE *pd)
{
    /* ! THE CR3 THAT IS LOADED, NOT THE LAST ONE SET HERE (0.377): context_switch
     * loads CR3 by itself and never told this cache, so it went stale. exec's
     * new directory can be the frame of the one the previous exec made (freed
     * when that program ended): same pointer, CR3 not loaded, and the new
     * program ran on the old one's tables - every exec after the first one
     * of a boot died (ld-exos.so without auxv, sh on nice's bytes). */
    g_corrente = pd;
    if ((cr3_leggi() & ~(uint64_t)0xFFF) == (uint64_t)VERSO_FISICO(pd)) return;
    cr3_scrivi(VERSO_FISICO(pd));
}

PDE *paging_get_kernel_directory(void)  { return k_pml4; }
PDE *paging_get_current_directory(void) { return g_corrente; }
