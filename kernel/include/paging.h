/* =============================================================================
 * kernel/include/paging.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * ============================================================================= */

#ifndef PAGING_H
#define PAGING_H

#include "kernel.h"
#include "idt.h"

#if defined(__x86_64__)
/* @EXOS-64: a 64 bit le voci sono di otto byte e i livelli quattro. «PDE *»
 * resta il nome di uno spazio di indirizzi (la' e' la PML4): fuori da
 * paging.c / paging64.c e' una maniglia, nessuno ci guarda dentro. */
typedef uint64_t PDE;
typedef uint64_t PTE;
#else
typedef uint32_t PDE;
typedef uint32_t PTE;
#endif

/* Flag pagine */
#define PG_PRESENT      (1 << 0)
#define PG_WRITABLE     (1 << 1)
#define PG_USER         (1 << 2)
#define PG_WRITE_THRU   (1 << 3)
#define PG_CACHE_DIS    (1 << 4)
#define PG_ACCESSED     (1 << 5)
#define PG_DIRTY        (1 << 6)
#define PG_GLOBAL       (1 << 8)
/* =============================================================================
 * PG_RISERVA — una pagina RISERVATA ma senza memoria (kernel 0.230)
 *
 * Una PTE non presente con il bit 10 (uno dei tre che la CPU lascia al
 * sistema; il 9 e' PG_SWAP, vedi swap.h). La mette una mmap anonima PROT_NONE:
 * lo spazio e' del processo, ma nessuna pagina fisica c'e' ancora. Chi la
 * tocca muore come per ogni PROT_NONE; mprotect le da' una pagina azzerata
 * nel momento in cui la rende accessibile. Prima PROT_NONE allocava e azzerava
 * davvero ogni pagina: Gecko ne riserva 1 GB per cercare un buco e lo rende
 * subito, e su una macchina da 1,5 GB passava per lo swap.
 * ========================================================================== */
#define PG_RISERVA      (1u << 10)
#define PTE_E_RISERVA(pte)  (((pte) & (PG_PRESENT | (1u << 9) | PG_RISERVA)) == PG_RISERVA)

/* =============================================================================
 * PG_PIGRA — una pagina PROMESSA: arriva al primo accesso (kernel 0.236)
 *
 * Una PTE non presente con il bit 11, l'ultimo dei tre lasciati al sistema, e
 * dentro i permessi che la pagina avra' (PG_USER, PG_WRITABLE). La mettono
 * mmap anonima e sbrk: lo spazio e' del processo e ci puo' scrivere, ma la
 * pagina fisica — azzerata — si alloca solo quando qualcuno la tocca davvero
 * (pf_pagina_pigra, dal gestore dei page fault).
 *
 * ! PRIMA OGNI mmap ALLOCAVA E AZZERAVA TUTTO SUBITO. Misurato con Firefox il
 * 7 ottobre 2026: un solo processo, 65 MB di programma e 329 MB di heap. Un
 * allocatore moderno chiede la memoria a blocchi grandi e ne usa una parte;
 * il motore JavaScript riserva decine di megabyte «per dopo». Pagarli tutti
 * alla richiesta voleva dire memoria occupata da zeri che nessuno legge,
 * tempo speso ad azzerarli, e — quando una richiesta era piu' grande della
 * RAM libera — lo swap, o un programma che muore.
 *
 * La differenza con PG_RISERVA: quella e' PROT_NONE, chi la tocca muore;
 * questa e' memoria del processo a tutti gli effetti, solo non ancora data.
 * ========================================================================== */
#define PG_PIGRA        (1u << 11)
#define PTE_E_PIGRA(pte)    (((pte) & (PG_PRESENT | (1u << 9) | PG_RISERVA | PG_PIGRA)) == PG_PIGRA)

/* =============================================================================
 * PG_FISSA — a PRESENT page a device reads or writes (24 October 2026)
 *
 * Bit 9 of a present PTE (on a missing one it is PG_SWAP: the two never meet,
 * PG_SWAP counts only with Present at zero). dma_alloc, mmio_map and the
 * framebuffer map with it, and paging_vittima never picks such a page.
 *
 * ! A DMA BUFFER HAS ONE OWNER like any heap page, and the swap took it: the
 * card went on writing into a frame the PMM had already given to someone
 * else. The ownership count cannot tell the two apart; this bit can.
 * ========================================================================== */
