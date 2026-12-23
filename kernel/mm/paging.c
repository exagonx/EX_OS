/* =============================================================================
 * kernel/mm/paging.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * ============================================================================= */

#include "kernel.h"
#include "vga.h"
#include "fpu.h"   /* cpu_capacita(): il bit PSE lo scopre CPUID */
#include "pmm.h"
#include "swap.h"   /* SWAP_PTE: il segnaposto di una pagina che se n'e' andata */
#include "ata.h"    /* ata_prendi: the swap bounce buffer is the disk lock's */
#include "paging.h"
#include "idt.h"
#include "sched.h"
#include "utente.h"     /* utente_ripara: a bad pointer of a program */
#include "fpu.h"        /* g_smap */
#include "smp.h"        /* cpu_n: CR0.WP is per processor */
#include "kmalloc.h"    /* g_wp_spento, one per processor (0.319) */
#include "blk.h"        /* blk_cache_cedi */
#include "filecache.h"  /* fc_pagina, fc_cedi: one copy of a file's pages */
#include "zone.h"       /* zones of files at the first touch (0.371) */
#include "vfs.h"   /* vfs_read: le pagine mancanti arrivano dall'eseguibile */
#include "syscall.h" /* PROT_* and the errno values of paging_proteggi */
#include "testo.h"   /* a panic says if the code changed (0.393) */

/* =============================================================================
 * Struttura Page Directory Entry (PDE) — formato hardware x86
 *
 * Bit  0: Present (P)         — 1 = page table presente
 * Bit  1: Read/Write (R/W)    — 0 = solo lettura, 1 = lettura+scrittura
 * Bit  2: User/Supervisor (U) — 0 = ring0 only, 1 = ring0+ring3
 * Bit  3: Write-Through (WT)
 * Bit  4: Cache Disable (CD)
 * Bit  5: Accessed (A)        — settato dalla CPU al primo accesso
 * Bit  6: riservato (0)
 * Bit  7: Page Size (PS)      — 0 = 4KB pages, 1 = 4MB pages (vedi PSE)
 * Bit  8: riservato
 * Bit  9-11: AVL               — uso OS
 * Bit 12-31: Page Table Base   — indirizzo fisico page table / 4096
 * ============================================================================= */
#if !defined(__x86_64__)
/* @EXOS-64 (10 ottobre 2026). QUESTO FILE E' IN DUE META'.
 *   - LE TABELLE (da qui fino a paging_get_current_directory): la paginazione
 *     a due livelli del processore a 32 bit. La versione a 64 bit ha le sue,
 *     a quattro livelli, in kernel/arch/x86_64/paging64.c, dietro la stessa
 *     interfaccia; questa meta' a 64 bit non si compila.
 *   - LA POLITICA (dopo): l'errore di pagina, la pila che cresce, le pagine
 *     dal file, lo scambio, mprotect. Non dipende dal processore ed e' la
 *     STESSA per i due kernel: tocca le tabelle solo attraverso le macro
 *     TAB_* definite al confine. */
typedef uint32_t PDE;   /* Page Directory Entry */
typedef uint32_t PTE;   /* Page Table Entry */

/* Flag PDE/PTE */
#define PG_PRESENT      (1 << 0)    /* Pagina presente in memoria */
#define PG_WRITABLE     (1 << 1)    /* Pagina scrivibile */
#define PG_USER         (1 << 2)    /* Accessibile da ring3 */
#define PG_WRITE_THRU   (1 << 3)    /* Write-through caching */
#define PG_CACHE_DIS    (1 << 4)    /* Cache disabilitata */
#define PG_ACCESSED     (1 << 5)    /* Acceduta (settata dalla CPU) */
#define PG_DIRTY        (1 << 6)    /* Modificata (solo PTE) */
#define PG_HUGE         (1 << 7)    /* pagina da 4 MB (solo PDE) — vedi PSE */
#define PG_GLOBAL       (1 << 8)    /* Non invalidare dal TLB su CR3 switch */

/* Estrae l'indirizzo fisico da un PDE/PTE (maschera i 12 flag bit bassi) */
#define PG_ADDR(entry)  ((entry) & 0xFFFFF000)

/* Definita piu' avanti, accanto al resto di PSE: serve gia' a paging_map_page,
 * che nel file viene prima. */
static int spezza_4mb(PDE *pd, uint32_t pd_idx);
static int pte_riservata(uint32_t virt);

/* Indici nella PD/PT da indirizzo virtuale */
#define PD_INDEX(vaddr) (((vaddr) >> 22) & 0x3FF)  /* Bit 31-22 */
#define PT_INDEX(vaddr) (((vaddr) >> 12) & 0x3FF)  /* Bit 21-12 */

/* =============================================================================
 * Kernel Page Directory (statica — allocata nel BSS del kernel)
 *
 * Allineata a 4KB (obbligatorio per CR3).
 * Questa è la PD usata dal kernel durante il boot e per tutti i contesti
 * che non hanno ancora una PD propria.
 * ============================================================================= */
static PDE kernel_page_directory[1024] ALIGNED(4096);

/* Page Table per il primo 1MB + zona kernel (mapping identità 0x0 - 0x400000)
 * Copre: 4MB = 1024 pagine × 4KB */
static PTE kernel_page_table_low[1024]  ALIGNED(4096);  /* 0x000000 - 0x3FFFFF */

/* Paginazione attiva? */
static int g_paging_enabled = 0;

/* Page directory corrente (usata dallo scheduler per context switch) */
static PDE *g_current_pd = NULL;

/* =============================================================================
 * FINESTRA DI RIMAPPATURA FISICA
 *
 * IL PROBLEMA. Il kernel deve scrivere dentro pagine che appartengono a un
 * ALTRO spazio di indirizzamento: i segmenti di un ELF che sta caricando
 * per un figlio, la pagina appena data a chi ha chiamato sbrk. Finora lo
 * faceva dereferenziando l'indirizzo FISICO, che funziona solo finche'
 * quella pagina e' mappata per identita' nel CR3 corrente. Ma la PD di un
 * processo copia dalla PD del kernel soltanto le PDE sotto
 * USER_SPACE_BASE: la prima pagina fisica allocata oltre quella soglia
 * dava un page fault in ring0, cioe' un kernel panic, e con esso un tetto
 * a quanto puo' crescere un processo — indipendente da quanta RAM c'e'.
 *
 * LA FINESTRA. Una pagina virtuale dentro kernel_page_table_low, la
 * tabella statica installata in PDE[0] e copiata per valore in ogni PD:
 * riscriverne una PTE ha effetto in TUTTI gli spazi di indirizzamento, che
 * qui e' esattamente cio' che serve. Il kernel la punta alla pagina fisica
 * che gli serve, lavora, e la richiude. E' il kmap_atomic/fixmap di Linux
 * per la highmem, ridotto all'osso.
 *
 * DUE REGOLE, e sono entrambe obbligatorie:
 *
 *   1. Gli interrupt restano SPENTI mentre la finestra e' aperta. La
 *      finestra e' una risorsa sola: una preemption in mezzo e un altro
 *      contesto la ripunta sotto i piedi del primo, che continua a
 *      scrivere all'indirizzo di prima credendo di scrivere altrove.
 *
 *   2. Non si tiene aperta attraverso una chiamata che puo' bloccarsi.
 *      In elf_load fra una pagina e l'altra c'e' una vfs_read, che e' un
 *      messaggio IPC a un driver in ring3: la finestra si apre e si
 *      chiude intorno alla singola copia, mai intorno al ciclo.
 *
 * La pagina fisica omonima e' riservata nel PMM (pmm_init): il suo
 * contenuto non e' affidabile, perche' la PTE che la descrive viene
 * riscritta di continuo.
 * ============================================================================= */
static int      g_finestra_aperta = 0;
static uint32_t g_finestra_eflags = 0;

void *paging_finestra_apri(uint32_t phys)
{
    uint32_t eflags;

    __asm__ volatile ("pushf; pop %0" : "=r"(eflags));
    __asm__ volatile ("cli");

    /* Aprire una finestra gia' aperta significa che due percorsi di codice
     * la stanno usando insieme, e il primo dei due scrivera' nel posto
     * sbagliato senza accorgersene. E' un errore di programmazione del
     * kernel, non una condizione d'errore da riportare: meglio fermarsi
     * qui che consegnare dati corrotti a un processo. */
    if (g_finestra_aperta) {
        kpanic("PAGING: finestra di rimappatura aperta due volte");
    }

    g_finestra_aperta = 1;
    g_finestra_eflags = eflags;

    kernel_page_table_low[PT_INDEX(PAGING_FINESTRA_VIRT)] =
        (phys & 0xFFFFF000) | PG_PRESENT | PG_WRITABLE;   /* mai PG_USER */

    __asm__ volatile ("invlpg (%0)" : : "r"(PAGING_FINESTRA_VIRT) : "memory");

    return (void *)(PAGING_FINESTRA_VIRT + (phys & 0xFFF));
}

void paging_finestra_chiudi(void)
{
    if (!g_finestra_aperta) return;

    /* Si lascia NON PRESENTE invece di rimettere l'identita': se qualcuno
     * conserva il puntatore e lo usa dopo, deve prendere un fault subito e
     * rumorosamente, non leggere di nascosto una pagina che nel frattempo
     * e' di qualcun altro. */
    kernel_page_table_low[PT_INDEX(PAGING_FINESTRA_VIRT)] = 0;
    __asm__ volatile ("invlpg (%0)" : : "r"(PAGING_FINESTRA_VIRT) : "memory");

    g_finestra_aperta = 0;

    /* Ripristina lo stato degli interrupt di CHI HA APERTO, che non e'
     * detto fosse "abilitati": questa funzione viene chiamata anche da
     * dentro sezioni gia' critiche. */
    if (g_finestra_eflags & (1u << 9)) __asm__ volatile ("sti");
}

/* La pagina fissa dell'APIC locale: vedi PAGING_APIC_VIRT in paging.h.
 * Non cacheabile (PCD e PWT): sono registri, non memoria. */
void *paging_mappa_apic(uint32_t phys)
{
    kernel_page_table_low[PT_INDEX(PAGING_APIC_VIRT)] =
        (phys & 0xFFFFF000) | PG_PRESENT | PG_WRITABLE | (1u << 4) | (1u << 3);
    __asm__ volatile ("invlpg (%0)" : : "r"(PAGING_APIC_VIRT) : "memory");
    return (void *)(PAGING_APIC_VIRT + (phys & 0xFFF));
}

/* Registri di una periferica a un indirizzo virtuale BASSO e fisso, nella
 * tabella che tutti i processi condividono col kernel: serve a chi quei
 * registri li deve toccare anche da dentro una chiamata di sistema (il
 * controller dei dischi AHCI). `virt` va scelto in una zona che nessuno usa
 * (la ROM di espansione sotto 1 MB); non cacheabile, come l'APIC. */
void *paging_mappa_mmio_basso(uint32_t virt, uint32_t phys, uint32_t pagine)
{
    uint32_t i;

    for (i = 0; i < pagine; i++) {
        uint32_t v = virt + i * PAGE_SIZE;

        kernel_page_table_low[PT_INDEX(v)] =
            ((phys + i * PAGE_SIZE) & 0xFFFFF000) | PG_PRESENT | PG_WRITABLE |
            (1u << 4) | (1u << 3);
        __asm__ volatile ("invlpg (%0)" : : "r"(v) : "memory");
    }
    return (void *)(virt + (phys & 0xFFF));
}

/* Azzeramento di una pagina fisica qualunque: e' il caso d'uso piu'
 * frequente (ogni pagina nuova consegnata a un processo va azzerata, se no
 * il processo vede i resti di chi c'era prima) e merita di non far
 * ripetere apri/chiudi a ogni chiamante. */
void paging_azzera_fisica(uint32_t phys)
{
    uint8_t  *p = (uint8_t *)paging_finestra_apri(phys & 0xFFFFF000);
    uint32_t  n = PAGE_SIZE;

    while (n--) *p++ = 0;

    paging_finestra_chiudi();
}

/* =============================================================================
 * paging_map_page — Mappa una pagina virtuale → fisica in una Page Directory
 *
 * pd:         Page Directory del processo (o kernel_page_directory)
 * virt_addr:  indirizzo virtuale da mappare (allineato a 4KB)
 * phys_addr:  indirizzo fisico destinazione (allineato a 4KB)
 * flags:      PG_PRESENT | PG_WRITABLE | PG_USER | ...
 *
 * Se la Page Table per questo indirizzo non esiste ancora, ne alloca una
 * nuova dal PMM.
 *
 * ! SOVRASCRIVE UNA PTE GIA' PRESENTE SENZA DIRE NIENTE, e non e' una
 * dimenticanza: e' il contratto. Chi chiama sa gia' che quella pagina e'
 * sua, e un rifiuto qui costringerebbe ogni chiamante a distinguere fra
 * "non era mappata" e "era mappata e va bene cosi'".
 *
 * IL PREZZO, e va conosciuto: la vecchia pagina fisica NON viene
 * liberata (chi la teneva la perde e resta occupata per sempre), e
 * soprattutto NON c'E' NESSUN SEGNALE. Un errore di calcolo
 * nell'indirizzo non da' un fault ne' un log: da' due oggetti diversi
 * allo stesso indirizzo virtuale, e il guasto salta fuori molto dopo,
 * altrove.
 *
 * ! PERCIO' IL CONFINE LO METTE CHI CHIAMA. Le due vie per cui lo spazio
 * di un processo cresce — sys_sbrk e sys_mmap — controllano
 * `proc->heap_max` PRIMA di allocare (kernel 0.156). Prima non lo
 * facevano, e uno heap abbastanza grande avrebbe rimappato il blocco TLS
 * del processo stesso proprio in questo modo, in silenzio. Vedi il
 * commento su heap_max in kernel/include/sched.h.
 *
 * Ritorna: 0 = successo, -1 = errore (OOM)
 * ============================================================================= */
int paging_map_page(PDE *pd, uint32_t virt_addr, uint32_t phys_addr, uint32_t flags)
{
    uint32_t  pd_idx = PD_INDEX(virt_addr);
    uint32_t  pt_idx = PT_INDEX(virt_addr);
    PTE      *pt;

    /* a user page below USER_SPACE_BASE would sit in the kernel's zone,
     * shared by every directory (analisi voce 61): never */
    if ((flags & PG_USER) && virt_addr < USER_SPACE_BASE) {
        klog(LOG_ERROR, "PAGING: user page at 0x%08x, inside the kernel's zone: refused", virt_addr);
        return -1;
    }

    /* Allineamento obbligatorio */
    virt_addr &= 0xFFFFF000;
    phys_addr &= 0xFFFFF000;

    /* Una pagina da 4 MB va prima riportata a pagine singole: vedi spezza_4mb. */
    if ((pd[pd_idx] & PG_PRESENT) && (pd[pd_idx] & PG_HUGE)) {
        if (spezza_4mb(pd, pd_idx) != 0) return -1;
    }

    if (pd[pd_idx] & PG_PRESENT) {
        /* Page Table già esistente: usa quella */
        pt = (PTE *)PG_ADDR(pd[pd_idx]);

        /* Una tabella dello spazio utente nata senza PG_USER (prima della
         * 0.230, vedi sotto) lo riceve adesso, e il TLB si ricarica: una voce
         * di directory vale per 4 MB, invlpg di un indirizzo non basta. */
        if ((flags & PG_USER) && !(pd[pd_idx] & PG_USER) &&
            virt_addr >= USER_SPACE_BASE) {
            pd[pd_idx] |= PG_USER;
            if (g_paging_enabled) write_cr3(read_cr3());
        }
    } else {
        /* Page Table non esiste: alloca una nuova pagina dal PMM.
         *
         * Dalla FASCIA KERNEL: questa tabella verra' letta e scritta al
         * proprio indirizzo fisico (qui sotto, e in paging_get_physical,
         * e in paging_destroy_directory) mentre e' caricato il CR3 di un
         * processo qualunque. Una page table sopra USER_SPACE_BASE
         * sarebbe irraggiungibile proprio nei momenti in cui serve. */
        uint32_t pt_phys = pmm_alloc_page_kernel();

        /* =================================================================
         * ! ANCHE UNA TABELLA E' UNA PAGINA, e questo era il punto in cui la
         * memoria virtuale non bastava.
         *
         * Una tabella deve venire dalla FASCIA KERNEL (il perche' e' qui
         * sopra), e quella fascia pmm_alloc_page() la regala come ULTIMA
         * RISORSA anche alle pagine utente. Uno heap che cresce fino a
         * riempire la macchina se la mangia tutta, e la tabella successiva —
         * una ogni 1024 pagine — non trova piu' niente. Il sintomo era
         * «PAGING: OOM durante map_page» dopo migliaia di sfratti riusciti:
         * la memoria virtuale funzionava e si fermava sull'unica pagina che
         * non poteva venire dal disco.
         *
         * Sfrattando si liberano pagine utente, e in questa situazione le
         * pagine utente SONO anche quelle della fascia: qualcuna torna
         * libera dove serve. Si insiste un numero limitato di volte — se
         * dopo qualche decina la fascia e' ancora vuota, non e' la fascia il
         * problema.
         * ================================================================= */
        if (pt_phys == 0) {
            int giri;

            for (giri = 0; giri < 64 && pt_phys == 0; giri++) {
                if (blk_cache_cedi(64) == 0 && !swap_sfratta()) break;
                pt_phys = pmm_alloc_page_kernel();
            }
        }

        if (pt_phys == 0) {
            klog(LOG_ERROR, "PAGING: OOM durante map_page virt=0x%08x", virt_addr);
            return -1;
        }

        /* Azzera la nuova Page Table */
        pt = (PTE *)pt_phys;
        {
            uint32_t *p = (uint32_t *)pt;
            uint32_t  n = 1024;
            while (n--) *p++ = 0;
        }

        /* Inserisci nella Page Directory.
         *
         * ! NELLO SPAZIO UTENTE LA VOCE DI DIRECTORY HA SEMPRE PG_USER
         * (kernel 0.230, 2 ottobre 2026). Prendeva i flag della PRIMA pagina
         * mappata nella fascia di 4 MB: se quella era PROT_NONE (presente,
         * senza PG_USER), la fascia restava del kernel per sempre — munmap
         * toglie le pagine, non la tabella. Gecko riserva 1 GB PROT_NONE per
         * cercare un buco (FindFreeAddressSpace) e lo rende subito; la malloc
         * faceva sbrk sulle stesse pagine e cadeva con un fault di PROTEZIONE
         * sulla prima scrittura oltre 0x1bc00000, un confine di 4 MB. Lo
         * stesso sarebbe toccato a un mprotect da PROT_NONE a scrittura (il
         * JIT). I permessi veri stanno nella PTE di ogni pagina: la voce di
         * directory deve solo non toglierli. Sotto USER_SPACE_BASE (la fascia
         * kernel) resta com'era. */
        /* =====================================================================
         * ! LA TABELLA SI INSTALLA SOLO SE NEL FRATTEMPO NON L'HA MESSA UN ALTRO
         * (7 ottobre 2026).
         *
         * Fra il «non c'e'» di qui sopra e questa riga passano un'allocazione,
         * forse uno sfratto verso lo swap, e l'azzeramento di 4 KB: il tick puo'
         * togliere la CPU in mezzo, e i fili di un programma hanno la STESSA
         * directory. Due fili che mappano nello stesso buco da 4 MB facevano
         * cosi': il primo alloca la sua tabella e viene sospeso; il secondo
         * alloca la propria, la installa e ci mappa le sue pagine; il primo
         * riparte e installa la sua SOPRA. Le pagine del secondo non ci sono
         * piu' — voce a zero, memoria persa — e lui muore piu' tardi con un
         * «pagina assente» in un posto che aveva gia' usato. Con Firefox, che
         * crea centocinquanta fili: uno stack sparito, una volta ogni qualche
         * avvio.
         *
         * Si ricontrolla a interrupt spenti e, se la tabella ora c'e', si usa
         * quella e si rende la nostra.
         * ===================================================================== */
        {
            uint32_t flag = read_eflags();

            interrupts_disable();
            if (pd[pd_idx] & PG_PRESENT) {
                if (flag & 0x200u) interrupts_enable();
                pmm_free_page(pt_phys);
                return paging_map_page(pd, virt_addr, phys_addr, flags);
            }
            pd[pd_idx] = pt_phys | PG_PRESENT | PG_WRITABLE |
                         ((virt_addr >= USER_SPACE_BASE) ? PG_USER : (flags & PG_USER));
            if (flag & 0x200u) interrupts_enable();
        }

        klog(LOG_DEBUG, "PAGING: nuova PT a 0x%08x per PD[%u]", pt_phys, pd_idx);
    }

    /* Scrivi l'entry nella Page Table */
    {
        PTE prima = pt[pt_idx];

        pt[pt_idx] = phys_addr | (flags & 0xFFF) | PG_PRESENT;

        /* Invalida TLB per questo indirizzo virtuale */
        if (g_paging_enabled) {
            __asm__ volatile ("invlpg (%0)" :: "r"(virt_addr) : "memory");
        }
        /* over a page that was there: the other processors too (0.321) */
        if (prima & PG_PRESENT) paging_tlb_altrove(pd);
    }

    return 0;
}

