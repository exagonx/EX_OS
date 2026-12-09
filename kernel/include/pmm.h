/* =============================================================================
 * kernel/include/pmm.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * ============================================================================= */

#ifndef PMM_H
#define PMM_H

#include "kernel.h"

#define PAGE_SIZE   4096

void     pmm_init(BootInfo *info);
paddr_t  pmm_alloc_page(void);
paddr_t  pmm_alloc_pages(uint32_t count);
paddr_t  pmm_alloc_pages_isa(uint32_t count);   /* contiguous, below 16 MB (ISA DMA) */

/* Allocazione nella FASCIA KERNEL (sotto USER_SPACE_BASE): obbligatoria per
 * tutto cio' che il kernel raggiunge al proprio indirizzo FISICO — heap di
 * kmalloc, stack kernel, page directory e page table. Vedi il commento in
 * pmm.c. Per le pagine dell'utente si usa pmm_alloc_page(), che pesca da
 * tutta la RAM. */
paddr_t  pmm_alloc_page_kernel(void);
paddr_t  pmm_alloc_pages_kernel(uint32_t count);
void     pmm_free_page(paddr_t addr);
void     pmm_free_pages(paddr_t addr, uint32_t count);
/* =============================================================================
 * CONTEGGIO DEI RIFERIMENTI — una pagina fisica con piu' di un proprietario
 *
 * Fino ad agosto 2026 ogni pagina mappata nello spazio utente di un processo
 * era ESCLUSIVAMENTE sua, e paging_destroy_directory() poteva liberare tutto
 * cio' che trovava. Con la memoria condivisa non e' piu' vero: la stessa
 * pagina fisica sta nella tabella di due processi, e il primo che muore non
 * deve portarsela via.
 *
 * ! IL CONTEGGIO STA QUI E NON NEL GESTORE DELLE ZONE, ed e' la decisione che
 * conta. Nel PMM copre OGNI strada che libera una pagina — munmap, la morte
 * del processo, un errore a meta' di elf_load — senza che nessuna di quelle
 * sappia che esiste la condivisione. Un conteggio tenuto piu' in alto avrebbe
 * richiesto di correggere ogni sito di liberazione, e ne basta uno dimenticato
 * perche' il guasto sia una pagina riusata mentre qualcuno ci scrive dentro.
 *
 * ! IL VALORE MEMORIZZATO E' «QUANTI IN PIU' DEL PRIMO»: zero vuol dire un
 * solo proprietario, cioe' il caso normale. Cosi' allocare non deve toccare
 * niente e l'array nasce azzerato con il significato giusto.
 *
 * pmm_ref_inc  aggiunge un proprietario. Rende 0, o <0 se la pagina non e' RAM
 *              (una finestra MMIO non si conta: non e' nostra) o se manca la
 *              memoria del kernel per contare oltre i 256.
 *
 * ! NESSUN TETTO DI PROPRIETARI (5 November 2026, fork, voce 33). Up to 256
 * the count is one byte per page, as before; past that the extra references
 * go into a table that grows (pmm.c, «g_oltre»). Apache prefork has a parent
 * and up to 256 children sharing the pages of the parent: the old ceiling of
 * 256 refused the 256th fork. The pages above 4 GB (64 bit) have their own
 * byte per page now (g_alta_rif), so they can be shared by fork as well.
 * pmm_ref_count rende quanti sono, 1 per una pagina normale. Per la
 *              diagnostica e per le prove.
 *
 * Chi libera NON deve sapere niente: pmm_free_page() cala il conteggio e
 * restituisce la pagina solo quando arriva all'ultimo proprietario.
 * ============================================================================= */
int      pmm_ref_inc(paddr_t addr);
uint32_t pmm_ref_count(paddr_t addr);
uint32_t pmm_rif_oltre(void);     /* pages with more than 256 owners (g_oltre) */

uint32_t pmm_get_free_pages(void);
uint32_t pmm_get_used_pages(void);
uint32_t pmm_get_total_pages(void);

/* The anonymous pages of programs (pmm.c, «RAM above 4 GB»). At 64 bit they
 * come from the RAM above 4 GB while there is some, then from the rest; at
 * 32 bit this is pmm_alloc_page. PMM_OLTRE_RAM(a): «a is not RAM» (a device,
 * MMIO) - at 32 bit exactly the old test against the top of RAM. */
/* ! THE LEGACY HOLE 0xA0000-0xFFFFF IS NOT RAM (0.327): VGA memory and the
 * option ROMs, below the top of RAM. mmio_map gives it to a driver (the
 * video BIOS of an IGP); when the driver died, the teardown took those pages
 * for RAM, and being PG_FISSA, for DMA: "16 pagine DMA di un driver finito
 * restano fuori uso" at every nv40.drv. Without PG_FISSA it would have
 * freed 0xC0000 into the PMM. Fucked either way. */
#define  PMM_BUCO_VGA(a)        ((a) >= 0xA0000u && (a) < 0x100000u)

#if defined(__x86_64__)
paddr_t  pmm_alloc_page_utente(void);
int      pmm_e_ram(paddr_t a);
uint32_t pmm_alta_libere(void);
uint32_t pmm_alta_totali(void);
uint64_t pmm_alta_fine(void);
#define  PMM_OLTRE_RAM(a)       (!pmm_e_ram(a))
#define  PMM_E_RAM_SOTTO(a, r)  pmm_e_ram(a)
#else
#define  pmm_alloc_page_utente  pmm_alloc_page
#define  PMM_OLTRE_RAM(a)       ((a) >= pmm_get_total_pages() * PAGE_SIZE || PMM_BUCO_VGA(a))
#define  PMM_E_RAM_SOTTO(a, r)  ((a) < (r))
#endif
int      pmm_is_page_free(paddr_t addr);
void     pmm_dump(void);

/* =============================================================================
 * pmm_region_stat — quante pagine, di cui libere, in [base, base+len)
 *
 * Serve a SYS_MEMINFO per dare i totali per fascia (convenzionale, area
 * superiore, estesa) invece del solo totale globale. Conta interrogando la
 * bitmap pagina per pagina: la fascia piu' grande su una macchina da 192MB
 * sono ~48000 iterazioni, irrilevanti per un comando interattivo e senza
 * alcuno stato da mantenere aggiornato in tempo reale.
 *
 * Le pagine oltre la RAM realmente presente non vengono contate: una
 * fascia interamente fuori dalla memoria installata risulta di zero
 * pagine, che e' esattamente cio' che si vuole mostrare.
 *
 * out_total e out_free possono essere NULL.
 * ============================================================================= */
void     pmm_region_stat(uint32_t base, uint32_t len,
                         uint32_t *out_total, uint32_t *out_free);

#endif /* PMM_H */