/* ! AND A DEVICE DOES NOT STOP WHEN ITS DRIVER DIES. On 2 November the OHCI
 * controller of the laptop, after `system -unload`, went on writing its frame
 * number every millisecond into the page of its dead driver, by then inside
 * chkdsk: "wrong bitmaps" on a sound disk (voce 63). So the RAM of these pages
 * is not given back at the exit of the process: a little memory until the next
 * reboot is the price, and paging_destroy_directory says how much. */
#define PG_FISSA        (1u << 9)

/* =============================================================================
 * PG_COW, PG_CONDIVISA — what a PRESENT page means after fork (5 November
 * 2026, kernel 0.313, voce 33)
 *
 * Bits 10 and 11 of a present PTE: on a missing one they are PG_RISERVA and
 * PG_PIGRA, which count only with Present at zero (PTE_E_RISERVA,
 * PTE_E_PIGRA), so the two meanings never meet.
 *
 * PG_COW      the page is writable for the program but mapped READ-ONLY,
 *             because fork gave the same frame to parent and child. The first
 *             write faults, and page_fault_handler (pf_copia_su_scrittura)
 *             gives the writer its own copy - or, when it is the last owner
 *             left, simply makes the page writable again.
 * PG_CONDIVISA a page that must stay the SAME memory for everybody who maps
 *             it: shm zones, mmap(MAP_SHARED | MAP_ANONYMOUS). fork maps the
 *             frame in the child as it is, writable, and mprotect never turns
 *             it into copy-on-write.
 *
 * ! THE KERNEL WRITES USER MEMORY TOO (read() into a buffer, the signal
 * frame...), so CR0.WP is on from 0.313 (paging_wp_accendi): without it a
 * write from ring 0 ignores read-only and would go straight into the frame
 * the other process still uses. See pf_copia_su_scrittura for what happens
 * when the kernel writes a read-only page that is not copy-on-write.
 * ========================================================================== */
#define PG_COW          (1u << 10)
#define PG_CONDIVISA    (1u << 11)

/* =============================================================================
 * PG_NOEXEC - no code runs in this page (0.400, voce 193, at 64 bit)
 *
 * In the FLAGS of paging_map_page, paging_pigra, a VMA or a zone it is bit
 * 31; in the page entry it is the CPU's bit 63, PTE_NX, and only when the
 * CPU has it (g_nx, EFER.NXE): on the others bit 63 is reserved and every
 * touch of the page would blow up. A promise and a page out on the swap
 * carry PTE_NX too, or the page would come back executable.
 *
 * At 32 bit PTE_NX is 0 and PG_NOEXEC is thrown away: NX there wants PAE.
 * ========================================================================== */
#define PG_NOEXEC       (1u << 31)
#if defined(__x86_64__)
extern int g_nx;
void nx_accendi(void);          /* EFER.NXE, before any entry with PTE_NX */
/* a module's memory and its rights (0.402, paging64.c) */
void *codice_prendi(uint32_t byte);
void  codice_rendi(void *base, uint32_t byte);
void  codice_diritti(void *base, uint32_t byte, int scrive, int esegue);
void  paging_trampolino(int esegue);   /* page 0x8000 runs, or not */
#define PTE_NX          (1ull << 63)
#define NX_DI(flags)    ((g_nx && ((flags) & PG_NOEXEC)) ? PTE_NX : 0ull)
#else
#define PTE_NX          0u
#define NX_DI(flags)    0u
#endif
/* CR0.WP on (kernel_main, after sched_init), and back on where a kernel write
 * into a read-only page turned it off (bkl_esci, sched_switch_to): see
 * paging.c. paging_copia_spazio: fork's copy of the user half (0 or -ENOMEM). */
void paging_wp_accendi(void);
void paging_wp_rimetti(void);
struct Process;
int  paging_copia_spazio(struct Process *dal, PDE *al);
/* PG_CONDIVISA_RO: bit 10 of a PRESENT PG_CONDIVISA page (0.366, voce 115):
 * mapped from a READ-ONLY descriptor (Gecko's frozen shared memory, handed to
 * a content process). mprotect never makes it writable: EACCES. On a shared
 * page bit 10 is not PG_COW - shared pages are never copied on write - so
 * PTE_E_COW leaves them out, or a write would get a private copy instead of
 * the fault it deserves. */
#define PG_CONDIVISA_RO (1u << 10)
#define PTE_E_COW(pte)  (((pte) & (PG_PRESENT | PG_COW | PG_CONDIVISA)) == (PG_PRESENT | PG_COW))
#define PTE_E_CONDIVISA(pte) (((pte) & (PG_PRESENT | PG_CONDIVISA)) == (PG_PRESENT | PG_CONDIVISA))