/* =============================================================================
 * PSE — pagine da 4 MB per la fascia kernel
 *
 * La fascia kernel (0 → USER_SPACE_BASE, cioe' 64 MB) e' mappata per identita'
 * e non cambia mai: stessi permessi ovunque, kernel e scrivibile. Descriverla
 * pagina per pagina vuol dire fino a 16.384 PTE sparse in 16 tabelle da 4 KB,
 * e soprattutto vuol dire che ogni indirizzo del kernel toccato per la prima
 * volta costa al TLB una voce sua. Con PSE bastano SEDICI voci: una per ogni
 * blocco da 4 MB.
 *
 * ! IL GUADAGNO E' NEL TLB, NON NELLA MEMORIA RISPARMIATA. Le tabelle in meno
 * sono 32 KB su 32 MB di RAM: niente. Il punto e' che il Pentium ha 32 voci di
 * TLB per i dati, e un kernel che ne consuma una per ogni 4 KB toccati le
 * esaurisce attraversando una struttura appena piu' grande di 128 KB. Con le
 * pagine da 4 MB la fascia kernel occupa 8 voci del TLB dedicato alle pagine
 * grandi, che e' separato, e smette di competere con i dati del processo.
 *
 * ! E VA ABILITATO IN CR4 PRIMA DI SCRIVERE LA PRIMA PDE CON PG_HUGE. Senza
 * CR4.PSE il bit 7 della PDE e' RISERVATO, e una PDE riservata non da' errore:
 * la CPU la interpreta come una tabella il cui indirizzo contiene bit di
 * troppo. Si otterrebbe una mappatura verso memoria a caso, silenziosa.
 * ============================================================================= */
#define CR4_PSE         (1u << 4)
#define PSE_4MB         0x400000u

static int g_pse = 0;

int paging_pse_attivo(void) { return g_pse; }

/* Accende CR4.PSE se la CPU ce l'ha. Va chiamata all'inizio di paging_init,
 * cioe' mentre CR0.PG e' ancora zero: da quel momento una PDE col bit 7 vuol
 * dire «blocco da 4 MB» e non piu' «campo riservato». */
static void pse_abilita(void)
{
    const CpuCapacita *cpu = cpu_capacita();

    if (!cpu->pse) {
        klog(LOG_INFO, "PAGING: PSE assente - la fascia kernel resta a 4 KB");
        return;
    }

    write_cr4(read_cr4() | CR4_PSE);
    g_pse = 1;
}

/* Mappa per identita' i blocchi da 4 MB INTERAMENTE contenuti in [base, fine),
 * e rende quanti ne ha mappati. Le code non allineate non le tocca: restano al
 * chiamante, che le mappa a 4 KB come ha sempre fatto.
 *
 * ! CON PSE SPENTO RENDE 0 E NON SCRIVE NIENTE, ed e' cio' che rende la strada
 * senza PSE quella di prima riga per riga invece di una seconda versione da
 * mantenere: il chiamante si ritrova l'intero intervallo come coda.
 *
 * ! E NON C'E' PG_GLOBAL. Il bit che tiene una voce nel TLB attraverso un
 * cambio di CR3 vuole CR4.PGE, cioe' un Pentium Pro: sulla CPU dichiarata non
 * esiste, e metterlo senza PGE vorrebbe dire scrivere un bit che la CPU
 * ignora — o peggio, che una CPU futura interpreta. Il guadagno qui e' che una
 * voce copre 4 MB, non che sopravviva al cambio di processo. */
static uint32_t mappa_blocchi_4mb(PDE *pd, uint32_t base, uint32_t fine,
                                  uint32_t flags)
{
    uint32_t addr, n = 0;

    if (!g_pse) return 0;

    base = ALIGN_UP(base, PSE_4MB);

    for (addr = base; addr + PSE_4MB <= fine; addr += PSE_4MB) {
        pd[PD_INDEX(addr)] = addr | flags | PG_HUGE;
        n++;
    }
    return n;
}

/* Trasforma una PDE da 4 MB nella page table equivalente, pagina per pagina.
 *
 * ! ESISTE PER NON DOVER FIDARSI DI UN CENSIMENTO. La fascia kernel oggi non
 * viene rimappata a pagine singole da nessuno — l'ho verificato — ma «oggi» e
 * «da nessuno» sono affermazioni che scadono al primo pezzo di codice nuovo.
 * Se un domani qualcuno chiedesse di mappare una pagina sola dentro un blocco
 * da 4 MB, senza questa funzione paging_map_page prenderebbe il campo
 * indirizzo della PDE per un puntatore a tabella e scriverebbe la PTE DENTRO
 * LA MEMORIA MAPPATA — dentro il kernel stesso, se il blocco e' il primo.
 * Corruzione silenziosa, che si manifesta altrove e molto dopo.
 *
 * Cosi' invece la richiesta e' semplicemente piu' lenta la prima volta.
 *
 * ! E SPEZZARE UN BLOCCO DELLA PD DEL KERNEL DOPO L'AVVIO NON SI PROPAGA ALLE
 * PD GIA' CREATE, ed e' un limite dichiarato. paging_create_directory COPIA le
 * entry sotto USER_SPACE_BASE: finche' sono puntatori a tabella, la tabella e'
 * la stessa e una modifica si vede da tutti; un blocco da 4 MB invece e' il
 * valore stesso, e chi l'ha gia' copiato continua a usarlo. Non e' un problema
 * oggi perche' la fascia kernel si mappa una volta sola in paging_init, prima
 * che esista una PD di processo, e nessuno la rimappa. Il giorno che servisse,
 * la strada e' spezzare il blocco all'avvio — non dopo.
 *
 * Ritorna 0 se ok, -1 se non c'e' memoria per la tabella. */
static int spezza_4mb(PDE *pd, uint32_t pd_idx)
{
    uint32_t base  = pd[pd_idx] & 0xFFC00000u;      /* 4 MB: 10 bit di indirizzo */
    uint32_t flags = pd[pd_idx] & 0xFFFu;
    uint32_t pt_phys, i;
    PTE     *pt;

    flags &= ~(uint32_t)PG_HUGE;                    /* nelle PTE non esiste */

    pt_phys = pmm_alloc_page_kernel();
    if (pt_phys == 0) {
        klog(LOG_ERROR, "PAGING: OOM spezzando la pagina da 4 MB PD[%u]", pd_idx);
        return -1;
    }

    pt = (PTE *)pt_phys;
    for (i = 0; i < 1024; i++) {
        pt[i] = (base + i * PAGE_SIZE) | flags;
    }

    pd[pd_idx] = pt_phys | (flags & (PG_PRESENT | PG_WRITABLE | PG_USER));

    /* ! QUI SERVE RICARICARE CR3, NON invlpg. Una voce di TLB per una pagina da
     * 4 MB copre 4 MB: invalidare il singolo indirizzo che ha provocato lo
     * spezzamento lascerebbe viva la voce grande per tutto il resto del blocco,
     * e per quegli indirizzi la CPU continuerebbe a usare la vecchia
     * traduzione ignorando la tabella appena scritta. */
    if (g_paging_enabled) write_cr3(read_cr3());

    klog(LOG_DEBUG, "PAGING: PD[%u] da 4 MB spezzata in tabella a 0x%08x",
         pd_idx, pt_phys);
    return 0;
}

/* Spezza un blocco da 4 MB, controlla che la tabella che ne esce traduca
 * ESATTAMENTE come traduceva il blocco, poi rimette tutto com'era.
 *
 * ! ESISTE PERCHE' spezza_4mb IN ESERCIZIO NON GIRA MAI, ed e' la stessa
 * ragione per cui il compositore ha `-nommx`: un codice di emergenza che non
 * viene eseguito e' un codice di cui non si sa se funziona. Qui il codice di
 * emergenza si esegue una volta a ogni avvio, su un blocco vero, e il costo e'
 * una pagina presa e restituita.
 *
 * ! E SI CHIAMA PRIMA DI CR0.PG, DELIBERATAMENTE. Con la paginazione ancora
 * spenta non c'e' nessun TLB da invalidare e nessuna traduzione in uso: se lo
 * spezzamento fosse sbagliato, si scopre qui invece di scoprirlo mentre la
 * CPU sta usando la mappa per eseguire questa stessa funzione. */
static void prova_spezzamento(PDE *pd, uint32_t base)
{
    uint32_t campione[4], prima[4], dopo[4], i;
    uint32_t pd_idx  = PD_INDEX(base);
    PDE      salvata = pd[pd_idx];

    campione[0] = base;                      /* il primo byte del blocco    */
    campione[1] = base + PAGE_SIZE + 0x123;  /* dentro la seconda pagina    */
    campione[2] = base + PSE_4MB / 2;        /* in mezzo                    */
    campione[3] = base + PSE_4MB - 1;        /* l'ultimo byte               */

    for (i = 0; i < 4; i++) prima[i] = paging_get_physical(pd, campione[i]);

    if (spezza_4mb(pd, pd_idx) != 0) {
        klog(LOG_WARN, "PAGING: prova dello spezzamento saltata (niente memoria)");
        return;
    }

    for (i = 0; i < 4; i++) dopo[i] = paging_get_physical(pd, campione[i]);

    /* Rimette il blocco e restituisce la tabella: la mappa torna quella
     * voluta, e la prova non lascia niente per terra. */
    pmm_free_page(PG_ADDR(pd[pd_idx]));
    pd[pd_idx] = salvata;

    for (i = 0; i < 4; i++) {
        if (prima[i] != dopo[i]) {
            kpanic("PAGING: spezzando un blocco da 4 MB la traduzione cambia");
        }
    }

    klog(LOG_INFO, "PAGING: spezzamento provato su 0x%08x - le traduzioni "
                   "coincidono", base);
}

/* =============================================================================
 * paging_unmap_page — Rimuove il mapping di una pagina virtuale
 *
 * NON libera la pagina fisica (quello lo fa il chiamante se necessario).
 * ============================================================================= */
void paging_unmap_page(PDE *pd, uint32_t virt_addr)
{
    uint32_t pd_idx = PD_INDEX(virt_addr);
    uint32_t pt_idx = PT_INDEX(virt_addr);
    PTE     *pt;

    if (!(pd[pd_idx] & PG_PRESENT)) return; /* PD entry non presente */

    /* Togliere UNA pagina da dentro un blocco da 4 MB vuol dire prima averlo
     * spezzato: non esiste modo di rendere non presenti 4 KB su 4 MB. Se la
     * memoria per la tabella non c'e', si preferisce non fare niente piuttosto
     * che scrivere in un indirizzo che non e' una tabella. */
    if (pd[pd_idx] & PG_HUGE) {
        if (spezza_4mb(pd, pd_idx) != 0) return;
    }

    pt = (PTE *)PG_ADDR(pd[pd_idx]);
    {
        PTE prima = pt[pt_idx];

        /* ! A PAGE IN THE SWAP KEEPS ITS SLOT IN THE PTE (analisi voce 12):
         * zeroing it alone lost the slot until the whole process died, and
         * munmap/free/threads ending filled the swap. Given back here. */
        if (SWAP_PTE_E_SWAP(prima)) swap_slot_molla(SWAP_PTE_SLOT(prima));
        pt[pt_idx] = 0;    /* Rimuovi entry */

        if (g_paging_enabled) {
            __asm__ volatile ("invlpg (%0)" :: "r"(virt_addr) : "memory");
        }
        if (prima & PG_PRESENT) paging_tlb_altrove(pd);   /* 0.321 */
    }
}

/* =============================================================================
 * paging_get_physical — Traduce un indirizzo virtuale → fisico
 *
 * Ritorna l'indirizzo fisico, o 0 se non mappato.
 * ============================================================================= */
uint32_t paging_get_physical(PDE *pd, uint32_t virt_addr)
{
    uint32_t pd_idx = PD_INDEX(virt_addr);
    uint32_t pt_idx = PT_INDEX(virt_addr);
    uint32_t offset = virt_addr & 0xFFF;
    PTE     *pt;

    if (!(pd[pd_idx] & PG_PRESENT)) return 0;

    /* ! DENTRO UN BLOCCO DA 4 MB LA TRADUZIONE FINISCE QUI, e l'offset non e'
     * di 12 bit ma di 22: la PDE porta i 10 bit alti dell'indirizzo fisico e
     * tutto il resto viene dall'indirizzo virtuale. Leggerla come tabella
     * darebbe un indirizzo fisico verosimile e sbagliato — il caso peggiore,
     * perche' non somiglia a un guasto. */
    if (pd[pd_idx] & PG_HUGE) {
        return (pd[pd_idx] & 0xFFC00000u) | (virt_addr & 0x003FFFFFu);
    }

    pt = (PTE *)PG_ADDR(pd[pd_idx]);
    if (!(pt[pt_idx] & PG_PRESENT)) return 0;

    return PG_ADDR(pt[pt_idx]) | offset;
}

/* =============================================================================
 * paging_map_range — Mappa un range di pagine con mapping identità
 *
 * Mappa [base, base+size) con virt == phys.
 * Usato per mappare il kernel stesso nella PD.
 * ============================================================================= */
static int paging_map_range_identity(PDE *pd, uint32_t base, uint32_t size,
                                      uint32_t flags)
{
    uint32_t addr;
    uint32_t end = ALIGN_UP(base + size, PAGE_SIZE);
    base = ALIGN_DOWN(base, PAGE_SIZE);

    for (addr = base; addr < end; addr += PAGE_SIZE) {
        if (paging_map_page(pd, addr, addr, flags) != 0) {
            return -1;
        }
    }
    return 0;
}

/* =============================================================================
 * paging_init — Inizializza la paginazione del kernel
 *
 * Chiamata da kernel_main() dopo pmm_init().
 * Al termine CR0.PG = 1 e il kernel gira con paginazione attiva.
 * ============================================================================= */