/* =============================================================================
 * FINESTRA DI RIMAPPATURA FISICA
 *
 * Una pagina virtuale sola, dentro la fascia mappata in OGNI page
 * directory, che il kernel ripunta alla pagina fisica che deve leggere o
 * scrivere. Serve per toccare memoria di un ALTRO spazio di
 * indirizzamento — le pagine di un processo che si sta creando, o quelle
 * appena allocate a chi ha chiamato sbrk — senza dipendere dal fatto che
 * quell'indirizzo fisico sia mappato nel CR3 corrente. Vedi paging.c per
 * il perche' e per le due regole d'uso.
 *
 * paging_finestra_apri ritorna un puntatore all'indirizzo fisico chiesto
 * (offset dentro la pagina compreso) e DISABILITA gli interrupt fino
 * alla chiusura: la finestra e' una risorsa sola.
 * ============================================================================= */
#define PAGING_FINESTRA_VIRT    0x003FF000u  /* ultima pagina dei primi 4 MB */
#define PAGING_FINESTRA_FISICA  0x003FF000u  /* la sua identita', riservata */

/* =============================================================================
 * La pagina fissa dell'APIC locale (tappa 2 dell'SMP, 7 ottobre 2026)
 *
 * L'APIC locale sta in cima alla memoria fisica (0xFEE00000), fuori dalla
 * fascia che ogni processo eredita dal kernel: mappato per identita' lo
 * vedrebbe solo la directory del kernel, e una chiamata di sistema — che gira
 * con le pagine del processo — non potrebbe confermare un interrupt ne'
 * mandare un messaggio a un altro processore.
 *
 * Gli si da' una pagina virtuale dentro la tabella statica dei primi 4 MB,
 * la stessa della finestra e per la stessa ragione: quella tabella e'
 * condivisa da OGNI spazio di indirizzamento, quindi scriverne una voce vale
 * dappertutto.
 *
 * ! LA PAGINA SCELTA STA NEL BUCO DELLE ROM (0xC0000-0xEFFFF), e non a caso:
 * la sua omonima fisica non e' RAM, il PMM non la da' a nessuno, e il kernel
 * non legge niente a quell'indirizzo. Dopo paging_mappa_apic() la ROM di
 * un'eventuale scheda che stesse proprio li' non e' piu' raggiungibile dal
 * kernel per identita' — e non lo si e' mai fatto; i driver in ring 3 le ROM
 * le mappano nel proprio spazio, che e' un'altra cosa.
 * ========================================================================== */
#define PAGING_APIC_VIRT        0x000DF000u

/* Punta la pagina fissa all'APIC locale di indirizzo fisico `phys` e rende
 * l'indirizzo virtuale a cui leggerlo. Una volta, all'avvio. */
void    *paging_mappa_apic(paddr_t phys);
void    *paging_mappa_mmio_basso(vaddr_t virt, paddr_t phys, uint32_t pagine);

/* Porta in RAM le pagine dell'eseguibile che coprono un buffer utente,
 * prima di consegnarlo a un driver. Vedi paging.c. */
void     vm_precarica_utente(vaddr_t addr, uint32_t len);

void    *paging_finestra_apri(paddr_t phys);
void     paging_finestra_chiudi(void);
void     paging_azzera_fisica(paddr_t phys);
/* copies frame `da` into frame `a`, interrupts off (the COW's copy) */
void     paging_copia_fisica(paddr_t da, paddr_t a);

void     paging_init(void);

/* 1 se la fascia kernel e' descritta con pagine da 4 MB (CR4.PSE acceso).
 * Lo si puo' chiedere per dirlo in un log: non cambia come si mappa niente,
 * perche' paging_map_page spezza da sola il blocco che le si para davanti. */
int      paging_pse_attivo(void);

/* Mappa il framebuffer VESA con identita' nella PD del kernel E lo annota,
 * cosi' ogni PD di processo creata dopo se lo ritrova. Vedi paging.c. */
int      paging_mappa_framebuffer(paddr_t phys, uint32_t byte);

/* Where the kernel reads and writes the framebuffer. At 32 bit its physical
 * address (identity, as always); at 64 bit an alias above 4 GB shared by
 * every address space, so that the processes' 3-4 GB is theirs. */
#if defined(__x86_64__)
void    *paging_framebuffer_virt(paddr_t phys);
#else
#define  paging_framebuffer_virt(phys)  ((void *)(uintptr_t)(phys))
#endif

/* =============================================================================
 * THE KERNEL STACKS OUT OF THE FIRST 64 MB (kernel 0.315, voce 33 f)
 *
 * Until 0.314 a kernel stack was 32 contiguous pages in the kernel zone, at
 * its physical address: at most 512 processes and threads on any machine
 * (USER_SPACE_BASE / KERNEL_STACK_SIZE, fewer with the heap and the tables
 * there too) - 291 children of tools/prova-fork on the CQ60 with 2.8 GB.
 * Now, where the architecture has it, the stacks live in a WINDOW of the
 * kernel's address space that every process shares by pointer: its pages
 * come from all the RAM, one at a time, and the ceiling is the RAM.
 *
 *   paging_pile_init()     at the start of sched_init, before any process
 *   paging_pile_base()     the window, 0 = none (32 bit for now: the stacks
 *                          stay in the kernel zone, as before)
 *   paging_pile_posti()    how many stacks the window holds
 *   paging_pila_mappa()    a page of the window gets `phys`, for everybody
 *   paging_pila_smappa()   the page is taken away; returns its frame
 *
 * The slots (which stack where, a free page below each one as a guard) are
 * sched.c's business: see «pila_nuova».
 * ============================================================================= */
int      paging_pile_init(void);
vaddr_t  paging_pile_base(void);
uint32_t paging_pile_posti(void);
int      paging_pila_mappa(vaddr_t virt, paddr_t phys);
paddr_t  paging_pila_smappa(vaddr_t virt);

/* kernel/arch/x86/mtrr.c: dichiara combinabile in scrittura la memoria video.
 * 0 se da adesso lo e', -1 se ha rinunciato (e il log dice perche'). */
int mtrr_framebuffer_wc(uint32_t base, uint32_t byte);

/* kernel/arch/x86/mtrr.c: il PAT con la voce 1 a WC (PWT=1, PCD=0 = WC).
 * pat_imposta() va chiamata su OGNI processore (il PAT e' per processore):
 * dal BSP prima di mappare il framebuffer, da ogni AP quando entra.
 * pat_flag_wc() rende i bit da mettere nella PTE del framebuffer: PG_WRITE_THRU
 * se il PAT e' pronto, 0 altrimenti (e allora decide l'MTRR, come prima). */
void     pat_imposta(void);
uint32_t pat_flag_wc(void);
int      paging_map_page(PDE *pd, vaddr_t virt, paddr_t phys, uint32_t flags);
void     paging_unmap_page(PDE *pd, vaddr_t virt);
paddr_t  paging_get_physical(PDE *pd, vaddr_t virt);
int      paging_riserva(PDE *pd, vaddr_t virt);
/* Promette la pagina `virt` con quei permessi (PG_USER, PG_WRITABLE): vedi
 * PG_PIGRA. Rende 0, o -1 se manca la memoria per la tabella. */
int  paging_pigra(PDE *pd, vaddr_t virt, uint32_t flags);
PDE     *paging_create_directory(void);
void     paging_destroy_directory(PDE *pd);

/* =============================================================================
 * Le due meta' dello sfratto che riguardano le TABELLE, non il disco
 *
 * ! STANNO QUI E NON IN swap.c PERCHE' LE MACRO CHE SPEZZANO UN INDIRIZZO IN
 * INDICI SONO PRIVATE DI paging.c, ed e' giusto che lo siano: due copie degli
 * stessi turni di bit sono due modi di sbagliarli. swap.c decide cosa farne,
 * qui si guarda e si scrive.
 *
 * paging_vittima  cerca una pagina utente che si possa mandare via e rende 1,
 *                 riempiendo i tre argomenti; 0 se non ce n'e' nessuna.
 * paging_marca_swap  sostituisce la mappatura con il segnaposto dello slot,
 *                 conservando i permessi che la pagina aveva.
 * ========================================================================== */
int      paging_vittima(PDE **out_pd, vaddr_t *out_virt, paddr_t *out_frame);
void     paging_marca_swap(PDE *pd, vaddr_t virt, uint32_t slot);
/* The PTE of `virt` in `pd` as it is (0 if no table covers it), and writing
 * it back with the TLB told when `pd` is the one loaded: swap.c checks that
 * the page it took is still where it left it, and puts it back. */
uintptr_t paging_pte_leggi(PDE *pd, vaddr_t virt);
void     paging_pte_scrivi(PDE *pd, vaddr_t virt, uintptr_t valore);
/* madvise(MADV_DONTNEED) (0.388, D29): the pages of [virt, +pagine) give
 * their frames back. A private anonymous page becomes a promise again (zeros
 * at the next touch, as Linux), a page of the program's file or of a file
 * zone comes back from its file, one on the swap leaves its slot; shared
 * pages (shm, MAP_SHARED) stay. 0, or -EINVAL. */