void paging_init(void)
{
    uint32_t i;

    klog(LOG_INFO, "PAGING: inizializzazione...");

    /* Prima di scrivere qualunque PDE: da qui in poi il bit 7 ha un
     * significato. Vedi pse_abilita(). */
    pse_abilita();

    /* -------------------------------------------------------------------------
     * Passo 1: Azzera la Page Directory del kernel
     * ------------------------------------------------------------------------- */
    for (i = 0; i < 1024; i++) {
        kernel_page_directory[i] = 0;
    }

    /* -------------------------------------------------------------------------
     * Passo 2: Mapping identità del primo 1MB (0x0 - 0xFFFFF)
     *
     * Necessario per:
     *   - Tabella IVT (0x0000)
     *   - BDA (0x0400)
     *   - Memoria VGA (0xB8000)
     *   - BIOS ROM (0xF0000)
     *   - Buffer Stage 2 (0x0500-0xC0FF): code, FAT@0xA000, BootInfo@0xC000
     *
     * Usiamo la page table statica kernel_page_table_low per evitare
     * chiamate al PMM durante l'init (PMM potrebbe non essere ancora pronto).
     * ------------------------------------------------------------------------- */
    klog(LOG_INFO, "PAGING: mapping primo 1MB (identita')...");

    /* Azzera la page table */
    for (i = 0; i < 1024; i++) kernel_page_table_low[i] = 0;

    /* Mappa 0x0 - 0x3FFFFF (4MB) con mapping identità, kernel+write */
    for (i = 0; i < 1024; i++) {
        kernel_page_table_low[i] = (i * PAGE_SIZE) | PG_PRESENT | PG_WRITABLE;
    }

    /* Installa PT nella PD (indice 0 → copre 0x0 - 0x3FFFFF) */
    kernel_page_directory[0] = (uint32_t)kernel_page_table_low
                                | PG_PRESENT | PG_WRITABLE;

    /* -------------------------------------------------------------------------
     * Passo 3: Mapping identità del kernel (0x100000 - fine kernel+bitmap)
     *
     * Il kernel è caricato a 0x100000 (1MB).
     * Mappiamo tutto il range kernel + bitmap PMM con mapping identità.
     * ------------------------------------------------------------------------- */
    {
        extern uint32_t _kernel_start;
        extern uint32_t _kernel_end;

        /* PMM è già inizializzato, possiamo usare pmm_alloc_page() per le PT */
        uint32_t kstart = ALIGN_DOWN((uint32_t)&_kernel_start, PAGE_SIZE);

        /* FIX CRITICO: mappa TUTTA la RAM fisica disponibile, non solo
         * kernel+bitmap. paging_create_directory() copia questo mapping
         * UNA VOLTA, al momento in cui la PD di un processo viene creata
         * — non è un riferimento condiviso live a kernel_page_directory.
         * Se il PMM alloca pagine oltre il limite qui mappato (es. lo
         * stack kernel da 128KB di un processo creato più tardi, come
         * "hello" lanciato dalla shell via sys_spawn), quelle pagine
         * restano invisibili in QUALUNQUE page directory creata PRIMA di
         * quel momento — inclusa quella della shell stessa, che è ancora
         * il CR3 attivo mentre esegue la syscall che crea "hello".
         * paging_get_physical() cammina quella PD stantia dereferenziando
         * puntatori fisici: un #PF silenzioso a metà syscall, con "cd"
         * (nessuna creazione processo) che continua a funzionare mentre
         * ogni spawn di un programma esterno fallisce o si blocca.
         * Mappare qui tutta la RAM elimina l'intera classe di bug: da
         * questo momento in poi kernel_page_directory non cresce più
         * nello spazio kernel, quindi ogni copia successiva (per ogni
         * nuovo processo) è già completa e resta valida per sempre. */
        uint32_t total_ram = pmm_get_total_pages() * PAGE_SIZE;
        uint32_t kend      = ALIGN_UP(total_ram, PAGE_SIZE);

        /* Non scendere sotto la vecchia soglia (kernel+bitmap) nel caso
         * pmm_get_total_pages() riporti meno RAM del previsto */
        uint32_t kend_min  = ALIGN_UP((uint32_t)&_kernel_end +
                              (pmm_get_total_pages() / 8) + PAGE_SIZE,
                              PAGE_SIZE);
        if (kend < kend_min) kend = kend_min;

        uint32_t primi  = (kend < PSE_4MB) ? kend : PSE_4MB;
        uint32_t blocchi, coda;

        klog(LOG_INFO, "PAGING: mapping RAM completa 0x%08x - 0x%08x (%u MB)",
             kstart, kend, (kend - kstart) / (1024 * 1024));

        /* ! I PRIMI 4 MB RESTANO A PAGINE DA 4 KB, SEMPRE. Dentro ci sono la
         * finestra (PAGING_FINESTRA_VIRT, l'ultima pagina dei primi 4 MB), che
         * per definizione cambia mappatura una pagina per volta, e la tabella
         * statica kernel_page_table_low che la contiene. Un blocco da 4 MB li'
         * verrebbe spezzato al primo uso della finestra, cioe' subito: si
         * pagherebbe l'allocazione per tornare esattamente a dove si era. */
        if (paging_map_range_identity(kernel_page_directory, kstart,
                                       primi - kstart,
                                       PG_PRESENT | PG_WRITABLE) != 0) {
            kpanic("PAGING: impossibile mappare il kernel!");
        }

        /* Da 4 MB in su, un blocco per volta finche' ce ne stanno interi. */
        blocchi = mappa_blocchi_4mb(kernel_page_directory, PSE_4MB, kend,
                                    PG_PRESENT | PG_WRITABLE);
        coda    = PSE_4MB + blocchi * PSE_4MB;

        /* Il resto — la coda che non arriva a 4 MB, o tutto quanto se PSE non
         * c'e' — a pagine singole. */
        if (kend > coda && kend > PSE_4MB) {
            if (paging_map_range_identity(kernel_page_directory, coda,
                                           kend - coda,
                                           PG_PRESENT | PG_WRITABLE) != 0) {
                kpanic("PAGING: impossibile mappare il kernel!");
            }
        }

        if (blocchi) {
            klog(LOG_INFO, "PAGING: PSE attivo - %u blocchi da 4 MB "
                 "(0x%08x-0x%08x), il resto a 4 KB",
                 blocchi, PSE_4MB, coda);

            /* Sull'ultimo blocco, che e' il meno trafficato. Vedi
             * prova_spezzamento: gira sempre, e finisce prima di CR0.PG. */
            prova_spezzamento(kernel_page_directory, coda - PSE_4MB);
        }
    }

    /* -------------------------------------------------------------------------
     * Passo 4: Mapping identità area VGA (0xB8000 - 0xBFFFF)
     * Già coperta dal mapping del primo 1MB (indice 0), ma lo esplicitiamo
     * per chiarezza e per future modifiche di permessi.
     * ------------------------------------------------------------------------- */
    /* Già mappata sopra nella PT index 0 */

    /* -------------------------------------------------------------------------
     * Passo 5: Carica CR3 con l'indirizzo fisico della Page Directory
     * e abilita paginazione (CR0 bit 31 = PG)
     * ------------------------------------------------------------------------- */
    klog(LOG_INFO, "PAGING: carico CR3 = 0x%08x", (uint32_t)kernel_page_directory);

    g_current_pd    = kernel_page_directory;
    g_paging_enabled = 0; /* Non ancora attiva */

    /* Carica CR3 */
    write_cr3((uint32_t)kernel_page_directory);

    /* Abilita paginazione: CR0 |= PG (bit 31) */
    uint32_t cr0 = read_cr0();
    cr0 |= 0x80000000;
    write_cr0(cr0);

    g_paging_enabled = 1;

    klog(LOG_INFO, "PAGING: paginazione attiva (CR0.PG=1)");
    klog(LOG_INFO, "PAGING: mapping identita' 0x0-0x3FFFFF + kernel");
}

/* =============================================================================
 * paging_create_directory — Crea una nuova Page Directory per un processo
 *
 * Copia il mapping del kernel nella nuova PD (così ogni processo può
 * eseguire syscall e usare il kernel).
 * Le aree utente (virt >= USER_SPACE_BASE) sono inizialmente non mappate.
 *
 * Ritorna: puntatore alla nuova PD, NULL se OOM
 * ============================================================================= */
/* =============================================================================
 * Il framebuffer VESA nelle page directory dei processi
 *
 * ! MAPPARLO NELLA SOLA PD DEL KERNEL NON BASTA, e il modo in cui non basta
 * e' istruttivo: la console scrive nel framebuffer anche mentre gira un
 * processo utente — dentro una syscall, o da klog — e in quel momento CR3 e'
 * la PD di quel processo. Se li' l'indirizzo non e' mappato si prende un page
 * fault su un indirizzo che nessuno collegherebbe allo schermo. Il sintomo
 * era «PF: RAM esaurita caricando 0xfd00c000 per PID 4»: il gestore lo
 * scambiava per una pagina da caricare su richiesta.
 *
 * Le PD dei processi copiano dal kernel solo le entry sotto USER_SPACE_BASE;
 * il framebuffer sta molto piu' in alto (PDE 1012 per 0xFD000000), fuori da
 * quell'intervallo. Si annota qui quali entry aggiungere alla copia.
 * ============================================================================= */
/* The kernel stacks' window (paging.h): not yet at 32 bit. The 3-4 GB of the
 * kernel holds the framebuffer at its physical address, which a video driver
 * may move at any time; the window needs a place no framebuffer can take.
 * Until then the stacks stay in the kernel zone, as before 0.315. */
#if !defined(__x86_64__)
int      paging_pile_init(void)                      { return 0; }
vaddr_t  paging_pile_base(void)                      { return 0; }
uint32_t paging_pile_posti(void)                     { return 0; }
int      paging_pila_mappa(vaddr_t v, paddr_t p)     { (void)v; (void)p; return -1; }
paddr_t  paging_pila_smappa(vaddr_t v)               { (void)v; return 0; }
#endif

static uint32_t g_fb_pde_da = 0;
static uint32_t g_fb_pde_a  = 0;   /* estremo escluso; 0 = nessun framebuffer */

int paging_mappa_framebuffer(uint32_t phys, uint32_t byte)
{
    uint32_t a;

    if (phys == 0 || byte == 0) return -1;

    for (a = 0; a < byte; a += PAGE_SIZE) {
        if (paging_map_page(kernel_page_directory, phys + a, phys + a,
                            PG_PRESENT | PG_WRITABLE | pat_flag_wc()) != 0) return -1;
    }

    g_fb_pde_da = PD_INDEX(phys);
    g_fb_pde_a  = PD_INDEX(phys + byte - 1) + 1;

    /* ! E I PROCESSI CHE CI SONO GIA' (SYS_VIDEO_CAMBIA, 23 ottobre 2026). Le
     * voci del framebuffer ogni processo se le copia quando nasce (qui sotto,
     * paging_create_directory). All'avvio non c'e' nessuno e basta cosi'; un
     * framebuffer che cambia DOPO, con un processo in piu' per ogni console,
     * sta su voci che loro non hanno - e il kernel che scrive sulla console
     * dalla loro syscall prenderebbe un page fault. Si danno a tutti. */
    if (g_proc_blocchi) {
        uint32_t p, i;

        for (p = 0; p < g_proc_posti; p++) {
            Process *pr = PROC_POSTO(p);

            if (pr->state == PROC_UNUSED || pr->page_directory == NULL ||
                pr->page_directory == kernel_page_directory) continue;
            for (i = g_fb_pde_da; i < g_fb_pde_a; i++)
                pr->page_directory[i] = kernel_page_directory[i];
        }
        if (g_paging_enabled) write_cr3(read_cr3());
    }
    return 0;
}

PDE *paging_create_directory(void)
{
    /* Fascia kernel, per la stessa ragione delle page table: la PD di un
     * processo viene letta e modificata al proprio indirizzo fisico anche
     * mentre gira un ALTRO processo (sys_spawn, elf_load). */
    uint32_t phys = pmm_alloc_page_kernel();
    PDE     *pd;
    uint32_t i;

    if (phys == 0) {
        klog(LOG_ERROR, "PAGING: OOM creando Page Directory processo");
        return NULL;
    }

    pd = (PDE *)phys;

    /* Azzera la nuova PD */
    for (i = 0; i < 1024; i++) pd[i] = 0;

    /* Copia il mapping del kernel dalla kernel_page_directory
     * Solo le entry che coprono lo spazio kernel (non user) */
    for (i = 0; i < PD_INDEX(USER_SPACE_BASE); i++) {
        pd[i] = kernel_page_directory[i];
    }

    /* E il framebuffer, che sta fuori da quell'intervallo. Vedi sopra. */
    for (i = g_fb_pde_da; i < g_fb_pde_a; i++) {
        pd[i] = kernel_page_directory[i];
    }

    klog(LOG_DEBUG, "PAGING: nuova PD processo a 0x%08x", phys);
    return pd;
}

/* =============================================================================
 * paging_destroy_directory — Distrugge la PD di un processo
 *
 * Libera TUTTA la memoria utente del processo: per ogni page table
 * presente nello spazio utente, libera prima le pagine fisiche di dati
 * che mappa (codice, dati, heap, stack — tutto cio' che elf_load() e
 * sys_mmap() hanno allocato con pmm_alloc_page() e mappato qui dentro),
 * poi la page table stessa, infine la PD.
 *
 * ! LA PROPRIETA' ESCLUSIVA NON E' PIU' VERA, e questa funzione non ha
 * dovuto cambiare per questo. Fino ad agosto 2026 qui c'era scritto che ogni
 * pagina utente era di un processo solo, e che con la memoria condivisa
 * sarebbe servito «un conteggio riferimenti per pagina». Il conteggio adesso
 * c'e', e sta nel PMM (vedi kernel/include/pmm.h): pmm_free_page() cala il
 * numero di proprietari e restituisce la pagina solo all'ultimo. Il ciclo qui
 * sotto continua a liberare tutto cio' che trova, ed e' giusto — chiede al
 * PMM di togliere QUESTO processo, non di buttare la pagina.
 *
 * E' il motivo per cui il conteggio e' stato messo li' invece che nel gestore
 * delle zone condivise: la strada che libera piu' pagine di tutte e' questa,
 * e non sa niente della condivisione.
 * ============================================================================= */
void paging_destroy_directory(PDE *pd)
{
    uint32_t i, j, dma_tenute = 0;

    if (pd == NULL || pd == kernel_page_directory) return;

    for (i = PD_INDEX(USER_SPACE_BASE); i < 1024; i++) {
        /* ! LE ENTRY DEL FRAMEBUFFER NON SI LIBERANO. Stanno sopra
         * USER_SPACE_BASE come quelle utente, ma non sono roba di questo
         * processo: sono la stessa page table del kernel, copiata qui da
         * paging_create_directory perche' la console deve poter scrivere
         * anche mentre gira un processo. Liberarle vorrebbe dire restituire
         * al PMM pagine che non sono RAM — il sintomo era una raffica di
         * «PMM: pagina fuori range: 1036746» a ogni processo che finiva — e,
         * peggio, liberare la page table condivisa: il primo processo che
         * muore lascerebbe senza schermo tutti gli altri. */
        if (i >= g_fb_pde_da && i < g_fb_pde_a) continue;

        if (pd[i] & PG_PRESENT) {
            PTE *pt = (PTE *)PG_ADDR(pd[i]);

            for (j = 0; j < 1024; j++) {
                /* ! UNA PAGINA SUL DISCO E' COMUNQUE UNA PAGINA DA LIBERARE.
                 * Il ciclo guarda PG_PRESENT, e una pagina sfrattata presente
                 * non e': senza questa riga il suo slot resterebbe occupato
                 * fino al riavvio, e un processo che nasce e muore mangiando
                 * memoria svuoterebbe l'area di scambio un pezzo per volta
                 * senza che nessuno usi piu' niente. */
                if (SWAP_PTE_E_SWAP(pt[j])) {
                    swap_slot_molla(SWAP_PTE_SLOT(pt[j]));
                    continue;
                }

                if (pt[j] & PG_PRESENT) {
                    uint32_t frame = PG_ADDR(pt[j]);

                    /* ! LE FINESTRE MMIO NON SI LIBERANO, per la stessa
                     * ragione del framebuffer qui sopra: non sono RAM e non
                     * sono mai state allocate da noi. Sono i registri di una
                     * scheda, messi qui da SYS_MMIO_MAP.
                     *
                     * Senza questo controllo la morte di ogni driver stampava
                     * una riga «PMM: pagina fuori range» per pagina mappata —
                     * un errore vero su un'operazione che non ha nessun
                     * errore, e che avrebbe insegnato a ignorare quel
                     * messaggio proprio quando serve. */
                    /* ! E QUESTO CONTROLLO VALE QUANTO VALE g_total_pages.
                     * Dice «oltre la RAM», quindi e' esatto solo se il PMM
                     * conta come RAM la sola RAM: vedi il Passo 1 di
                     * pmm_init(). Quando li' si prendeva il massimo su TUTTA
                     * la mappa E820, il tetto finiva sull'APIC e questa riga
                     * lasciava passare il framebuffer di VirtualBox. */
                    if (PMM_OLTRE_RAM(frame)) continue;

                    /* ! DMA MEMORY OF A DEAD DRIVER STAYS OUT OF USE: see
                     * dma_tenuta in paging.h. */
                    if (pt[j] & PG_FISSA) { dma_tenute++; continue; }

                    pmm_free_page(frame);
                }
            }

            /* Libera la page table stessa */
            pmm_free_page(PG_ADDR(pd[i]));
        }
    }

    if (dma_tenute)
        klog(LOG_WARN, "PAGING: %u pagine DMA di un driver finito restano fuori "
             "uso fino al riavvio", dma_tenute);

    /* Libera la PD stessa */
    pmm_free_page((uint32_t)pd);

    klog(LOG_DEBUG, "PAGING: PD processo 0x%08x distrutta (dati utente inclusi)",
         (uint32_t)pd);
}

/* =============================================================================
 * paging_vittima — quale pagina si puo' mandare via, e perche' proprio quella
 *
 * ! SECONDA CHANCE, E NON «LA PRIMA CHE CAPITA». Il bit Accessed lo accende la
 * CPU da sola a ogni lettura: una pagina che ce l'ha acceso e' stata toccata da
 * quando ci si e' passati sopra l'ultima volta, e mandarla via vuol dire quasi
 * certamente doverla rileggere subito. Al primo incontro le si spegne il bit e
 * le si da' un'altra possibilita'; se al giro dopo e' ancora spento, quella
 * pagina non la sta usando nessuno.
 *
 * ! E SI RIPARTE DA DOVE SI ERA ARRIVATI, non dal primo processo. Ricominciare
 * sempre da capo vorrebbe dire scegliere la vittima in base all'ORDINE nella
 * tabella dei processi invece che all'uso — e il primo processo e' la shell,
 * che finirebbe sfrattata a ogni giro mentre chi mangia memoria resta intatto.
 *
 * ! CHI HA PIU' DI UN PROPRIETARIO NON SI TOCCA. Il perche' sta in swap.h:
 * mandare via una pagina vuol dire segnare TUTTE le tabelle che la mappano, e
 * qui non c'e' una mappa all'indietro. Il PMM sa contare i proprietari, e uno
 * solo e' l'unico caso in cui la tabella che si sta guardando e' anche l'unica
 * da cambiare.
 *
 * ! E NON SI GUARDA SOTTO USER_SPACE_BASE. Li' c'e' la meta' kernel, che e'
 * la STESSA in ogni processo: sfrattarla vorrebbe dire toglierla a tutti.
 *
 * ! NE' DENTRO UNA VOCE DA 4 MB (24 October 2026). A PSE entry has no table
 * under it: reading its address as one walked physical memory that is not
 * mapped, and the kernel stopped on «page fault in ring0 at 0x04000000» at
 * the first eviction. The 64-bit walk already skipped them.
 * ! NOR A PAGE WITH PG_FISSA: a device is using it (see paging.h).
 * ========================================================================== */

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

uint32_t paging_tratti_utente(PDE *pd, PagTratto *v, uint32_t posti)
{
    TrattiGiro g;
    uint32_t   i, j, fl;

    g.v = v; g.posti = posti; g.n = 0; g.ora.tipo = 0;
    if (pd == NULL || pd == kernel_page_directory) return 0;
    __asm__ volatile ("pushf; pop %0; cli" : "=r"(fl) : : "memory");
    for (i = PD_INDEX(USER_SPACE_BASE); i < 1024; i++) {
        PTE *pt;

        if (i >= g_fb_pde_da && i < g_fb_pde_a) continue;       /* the kernel's */
        if (!(pd[i] & PG_PRESENT) || (pd[i] & PG_HUGE)) continue;
        if (PMM_OLTRE_RAM(PG_ADDR(pd[i]))) continue;
        pt = (PTE *)PG_ADDR(pd[i]);
        for (j = 0; j < 1024; j++)
            tratto_pagina(&g, (i << 22) | (j << 12), tratto_tipo(pt[j]));
    }
    tratto_pagina(&g, 0, 0);
    if (fl & 0x200u) __asm__ volatile ("sti" : : : "memory");
    return g.n;
}

static uint32_t g_giro_proc = 0;

void paging_conta_utente(PDE *pd, uint32_t *presenti, uint32_t *su_disco)
{
    uint32_t i, j, n = 0, s = 0, fl;

    if (pd != NULL && pd != kernel_page_directory) {
        __asm__ volatile ("pushf; pop %0; cli" : "=r"(fl) : : "memory");
        for (i = PD_INDEX(USER_SPACE_BASE); i < 1024; i++) {
            PTE *pt;

            if (i >= g_fb_pde_da && i < g_fb_pde_a) continue;   /* the kernel's */
            if (!(pd[i] & PG_PRESENT) || (pd[i] & PG_HUGE)) continue;
            if (PMM_OLTRE_RAM(PG_ADDR(pd[i]))) continue;
            pt = (PTE *)PG_ADDR(pd[i]);
            for (j = 0; j < 1024; j++) {
                uint32_t pte = pt[j];

                if (SWAP_PTE_E_SWAP(pte)) { s++; continue; }
                if ((pte & (PG_PRESENT | PG_USER)) != (PG_PRESENT | PG_USER)) continue;
                if (PMM_OLTRE_RAM(PG_ADDR(pte))) continue;      /* MMIO, framebuffer */
                n++;
            }
        }
        if (fl & 0x200u) __asm__ volatile ("sti" : : : "memory");
    }
    if (presenti) *presenti = n;
    if (su_disco) *su_disco = s;
}

int paging_vittima(PDE **out_pd, uint32_t *out_virt, uint32_t *out_frame)
{
    uint32_t tentativi;

    if (out_pd == NULL || out_virt == NULL || out_frame == NULL) return 0;

    /* Due giri completi sulla tabella dei processi: nel primo si spengono i
     * bit Accessed, nel secondo si prende chi non li ha riaccesi. Piu' di
     * cosi' non serve — se dopo due passaggi risulta tutto in uso, e' tutto
     * davvero in uso, e insistere costerebbe solo tempo. */
    for (tentativi = 0; tentativi < 2 * g_proc_posti; tentativi++) {
        Process *p = PROC_POSTO(g_giro_proc % g_proc_posti);
        Process *capo;
        uint32_t pdi;

        g_giro_proc++;

        if (p->state == PROC_UNUSED || p->state == PROC_ZOMBIE) continue;
        if (p->page_directory == NULL) continue;
        if (p->page_directory == kernel_page_directory) continue;
        /* ! NON SI TOGLIE UNA PAGINA A CHI STA GIRANDO SU UN ALTRO PROCESSORE
         * (tappa 3 dell'SMP): ne ha la traduzione nel suo TLB e continuerebbe
         * a scriverci dopo che la pagina e' stata data a un altro. Si passa
         * al processo dopo; con un processore solo non succede mai. */
        if (sched_spazio_altrove(p->page_directory)) continue;
        /* (0.393, voce 181) mlockall: none of its pages; mlock: its ranges */
        capo = proc_spazio_capo(p);
        if (capo != NULL && capo->blocca_tutto) continue;

        for (pdi = PD_INDEX(USER_SPACE_BASE); pdi < 1024; pdi++) {
            PDE *pd = p->page_directory;
            PTE *pt;
            uint32_t pti;

            if (!(pd[pdi] & PG_PRESENT) || (pd[pdi] & PG_HUGE)) continue;
            pt = (PTE *)PG_ADDR(pd[pdi]);

            for (pti = 0; pti < 1024; pti++) {
                uint32_t pte = pt[pti];
                uint32_t frame;

                if (!(pte & PG_PRESENT)) continue;
                if (!(pte & PG_USER))    continue;
                if (pte & PG_FISSA)      continue;
                /* shm, MAP_SHARED: the swap would bring it back private */
                if (pte & PG_CONDIVISA)  continue;
                if (capo != NULL && capo->blocchi_n &&
                    blocchi_dentro(capo, (pdi << 22) | (pti << 12))) continue;

                frame = PG_ADDR(pte);

                /* Non e' RAM: e' il framebuffer o una finestra MMIO. Vedi la
                 * stessa domanda in paging_destroy_directory. */
                if (PMM_OLTRE_RAM(frame)) continue;

                /* Condivisa con qualcun altro: vedi sopra. */
                if (pmm_ref_count(frame) != 1) continue;

                if (pte & PG_ACCESSED) {
                    pt[pti] = pte & ~(uint32_t)PG_ACCESSED;
                    /* ! E IL TLB VA AVVISATO, o la CPU continuerebbe a usare
                     * la copia vecchia e il bit non si spegnerebbe mai: la
                     * seconda chance diventerebbe una chance infinita. */
                    if (p == proc_get_current()) {
                        uint32_t v = (pdi << 22) | (pti << 12);
                        __asm__ volatile ("invlpg (%0)" : : "r"(v) : "memory");
                    }
                    continue;
                }

                *out_pd    = pd;
                *out_virt  = (pdi << 22) | (pti << 12);
                *out_frame = frame;
                return 1;
            }
        }
    }
    return 0;
}

void paging_marca_swap(PDE *pd, uint32_t virt, uint32_t slot)
{
    PTE *pt;
    uint32_t pdi = PD_INDEX(virt), pti = PT_INDEX(virt);

    if (pd == NULL || !(pd[pdi] & PG_PRESENT)) return;
    pt = (PTE *)PG_ADDR(pd[pdi]);

    /* ! A COPY-ON-WRITE PAGE GOES OUT WRITABLE (0.313): the swap keeps only
     * W and U, and it picks a page only when it is the last owner of it
     * (paging_vittima), so writable is what it is. */
    pt[pti] = SWAP_PTE(slot, (pt[pti] & PG_COW) ? (pt[pti] | PG_WRITABLE) : pt[pti]);

    /* ! IL TLB TIENE ANCORA LA TRADUZIONE VECCHIA, e senza questa riga la CPU
     * continuerebbe a scrivere nella pagina fisica che stiamo per restituire
     * al PMM — cioe' dentro la memoria del prossimo che la ricevera'. */
    if (proc_get_current() != NULL && proc_get_current()->page_directory == pd)
        __asm__ volatile ("invlpg (%0)" : : "r"(virt) : "memory");
    paging_tlb_altrove(pd);     /* and on every other processor (0.321) */
}

uintptr_t paging_pte_leggi(PDE *pd, vaddr_t virt)
{
    uint32_t pdi = PD_INDEX(virt);

    if (pd == NULL || !(pd[pdi] & PG_PRESENT) || (pd[pdi] & PG_HUGE)) return 0;
    return ((PTE *)PG_ADDR(pd[pdi]))[PT_INDEX(virt)];
}

void paging_pte_scrivi(PDE *pd, vaddr_t virt, uintptr_t valore)
{
    uint32_t pdi = PD_INDEX(virt);

    PTE  prima;

    if (pd == NULL || !(pd[pdi] & PG_PRESENT) || (pd[pdi] & PG_HUGE)) return;
    prima = ((PTE *)PG_ADDR(pd[pdi]))[PT_INDEX(virt)];
    ((PTE *)PG_ADDR(pd[pdi]))[PT_INDEX(virt)] = (PTE)valore;
    if (proc_get_current() != NULL && proc_get_current()->page_directory == pd)
        __asm__ volatile ("invlpg (%0)" : : "r"(virt) : "memory");
    if ((prima & PG_PRESENT) && prima != (PTE)valore) paging_tlb_altrove(pd);
}

/* =============================================================================
 * paging_switch — Cambia la Page Directory attiva (context switch)
 *
 * Chiamato dallo scheduler ad ogni switch di processo.
 * Aggiorna CR3 → il TLB viene automaticamente invalidato dalla CPU.
 * ============================================================================= */
void paging_switch(PDE *pd)
{
    /* ! THE CR3 THAT IS LOADED, NOT THE LAST ONE SET HERE (0.377): context_switch
     * loads CR3 by itself and never told this cache, so it went stale. exec's
     * new directory can be the frame of the one the previous exec made (freed
     * when that program ended): same pointer, CR3 not loaded, and the new
     * program ran on the old one's tables - every exec after the first one
     * of a boot died (ld-exos.so without auxv, sh on nice's bytes). */
    g_current_pd = pd;
    if ((read_cr3() & ~(uintptr_t)0xFFF) == (uintptr_t)pd) return;
    write_cr3((uint32_t)pd);
}

/* =============================================================================
 * paging_get_kernel_directory — Ritorna la PD del kernel
 * ============================================================================= */
PDE *paging_get_kernel_directory(void)
{
    return kernel_page_directory;
}

/* =============================================================================
 * paging_get_current_directory — Ritorna la PD corrente
 * ============================================================================= */
PDE *paging_get_current_directory(void)
{
    return g_current_pd;
}
#endif /* !__x86_64__: fine della meta' delle tabelle */

/* =============================================================================
 * IL CONFINE: come la politica guarda dentro le tabelle
 *
 * ! DA QUI IN GIU' NIENTE INDICI SCRITTI A MANO. La politica chiede quattro
 * cose alle tabelle, sempre partendo da uno spazio (pd) e da un indirizzo:
 *
 *   TAB_C_E(pd, v)      c'e' una tabella delle pagine per v?
 *   TAB_GRANDE(pd, v)   li' c'e' una pagina grande (4 MB, o 2 MB a 64 bit)?
 *   TAB_DI(pd, v)       la tabella delle pagine di v (solo se TAB_C_E)
 *   NELLA_TAB(v)        l'indice di v dentro la sua tabella
 *   TAB_SPEZZA(pd, v)   la pagina grande di v diventa una tabella; 0 = fatto
 *
 * A 32 bit sono le espressioni di sempre, parola per parola: il kernel a
 * 32 bit compilato da questo file e' identico a prima, istruzione per
 * istruzione (tools/kernel32-uguale.sh). A 64 bit scendono i quattro livelli
 * di paging64.c.
 * ========================================================================== */
#if defined(__x86_64__)
#define PG_HUGE                 (1 << 7)
#define PG_ADDR(entry)          ((entry) & 0x000FFFFFFFFFF000ull)
uint64_t paging64_voce_pd(PDE *pd, vaddr_t virt);       /* paging64.c */
int      paging64_spezza(PDE *pd, vaddr_t virt);
#define TAB_C_E(pd, v)          (paging64_voce_pd((pd), (v)) & PG_PRESENT)
#define TAB_GRANDE(pd, v)       (paging64_voce_pd((pd), (v)) & PG_HUGE)
#define TAB_DI(pd, v)           ((PTE *)DA_FISICO(PG_ADDR(paging64_voce_pd((pd), (v)))))
#define NELLA_TAB(v)            (((v) >> 12) & 511)
#define TAB_SPEZZA(pd, v)       paging64_spezza((pd), (v))
#else
#define TAB_C_E(pd, v)          ((pd)[PD_INDEX(v)] & PG_PRESENT)
#define TAB_GRANDE(pd, v)       ((pd)[PD_INDEX(v)] & PG_HUGE)
#define TAB_DI(pd, v)           ((PTE *)PG_ADDR((pd)[PD_INDEX(v)]))
#define NELLA_TAB(v)            PT_INDEX(v)
#define TAB_SPEZZA(pd, v)       spezza_4mb((pd), PD_INDEX(v))
#endif
/* l'indirizzo della pagina che contiene v */
#define PAGINA_DI(v)            ((v) & ~(vaddr_t)0xFFF)

/* =============================================================================
 * THE OTHER PROCESSORS' TLB and the batch (0.321): see paging.h
 *
 * ! THE BATCH HAS A FIXED SIZE AND IT IS NOT A CEILING: LOTTO_PAGINE frames
 * wait at most, then the round goes and the batch starts again. It only
 * decides how many pages share one message.
 * ========================================================================== */
#define LOTTO_PAGINE    128u

static struct {
    PDE     *pd;            /* NULL = no batch open */
    const void *chi;        /* the process that opened it (0.322) */
    int      sporco;        /* a round for pd is owed */
    uint32_t n;
    paddr_t  frame[LOTTO_PAGINE];
} g_lotto;

/* ! THE OWNER IS THE PROCESS, NOT THE PROCESSOR (kernel 0.322). Kernel code
 * can be switched away by a tick and come back on the other processor: with
 * the processor as owner, a munmap moved halfway freed its frames at once
 * (no round for the other TLBs) and left the batch open, and whoever ran next
 * on the first processor took it as its own. */
static int lotto_mio(void)
{
    return g_lotto.pd != NULL && g_lotto.chi == (const void *)proc_get_current();
}

static void lotto_svuota(void)
{
    if (g_lotto.sporco) { g_lotto.sporco = 0; smp_tlb_spazio(g_lotto.pd); }
    while (g_lotto.n) pmm_free_page(g_lotto.frame[--g_lotto.n]);
}

void paging_tlb_altrove(PDE *pd)
{
    if (!g_smp_lavora || pd == NULL) return;
    if (lotto_mio() && g_lotto.pd == pd) { g_lotto.sporco = 1; return; }
    smp_tlb_spazio(pd);
}

int paging_lotto_apri(PDE *pd)
{
    uint32_t fl;

    if (!g_smp_lavora || pd == NULL) return 0;
    fl = read_eflags();
    interrupts_disable();
    if (g_lotto.pd != NULL) { if (fl & 0x200u) interrupts_enable(); return 0; }
    g_lotto.pd = pd; g_lotto.chi = (const void *)proc_get_current(); g_lotto.sporco = 0; g_lotto.n = 0;
    if (fl & 0x200u) interrupts_enable();
    return 1;
}

void paging_lotto_libera(paddr_t frame)
{
    if (frame == 0) return;
    if (!lotto_mio()) { pmm_free_page(frame); return; }
    if (g_lotto.n == LOTTO_PAGINE) lotto_svuota();
    g_lotto.frame[g_lotto.n++] = frame;
}

void paging_lotto_chiudi(int t)
{
    if (!t || !lotto_mio()) return;
    lotto_svuota();
    g_lotto.pd = NULL;
}

/* =============================================================================
 * pf_gia_a_posto — the fault of a page that is already as the access wants
 *
 * ! WITH TWO THREADS ON TWO PROCESSORS THIS IS NORMAL (0.321). Both touch
 * the same promised page: the first takes the kernel's lock and maps it, the
 * second waits for the lock with its fault in hand, and when it gets in the
 * page is there. Up to 0.320 the second could not be running. Here it just
 * goes back and retries; the CPU forgot the translation that faulted.
 *
 * ! A GUARD AGAINST A LOOP: if the same address of the same process comes
 * back here GIA_VOLTE times in a row, something else is wrong (a table above
 * the PTE that does not allow it), and the fault goes on to the normal path
 * and its diagnostics instead of spinning for ever.
 * ========================================================================== */
#define GIA_VOLTE   16u
static vaddr_t  g_gia_addr;
static uint32_t g_gia_pid, g_gia_volte;

static int pf_gia_a_posto(Process *p, vaddr_t addr, uint32_t err)
{
    PDE      *pd;
    uintptr_t voce;
    PTE       pte;
    vaddr_t   pagina = PAGINA_DI(addr);

    if (p == NULL || (pd = p->page_directory) == NULL) return 0;
    if (pagina < USER_SPACE_BASE || pagina >= USER_SPACE_END) return 0;
    if (err & 0x8) return 0;                    /* reserved bit: never "fine" */
    if (!TAB_C_E(pd, pagina) || TAB_GRANDE(pd, pagina)) return 0;
#if defined(__x86_64__)
    voce = (uintptr_t)paging64_voce_pd(pd, pagina);
#else
    voce = pd[PD_INDEX(pagina)];
#endif
    pte = TAB_DI(pd, pagina)[NELLA_TAB(pagina)];
    if (!(pte & PG_PRESENT)) return 0;
    if ((err & 0x4) && (!(pte & PG_USER) || !(voce & PG_USER))) return 0;
    if ((err & 0x2) && (!(pte & PG_WRITABLE) || !(voce & PG_WRITABLE))) return 0;
    if ((err & 0x10) && (pte & PTE_NX)) return 0;   /* a jump into data: never "fine" */

    if (pagina == g_gia_addr && p->pid == g_gia_pid) {
        if (++g_gia_volte >= GIA_VOLTE) { g_gia_volte = 0; return 0; }
    } else {
        g_gia_addr = pagina; g_gia_pid = p->pid; g_gia_volte = 1;
    }
    __asm__ volatile ("invlpg (%0)" : : "r"(pagina) : "memory");
    return 1;
}

/* =============================================================================
 * pagina_utente — a page for a program's fault, making room if need be
 *
 * ! «NOTHING TO EVICT» CAN BE A MOMENT, NOT A STATE (24 October 2026). With
 * more than one CPU the program that owns most of the memory is often running
 * on the other one, and paging_vittima rightly leaves its pages alone. The
 * fault used to give up at once and its owner died - kbd, in QEMU at 64 bit,
 * right after swaptest had filled the RAM. Now it waits a little (up to about
 * a second) and tries again: the other CPU changes process every tick.
 * ========================================================================== */
static paddr_t pagina_utente(void)
{
    paddr_t  f = pmm_alloc_page_utente();
    uint32_t giri;

    for (giri = 0; f == 0 && giri < 100; giri++) {
        /* what the disk can read again goes before what it would have to
         * store */
        if (blk_cache_cedi(64) != 0) { f = pmm_alloc_page_utente(); continue; }
        /* file pages nobody maps: the file has them again (0.369) */
        if (fc_cedi(64) != 0) { f = pmm_alloc_page_utente(); continue; }
        if (swap_sfratta()) { f = pmm_alloc_page(); continue; }
        if (!swap_attivo()) break;
        sched_sleep(10);
        f = pmm_alloc_page_utente();
    }
    return f;
}

/* The same, for filecache.c. */
paddr_t paging_pagina_utente(void)
{
    return pagina_utente();
}

static int pte_riservata(vaddr_t virt);

/* =============================================================================
 * page_fault_handler — Handler per #PF Page Fault (INT 14)
 *
 * Registrato in isr.c tramite isr_register_handler(14, page_fault_handler).
 *
 * Un fault generato da codice in ring3 (bit U dell'error code) NON deve
 * abbattere l'intero kernel: significa solo che QUEL programma ha un bug
 * (puntatore nullo, overflow, accesso a memoria non sua, ecc.). In
 * un'architettura dove driver/servizi/comandi gireranno come processi
 * userspace, questo e' essenziale — un driver buggy deve poter "morire"
 * da solo senza portarsi dietro il sistema. Solo un fault originato in
 * ring0 (bug reale nel kernel) giustifica un panic.
 *
 * In futuro: copy-on-write, demand paging, stack growth (gestiti PRIMA
 * di decidere se e' un fault "vero" o uno di questi casi legittimi).
 * ============================================================================= */
/* =============================================================================
 * pf_cresci_stack — il fault e' una crescita legittima dello stack utente?
 *
 * Ritorna 1 se il fault e' stato SODDISFATTO (il chiamante deve tornare, e
 * l'iret rieseguira' l'istruzione che ha faultato), 0 se non era un caso di
 * crescita e va trattato come un errore vero.
 *
 * Sono due funzioni perche' sono due domande: pf_cresci_stack decide SE la
 * crescita e' legittima e DI CHI e' lo stack, pf_cresci_pagine impegna le
 * pagine. La seconda domanda esiste da quando anche i fili crescono su
 * richiesta: chi fa il fault non e' per forza il padrone della piazzola.
 *
 * QUESTA FUNZIONE PUO' TRASFORMARE UN BUG IN CORRUZIONE SILENZIOSA, ed e'
 * scritta per non farlo. Il gestore dei fault ha oggi una proprieta'
 * preziosa: qualunque accesso inatteso termina il processo con una
 * diagnostica esatta. Ogni condizione qui sotto esiste per NON perderla —
 * in caso di dubbio si ritorna 0 e il processo muore come prima.
 *
 * LE CONDIZIONI, e cosa scartano:
 *
 *   1. pagina ASSENTE (P=0). Una violazione di protezione su una pagina
 *      gia' mappata non e' mai crescita: e' una scrittura su sola lettura
 *      o un accesso ring3 a memoria kernel. Resta un errore.
 *   2. il processo deve avere una riserva (limit != 0), cioe' essere
 *      passato da elf_load. Un task kernel non ha stack utente.
 *   3. l'indirizzo deve stare SOTTO la parte gia' impegnata: sopra e'
 *      gia' mappato, quindi un fault li' e' un'altra cosa.
 *   4. l'indirizzo deve stare SOPRA il confine della riserva. Sotto non e'
 *      crescita ma ESAURIMENTO: e' il caso della ricorsione infinita, e il
 *      processo deve morire. E' il motivo per cui la riserva e' limitata.
 *   5. solo per i fault da ring3: l'indirizzo deve essere VICINO A ESP.
 *      E' la condizione che distingue "lo stack sta crescendo" da "un
 *      puntatore impazzito e' finito per caso dentro la finestra dello
 *      stack". Un accesso molto piu' in basso di ESP non e' uno stack che
 *      cresce, e va ucciso.
 *
 * PERCHE' SI SERVONO ANCHE I FAULT DA RING0 (senza la condizione 5).
 * syscall_verify_ptr() controlla solo l'INTERVALLO di un puntatore utente,
 * non che le sue pagine siano mappate. Un programma che fa
 *     char buf[8192];  read(0, buf, sizeof buf);
 * passa un buffer perfettamente legittimo di cui pero' non ha mai toccato
 * le pagine: e' il KERNEL a scriverci per primo, con CPL=0, quindi il
 * fault arriva con U=0. Senza questo ramo sarebbe un kernel panic — un
 * guasto che l'allocazione ansiosa di prima nascondeva perche' le pagine
 * c'erano comunque tutte. La condizione 5 li' non e' applicabile: in un
 * fault ring0->ring0 la CPU non impila SS:ESP, quindi frame->user_esp non
 * contiene l'ESP utente e leggerlo darebbe un valore arbitrario.
 * ============================================================================= */