int      paging_scarta(struct Process *p, vaddr_t virt, uint32_t pagine);
void     paging_switch(PDE *pd);
/* (kernel 0.385, voce 143: memory per process in Gestione risorse) the user
 * pages of a space: in RAM (`presenti`, shared ones included, as Linux's
 * RSS) and out on the swap (`su_disco`). Interrupts off while it walks, as
 * paging_vittima; a table address that is not RAM is skipped. */
void     paging_conta_utente(PDE *pd, uint32_t *presenti, uint32_t *su_disco);

/* (0.388, D29: /proc/PID/maps) the runs of user pages a space has - in RAM,
 * promised (PG_PIGRA) or on the swap - each [da, a) with one kind: bit 0
 * readable, 1 writable (copy-on-write too), 3 shared. Fills at most `posti`
 * and returns how many there are, so the caller can ask again with room.
 * Interrupts off while it walks, as paging_conta_utente. */
#define PAG_TRATTO_W 2u
#define PAG_TRATTO_S 8u
typedef struct { uint32_t da, a, tipo; } PagTratto;
uint32_t paging_tratti_utente(PDE *pd, PagTratto *v, uint32_t posti);

/* =============================================================================
 * THE OTHER PROCESSORS' TLB (0.321, voce 92 b)
 *
 * paging_tlb_altrove(pd): a translation of `pd` that was there has just
 * changed (taken away, made read-only, moved); the processor doing it has
 * done its invlpg, this tells every other processor running `pd`
 * (smp_tlb_spazio). The functions of this file and of paging64.c/pagine64.c
 * call it themselves: map over a present page, unmap, marca_swap, pte_scrivi,
 * copy-on-write, fork, mprotect.
 *
 * A BATCH, for the loops that free many pages of one space (munmap, sbrk
 * going down, a thread's stack): between paging_lotto_apri(pd) and
 * paging_lotto_chiudi(t) the rounds for `pd` become ONE, at the end, and the
 * frames given to paging_lotto_libera go back to the PMM only after it.
 *
 * ! UNMAP FIRST, THEN paging_lotto_libera. A full batch sends its round and
 * frees what it holds right then: a frame handed over while still mapped
 * would be free while another processor can still write it.
 * ! NOTHING THAT SLEEPS INSIDE A BATCH: the batch is one, of the holder of
 * the kernel's lock. paging_lotto_apri returns 0 when the batch is taken
 * (or with one processor): then every call does its work at once, as if
 * there were no batch, and paging_lotto_chiudi(0) does nothing.
 * ========================================================================== */
void     paging_tlb_altrove(PDE *pd);
int      paging_lotto_apri(PDE *pd);
void     paging_lotto_libera(paddr_t frame);
void     paging_lotto_chiudi(int t);

PDE     *paging_get_kernel_directory(void);
PDE     *paging_get_current_directory(void);
void     page_fault_handler(InterruptFrame *frame);

/* mprotect(): PROT_* on `pagine` pages from `virt` of process `p` (a
 * struct Process *). 0, -ENOMEM (a page that does not exist), -EACCES (write
 * on a frame shared with other processes). See paging.c. */
struct Process;
int      paging_proteggi(struct Process *p, uint32_t virt, uint32_t pagine,
                         uint32_t prot);
/* 1 if the kernel may write [va, va+len) for process p: present (brought in
 * if it has to be), user and writable. For the signal frame. See paging.c. */
int      paging_utente_pronta(struct Process *p, vaddr_t va, uint32_t len);
/* Da' subito la pagina promessa a `virt` del processo p, se e' una pigra
 * (PG_PIGRA): rende 1 se adesso c'e', 0 se non era una pigra o la memoria e'
 * finita. */
int      paging_pigra_tocca(struct Process *p, vaddr_t virt);
/* the page at virt made present as a fault would (0.393, mlock): 1, or 0
 * when nothing is there - see paging.c */
int      paging_porta_dentro(struct Process *p, vaddr_t virt);
int      paging_porta_dentro_tutto(struct Process *p);   /* 0 or -ENOMEM */

/* A page for a program, making room if need be (disk cache, file cache,
 * swap): the one the page fault uses. 0 = the RAM is gone. */
paddr_t paging_pagina_utente(void);

#endif /* PAGING_H */