/* Le pagine, una volta deciso CHE la crescita e' legittima e DI CHI e' lo
 * stack. `p` e' il proprietario della piazzola, che non e' per forza chi ha
 * fatto il fault: vedi pf_cresci_stack qui sotto. */
static int pf_cresci_pagine(Process *p, vaddr_t fault_addr, int from_user)
{
    vaddr_t pagina, ind;

    /* Impegna TUTTE le pagine da quella che ha faultato fino alla base
     * attuale, non solo quella. Un programma puo' scendere di parecchie
     * pagine in un colpo solo ("sub esp, N" seguito da una scrittura), e
     * lasciare buchi non mappati in mezzo significherebbe un fault per
     * ognuno, con il rischio che uno di essi arrivi in un contesto dove
     * non possiamo servirlo. Il ciclo e' limitato dalla riserva. */
    pagina = PAGINA_DI(fault_addr);

    for (ind = pagina; ind < p->user_stack_base; ind += PAGE_SIZE) {
        /* ! SE NON C'E' POSTO SE NE FA: e' tutto il senso della memoria
         * virtuale. Prima di questa riga «RAM esaurita» voleva dire che il
         * processo moriva; adesso vuol dire che non c'era nemmeno una
         * pagina da mandare via, che e' un'altra cosa e molto piu' rara. */
        paddr_t phys = pagina_utente();

        if (phys == 0) {
            /* Memoria esaurita: non e' un errore del programma, ma non
             * possiamo soddisfarlo. Si torna 0 e il chiamante lo termina
             * con la diagnostica normale — meglio un processo morto e un
             * messaggio che un sistema che prosegue con un mapping a meta'. */
            klog(LOG_ERROR, "PF: RAM esaurita crescendo lo stack di PID %u a 0x%08x",
                 p->pid, ind);
            return 0;
        }

        /* Azzerare e' obbligatorio, non igiene: senza, il processo
         * vedrebbe nel proprio stack i resti di un altro processo.
         * Attraverso la finestra, perche' la pagina puo' stare ovunque. */
        paging_azzera_fisica(phys);

        if (paging_map_page(p->page_directory, ind, phys, PG_PRESENT | PG_WRITABLE |
                            PG_USER | (proc_spazio_capo(p)->pila_esegue ? 0u : PG_NOEXEC)) != 0) {
            pmm_free_page(phys);
            klog(LOG_ERROR, "PF: mapping fallito crescendo lo stack di PID %u a 0x%08x",
                 p->pid, ind);
            return 0;
        }
    }

    p->user_stack_base = pagina;

    /* LOG_INFO e non DEBUG: con verboseboot=1 si vede quando e quanto gli
     * stack crescono davvero — serve a capire se USER_STACK_INIT e' tarato
     * bene — mentre con verboseboot=0 sparisce e non disturba l'uso
     * normale. Riga rimovibile senza conseguenze. */
    klog(LOG_INFO, "PF: stack di PID %u '%s' cresciuto a 0x%08x (%u KB, %s)",
         p->pid, p->name, pagina,
         (p->user_stack_top - pagina) / 1024,
         from_user ? "ring3" : "ring0");

    return 1;
}

static int pf_cresci_stack(Process *p, InterruptFrame *frame,
                           vaddr_t fault_addr, uint32_t err, int from_user)
{
    Process *padrone;

    if (p == NULL)                          return 0;
    if (err & 0x1)                          return 0;   /* 1: non "assente" */

    /* IL PROPRIO STACK — il caso di sempre, con tutte e cinque le condizioni. */
    if (p->user_stack_limit != 0 && p->user_stack_base != 0 &&
        fault_addr <  p->user_stack_base &&     /* 3: sopra e' gia' mappato */
        fault_addr >= p->user_stack_limit) {    /* 4: sotto e' esaurimento  */

        /* 5: vicinanza a ESP, solo dove ESP e' davvero disponibile.
         * Nessun rischio di overflow nella somma: fault_addr e' gia' stato
         * confinato fra limit e base, entrambi ampiamente sotto 0xC0000000. */
        if (from_user && fault_addr + USER_STACK_SLACK < FR_SP(frame))
            return 0;

        return pf_cresci_pagine(p, fault_addr, from_user);
    }

    /* =========================================================================
     * LO STACK DI UN ALTRO FILO DELLO STESSO PROGRAMMA (4 settembre 2026)
     *
     * ! LA CONDIZIONE 5 QUI NON SI APPLICA, e non e' una rinuncia: l'ESP di
     * chi fa il fault sta in un'ALTRA piazzola, quindi confrontarlo con
     * l'indirizzo non direbbe niente di vero. Al suo posto c'e' un confine
     * altrettanto stretto — l'indirizzo deve cadere dentro la riserva di un
     * filo VIVO del proprio gruppo, cioe' in mezzo megabyte di banda che il
     * kernel ha riservato lui — e resta la guardia fra una piazzola e
     * l'altra, che nessuna crescita puo' scavalcare.
     *
     * Perche' serve: i fili condividono la memoria. Un filo che dichiara
     * `char buf[8192]` senza toccarlo e ne passa l'indirizzo a un altro — o a
     * una read() — fa faultare qualcun ALTRO dentro la propria piazzola.
     * Finche' i 64 KB erano impegnati tutti il caso non esisteva.
     * ========================================================================= */
    if (p->tgid == 0) return 0;

    /* ! E PRIMA DI CERCARE, UN CONTROLLO CHE NON COSTA NIENTE. Da qui passa
     * OGNI page fault, compresi i mille del caricamento su richiesta, e
     * scorrere il pool dei PCB per ognuno sarebbe un prezzo pagato dove non
     * c'e' niente da trovare. La banda dei fili sta SOPRA il tetto dello heap
     * (elf_load: heap ... heap_max | guardia | banda | TLS | stack), quindi un
     * indirizzo sotto quel tetto non e' la pila di nessun filo. */
    if (fault_addr < p->heap_max) return 0;

    padrone = proc_filo_dello_stack(p->tgid, fault_addr);
    if (padrone == NULL || padrone == p) return 0;

    return pf_cresci_pagine(padrone, fault_addr, from_user);
}

/* =============================================================================
 * pf_carica_da_file — la pagina che manca sta nell'eseguibile
 *
 * E' la seconda meta' del caricamento su richiesta (la prima e' in elf.c):
 * il processo tocca un indirizzo che appartiene a un segmento annotato ma
 * non ancora presente in RAM, e qui lo si va a prendere dal file.
 *
 * Ritorna 1 se la pagina e' stata portata dentro (l'iret rieseguira'
 * l'istruzione che ha faultato), 0 in ogni caso dubbio — e "caso dubbio"
 * comprende "non e' un indirizzo di un segmento", perche' allora il fault
 * e' un errore vero e va diagnosticato dal chiamante.
 *
 * ! GLI INTERRUPT SI RIACCENDONO PER LA LETTURA. Il gate di #PF e' un
 * interrupt gate, quindi qui dentro IF e' spento; ma leggere dal disco
 * significa parlare con un driver e aspettare il timer, e con IF spento
 * l'attesa non finirebbe mai. Si riaccendono per la sola vfs_read e si
 * ripristina lo stato di prima — lo stesso schema di fdc_delay_ms in
 * fat12.c. La conseguenza da avere presente e' che il processo puo'
 * essere sospeso QUI DENTRO: e' legittimo (siamo nel suo contesto, sul
 * suo stack kernel) ed e' il motivo per cui, al ritorno, si ricontrolla
 * che la pagina non sia arrivata nel frattempo.
 *
 * Il buffer di lettura sta sullo STACK KERNEL e non e' uno statico: due
 * processi possono trovarsi qui insieme, uno fermo in attesa del disco e
 * l'altro appena entrato, e un buffer condiviso significherebbe il
 * contenuto di una pagina scritto dentro quella di un altro processo.
 * ============================================================================= */
/* ! L'IMMAGINE DELL'ESEGUIBILE E' DEL CAPOGRUPPO (28 settembre 2026). Un filo
 * nasce con exe_handle = -1 e nessuna VMA: il file e i segmenti li tiene il
 * primo del gruppo, e la page directory e' la stessa. Senza questo passaggio
 * un filo che eseguiva per PRIMO una pagina di codice mai toccata dal
 * principale moriva di page fault sulla propria EIP — il caricamento su
 * richiesta c'era dal 4 settembre, e nessuna prova aveva un filo che
 * arrivasse prima del principale su una pagina. L'ha trovato la prova dei
 * thread POSIX (tools/exilla/prova-pthread.sh). */
static Process *immagine_di(Process *p)
{
    if (p && p->tgid != 0 && p->tgid != p->pid && p->exe_handle < 0) {
        Process *capo = proc_get_by_pid(p->tgid);

        if (capo && capo->page_directory == p->page_directory) return capo;
    }
    return p;
}

/* pages around a fault in the executable: 32 = 128 KB, Linux's ra_pages */
#define PF_INTORNO 32u

static int pf_carica_da_file(Process *p, vaddr_t fault_addr)
{
    vaddr_t  pagina = PAGINA_DI(fault_addr);
    ProcVma *v      = NULL;
    uint32_t i, letti = 0, da_leggere = 0, off_file = 0;
    paddr_t  phys;
    uint8_t  buf[PAGE_SIZE];

    p = immagine_di(p);
    if (p == NULL || p->exe_handle < 0 || p->page_directory == NULL) return 0;

    for (i = 0; i < p->n_vma; i++) {
        if (pagina >= p->vma[i].vstart && pagina < p->vma[i].vend) {
            v = &p->vma[i];
            break;
        }
    }
    if (v == NULL) return 0;

    /* Quanti byte di QUESTA pagina vengono dal file. Oltre file_fine c'e'
     * il BSS: non e' un errore e non si legge niente, si lascia azzerato.
     * E' il caso di ogni programma — l'ultima pagina dei dati e' quasi
     * sempre mezza file e mezza BSS. */
    if (pagina < v->file_fine) {
        da_leggere = v->file_fine - pagina;
        if (da_leggere > PAGE_SIZE) da_leggere = PAGE_SIZE;
        off_file = v->file_off + (pagina - v->vstart);
    }

    /* ! A WHOLE READ-ONLY PAGE IS THE SAME FOR EVERY PROCESS (0.369,
     * debug/bug_FIREFOX001 C2): code and constants of an executable come
     * from filecache.c, one frame for the whole machine, and a second
     * Firefox process reads nothing from the disk. Writable pages, the
     * page where the file ends and a page not aligned in the file stay
     * private, as before; so does any page the cache cannot give. */
    /* ! AND AS ON LINUX (0.371, voce 120): a page the cache has costs no
     * VFS (the key was read at exec), a missing one comes with the missing
     * pages around it in one request, and the neighbours the cache has are
     * mapped at once (PF_INTORNO pages, inside the segment's whole pages). */
    if (!(v->pg_flags & PG_WRITABLE) && da_leggere == PAGE_SIZE &&
        (off_file & (PAGE_SIZE - 1)) == 0) {
        vaddr_t  da = v->vstart, a = PAGINA_DI(v->file_fine), mezzo = (PF_INTORNO / 2u) * PAGE_SIZE;
        uint32_t idx = off_file / PAGE_SIZE;

        if (a > v->vend) a = v->vend;
        if (pagina - da > mezzo) da = pagina - mezzo;
        if (a - da > PF_INTORNO * PAGE_SIZE) a = da + PF_INTORNO * PAGE_SIZE;
        phys = p->exe_chiave_ok ? fc_c_e(&p->exe_chiave, idx) : 0;
        if (phys == 0 && p->exe_chiave_ok)
            phys = fc_leggi(&p->exe_chiave, p->exe_handle, idx,
                            (uint32_t)((v->file_off + (da - v->vstart)) / PAGE_SIZE),
                            (uint32_t)((v->file_off + (a - v->vstart)) / PAGE_SIZE));
        else if (phys == 0)
            phys = fc_pagina(p->exe_handle, idx);
        if (phys != 0) {
            if (paging_get_physical(p->page_directory, pagina) != 0) {
                pmm_free_page(phys);    /* another thread mapped it meanwhile */
                return 1;
            }
            if (paging_map_page(p->page_directory, pagina, phys, v->pg_flags) != 0) {
                pmm_free_page(phys);
                klog(LOG_ERROR, "PF: mapping fallito per 0x%08x (PID %u)", pagina, p->pid);
                return 0;
            }
            for (; p->exe_chiave_ok && da < a; da += PAGE_SIZE) {
                paddr_t f2;

                if (da == pagina || paging_get_physical(p->page_directory, da) != 0) continue;
                f2 = fc_c_e(&p->exe_chiave, (uint32_t)((v->file_off + (da - v->vstart)) / PAGE_SIZE));
                if (f2 == 0) continue;
                if (paging_map_page(p->page_directory, da, f2, v->pg_flags) != 0) { pmm_free_page(f2); break; }
            }
            return 1;
        }
    }

    if (da_leggere > 0) {
        uintptr_t eflags;       /* largo come la pila: vale a 32 e a 64 bit */
        int      n;

        __asm__ volatile ("pushf; pop %0" : "=r"(eflags));
        __asm__ volatile ("sti");
        n = vfs_read(p->exe_handle, buf, da_leggere, off_file);
        if (!(eflags & (1u << 9))) __asm__ volatile ("cli");

        /* ! A SHORT READ IS A FAILURE TOO: the rest of the page would be zeros
         * where code should be, and the program would die somewhere else, of
         * something that says nothing (voce 59). */
        if (n < 0 || (uint32_t)n < da_leggere) {
            klog(LOG_ERROR, "PF: PID %u, lettura della pagina 0x%08x "
                 "dall'eseguibile fallita (%d di %u byte)", p->pid, pagina, n,
                 da_leggere);
            return 0;
        }
        letti = (uint32_t)n;
    }

    /* Mentre si aspettava il disco il processo era sospeso: se un altro
     * percorso ha gia' mappato questa pagina, mapparla di nuovo
     * perderebbe la prima (e la sua pagina fisica, per sempre). */
    if (paging_get_physical(p->page_directory, pagina) != 0) return 1;

    phys = pagina_utente();
    if (phys == 0) {
        klog(LOG_ERROR, "PF: RAM esaurita caricando 0x%08x per PID %u",
             pagina, p->pid);
        return 0;
    }

    {
        uint8_t *dst = (uint8_t *)paging_finestra_apri(phys);
        uint32_t k;

        for (k = 0; k < letti; k++)     dst[k] = buf[k];
        for (; k < PAGE_SIZE; k++)      dst[k] = 0;

        paging_finestra_chiudi();
    }

    if (paging_map_page(p->page_directory, pagina, phys, v->pg_flags) != 0) {
        pmm_free_page(phys);
        klog(LOG_ERROR, "PF: mapping fallito per 0x%08x (PID %u)", pagina, p->pid);
        return 0;
    }

    return 1;
}

/* =============================================================================
 * vm_precarica_utente — porta in RAM le pagine di un buffer PRIMA che sia
 * un driver a toccarlo.
 *
 * Serve a una cosa sola, ma indispensabile: rompere il ciclo fra il
 * lucchetto del VFS e il fault-in. Una read() il cui buffer cade in una
 * pagina non ancora presente farebbe scrivere il driver dentro quella
 * pagina, con il lucchetto gia' in mano; il page fault chiamerebbe il VFS
 * per andarla a prendere e resterebbe fermo sul lucchetto di se stesso.
 *
 * Chiamarla PRIMA di entrare nel VFS toglie il caso: qui il lucchetto non
 * ce l'ha nessuno, e le pagine arrivano con la strada libera.
 *
 * Riguarda solo le pagine dell'ESEGUIBILE: heap e mmap sono gia' in RAM
 * quando vengono consegnati, e lo stack cresce da un fault che non tocca
 * il filesystem. Gli errori si ignorano di proposito — se la pagina non
 * si puo' caricare lo scoprira' l'accesso vero, con la sua diagnostica.
 * ============================================================================= */
void vm_precarica_utente(vaddr_t addr, uint32_t len)
{
    Process *io = proc_get_current();
    Process *p  = immagine_di(io);
    vaddr_t  pag, fine;

    if (p == NULL || io == NULL || io->page_directory == NULL || len == 0) return;

    fine = addr + len;
    if (fine < addr) return;   /* somma che gira: non e' un buffer valido */

    for (pag = PAGINA_DI(addr); pag < fine; pag += PAGE_SIZE) {
        if (paging_get_physical(io->page_directory, pag) != 0) continue;
        /* ! ANCHE LE PAGINE PROMESSE (0.236), e per la stessa ragione di
         * quelle dell'eseguibile: darle da dentro un driver, col lucchetto
         * del VFS in mano e magari a meta' di un comando al disco, vorrebbe
         * dire che se la memoria e' finita lo swap parla col disco DENTRO il
         * disco. Qui la strada e' libera. */
        if (paging_pigra_tocca(io, pag)) continue;
        if (p->exe_handle >= 0 && p->n_vma != 0 && pf_carica_da_file(p, pag)) continue;
        zona_carica(io, pag);                   /* (0.371) the same reason */
    }
}

/* ! MADV_DONTNEED GIVES THE RAM BACK (0.388, D29): until then madvise was
 * a no-op in the libc and a JVM's or a malloc's freed memory stayed taken. */
int paging_scarta(Process *p, vaddr_t virt, uint32_t pagine)
{
    Process *capo = proc_spazio_capo(p);
    PDE     *pd;
    paddr_t  ram = (paddr_t)pmm_get_total_pages() * PAGE_SIZE;
    uint32_t i, k;
    int      lotto;

    (void)ram;
    if (p == NULL || capo == NULL || p->page_directory == NULL) return -EINVAL;
    pd = p->page_directory;
    lotto = paging_lotto_apri(pd);
    for (i = 0; i < pagine; i++) {
        vaddr_t   va = virt + (vaddr_t)i * PAGE_SIZE;
        uintptr_t pte, nuovo;
        int       dal_file = 0;

        for (k = 0; k < capo->n_vma && !dal_file; k++)
            if (va >= capo->vma[k].vstart && va < capo->vma[k].vend) dal_file = capo->exe_handle >= 0;
        if (!dal_file) dal_file = zona_contiene(capo, (uint32_t)va);

        interrupts_disable();           /* the swap picks its victims so */
        pte = paging_pte_leggi(pd, va);
        if (pte & PG_PRESENT) {
            paddr_t fr = PG_ADDR(pte);

            if (PTE_E_CONDIVISA(pte) || !(pte & PG_USER) || !PMM_E_RAM_SOTTO(fr, ram)) {
                interrupts_enable();
                continue;
            }
            /* bit 10 is PG_COW here: copy-on-write was writable */
            nuovo = dal_file ? 0 : (PG_PIGRA | (pte & PG_USER) |
                                   ((pte & (PG_WRITABLE | PG_COW)) ? PG_WRITABLE : 0) |
                                   (pte & PTE_NX));
            paging_pte_scrivi(pd, va, nuovo);
            interrupts_enable();
            paging_lotto_libera(fr);
            continue;
        }
        if (SWAP_PTE_E_SWAP(pte)) {
            uint32_t slot = (uint32_t)SWAP_PTE_SLOT(pte);

            nuovo = dal_file ? 0 : (PG_PIGRA | (pte & (PG_USER | PG_WRITABLE | PTE_NX)));
            paging_pte_scrivi(pd, va, nuovo);
            interrupts_enable();
            swap_slot_molla(slot);
            continue;
        }
        interrupts_enable();            /* a promise, a reserve, nothing: as it is */
    }
    paging_lotto_chiudi(lotto);
    return 0;
}

/* =============================================================================
 * LE PAGINE PIGRE — vedi PG_PIGRA in paging.h (kernel 0.236)
 * ============================================================================= */
#if !defined(__x86_64__)      /* a 64 bit: paging64.c */
int paging_pigra(PDE *pd, uint32_t virt, uint32_t flags)
{
    PTE *pt;

    virt &= 0xFFFFF000;
    if (paging_map_page(pd, virt, 0, 0) != 0) return -1;
    pt = (PTE *)PG_ADDR(pd[PD_INDEX(virt)]);
    pt[PT_INDEX(virt)] = PG_PIGRA | (flags & (PG_USER | PG_WRITABLE));
    if (g_paging_enabled) {
        __asm__ volatile ("invlpg (%0)" :: "r"(virt) : "memory");
    }
    return 0;
}
#endif

/* La pagina promessa arriva: azzerata, coi permessi che la promessa portava.
 *
 * ! AZZERATA SEMPRE, come quando si allocava subito: e' cio' che mmap
 * promette, e senza il processo leggerebbe i resti di un altro.
 *
 * ! E SE LA MEMORIA E' FINITA SI PROVA A FARE POSTO, come ogni altra strada
 * che chiede una pagina. Se non c'e' nemmeno cosi' si rende 0, e il fault
 * prosegue verso la sua diagnostica: il processo muore con «pagina assente»
 * su un indirizzo del suo heap. E' il prezzo dichiarato del dare la memoria
 * dopo — prima la stessa situazione era una mmap che rispondeva ENOMEM. */
int paging_pigra_tocca(Process *p, vaddr_t virt)
{
    vaddr_t  pagina = PAGINA_DI(virt);
    uint32_t pti;
    PTE      pte;
    paddr_t  fisico;
    PTE     *pt;
    PDE     *pd;

    if (p == NULL || p->page_directory == NULL) return 0;
    if (pagina < USER_SPACE_BASE || pagina >= USER_SPACE_END) return 0;

    pd  = p->page_directory;
    pti = NELLA_TAB(pagina);
    if (!TAB_C_E(pd, pagina) || TAB_GRANDE(pd, pagina)) return 0;
    pt  = TAB_DI(pd, pagina);
    pte = pt[pti];
    if (!PTE_E_PIGRA(pte)) return 0;

    fisico = pagina_utente();
    if (fisico == 0) {
        klog(LOG_ERROR, "PF: RAM esaurita dando la pagina 0x%08x a PID %u",
             pagina, p->pid);
        return 0;
    }
    paging_azzera_fisica(fisico);

    /* ! SI RIGUARDA LA PTE: swap_sfratta puo' aver ceduto la CPU (scrive sul
     * disco), e un altro filo dello stesso processo puo' aver toccato la
     * stessa pagina nel frattempo. Mapparla due volte perderebbe la prima. */
    if (!PTE_E_PIGRA(pt[pti])) {
        pmm_free_page(fisico);
        return (pt[pti] & PG_PRESENT) ? 1 : 0;
    }

    pt[pti] = PG_ADDR(fisico) | (pte & (PG_USER | PG_WRITABLE | PTE_NX)) | PG_PRESENT;
    __asm__ volatile ("invlpg (%0)" : : "r"(pagina) : "memory");
    return 1;
}

/* =============================================================================
 * pf_torna_da_swap — la pagina che era andata sul disco, e adesso serve
 *
 * ! E' LA META' CHE RENDE LO SFRATTO REVERSIBILE, e va guardata PRIMA di
 * decidere che un fault sia un errore. Una PTE non presente ma col marcatore
 * dello swap non e' un puntatore sbagliato: e' una pagina che esiste, ha un
 * contenuto, e sta su un disco.
 *
 * ! E LA DIFFERENZA CON UNA PTE A ZERO E' TUTTO. Zero vuol dire «questa pagina
 * non e' mai esistita», e allora il fault e' davvero un errore del programma.
 * Le due si distinguono per un bit — vedi PG_SWAP in swap.h — e senza quel bit
 * ogni puntatore sbagliato diventerebbe la lettura di uno slot a caso.
 * ========================================================================== */
static int pf_torna_da_swap_dentro(Process *p, vaddr_t addr)
{
    vaddr_t  pagina = ALIGN_DOWN(addr, PAGE_SIZE);
    uint32_t pti;
    PTE      pte;
    paddr_t  fisico;
    PTE     *pt;
    PDE     *pd;

    if (p == NULL || p->page_directory == NULL) return 0;
    if (pagina < USER_SPACE_BASE) return 0;

    pd  = p->page_directory;
    pti = NELLA_TAB(pagina);

    if (!TAB_C_E(pd, pagina)) return 0;
    pt  = TAB_DI(pd, pagina);
    pte = pt[pti];

    if (!SWAP_PTE_E_SWAP(pte)) return 0;

    /* ! LA PAGINA FISICA SI CHIEDE PRIMA DI LEGGERE, e se non c'e' si prova a
     * fare posto: siamo qui perche' la memoria e' stretta, ed e' esattamente il
     * momento in cui un'altra pagina puo' dover uscire per far entrare questa.
     * Sfrattare per rientrare non e' un giro a vuoto: la pagina che esce e'
     * quella che nessuno tocca, questa e' quella che serve adesso. */
    fisico = pagina_utente();
    if (fisico == 0) {
        klog(LOG_ERROR, "PF: RAM esaurita rileggendo 0x%08x per PID %u",
             pagina, p->pid);
        return 0;
    }

    /* ! UNDER THE DISK LOCK, AND THE PTE LOOKED AT AGAIN (24 October 2026).
     * swap_leggi uses the kernel's one bounce buffer, which an eviction fills
     * too; and while the allocation above evicted, or this read slept,
     * another thread of the same program may have faulted on the same page
     * and brought it back already - reading the slot a second time released
     * it twice («slot mollato due volte») and mapped a stale copy over the
     * live one. */
    ata_prendi();
    if (pt[pti] != pte) {
        PTE ora = pt[pti];

        ata_lascia();
        pmm_free_page(fisico);
        return (ora & PG_PRESENT) ? 1 : 0;
    }
    if (swap_leggi(SWAP_PTE_SLOT(pte), fisico) != 0 || pt[pti] != pte) {
        PTE ora = pt[pti];

        ata_lascia();
        pmm_free_page(fisico);
        return (ora & PG_PRESENT) ? 1 : 0;
    }

    /* ! I PERMESSI ERANO NELLA PTE, e si rimettono da li'. Ricostruirli a
     * indovinare — «e' utente, sara' scrivibile» — vorrebbe dire restituire
     * scrivibile una pagina che era di sola lettura. */
    pt[pti] = PG_ADDR(fisico) | SWAP_PTE_FLAGS(pte);
    __asm__ volatile ("invlpg (%0)" : : "r"(pagina) : "memory");

    /* ! LO SLOT SI MOLLA SOLO ADESSO, a pagina rimessa a posto: mollarlo prima
     * della lettura vorrebbe dire che uno sfratto in mezzo puo' prenderselo e
     * scriverci sopra cio' che stiamo per leggere. */
    swap_slot_molla(SWAP_PTE_SLOT(pte));
    ata_lascia();

    klog(LOG_DEBUG, "PF: PID %u, 0x%08x rientrata dallo slot %u",
         p->pid, pagina, SWAP_PTE_SLOT(pte));
    return 1;
}

/* ! INTERRUPTS ON FOR THE TRIP TO THE SWAP, SAID OUT LOUD (analisi voce 54).
 * The fault comes in with IF = 0, and it was ata_prendi that switched them on
 * behind everybody's back; now the locks put back what they found, so the
 * one place that needs them on (an eviction and a disk read that may sleep
 * on a ring 3 driver) asks for it here, as the read from the executable
 * does, and gives the caller its IF back afterwards. */
static int pf_torna_da_swap(Process *p, vaddr_t addr)
{
    uint32_t fl = read_eflags();
    int      r;

    interrupts_enable();
    r = pf_torna_da_swap_dentro(p, addr);
    if (!(fl & 0x200u)) interrupts_disable();
    return r;
}

/* =============================================================================
 * paging_porta_dentro - a user page made present without a fault (0.393,
 * voce 181: mlock populates what it locks, as Linux)
 *
 * The same ways the fault handler tries, in its order: a promised page, the
 * swap, the program's file, a mapped file. 1 present (or made so), 0 there is
 * nothing at va (mlock answers ENOMEM, as Linux for an unmapped range). Runs
 * in the process's own system call: the reads may sleep.
 * ============================================================================= */
int paging_porta_dentro(Process *p, vaddr_t va)
{
    vaddr_t pagina = PAGINA_DI(va);

    if (p == NULL || p->page_directory == NULL) return 0;
    if (pagina < USER_SPACE_BASE || pagina >= USER_SPACE_END) return 0;
    if (paging_get_physical(p->page_directory, pagina) != 0) return 1;
    if (paging_pigra_tocca(p, pagina)) return 1;
    if (pf_torna_da_swap(p, pagina)) return 1;
    if (pf_carica_da_file(p, pagina)) return 1;
    if (zona_carica(p, pagina) == 1) return 1;
    return paging_get_physical(p->page_directory, pagina) != 0;
}

/* every page the process has, made present (mlockall MCL_CURRENT): the
 * promised and swapped ones of the page tables, the program's segments not
 * read yet, the mapped files' zones. 0, or -ENOMEM when one cannot come. */
#if defined(__x86_64__)
#define TAB_PASSO  (512u * PAGE_SIZE)
#else
#define TAB_PASSO  (1024u * PAGE_SIZE)
#endif
int paging_porta_dentro_tutto(Process *p)
{
    Process *im = immagine_di(p), *capo = proc_spazio_capo(p);
    PDE     *pd;
    vaddr_t  va;
    uint32_t i;

    if (p == NULL || (pd = p->page_directory) == NULL) return 0;
    for (va = USER_SPACE_BASE; va < USER_SPACE_END && va >= USER_SPACE_BASE; ) {
        PTE pte;

        if (!TAB_C_E(pd, va) || TAB_GRANDE(pd, va)) { va = (va & ~(vaddr_t)(TAB_PASSO - 1)) + TAB_PASSO; continue; }
        pte = TAB_DI(pd, va)[NELLA_TAB(va)];
        if ((PTE_E_PIGRA(pte) || SWAP_PTE_E_SWAP(pte)) && !paging_porta_dentro(p, va)) return -ENOMEM;
        va += PAGE_SIZE;
    }
    for (i = 0; im != NULL && i < im->n_vma; i++)
        for (va = im->vma[i].vstart; va < im->vma[i].vend; va += PAGE_SIZE)
            if (!paging_porta_dentro(p, va)) return -ENOMEM;
    for (i = 0; capo != NULL && i < capo->n_zone; i++)
        for (va = capo->zone[i].vstart; va < capo->zone[i].vend; va += PAGE_SIZE)
            if (!paging_porta_dentro(p, va)) return -ENOMEM;
    return 0;
}

/* =============================================================================
 * COPY-ON-WRITE (5 November 2026, kernel 0.313, voce 33: fork)
 *
 * fork gives the child the SAME frames as the parent, read-only and marked
 * PG_COW in both (paging_copia_spazio, below); the first write from either
 * side faults here, and the writer gets its own copy. When the writer is the
 * last owner left (the other one has written already, or died) there is
 * nothing to copy: the page is simply made writable again.
 *
 * ! THE COPY GOES THROUGH A BUFFER AND THE WINDOW, NOT THROUGH THE ADDRESS
 * OF THE PROGRAM: paging_utente_pronta resolves a copy-on-write page of a
 * process that is not running (the signal frame), whose addresses are not the
 * ones of this CR3. Both copies with interrupts off, so nobody points the
 * window elsewhere in between (the buffer is one, like the window).
 *
 * ! THE PTE IS READ AGAIN AFTER pagina_utente, which may sleep (it makes room
 * on the swap): another thread of the same program may have written the
 * page meanwhile, and copying over its copy would lose what it wrote.
 * ============================================================================= */
static uint8_t g_cow_buf[PAGE_SIZE] ALIGNED(16);

static void cow_copia_fisica(paddr_t da, paddr_t a)
{
    uint32_t fl = read_eflags();
    uint8_t *w;
    uint32_t i;

    interrupts_disable();
    w = (uint8_t *)paging_finestra_apri(da);
    for (i = 0; i < PAGE_SIZE; i++) g_cow_buf[i] = w[i];
    paging_finestra_chiudi();
    w = (uint8_t *)paging_finestra_apri(a);
    for (i = 0; i < PAGE_SIZE; i++) w[i] = g_cow_buf[i];
    paging_finestra_chiudi();
    if (fl & 0x200u) interrupts_enable();
}

/* the same copy for the cache of the shared objects (loader/condivise.c) */
void paging_copia_fisica(paddr_t da, paddr_t a)
{
    cow_copia_fisica(da, a);
}

static void cow_tlb(PDE *pd, vaddr_t pagina)
{
    Process *io = proc_get_current();

    if (io != NULL && io->page_directory == pd)
        __asm__ volatile ("invlpg (%0)" : : "r"(pagina) : "memory");
    /* ! AND THE OTHER THREADS' PROCESSORS (0.321): one still reading the old
     * shared frame would not see what this thread writes in its copy */
    paging_tlb_altrove(pd);
}

/* 1 = the page is writable now, 0 = it is not a copy-on-write page,
 * -1 = no memory for the copy. */
static int cow_risolvi(PDE *pd, vaddr_t pagina)
{
    PTE      *pt, pte;
    uint32_t  pti;
    paddr_t   vecchio, nuovo;

    if (pd == NULL || pagina < USER_SPACE_BASE || pagina >= USER_SPACE_END) return 0;
    if (!TAB_C_E(pd, pagina) || TAB_GRANDE(pd, pagina)) return 0;
    pt  = TAB_DI(pd, pagina);
    pti = NELLA_TAB(pagina);
    pte = pt[pti];
    if (!PTE_E_COW(pte)) return 0;

    vecchio = PG_ADDR(pte);
    if (pmm_ref_count(vecchio) <= 1) {          /* the last owner: just write */
        pt[pti] = (pte & ~(PTE)PG_COW) | PG_WRITABLE;
        cow_tlb(pd, pagina);
        return 1;
    }

    nuovo = pagina_utente();
    if (nuovo == 0) return -1;
    if (pt[pti] != pte) {                       /* somebody got here first */
        pmm_free_page(nuovo);
        return PTE_E_COW(pt[pti]) ? cow_risolvi(pd, pagina) : 1;
    }
    cow_copia_fisica(vecchio, nuovo);
    /* the flags as they were (U, A, D, the high bits at 64), without COW,
     * with W, on the new frame: pte ^ PG_ADDR(pte) is just the flags */
    pt[pti] = ((pte ^ PG_ADDR(pte)) & ~(PTE)PG_COW) | PG_WRITABLE | PG_ADDR(nuovo);
    cow_tlb(pd, pagina);
    pmm_free_page(vecchio);                     /* one owner less */
    return 1;
}

/* =============================================================================
 * CR0.WP — the kernel respects read-only too (0.313)
 *
 * Until 0.313 CR0.WP was off: a write from ring 0 ignored read-only, and the
 * kernel wrote user memory (read() into a buffer, sys_pipe's two numbers, the
 * signal frame) without asking. With copy-on-write that write would land in
 * the frame the OTHER process still has, so WP is on (paging_wp_accendi, from
 * paging_init; the other processors copy CR0 from this one).
 *
 * ! A KERNEL WRITE INTO A READ-ONLY PAGE THAT IS NOT COPY-ON-WRITE WENT
 * THROUGH BEFORE, AND STILL DOES. A read() into a buffer the program made
 * PROT_READ, a page the kernel itself maps read-only and writes: none of
 * them was an error for 18 versions, and a ring-0 fault is a panic. So the
 * fault turns WP off on this processor and the instruction runs again, as it
 * always did; WP comes back at the next exit from the kernel (bkl_esci) or
 * process switch (sched_switch_to). The first few are logged, with where:
 * each one is a path that writes what it should not.
 * ============================================================================= */
#define CR0_WP (1u << 16)
/* one per processor slot (0.319: as many as smp_init found, see smp.h) */
static volatile uint8_t  g_wp_spento_1[1];
static volatile uint8_t *g_wp_spento = g_wp_spento_1;
static uint32_t          g_wp_posti  = 1;

int paging_posti(uint32_t posti)
{
    volatile uint8_t *n;
    uint32_t i;

    if (posti <= g_wp_posti) return 0;
    n = (volatile uint8_t *)kmalloc(posti);
    if (n == NULL) return -1;
    for (i = 0; i < posti; i++) n[i] = 0;
    n[0] = g_wp_spento[0];
    g_wp_spento = n;
    g_wp_posti  = posti;
    return 0;
}
static uint32_t         g_wp_detti = 0;

void paging_wp_accendi(void)
{
    write_cr0(read_cr0() | CR0_WP);
    klog(LOG_INFO, "PAGING: CR0.WP acceso (copia su scrittura)");
}

void paging_wp_rimetti(void)
{
    uint32_t c = cpu_n();

    if (g_wp_spento[c]) {
        g_wp_spento[c] = 0;
        write_cr0(read_cr0() | CR0_WP);
    }
}

/* =============================================================================
 * pf_copia_su_scrittura — a write into a present read-only page
 *
 * 1 = done, the instruction runs again; 0 = a real error (the program
 * wrote where it may not: SIGSEGV as before).
 * ============================================================================= */
static int pf_copia_su_scrittura(Process *p, vaddr_t addr, uintptr_t ip, int from_user)
{
    int r = (p != NULL) ? cow_risolvi(p->page_directory, PAGINA_DI(addr)) : 0;

    if (r == 1) return 1;
    if (r < 0) {
        klog(LOG_ERROR, "PF: PID %u '%s': RAM esaurita copiando la pagina 0x%08x "
             "(copia su scrittura)", p->pid, p->name, (uint32_t)PAGINA_DI(addr));
        if (!from_user) proc_esci_segnale(-12, 9);   /* SIGKILL, as Linux's OOM killer */  /* a panic would take everybody */
        return 0;
    }
    if (from_user) return 0;
    /* utente.c asks if the page may be written: the answer is no (179 B) */
    if (utente_ripara(ip)) return 0;
#if defined(__x86_64__)
    /* ! THE KERNEL'S OWN READ-ONLY PAGES ARE NOT FORGIVEN (0.402): its code
     * and constants, seen from anywhere. Turning WP off here would make the
     * whole W^X a painted door. It ends in the panic below. */
    if (addr < USER_SPACE_BASE || addr >= USER_SPACE_END) return 0;
#endif

    /* ring 0, not copy-on-write: as before WP (see above) */
    if (g_wp_detti < 8) {
        g_wp_detti++;
        klog(LOG_WARN, "PF: il kernel scrive una pagina di sola lettura a 0x%08x "
             "(EIP 0x%08x, PID %u): lasciato fare, come prima della 0.313",
             (uint32_t)addr, (uint32_t)ip, p ? p->pid : 0);
    }
    g_wp_spento[cpu_n()] = 1;
    write_cr0(read_cr0() & ~CR0_WP);
    return 1;
}

/* =============================================================================
 * paging_copia_spazio — the user half of `dal` into `al`, for fork
 *
 * `al` is a directory just made by paging_create_directory (kernel half
 * only). Every page of `dal` above USER_SPACE_BASE goes into `al`:
 *
 *   private, present   same frame, one owner more; if writable (or already
 *                      copy-on-write) read-only + PG_COW in BOTH. A page the
 *                      PMM cannot count (high RAM without its byte, no
 *                      memory for g_oltre) is copied at once instead.
 *   PG_CONDIVISA       same frame, one owner more, as it is: shm, MAP_SHARED
 *   not RAM            as it is, nobody counts it (framebuffer, MMIO)
 *   PG_FISSA           as it is (a device buffer: freed by nobody, see
 *                      paging_destroy_directory)
 *   promised/reserved  the same promise (PG_PIGRA, PG_RISERVA): each one
 *                      gets its own zero page at the first touch
 *   on the swap        brought back first (pass 1): a slot has one owner
 *
 * ! THE TABLES OF THE FRAMEBUFFER ARE THE KERNEL'S (32 bit: copied by
 * paging_create_directory above USER_SPACE_BASE): a table that `al` already
 * has and that is the same as `dal`'s is skipped.
 *
 * ! THE CALLER HOLDS THE LOCK OF THE SPACE (proc_spazio_prendi): no mmap,
 * munmap or sbrk of another thread runs meanwhile. Faults of other threads
 * can, between one table and the next: each table is done with interrupts
 * off, and what they change afterwards is copy-on-write already.
 *
 * Returns 0, or -ENOMEM (then `al` holds what was done: destroying it gives
 * back exactly those references; the pages of `dal` left PG_COW with one
 * owner become writable at their next write).
 * ============================================================================= */
#if defined(__x86_64__)
#define TAB_VOCI 512u
#else
#define TAB_VOCI 1024u
#endif

int paging_copia_spazio(Process *dal, PDE *al)
{
    PDE     *pd = dal->page_directory;
    vaddr_t  blocco;
    uint32_t i, giro, copiate = 0, condivise = 0;

    /* 1. the swap gives back what it holds (it sleeps on the disk: before
     *    the tables are touched). Two rounds: a fault of another thread may
     *    send something out meanwhile, and what is still out after that is
     *    brought back in pass 2, one page at a time. */
    for (giro = 0; giro < 2; giro++) {
        for (blocco = USER_SPACE_BASE; blocco < USER_SPACE_END && blocco >= USER_SPACE_BASE;
             blocco += TAB_VOCI * PAGE_SIZE) {
            PTE *pt;

            if (!TAB_C_E(pd, blocco) || TAB_GRANDE(pd, blocco)) continue;
            pt = TAB_DI(pd, blocco);
            for (i = 0; i < TAB_VOCI; i++)
                if (SWAP_PTE_E_SWAP(pt[i]) &&
                    !pf_torna_da_swap(dal, blocco + (vaddr_t)i * PAGE_SIZE)) return -ENOMEM;
        }
    }

    /* 2. the tables */
    for (blocco = USER_SPACE_BASE; blocco < USER_SPACE_END && blocco >= USER_SPACE_BASE;
         blocco += TAB_VOCI * PAGE_SIZE) {
        PTE     *pt;
        uint32_t fl;

        if (!TAB_C_E(pd, blocco)) continue;
        if (TAB_GRANDE(pd, blocco) && TAB_SPEZZA(pd, blocco) != 0) return -ENOMEM;
        if (TAB_C_E(al, blocco) && !TAB_GRANDE(al, blocco) &&
            TAB_DI(al, blocco) == TAB_DI(pd, blocco)) continue;     /* the kernel's */

        fl = read_eflags();
        interrupts_disable();
        pt = TAB_DI(pd, blocco);
        for (i = 0; i < TAB_VOCI; i++) {
            vaddr_t va  = blocco + (vaddr_t)i * PAGE_SIZE;
            PTE     pte = pt[i], figlio;
            paddr_t frame;

            if (pte == 0) continue;
            if (SWAP_PTE_E_SWAP(pte)) {
                /* sent out after pass 1: back now, with interrupts on */
                if (fl & 0x200u) interrupts_enable();
                if (!pf_torna_da_swap(dal, va)) return -ENOMEM;
                interrupts_disable();
                pt  = TAB_DI(pd, blocco);
                pte = pt[i];
                if (pte == 0) continue;
                if (SWAP_PTE_E_SWAP(pte)) { if (fl & 0x200u) interrupts_enable(); return -ENOMEM; }
            }
            figlio = pte;
            if (pte & PG_PRESENT) {
                frame = PG_ADDR(pte);
                if (PMM_OLTRE_RAM(frame) || (pte & PG_FISSA)) {
                    /* as it is */
                } else if (PTE_E_CONDIVISA(pte)) {
                    if (pmm_ref_inc(frame) != 0) { if (fl & 0x200u) interrupts_enable(); return -ENOMEM; }
                    condivise++;
                } else if (pmm_ref_inc(frame) == 0) {
                    if (pte & (PG_WRITABLE | PG_COW)) {
                        figlio = (pte & ~(PTE)PG_WRITABLE) | PG_COW;
                        pt[i]  = figlio;
                    }
                    condivise++;
                } else {
                    /* the PMM cannot count it: the child gets a copy now */
                    paddr_t nuovo = pmm_alloc_page_utente();

                    if (nuovo == 0) { if (fl & 0x200u) interrupts_enable(); return -ENOMEM; }
                    cow_copia_fisica(frame, nuovo);
                    figlio = ((pte ^ PG_ADDR(pte)) & ~(PTE)PG_COW) | PG_ADDR(nuovo) |
                             ((pte & PG_COW) ? PG_WRITABLE : 0);
                    copiate++;
                }
            }
            /* the table of the child: made by mapping, then the entry as
             * it must be (as paging_pigra does) */
            if (paging_map_page(al, va, 0, 0) != 0) {
                if ((figlio & PG_PRESENT) && figlio != pte && !(figlio & PG_COW))
                    pmm_free_page(PG_ADDR(figlio));         /* the copy just made */
                else if ((figlio & PG_PRESENT) && !PMM_OLTRE_RAM(PG_ADDR(figlio)) &&
                         !(figlio & PG_FISSA))
                    pmm_free_page(PG_ADDR(figlio));         /* the reference just taken */
                if (fl & 0x200u) interrupts_enable();
                return -ENOMEM;
            }
            paging_pte_scrivi(al, va, figlio);
        }
        if (fl & 0x200u) interrupts_enable();
    }

    /* the parent's own TLB still has the writable translations, and so do
     * the processors running its other threads (0.321): from here they
     * fault on their first write too */
    write_cr3(read_cr3());
    paging_tlb_altrove(dal->page_directory);
    klog(LOG_DEBUG, "PAGING: fork di PID %u: %u pagine in comune, %u copiate",
         dal->pid, condivise, copiate);
    return 0;
}

void page_fault_handler(InterruptFrame *frame)
{
    vaddr_t  fault_addr = read_cr2();
    uint32_t err        = frame->err_code;

    if (proc_get_current() != NULL) proc_get_current()->sc_ultima = 0x10000u;

    /* Decodifica error code:
     *   Bit 0: P — 0=not present, 1=protection violation
     *   Bit 1: W — 0=read, 1=write
     *   Bit 2: U — 0=supervisor, 1=user
     *   Bit 3: R — reserved bit violation
     *   Bit 4: I — instruction fetch */
    const char *reason    = (err & 0x1) ? "protezione" : "pagina assente";
    const char *access    = (err & 0x10) ? "esecuzione" : (err & 0x2) ? "scrittura" : "lettura";
    int         from_user = (err & 0x4) != 0;
    const char *ring      = from_user ? "user" : "kernel";
    int         oltre     = 0;

    /* CRESCITA DELLO STACK — va provata PRIMA di decidere che il fault sia
     * un errore, e per entrambi i livelli: un fault ring0 su un buffer
     * utente non ancora impegnato e' legittimo quanto uno ring3. Vedi
     * pf_cresci_stack, che ritorna 0 in ogni caso dubbio. */
    /* ! SMAP: the kernel touched a program's page without opening it. The page
     * is there and allowed, so everything below would say "already fine" and
     * the damn instruction would fault again for ever: straight to the end. */
    if (g_smap && !from_user && (err & 0x1) && fault_addr >= USER_SPACE_BASE &&
        fault_addr < USER_SPACE_END && !(FR_FLAGS(frame) & 0x40000u))
        kpanic("SMAP: il kernel tocca la memoria di un programma a 0x%08x fuori da utente.c "
               "(EIP=0x%08x)", (uint32_t)fault_addr, (uint32_t)FR_IP(frame));
    utente_apri();      /* the frame of a signal, the map of who dies; iret puts AC back */
    {
        Process *p = proc_get_current();

        /* another thread got here first, on another processor (0.321) */
        if (pf_gia_a_posto(p, fault_addr, err)) {
            return;
        }

        /* a write into a present page that is read-only: copy-on-write
         * after fork, or a kernel write as before CR0.WP (0.313) */
        if ((err & 0x3) == 0x3 &&
            pf_copia_su_scrittura(p, fault_addr, (uintptr_t)FR_IP(frame), from_user)) {
            return;
        }

        if (pf_cresci_stack(p, frame, fault_addr, err, from_user)) {
            return;   /* l'iret rieseguira' l'istruzione che ha faultato */
        }

        /* CARICAMENTO SU RICHIESTA — dopo lo stack e prima della
         * diagnostica, e anche qui per entrambi i livelli: un fault ring0
         * su un puntatore che il programma ha passato a una syscall (una
         * stringa in .rodata mai letta prima) e' legittimo quanto uno
         * ring3, ed e' cio' che permette a syscall_verify_str di
         * dereferenziare senza sapere niente di paginazione. */
        /* ! LO SWAP PRIMA DEL FILE, e l'ordine non e' indifferente: una
         * pagina di dati che e' stata sfrattata ha ANCHE una VMA che dice da
         * quale file veniva, ed e' la stessa da cui era stata caricata la
         * prima volta. Provando prima il file si rileggerebbe il contenuto
         * ORIGINALE, buttando via tutto cio' che il programma ci aveva
         * scritto sopra — un guasto silenzioso e perfetto. */
        /* ! LA PAGINA PROMESSA, prima di tutto il resto: e' il caso di gran
         * lunga piu' frequente (ogni prima scrittura in memoria nuova), e
         * vale per i due livelli — il kernel che riempie un buffer appena
         * allocato dal programma arriva qui con CPL=0. */
        if (!(err & 0x1) && paging_pigra_tocca(p, fault_addr)) {
            return;
        }

        if (!(err & 0x1) && pf_torna_da_swap(p, fault_addr)) {
            return;
        }

        if (!(err & 0x1) && pf_carica_da_file(p, fault_addr)) {
            return;
        }

        /* a page of a file mapped without writing, or of a .so (0.371) */
        if (!(err & 0x1)) {
            int z = zona_carica(p, fault_addr);

            if (z == 1) return;
            oltre = z == 2;             /* past the end of its file: SIGBUS (0.409) */
        }
    }

    /* the kernel touching a program's memory through utente.c: -EFAULT */
    if (!from_user && fault_addr >= USER_SPACE_BASE && fault_addr < USER_SPACE_END) {
        uintptr_t vai = utente_ripara((uintptr_t)FR_IP(frame));

        if (vai != 0) { FR_IP(frame) = vai; return; }
    }

    /* A handler for SIGSEGV runs instead of the obituary below. SEGV_ACCERR
     * (2) for a page of the process that is there but not allowed
     * (mprotect), SEGV_MAPERR (1) for one that is not there.
     * ! BELOW USER_SPACE_BASE THE CPU SAYS "PROTECTION", because the kernel
     * half is mapped (supervisor only) in every process: NULL lands there.
     * For the program nothing is there, and Linux says MAPERR for NULL, so
     * that is what code that tells the two apart expects.
     * See kernel/sched/segnali.c. */
    /* Una pagina PG_RISERVA (mmap PROT_NONE) e' del processo e non e'
     * permessa: SEGV_ACCERR come se fosse presente, che e' cio' che dice
     * Linux per PROT_NONE. */
    if (from_user && oltre && segnali_fault(frame, 7, 2 /* BUS_ADRERR */, fault_addr)) return;
    if (from_user && !oltre &&
        segnali_fault(frame, 11,
                      (((err & 0x1) || pte_riservata(fault_addr)) &&
                       fault_addr >= USER_SPACE_BASE &&
                       fault_addr < USER_SPACE_END) ? 2 : 1,
                      fault_addr)) {
        return;
    }

    if (from_user) {
        Process *p = proc_get_current();

        /* Distingue l'esaurimento dello stack da un fault qualunque: e' la
         * differenza fra "ricorsione infinita" e "puntatore sbagliato", e
         * senza questo dettaglio le due si presentano identiche. */
        if (p != NULL && p->user_stack_limit != 0 &&
            fault_addr <  p->user_stack_limit &&
            fault_addr >= p->user_stack_limit - USER_STACK_MAX) {
            /* La riserva si MISURA, non si scrive: un processo ne ha 8 MB
             * e un filo i 64 della sua piazzola, e dire il numero sbagliato
             * manda a cercare il guasto dalla parte sbagliata. */
            klog(LOG_ERROR, "PF: PID %u '%s' ha esaurito lo stack "
                 "(riserva di %u KB fino a 0x%08x, richiesto 0x%08x)",
                 p->pid, p->name,
                 (p->user_stack_top - p->user_stack_limit) / 1024,
                 p->user_stack_limit, fault_addr);
        }

        vga_setcolor(VGA_COLOR_WHITE, VGA_COLOR_RED);
        kprintf("\n[FAULT] PID %u '%s': page fault a 0x%08x (%s, %s, EIP=0x%08x) - processo terminato\n",
                p ? p->pid : 0, p ? p->name : "?", fault_addr, reason, access, (uint32_t)FR_IP(frame));
        vga_setcolor(VGA_COLOR_WHITE, VGA_COLOR_BLACK);

        klog(LOG_ERROR, "PF: PID %u '%s' terminato per fault a 0x%08x EIP=0x%08x (%s/%s)",
             p ? p->pid : 0, p ? p->name : "?", fault_addr, (uint32_t)FR_IP(frame), reason, access);
        /* Le voci della directory e della tabella per l'indirizzo: dicono se la
         * pagina non c'e' mai stata (0), se e' una riserva o una pagina pigra,
         * o se qualcuno l'ha tolta. Il 7 ottobre 2026 e' stata la riga che ha
         * fatto trovare la corsa in paging_map_page. */
        if (p != NULL && p->page_directory != NULL) {
#if defined(__x86_64__)
            uint64_t pde = paging64_voce_pd(p->page_directory, fault_addr);
            uint64_t pte = ((pde & PG_PRESENT) && !(pde & PG_HUGE))
                         ? TAB_DI(p->page_directory, fault_addr)[NELLA_TAB(fault_addr)]
                         : ~0ull;
            klog(LOG_ERROR, "PF:   pde 0x%08x%08x pte 0x%08x%08x rsp 0x%08x cr3 0x%08x",
                 (uint32_t)(pde >> 32), (uint32_t)pde, (uint32_t)(pte >> 32), (uint32_t)pte,
                 (uint32_t)FR_SP(frame), (uint32_t)read_cr3());
            /* Gli indirizzi INTERI (le righe sopra ne stampano 32 bit), il
             * codice d'errore, e i byte dell'istruzione che ha fallito, letti
             * dalla pagina fisica: dicono se il codice in memoria e' quello
             * del file. Servito il 10 ottobre 2026 per ip.drv. */
            {
                uint64_t rip = FR_IP(frame);
                paddr_t  fis = paging_get_physical(p->page_directory, (vaddr_t)rip);

                klog(LOG_ERROR, "PF:   cr2 0x%08x%08x rip 0x%08x%08x err 0x%x rax 0x%08x%08x",
                     (uint32_t)((uint64_t)fault_addr >> 32), (uint32_t)fault_addr,
                     (uint32_t)(rip >> 32), (uint32_t)rip, (uint32_t)err,
                     (uint32_t)(frame->rax >> 32), (uint32_t)frame->rax);
                if (fis != 0 && (rip & 0xFFF) <= 0xFF0) {
                    const uint8_t *b = (const uint8_t *)paging_finestra_apri(fis);
                    uint8_t c[8]; int k;

                    for (k = 0; k < 8; k++) c[k] = b[k];
                    paging_finestra_chiudi();
                    klog(LOG_ERROR, "PF:   codice a rip: %02x %02x %02x %02x %02x %02x %02x %02x (fisico 0x%08x)",
                         c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], (uint32_t)fis);
                } else {
                    klog(LOG_ERROR, "PF:   la pagina di rip non e' mappata");
                }
            }
#else
            PDE pde = p->page_directory[PD_INDEX(fault_addr)];
            uint32_t pte = ((pde & PG_PRESENT) && !(pde & PG_HUGE))
                         ? ((PTE *)PG_ADDR(pde))[PT_INDEX(fault_addr)] : 0xFFFFFFFFu;
            klog(LOG_ERROR, "PF:   pde 0x%08x pte 0x%08x esp 0x%08x cr3 0x%08x pd 0x%08x",
                 pde, pte, frame->user_esp, (uint32_t)read_cr3(), (uint32_t)p->page_directory);
#endif
        }

        /* =====================================================================
         * LA MAPPA DEL PROCESSO, subito sotto il fault
         *
         * ! SERVE A DIRE *DOVE* E' CADUTO, e senza costa una serata. Il
         * nome sta in PROCESS_NAME_LEN byte e i percorsi lunghi ci si
         * troncano dentro: '/cdrom/exos/libexec/gcc/i386-ex' puo' essere
         * cc1 come collect2, che stanno nella stessa directory. Restava
         * da dedurre l'identita' dagli indirizzi confrontandoli a mano con
         * `readelf -l` — cioe' da indovinare, con una prova per ipotesi.
         *
         * Heap e VMA il kernel li ha gia' in mano: stampandoli, un fault
         * si classifica leggendo, in una corsa sola. Sopra heap_end e
         * sotto heap_max e' lo heap che sbrk non ha mai mappato; dentro
         * una VMA e' il caricamento su richiesta che ha rinunciato; fuori
         * da tutto e' un puntatore sbagliato.
         * ===================================================================== */
        if (p != NULL) {
            uint32_t i;
            /* ! A THREAD'S VMAs ARE ITS LEADER'S (0.282): the thread's own
             * PCB has none, and a fault in a thread printed no map at all. */
            Process *mappa = proc_spazio_capo(p) ? proc_spazio_capo(p) : p;

            klog(LOG_ERROR, "PF:   heap 0x%08x..0x%08x (tetto 0x%08x), "
                 "stack 0x%08x..0x%08x",
                 p->heap_start, proc_spazio_capo(p)->heap_end, p->heap_max,
                 p->user_stack_limit, p->user_stack_top);

            for (i = 0; i < mappa->n_vma; i++) {
                klog(LOG_ERROR, "PF:   vma[%u] 0x%08x..0x%08x  file+0x%x, "
                     "byte del file fino a 0x%08x%s",
                     i, mappa->vma[i].vstart, mappa->vma[i].vend, mappa->vma[i].file_off,
                     mappa->vma[i].file_fine,
                     (fault_addr >= mappa->vma[i].vstart &&
                      fault_addr <  mappa->vma[i].vend) ? "   <-- QUI" : "");
            }
            zone_racconta(p, (uint32_t)fault_addr);  /* the .so live here (15/12/2026) */

            /* ! WHO CALLED (kernel 0.282, Apache's crash at -k stop): the
             * words on the user stack that point into the program's
             * segments. Most are return addresses; `addr2line -e <program>`
             * turns them into the chain of calls even for code built without
             * frame pointers. Only pages that are there are read: this is the
             * faulting process's CR3.
             *
             * ! 0.357: 16 of 512 words was ONE caller of Firefox (23/11/2026,
             * nsDocShellLoadState::Serialize): its frames are big and half of
             * the hits are .rodata in the same segment, and the single line
             * was cut by klog after 9. Now up to 48 hits in 64 KB of stack,
             * lines that fit the 120 of klog, the same value twice in a row once, the whole address
             * (a 64-bit library above 4 GB was printed cut to 32 bits). Only
             * values inside the program's own segments go out: code
             * addresses, never data of the stack. */
            {
                uintptr_t sp = (uintptr_t)FR_SP(frame), a, prima = 0;
                uint32_t  n = 0, k, j, nr = 0, nl = 0;
                char      riga[8 * 19 + 1];     /* klog keeps 120 (PROB_LEN) */

                riga[0] = 0;
                for (k = 0; k < 8192 && n < 48; k++) {
                    a = sp + k * sizeof(uintptr_t);
                    if ((a & (PAGE_SIZE - 1)) == 0 || k == 0) {
                        if (a >= USER_SPACE_END ||
                            paging_get_physical(p->page_directory, (vaddr_t)a) == 0) break;
                    }
                    {
                        uintptr_t v = *(volatile uintptr_t *)a;

                        if (v == prima) continue;
                        for (j = 0; j < mappa->n_vma; j++)
                            if (v >= mappa->vma[j].vstart && v < mappa->vma[j].vend) {
                                uint64_t x = (uint64_t)v;
                                int      cifre = (x >> 32) ? 16 : 8, d;
                                char    *q = riga + nr;

                                q[0] = ' '; q[1] = '0'; q[2] = 'x';
                                for (d = 0; d < cifre; d++)
                                    q[3 + d] = "0123456789abcdef"[(x >> (4 * (cifre - 1 - d))) & 15];
                                nr += 3 + (uint32_t)cifre;
                                riga[nr] = 0;
                                prima = v;
                                n++;
                                if (nr + 19 > 88) {
                                    klog(LOG_ERROR, "PF:   sulla pila %u:%s", ++nl, riga);
                                    nr = 0;
                                    riga[0] = 0;
                                }
                                break;
                            }
                    }
                }
                if (nr) klog(LOG_ERROR, "PF:   sulla pila %u:%s", ++nl, riga);
            }

            if (fault_addr >= p->heap_start && fault_addr < p->heap_max) {
                klog(LOG_ERROR, "PF:   l'indirizzo e' nello HEAP, %s heap_end: "
                     "%s", (fault_addr < proc_spazio_capo(p)->heap_end) ? "SOTTO" : "SOPRA",
                     (fault_addr < proc_spazio_capo(p)->heap_end)
                       ? "pagina persa sotto il confine (smappata da un sbrk "
                         "negativo?)"
                       : "il programma ha scritto oltre cio' che ha chiesto");
            }
        }

        /* proc_exit() non ritorna: fa il context switch verso il
         * prossimo processo pronto da qui stesso, esattamente come fa
         * sys_exit() per un'uscita volontaria. */
        proc_esci_segnale(-11, 11);    /* SIGSEGV */
        /* mai raggiunto */
    }

    /* ! A BAD POINTER FROM A PROGRAM IS THE PROGRAM'S FAULT (analisi voce
     * 5): write(1, (char *)0x50000000, 10) passed syscall_verify_ptr (the
     * range is right, the page is not there), the kernel touched it in ring
     * 0 and the whole box stopped. Only that process dies; a lock it held
     * is taken over by the next one who wants it (voce 6, step 1). */
    {
        Process *cur = proc_get_current();

        if (fault_addr >= USER_SPACE_BASE && fault_addr < USER_SPACE_END &&
            cur != NULL && !cur->nel_kernel) {
            klog(LOG_ERROR, "PF: PID %u '%s' passed a bad pointer 0x%08x to the kernel "
                 "(EIP 0x%08x, %s): killed", cur->pid, cur->name, (uint32_t)fault_addr,
                 (uint32_t)FR_IP(frame), reason);
            g_console_scrive = 0;   /* dead halfway through a character: nobody would switch again */
            proc_esci_segnale(-14, 11);     /* SIGSEGV */
            /* never reached */
        }
    }

    /* Fault in ring0: bug reale del kernel, qui ha senso fermare tutto
     * per non proseguire con stato potenzialmente corrotto. */
    vga_setcolor(VGA_COLOR_WHITE, VGA_COLOR_RED);
    kprintf("\n");
    kprintf("+==============================================+\n");
    kprintf("|            PAGE FAULT (KERNEL)               |\n");
    kprintf("+==============================================+\n");
    kprintf("|  Indirizzo : 0x%08x                    |\n", fault_addr);
    kprintf("|  Causa     : %-32s  |\n", reason);
    kprintf("|  Accesso   : %-32s  |\n", access);
    kprintf("|  Livello   : %-32s  |\n", ring);
    kprintf("|  EIP       : 0x%08x                    |\n", (uint32_t)FR_IP(frame));
    kprintf("|  Err code  : 0x%08x                    |\n", err);
    kprintf("+==============================================+\n");

    testo_dici((uintptr_t)FR_IP(frame));       /* somebody wrote over the code? */
    kpanic("Page Fault non gestito in ring0 a 0x%08x (EIP=0x%08x)",
           fault_addr, (uint32_t)FR_IP(frame));
}

/* La PTE di `virt` nel processo corrente e' un segnaposto PG_RISERVA? */
static int pte_riservata(vaddr_t virt)
{
    Process *p = proc_get_current();
    PDE     *pd;
    PTE     *pt;

    if (p == NULL || p->page_directory == NULL) return 0;
    pd = p->page_directory;
    if (!TAB_C_E(pd, virt) || TAB_GRANDE(pd, virt)) return 0;
    pt = TAB_DI(pd, virt);
    return PTE_E_RISERVA(pt[NELLA_TAB(virt)]);
}

/* =============================================================================
 * paging_riserva — mette a `virt` il segnaposto PG_RISERVA (vedi paging.h)
 *
 * La tabella si fa con paging_map_page, che sa crearla; la PTE che lascia
 * per un istante (fisico 0, senza PG_USER: ring 3 non la puo' toccare) si
 * sostituisce subito col segnaposto. Rende 0, o -1 se manca la tabella.
 * ============================================================================= */
#if !defined(__x86_64__)      /* a 64 bit: paging64.c */
int paging_riserva(PDE *pd, uint32_t virt)
{
    PTE *pt;

    virt &= 0xFFFFF000;
    if (paging_map_page(pd, virt, 0, 0) != 0) return -1;
    pt = (PTE *)PG_ADDR(pd[PD_INDEX(virt)]);
    pt[PT_INDEX(virt)] = PG_RISERVA;
    if (g_paging_enabled) {
        __asm__ volatile ("invlpg (%0)" :: "r"(virt) : "memory");
    }
    return 0;
}
#endif

/* =============================================================================
 * paging_proteggi — mprotect(): change what ring 3 may do with its own pages
 *
 * The i386 without PAE has two bits for this, and they are enough:
 *
 *   PROT_NONE              PG_USER off: the page stays PRESENT, with its frame,
 *                          but ring 3 cannot touch it (a #PF with P=1, U=1).
 *   PROT_READ / PROT_EXEC  PG_USER on, PG_WRITABLE off.
 *   PROT_WRITE             PG_USER and PG_WRITABLE on.
 *
 * ! PROT_NONE IS NOT "NOT PRESENT", and the difference matters. A non-present
 * PTE here already means three things (never mapped, on swap via PG_SWAP,
 * still in the executable via a VMA), and every walker of the tables reads it
 * that way. A present page without PG_USER is invisible to all of them: it is
 * freed on exit like any other, and paging_vittima never picks it for swap
 * (it skips !PG_USER), so it is never lost either.
 *
 * ! THE KERNEL STILL READS AND WRITES THESE PAGES. Until 0.313 because
 * CR0.WP was off and supervisor accesses ignored both bits; since 0.313 WP
 * is on (copy-on-write needs it), and a kernel write into a read-only page
 * that is not copy-on-write is let through as before by
 * pf_copia_su_scrittura. A read() into a PROT_READ buffer succeeds instead of
 * failing with EFAULT: POSIX allows either.
 *
 * ! EXEC IS READ. Without NX there is no way to refuse execution, so a JIT
 * that writes code and then asks for PROT_READ|PROT_EXEC gets exactly what it
 * needs, and one that forgets to ask still runs.
 *
 * ! A SHARED FRAME NEVER BECOMES WRITABLE AS IT IS. Library code is the same
 * frame in every process, and after fork so is almost everything
 * (pmm_ref_count > 1): making it writable here would let this process write
 * into everybody else's copy. Until 0.313 that was EACCES; now it becomes
 * PG_COW, and the first write copies it, as Linux does. PG_CONDIVISA pages
 * (shm, MAP_SHARED) are the exception: they are meant to be written by all.
 * Taking write AWAY from a shared page is fine: it is ours to lose.
 *
 * Pages that exist but are not in RAM (on swap, or still in the executable)
 * are brought in first, so the new bits have a PTE to land on. A page that
 * does not exist at all fails the whole call with ENOMEM, before anything is
 * changed: POSIX wants either the whole range or an error.
 * ============================================================================= */
int paging_proteggi(Process *p, uint32_t virt, uint32_t pagine, uint32_t prot)
{
    PDE     *pd;
    uint32_t i, nuovi;
    PTE      nx;
    vaddr_t  va;
    paddr_t  ram = (paddr_t)pmm_get_total_pages() * PAGE_SIZE;

    (void)ram;                  /* at 64 bit PMM_E_RAM_SOTTO asks the PMM */
    if (p == NULL || p->page_directory == NULL) return -EINVAL;
    pd = p->page_directory;

    /* 1. Every page must be resident. */
    for (i = 0; i < pagine; i++) {
        PTE *pt;
        uint32_t pti;

        va  = virt + i * PAGE_SIZE;
        pti = NELLA_TAB(va);

        if (TAB_C_E(pd, va) && TAB_GRANDE(pd, va)) {
            if (TAB_SPEZZA(pd, va) != 0) return -ENOMEM;
        }
        if (TAB_C_E(pd, va)) {
            pt = TAB_DI(pd, va);
            if (pt[pti] & PG_PRESENT) continue;
            if (SWAP_PTE_E_SWAP(pt[pti])) {
                if (!pf_torna_da_swap(p, va)) return -ENOMEM;
                continue;
            }
            /* ! UNA RISERVA O UNA PROMESSA RESTANO SENZA PAGINA (0.236). Prima
             * mprotect dava subito a ogni riserva la sua pagina azzerata: ma
             * e' cosi' che il JIT di SpiderMonkey «impegna» la memoria che ha
             * riservato, a blocchi grandi, e ne usa una parte. Cambiano i
             * permessi della promessa (passo 3); la pagina arriva al primo
             * accesso. */
            if (PTE_E_RISERVA(pt[pti]) || PTE_E_PIGRA(pt[pti])) continue;
        }
        if (!pf_carica_da_file(p, va) && !zona_carica(p, va)) return -ENOMEM;
    }

    nuovi = 0;
    if (prot & (PROT_READ | PROT_WRITE | PROT_EXEC)) nuovi |= PG_USER;
    if (prot & PROT_WRITE)                           nuovi |= PG_WRITABLE;
    nx = (prot & PROT_EXEC) ? 0 : NX_DI(PG_NOEXEC);

    interrupts_disable();

    /* 2. Check the whole range before changing any of it. */
    for (i = 0; i < pagine; i++) {
        PTE *pt;
        PTE      pte;
        paddr_t  frame;

        va = virt + i * PAGE_SIZE;
        /* past the end of a mapped file (0.409): no page to change, the zone
         * already has the new rights (zona_permessi) */
        if ((!TAB_C_E(pd, va) || TAB_DI(pd, va)[NELLA_TAB(va)] == 0) && zona_contiene(p, va)) continue;
        if (!TAB_C_E(pd, va)) { interrupts_enable(); return -ENOMEM; }
        pt  = TAB_DI(pd, va);
        pte = pt[NELLA_TAB(va)];
        if (PTE_E_RISERVA(pte) || PTE_E_PIGRA(pte)) continue;   /* senza pagina: niente da controllare */
        if (!(pte & PG_PRESENT)) { interrupts_enable(); return -ENOMEM; }
        /* frozen memory stays frozen: the descriptor was read-only (0.366) */
        if ((nuovi & PG_WRITABLE) && PTE_E_CONDIVISA(pte) && (pte & PG_CONDIVISA_RO)) {
            interrupts_enable();
            return -EACCES;
        }
        (void)frame;
    }

    /* 3. Apply. */
    for (i = 0; i < pagine; i++) {
        PTE *pt;

        va = virt + i * PAGE_SIZE;
        if ((!TAB_C_E(pd, va) || TAB_DI(pd, va)[NELLA_TAB(va)] == 0) && zona_contiene(p, va)) continue;
        pt = TAB_DI(pd, va);
        if (!(pt[NELLA_TAB(va)] & PG_PRESENT)) {
            /* Senza pagina: PROT_NONE e' una riserva, il resto una promessa
             * coi permessi nuovi. */
            pt[NELLA_TAB(va)] = (nuovi & PG_USER) ? (PG_PIGRA | nuovi | nx) : PG_RISERVA;
        } else {
            /* ! A FRAME SOMEBODY ELSE HAS TOO IS NOT MADE WRITABLE: IT BECOMES
             * COPY-ON-WRITE (0.313, fork). Until fork this was EACCES - a
             * shared page was a library page, and writing it would have
             * written every program that maps it. After fork most pages are
             * shared, and a JIT or a loader that makes one writable again
             * must get it: the first write copies (pf_copia_su_scrittura).
             * Only PG_CONDIVISA pages (shm, MAP_SHARED) become writable
             * as they are: being the same memory is their point. */
            PTE      pte   = pt[NELLA_TAB(va)];
            paddr_t  frame = PG_ADDR(pte);
            uint32_t n     = nuovi;

            if ((n & PG_WRITABLE) && !PTE_E_CONDIVISA(pte) && PMM_E_RAM_SOTTO(frame, ram) &&
                ((pte & PG_COW) || pmm_ref_count(frame) > 1))
                n = (n & ~(uint32_t)PG_WRITABLE) | PG_COW;
            /* bit 10 is PG_CONDIVISA_RO on a shared page: it stays */
            pt[NELLA_TAB(va)] = (pte & ~((PTE)(PG_USER | PG_WRITABLE |
                                 (PTE_E_CONDIVISA(pte) ? 0u : PG_COW)) | PTE_NX)) | n | nx;
        }
        if (proc_get_current() != NULL &&
            proc_get_current()->page_directory == pd)
            __asm__ volatile ("invlpg (%0)" : : "r"(va) : "memory");
    }
    /* ! AND ONCE FOR THE WHOLE RANGE ON THE OTHER PROCESSORS (0.321): up to
     * 0.320 "current" was enough, every thread of a program ran on this
     * CR3 one at a time; now another thread may be running elsewhere. No
     * frame was freed, so one round at the end is as good as one a page. */
    paging_tlb_altrove(pd);

    interrupts_enable();
    return 0;
}

/* =============================================================================
 * paging_utente_pronta — may the kernel write [va, va+len) of process p?
 *
 * For the signal frame, which the kernel writes on the user stack while the
 * process is not running it. Pages below ESP are often not committed yet:
 * they are brought in exactly as a fault from the stack would (growth, swap,
 * the executable). A page that is absent for good, or that the process has
 * made read-only or PROT_NONE, gives 0.
 *
 * ! THE ANSWER MUST COME BEFORE THE WRITE, not from a fault during it. The
 * kernel writes with supervisor rights, so a read-only page would be written
 * anyway (CR0.WP is off), and a page that is missing would be a ring-0 fault
 * — a panic. The most common reason to deliver SIGSEGV is a stack that has
 * run out, which is exactly the case where the write would land on nothing.
 * ============================================================================= */
int paging_utente_pronta(Process *p, vaddr_t va, uint32_t len)
{
    vaddr_t  pagina, fine;

    if (p == NULL || p->page_directory == NULL || len == 0) return 0;
    if (va < USER_SPACE_BASE || va + len < va || va + len > USER_SPACE_END)
        return 0;

    fine = va + len;
    for (pagina = PAGINA_DI(va); pagina < fine; pagina += PAGE_SIZE) {
        PDE *pd = p->page_directory;
        PTE *pt;
        PTE  pte = 0;

        if (TAB_C_E(pd, pagina) &&
            !TAB_GRANDE(pd, pagina)) {
            pt  = TAB_DI(pd, pagina);
            pte = pt[NELLA_TAB(pagina)];
        }

        if (!(pte & PG_PRESENT)) {
            int ok = SWAP_PTE_E_SWAP(pte) ? pf_torna_da_swap(p, pagina)
                   : PTE_E_PIGRA(pte)     ? paging_pigra_tocca(p, pagina)
                   : (pf_cresci_stack(p, NULL, pagina, 0, 0) ||
                      pf_carica_da_file(p, pagina));
            if (!ok) return 0;
            if (!TAB_C_E(pd, pagina)) return 0;
            pt  = TAB_DI(pd, pagina);
            pte = pt[NELLA_TAB(pagina)];
        }

        /* copy-on-write (fork, 0.313): the copy now, as a write would */
        if (PTE_E_COW(pte) && (pte & PG_USER)) {
            if (cow_risolvi(pd, pagina) != 1) return 0;
            pte = TAB_DI(pd, pagina)[NELLA_TAB(pagina)];
        }

        if ((pte & (PG_PRESENT | PG_USER | PG_WRITABLE)) !=
            (PG_PRESENT | PG_USER | PG_WRITABLE)) return 0;
    }
    return 1;
}
