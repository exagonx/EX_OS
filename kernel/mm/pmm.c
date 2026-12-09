/* =============================================================================
 * kernel/mm/pmm.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * ============================================================================= */

#include "kernel.h"
#include "pmm.h"
#include "kmalloc.h"  /* g_oltre: references past 256 owners */
#include "paging.h"   /* PAGING_FINESTRA_FISICA: la pagina da non allocare mai */
#include "cfg.h"      /* riservakernel */
#include "sched.h"    /* g_ticks: the warnings, once a second */

/* =============================================================================
 * Costanti
 * ============================================================================= */
#define PAGE_SIZE       4096            /* 4KB per pagina */
#define PAGES_PER_BYTE  8               /* 8 pagine per byte di bitmap */
#define BITMAP_BIT_SET  1
#define BITMAP_BIT_CLR  0

/* Indirizzo fisico massimo gestibile (4GB per x86 32-bit senza PAE) */
#define MAX_PHYS_ADDR   0xFFFFFFFFUL

/* =============================================================================
 * Stato interno PMM
 * ============================================================================= */
static uint8_t  *g_bitmap       = NULL; /* Puntatore alla bitmap */
static uint32_t  g_total_pages  = 0;    /* Numero totale pagine fisiche */
static uint32_t  g_free_pages   = 0;    /* Pagine libere correnti */
static uint32_t  g_used_pages   = 0;    /* Pagine usate correnti */
static uint32_t  g_bitmap_size  = 0;    /* Dimensione bitmap in byte */

/* Riferimenti IN PIU' DEL PRIMO, un byte per pagina: 0 = un solo
 * proprietario, cioe' il caso normale. Il perche' sta in pmm.h. Sta subito
 * dopo la bitmap e viene protetto insieme a lei. */
static uint8_t  *g_rif          = NULL;
static uint32_t  g_rif_size     = 0;
#define RIF_MAX  255u
static uint32_t  g_last_alloc   = 0;    /* Ultima pagina allocata (hint next-fit) */
static uint32_t  g_last_alloc_k = 0;    /* Hint separato per la fascia kernel:
                                         * condividerlo con quello generale
                                         * farebbe ripartire ogni ricerca
                                         * kernel da dove l'ha lasciata una
                                         * allocazione utente, cioe' quasi
                                         * sempre fuori fascia. */

/* Prima pagina FUORI dalla fascia kernel (definita piu' sotto, insieme
 * alle allocazioni di fascia: qui serve solo la firma). */
static uint32_t pmm_limite_kernel(void);

/* =============================================================================
 * Macro bitmap
 * ============================================================================= */
#define BITMAP_SET(page)    (g_bitmap[(page) / 8] |=  (uint8_t)(1 << ((page) % 8)))
#define BITMAP_CLR(page)    (g_bitmap[(page) / 8] &= (uint8_t)~(1 << ((page) % 8)))
#define BITMAP_TEST(page)   (g_bitmap[(page) / 8] &   (uint8_t)(1 << ((page) % 8)))

/* =============================================================================
 * REFERENCES PAST THE BYTE (5 November 2026, fork, voce 33)
 *
 * The byte per page counts up to RIF_MAX owners beyond the first; what goes
 * past it is kept here, page -> how many more, in a table that doubles when
 * half full (open addressing, linear probing, removal by shifting back so no
 * tombstones pile up). It holds only pages shared by more than 256 owners:
 * a prefork server with hundreds of children, a library page mapped by every
 * program. Empty slot = page 0, which is never counted.
 *
 * ! THE ORDER IS THE CONTRACT: a reference is added to the byte while there
 * is room, then here; it is taken from here first, then from the byte. So an
 * entry exists only while the byte is full, and pmm_ref_count is 1 + byte +
 * entry.
 *
 * ! kmalloc ONLY WHEN THE TABLE GROWS, in pmm_ref_inc: freeing never
 * allocates (pmm_free_page is called from everywhere, the death of a process
 * included). Everything here runs under the kernel lock, like the bitmap.
 * ============================================================================= */
typedef struct { paddr_t pagina; uint32_t in_piu; } RifOltre;
static RifOltre *g_oltre       = NULL;
static uint32_t  g_oltre_posti = 0;     /* a power of 2, 0 = none yet */
static uint32_t  g_oltre_usati = 0;

static uint32_t oltre_casa(paddr_t a)
{
    return (uint32_t)(((uint64_t)(a >> 12) * 2654435761u) & (g_oltre_posti - 1));
}

static RifOltre *oltre_trova(paddr_t a)
{
    uint32_t i;

    if (g_oltre_posti == 0) return NULL;
    for (i = oltre_casa(a); g_oltre[i].pagina != 0; i = (i + 1) & (g_oltre_posti - 1))
        if (g_oltre[i].pagina == a) return &g_oltre[i];
    return NULL;
}

static int oltre_cresci(void)
{
    uint32_t  posti = g_oltre_posti ? g_oltre_posti * 2 : 64, i;
    RifOltre *vecchia = g_oltre, *nuova;
    uint32_t  vecchi = g_oltre_posti;

    nuova = (RifOltre *)kmalloc(posti * sizeof(RifOltre));
    if (nuova == NULL) return -1;
    for (i = 0; i < posti; i++) { nuova[i].pagina = 0; nuova[i].in_piu = 0; }
    g_oltre = nuova;
    g_oltre_posti = posti;
    for (i = 0; i < vecchi; i++) {
        if (vecchia[i].pagina != 0) {
            uint32_t j = oltre_casa(vecchia[i].pagina);

            while (g_oltre[j].pagina != 0) j = (j + 1) & (posti - 1);
            g_oltre[j] = vecchia[i];
        }
    }
    if (vecchia) kfree(vecchia);
    return 0;
}

/* One more reference for `a`, past the byte. 0, or -1 without memory. */
static int oltre_aggiungi(paddr_t a)
{
    RifOltre *r = oltre_trova(a);
    uint32_t  i;

    if (r != NULL) {
        if (r->in_piu == 0xFFFFFFFFu) return -1;
        r->in_piu++;
        return 0;
    }
    if ((g_oltre_usati + 1) * 2 > g_oltre_posti && oltre_cresci() != 0) {
        klog(LOG_ERROR, "PMM: niente memoria per contare i proprietari della pagina 0x%x%08x",
             (uint32_t)((uint64_t)a >> 32), (uint32_t)a);
        return -1;
    }
    for (i = oltre_casa(a); g_oltre[i].pagina != 0; i = (i + 1) & (g_oltre_posti - 1)) {}
    g_oltre[i].pagina = a;
    g_oltre[i].in_piu = 1;
    g_oltre_usati++;
    return 0;
}

/* One reference less for `a` from the table: 1 if it had one, 0 if not. */
static int oltre_togli(paddr_t a)
{
    RifOltre *r = oltre_trova(a);
    uint32_t  i, j, m;

    if (r == NULL) return 0;
    if (--r->in_piu != 0) return 1;
    /* the entry goes: the ones after it that would no longer be found
     * move back into the hole */
    m = g_oltre_posti - 1;
    i = (uint32_t)(r - g_oltre);
    g_oltre[i].pagina = 0;
    g_oltre_usati--;
    for (j = (i + 1) & m; g_oltre[j].pagina != 0; j = (j + 1) & m) {
        uint32_t k = oltre_casa(g_oltre[j].pagina);

        /* k is where j's entry wants to be: it may stay unless the hole i
         * lies on its way from k to j */
        if ((i <= j) ? (k <= i || k > j) : (k <= i && k > j)) {
            g_oltre[i] = g_oltre[j];
            g_oltre[j].pagina = 0;
            g_oltre[j].in_piu = 0;
            i = j;
        }
    }
    return 1;
}

/* How many references past the byte (pmm_dump, the tests). */
uint32_t pmm_rif_oltre(void) { return g_oltre_usati; }

/* =============================================================================
 * Funzioni helper
 * ============================================================================= */

/* Indirizzo fisico → numero pagina */
static inline uint32_t addr_to_page(uint32_t addr)
{
    return addr / PAGE_SIZE;
}

/* Numero pagina → indirizzo fisico (inizio pagina) */
static inline uint32_t page_to_addr(uint32_t page)
{
    return page * PAGE_SIZE;
}

/* Marca un range di pagine come usate */
static void pmm_mark_used(uint32_t base_addr, uint32_t length)
{
    uint32_t page_start = addr_to_page(base_addr);
    uint32_t page_end   = addr_to_page(base_addr + length + PAGE_SIZE - 1);
    uint32_t i;

    if (page_end > g_total_pages) page_end = g_total_pages;

    for (i = page_start; i < page_end; i++) {
        if (!BITMAP_TEST(i)) {
            BITMAP_SET(i);
            g_used_pages++;
            if (g_free_pages > 0) g_free_pages--;
        }
    }
}

/* Marca un range di pagine come libere */
static void pmm_mark_free(uint32_t base_addr, uint32_t length)
{
    uint32_t page_start = addr_to_page(base_addr);
    uint32_t page_end   = addr_to_page(base_addr + length);
    uint32_t i;

    if (page_end > g_total_pages) page_end = g_total_pages;

    for (i = page_start; i < page_end; i++) {
        if (BITMAP_TEST(i)) {
            BITMAP_CLR(i);
            g_free_pages++;
            if (g_used_pages > 0) g_used_pages--;
        }
    }
}

/* =============================================================================
 * pmm_init — Inizializza il Physical Memory Manager
 *
 * Chiamata da kernel_main() con la mappa E820 di Stage 2.
 * Dopo questa chiamata pmm_alloc_page() e pmm_free_page() sono utilizzabili.
 * ============================================================================= */
#if defined(__x86_64__)
static void alta_init(BootInfo *info);
#endif

void pmm_init(BootInfo *info)
{
    E820Entry *map;
    uint32_t   i;
    uint32_t   max_addr   = 0;

    klog(LOG_INFO, "PMM: inizializzazione Physical Memory Manager...");

    /* =========================================================================
     * Passo 1: fin dove arriva la RAM VERA
     *
     * ! SOLO LE REGIONI USABILI, e il commento lo diceva gia' mentre il codice
     * faceva un'altra cosa: il ciclo prendeva il massimo su TUTTE le voci
     * della mappa E820, comprese quelle riservate. Su una macchina con 64 MB
     * il risultato non era 0x04000000 ma 0xFEE01000 — il registro dell'APIC
     * locale, che di RAM non ne ha nemmeno un byte.
     *
     * ! E NON ERA UN NUMERO SBAGLIATO DENTRO UN LOG. g_total_pages e' la
     * risposta del PMM alla domanda «questo indirizzo fisico e' RAM?», e su
     * quella risposta si regge chi libera lo spazio di un processo morto:
     * paging_destroy_directory salta le pagine che stanno OLTRE la RAM,
     * perche' sono finestre MMIO mappate da mmio_map/fb_map e non sono mai
     * state allocate da noi. Con il tetto a 0xFEE01000, il framebuffer di
     * VirtualBox — che sta a 0xE0000000, cioe' SOTTO — non veniva piu'
     * riconosciuto: alla morte del server grafico le sue 469 pagine di
     * memoria video entravano nell'elenco delle pagine libere.
     *
     * Da li' in poi l'allocatore le consegnava come RAM qualunque. Il primo
     * programma avviato dopo aver chiuso la scrivania si ritrovava lo stack o
     * una tabella delle pagine DENTRO la scheda video: sullo schermo
     * comparivano colori e disegni casuali, e il programma moriva di page
     * fault su una pagina che aveva appena ottenuto. Su QEMU il framebuffer
     * sta piu' in alto e la stessa mappa lo salvava per caso.
     *
     * ! COSTAVA ANCHE 1,1 MB DI RAM su una macchina da 64. La bitmap e
     * l'elenco dei riferimenti sono dimensionati su g_total_pages: un byte
     * per pagina per un milione di pagine inesistenti.
     * ========================================================================= */
    if (info->e820_count == 0 || info->e820_addr == 0) {
        /* Fallback: usa mem_upper da Stage 2 */
        max_addr = (info->mem_lower + info->mem_upper) * 1024;
        klog(LOG_WARN, "PMM: nessuna mappa E820, uso fallback: %u KB", 
             info->mem_lower + info->mem_upper);
    } else {
        map = (E820Entry *)DA_FISICO(info->e820_addr);
        for (i = 0; i < info->e820_count; i++) {
            /* Solo regioni usabili e con base < 4GB */
            if (map[i].type != E820_TYPE_USABLE) continue;
            if (map[i].base_high != 0) continue; /* > 4GB, ignora */
            uint32_t end = map[i].base_low + map[i].length_low;
            if (end > max_addr) max_addr = end;
        }
    }

    if (max_addr == 0) {
        kpanic("PMM: impossibile determinare la dimensione della RAM!");
    }

    /* Allinea max_addr a pagina */
    max_addr = ALIGN_UP(max_addr, PAGE_SIZE);

    g_total_pages = max_addr / PAGE_SIZE;
    g_bitmap_size = ALIGN_UP(g_total_pages / 8, PAGE_SIZE);

    klog(LOG_INFO, "PMM: RAM massima rilevata: 0x%08x (%u MB)",
         max_addr, max_addr / (1024 * 1024));
    klog(LOG_INFO, "PMM: pagine totali: %u (bitmap: %u byte)",
         g_total_pages, g_bitmap_size);

    /* -------------------------------------------------------------------------
     * Passo 2: Posiziona la bitmap subito dopo la fine del kernel
     * Il simbolo _kernel_end è definito nel linker script.
     * ------------------------------------------------------------------------- */
    extern uint32_t _kernel_end;
    g_bitmap = (uint8_t *)ALIGN_UP(IN_NUMERO(&_kernel_end), PAGE_SIZE);

    klog(LOG_INFO, "PMM: bitmap a 0x%08x (dimensione: %u byte)",
         (uint32_t)IN_NUMERO(g_bitmap), g_bitmap_size);

    /* I riferimenti stanno subito dopo la bitmap: un byte per pagina. Su una
     * macchina da 64 MB sono 16 KB, e li paga anche chi la condivisione non la
     * usa — ma il costo dell'alternativa (un conteggio consultato solo da chi
     * sa della condivisione) e' un sito di liberazione dimenticato, e quello
     * si paga con una pagina riusata sotto qualcuno. */
    g_rif      = g_bitmap + g_bitmap_size;
    g_rif_size = ALIGN_UP(g_total_pages, PAGE_SIZE);

    klog(LOG_INFO, "PMM: riferimenti a 0x%08x (%u byte, 1 per pagina)",
         (uint32_t)IN_NUMERO(g_rif), g_rif_size);

    /* ! IL SISTEMA DI BASE STA A 6 MB (@RDBOOT, RD_ESPANSO in rdlz4.h), e la
     * bitmap con i riferimenti cresce con la RAM: su 4 GB arriva sopra i 3,5
     * MB. Se un kernel piu' grosso ce la portasse sopra, il primo passo qui
     * sotto lo azzererebbe; meglio partire senza, e dirlo. */
    if (info != NULL && info->rb_firma == RB_FIRMA && info->rb_addr != 0 &&
        (uint32_t)IN_NUMERO(g_rif) + g_rif_size > info->rb_addr) {
        klog(LOG_ERROR, "PMM: la bitmap arriva a 0x%08x, sopra il sistema di base "
                        "a 0x%08x: parto senza", (uint32_t)IN_NUMERO(g_rif) + g_rif_size,
                        info->rb_addr);
        info->rb_addr = 0;
        info->rb_byte = 0;
    }

    /* -------------------------------------------------------------------------
     * Passo 3: Inizializza bitmap — TUTTO marcato come usato (sicuro di default)
     * ------------------------------------------------------------------------- */
    {
        uint8_t *p = g_bitmap;
        uint32_t sz = g_bitmap_size;
        while (sz--) *p++ = 0xFF;   /* 0xFF = tutte le pagine usate */
    }
    /* ! ZERO E' IL VALORE GIUSTO, non solo un azzeramento di cortesia: vuol
     * dire «un solo proprietario». */
    {
        uint8_t *p = g_rif;
        uint32_t sz = g_rif_size;
        while (sz--) *p++ = 0;
    }
    g_free_pages = 0;
    g_used_pages = g_total_pages;

    /* -------------------------------------------------------------------------
     * Passo 4: Marca come libere SOLO le regioni E820 usabili
     * ------------------------------------------------------------------------- */
    if (info->e820_count > 0 && info->e820_addr != 0) {
        map = (E820Entry *)DA_FISICO(info->e820_addr);
        for (i = 0; i < info->e820_count; i++) {
            if (map[i].type  != E820_TYPE_USABLE) continue;
            if (map[i].base_high != 0)            continue; /* > 4GB */
            if (map[i].length_low == 0)           continue;

            klog(LOG_DEBUG, "PMM: regione usabile: base=0x%08x len=0x%08x",
                 map[i].base_low, map[i].length_low);

            pmm_mark_free(map[i].base_low, map[i].length_low);
        }
    } else {
        /* Fallback: marca manualmente le regioni standard */
        /* RAM convenzionale: 0x1000 - 0x9FC00 (salta prima pagina e area BIOS) */
        pmm_mark_free(0x00001000, 0x9F000);
        /* RAM estesa: 0x100000 + info->mem_upper * 1024 */
        if (info->mem_upper > 0) {
            pmm_mark_free(0x00100000, (uint32_t)info->mem_upper * 1024);
        }
    }

    /* -------------------------------------------------------------------------
     * Passo 5: Re-marca come usate le regioni critiche
     * Anche se E820 le dichiarasse libere, noi le proteggiamo sempre.
     * ------------------------------------------------------------------------- */

    /* Prima pagina (0x0000-0x0FFF): IVT + BDA — non toccare */
    pmm_mark_used(0x00000000, PAGE_SIZE);

    /* BIOS area bassa (0x9FC00-0xFFFFF): EBDA, VGA, ROM */
    pmm_mark_used(0x0009FC00, 0x00060400);

    /* Kernel (da _kernel_start a fine bitmap) */
    {
        extern uint32_t _kernel_start;
        uint32_t kernel_start = (uint32_t)IN_NUMERO(&_kernel_start);
        /* ! FINO ALLA FINE DEI RIFERIMENTI, non della bitmap. Sono contigui e
         * vanno protetti insieme: lasciare fuori l'array dei riferimenti
         * vorrebbe dire che il PMM lo puo' consegnare a un processo, e i
         * conteggi comincerebbero a cambiare da soli. */
        uint32_t riservato_fine = (uint32_t)IN_NUMERO(g_rif) + g_rif_size;
        pmm_mark_used(kernel_start, riservato_fine - kernel_start);
        klog(LOG_INFO, "PMM: kernel+bitmap+riferimenti protetti: 0x%08x - 0x%08x",
             kernel_start, riservato_fine);
    }

    /* Stage 2 ancora in memoria (0x0500-0x7FFF) */
    pmm_mark_used(0x00000500, 0x00007B00);

    /* Root dir FAT12 (0x7E00-0x9A00) e FAT buffer (0xA000-0xB200)
     * + DISK_BUFFER (0xB000-0xB200) usati da Stage 2.
     * FIX BUG #2/#3: FAT ora a 0xA000, BootInfo a 0xC000.
     * Riserviamo tutto il range 0x7E00-0xC0FF per sicurezza. */
    pmm_mark_used(0x00007E00, 0x00004300);

    /* BootInfo (0xC000-0xC0FF) — FIX BUG #3: era 0xB000 */
    pmm_mark_used(0x0000C000, PAGE_SIZE);

    /* ! AND THE PAGE AFTER IT (0.328, voce 99): Stage 2's E820 map (0xD000),
     * the VBE modes (0xD400) and the card's strings (0xD600). Unprotected,
     * on a machine with 4 GB and more the kernel's own pages ran out above
     * 1 MB and wrapped down here before vga_modi_prendi copied them: on the
     * .247 `svga.drv -lista` said "0x0 0 bit" and the card had no name.
     * 128 MB in QEMU never got that far. 4 KB, kept for good. */
    pmm_mark_used(0x0000D000, PAGE_SIZE);

    /* ! IL VOLUME IN RAM, se Stage 2 ce n'e' messo uno. E820 lo dichiara
     * memoria libera — perche' lo e', fino a un istante fa — e senza questa
     * riga il PMM lo consegnerebbe al primo che chiede pagine: la radice del
     * sistema riscritta da un processo qualunque, un pezzo per volta. */
    if (info != NULL && info->rd_addr != 0 && info->rd_byte != 0) {
        pmm_mark_used(info->rd_addr, info->rd_byte);
        klog(LOG_INFO, "PMM: volume in RAM protetto: 0x%08x - 0x%08x",
             info->rd_addr, info->rd_addr + info->rd_byte);
    }
    if (info != NULL && info->rb_firma == RB_FIRMA && info->rb_addr != 0 &&
        info->rb_byte != 0) {
        pmm_mark_used(info->rb_addr, info->rb_byte);
        klog(LOG_INFO, "PMM: sistema di base protetto: 0x%08x - 0x%08x",
             info->rb_addr, info->rb_addr + info->rb_byte);
    }

    /* La pagina della finestra di rimappatura fisica non deve essere
     * allocata a nessuno: il kernel ne riscrive la PTE a piacere, quindi
     * il suo contenuto non e' affidabile. Vedi paging_finestra_apri(). */
    pmm_mark_used(PAGING_FINESTRA_FISICA, PAGE_SIZE);

    g_last_alloc   = addr_to_page(0x00100000); /* Hint: inizia dalla RAM estesa */
    g_last_alloc_k = addr_to_page(0x00100000);

#if defined(__x86_64__)
    alta_init(info);
#endif

    /* -------------------------------------------------------------------------
     * Passo 6: Statistiche finali
     * ------------------------------------------------------------------------- */
    klog(LOG_INFO, "PMM: inizializzazione completata");
    klog(LOG_INFO, "PMM: pagine libere  : %u (%u MB)",
         g_free_pages, (g_free_pages * PAGE_SIZE) / (1024*1024));
    klog(LOG_INFO, "PMM: pagine usate   : %u (%u KB)",
         g_used_pages, (g_used_pages * PAGE_SIZE) / 1024);
    klog(LOG_INFO, "PMM: pagine totali  : %u (%u MB)",
         g_total_pages, (g_total_pages * PAGE_SIZE) / (1024*1024));
}

/* =============================================================================
 * pmm_alloc_page — Alloca una singola pagina fisica (4KB)
 *
 * Algoritmo: next-fit con hint g_last_alloc per velocità.
 * Cerca la prima pagina libera a partire dall'ultima allocazione.
 *
 * ! SERVE LA FASCIA KERNEL PER ULTIMA, e non e' un dettaglio di
 * efficienza. La fascia (0 → USER_SPACE_BASE) e' l'unica memoria che il
 * kernel puo' rileggere mentre gira un processo, ma nessuno ne vieta l'uso
 * a una pagina utente: senza questa preferenza, il primo programma che
 * chiede memoria la consuma dal basso, si prende tutta la fascia e poi il
 * kernel non trova piu' una pagina per una page table. Successo apparente
 * del programma, fallimento del kernel poco dopo — con 437 MB liberi.
 * (Visto: 72 MB di heap su una macchina da 512 MB.)
 *
 * Su una macchina piccola, dove la RAM sta tutta dentro la fascia, il
 * ripiego e' immediato e il comportamento torna quello di prima: e' giusto
 * cosi', li' non c'e' niente da preservare.
 *
 * Ritorna: indirizzo fisico della pagina (allineato a 4KB)
 *          0 se non ci sono pagine libere (OUT OF MEMORY)
 * ============================================================================= */
/* The warnings of an allocator that may be asked a thousand times a second
 * when the RAM is gone: the first at once, then one line a second with how
 * many there were (985 identical lines in one Firefox test, 25/11). */
typedef struct { uint32_t tick, n, primo; } Avviso;
static Avviso g_avv_riserva, g_avv_fascia;

static void avviso_al_secondo(Avviso *a, const char *fmt, uint32_t v)
{
    a->n++;
    if (a->primo && g_ticks - a->tick < 100u) return;
    if (a->n > 1)
        klog(LOG_ERROR, "PMM: %u volte nell'ultimo secondo:", a->n);
    klog(LOG_ERROR, fmt, v);
    a->primo = 1;
    a->tick  = g_ticks;
    a->n     = 0;
}

/* Free pages inside the kernel band. A byte at a time: 2 KB of bitmap for
 * 64 MB, and only counted when the band is already the last resort. */
static uint32_t fascia_libere(void)
{
    uint32_t lim = pmm_limite_kernel(), i, n = 0;

    for (i = 0; i < lim && (i & 7u); i++) if (!BITMAP_TEST(i)) n++;
    for (; i + 8u <= lim; i += 8u) {
        uint8_t b = g_bitmap[i / 8u];
        if (b == 0xFFu) continue;
        b = (uint8_t)~b;
        while (b) { n++; b &= (uint8_t)(b - 1u); }
    }
    for (; i < lim; i++) if (!BITMAP_TEST(i)) n++;
    return n;
}

/* The band's pages programs may not take: riservakernel MB, or 1/8 of the
 * band (8 MB of 64; 4 of a 32 MB machine, where the band is all the RAM). */
static uint32_t fascia_riserva(uint32_t fascia)
{
    const char *s = cfg_get_option("riservakernel");
    uint32_t    mb = 0;

    if (s == NULL || *s < '0' || *s > '9') return fascia / 8u;
    while (*s >= '0' && *s <= '9') mb = mb * 10u + (uint32_t)(*s++ - '0');
    mb *= 256u;
    return mb > fascia / 2u ? fascia / 2u : mb;   /* never half the band away */
}

static paddr_t pmm_alloc_page_dentro(void)
{
    uint32_t i;
    uint32_t start;
    uint32_t fascia = pmm_limite_kernel();   /* prima pagina fuori fascia */

    if (g_free_pages == 0) {
        klog(LOG_ERROR, "PMM: OUT OF MEMORY! Nessuna pagina fisica libera.");
        return 0;
    }

    /* Cerca dal hint g_last_alloc in poi (next-fit), mai sotto la fascia */
    start = (g_last_alloc < fascia) ? fascia : g_last_alloc;

    for (i = start; i < g_total_pages; i++) {
        if (!BITMAP_TEST(i)) {
            BITMAP_SET(i);
            g_free_pages--;
            g_used_pages++;
            g_last_alloc = i + 1;
            return page_to_addr(i);
        }
    }

    /* Wrap-around, sempre sopra la fascia */
    for (i = fascia; i < start; i++) {
        if (!BITMAP_TEST(i)) {
            BITMAP_SET(i);
            g_free_pages--;
            g_used_pages++;
            g_last_alloc = i + 1;
            return page_to_addr(i);
        }
    }

    /* Ultima risorsa: la fascia kernel. Meglio consegnarla che rispondere
     * "memoria esaurita" mentre c'e' — su una macchina piccola e' l'unica
     * memoria che esista.
     *
     * ! BUT NOT TO THE LAST PAGE (25 November 2026, FIREFOX001 C3). The
     * band also feeds page tables, kernel stacks and the kernel heap, and
     * those come from pmm_alloc_page_kernel, which has nowhere else to
     * look. Firefox at 1536 MB took the band to the bone, map_page found
     * no page for a table, the fault went unresolved and the PARENT died
     * at 0x00000000 - the whole browser gone for a child that ate the RAM.
     * Now programs stop at the reserve: the one asking gets «RAM finita»
     * (and swap, if there is any), the kernel still has its tables. */
    if (fascia_libere() <= fascia_riserva(fascia)) {
        avviso_al_secondo(&g_avv_riserva, "PMM: RAM finita per i programmi, "
                          "resta la riserva del kernel (%u pagine, riservakernel "
                          "in kernel.cfg)", fascia_riserva(fascia));
        return 0;
    }
    for (i = 0; i < fascia; i++) {
        if (!BITMAP_TEST(i)) {
            BITMAP_SET(i);
            g_free_pages--;
            g_used_pages++;
            return page_to_addr(i);
        }
    }

    klog(LOG_ERROR, "PMM: OUT OF MEMORY (bitmap corrotta?)");
    return 0;
}

/* =============================================================================
 * LA FASCIA KERNEL — pmm_alloc_page_kernel / pmm_alloc_pages_kernel
 *
 * PERCHE' ESISTONO. La page directory di un processo copia dalla PD del
 * kernel solo le PDE che stanno SOTTO USER_SPACE_BASE
 * (paging_create_directory). Tutto cio' che il kernel raggiunge
 * dereferenziando un indirizzo FISICO — lo heap di kmalloc, gli stack
 * kernel dei processi, le page directory e le page table — deve quindi
 * vivere sotto quella soglia, altrimenti diventa invisibile non appena e'
 * caricato il CR3 di un processo.
 *
 * Il guasto, quando capita, non assomiglia alla causa: uno stack kernel
 * allocato sopra la soglia manda in page fault la CPU mentre commuta lo
 * stack all'ingresso di un interrupt — cioe' prima che qualunque
 * istruzione del kernel possa dire cosa e' successo.
 *
 * Le pagine dell'UTENTE (segmenti ELF, sbrk, mmap, stack ring3) non hanno
 * questo vincolo: il kernel le tocca attraverso la finestra di
 * rimappatura (vedi paging_finestra_apri), non al loro indirizzo fisico.
 * Per quelle si continua a usare pmm_alloc_page(), che pesca da tutta la
 * RAM — ed e' importante che sia cosi', se no la fascia kernel diventa il
 * tetto della memoria di sistema.
 * ============================================================================= */

/* Ultima pagina + 1 della fascia kernel. Se la RAM e' meno di
 * USER_SPACE_BASE, il limite e' la RAM. */
static uint32_t pmm_limite_kernel(void)
{
    uint32_t limite = addr_to_page(USER_SPACE_BASE);
    return (limite > g_total_pages) ? g_total_pages : limite;
}

static paddr_t pmm_alloc_page_kernel_dentro(void)
{
    uint32_t limite = pmm_limite_kernel();
    uint32_t i;

    for (i = g_last_alloc_k; i < limite; i++) {
        if (!BITMAP_TEST(i)) {
            BITMAP_SET(i);
            g_free_pages--;
            g_used_pages++;
            g_last_alloc_k = i + 1;
            return page_to_addr(i);
        }
    }

    /* Wrap-around dentro la sola fascia kernel */
    for (i = 0; i < g_last_alloc_k && i < limite; i++) {
        if (!BITMAP_TEST(i)) {
            BITMAP_SET(i);
            g_free_pages--;
            g_used_pages++;
            g_last_alloc_k = i + 1;
            return page_to_addr(i);
        }
    }

    /* Messaggio esplicito: "la RAM e' finita" e "la fascia kernel e'
     * finita" sono due guasti diversi, e confonderli manda a cercare
     * memoria che c'e'. */
    avviso_al_secondo(&g_avv_fascia, "PMM: fascia kernel esaurita: %u pagine "
                      "libere altrove, ma il kernel non potrebbe rileggerle",
                      g_free_pages);
    return 0;
}

static paddr_t pmm_alloc_pages_kernel_dentro(uint32_t count)
{
    uint32_t limite = pmm_limite_kernel();
    uint32_t i, j, consecutive;

    if (count == 0) return 0;
    if (count == 1) return pmm_alloc_page_kernel();
    if (limite < count) return 0;

    for (i = 0; i <= limite - count; i++) {
        if (BITMAP_TEST(i)) continue;

        consecutive = 1;
        for (j = i + 1; j < i + count && j < limite; j++) {
            if (BITMAP_TEST(j)) break;
            consecutive++;
        }

        if (consecutive == count) {
            for (j = i; j < i + count; j++) {
                BITMAP_SET(j);
                g_free_pages--;
                g_used_pages++;
            }
            return page_to_addr(i);
        }

        i = j;
    }

    klog(LOG_ERROR, "PMM: %u pagine contigue non disponibili nella fascia "
         "kernel (0x0-0x%08x)", count, USER_SPACE_BASE);
    return 0;
}

/* =============================================================================
 * pmm_alloc_pages — Alloca N pagine fisiche CONTIGUE
 *
 * Its only caller is dma_alloc: the rings and buffers of a card, which the
 * card reaches by physical address and the driver through its own mapping.
 *
 * ! ABOVE THE KERNEL BAND FIRST (kernel 0.287, voce 41). Until 0.286 the
 * search started at page 0: with dma_alloc capped at 256 KB nobody saw it,
 * but the 5 MB of the e1000 with 2040 descriptors landed at 0xa00000,
 * inside the band where the kernel stacks live (128 KB contiguous each),
 * and in the Apache stress test the next program could not start
 * ("32 pagine contigue non disponibili nella fascia kernel"). Now the band
 * is used only when no block fits above it (a machine with little RAM),
 * and the log says so.
 *
 * ! AND BELOW 4 GB: DmaZona hands the driver a 32-bit physical address, and
 * the cards are programmed with the high half at 0 (RDBAH of the e1000).
 *
 * Algoritmo: first-fit lineare (meno efficiente ma semplice e corretto)
 *
 * Ritorna: indirizzo fisico prima pagina del blocco, 0 se fallito
 * ============================================================================= */
#define PMM_PAGINE_4GB  0x100000u   /* first page at or above 4 GB */

/* First-fit for count free pages in [da, a). Returns the first page, or
 * a (none). */
static uint32_t pmm_cerca_contigue(uint32_t da, uint32_t a, uint32_t count)
{
    uint32_t i, j, consecutive;

    if (a < count || da > a - count) return a;
    for (i = da; i <= a - count; i++) {
        if (BITMAP_TEST(i)) continue; /* Pagina usata, skip */

        /* Controlla che le successive 'count-1' siano libere */
        consecutive = 1;
        for (j = i + 1; j < i + count && j < a; j++) {
            if (BITMAP_TEST(j)) break;
            consecutive++;
        }
        if (consecutive == count) return i;

        /* Salta avanti al primo set dopo il blocco fallito */
        i = j;
    }
    return a;
}

static paddr_t pmm_alloc_pages_dentro(uint32_t count)
{
    uint32_t i, j;
    uint32_t fascia = pmm_limite_kernel();
    uint32_t tetto  = g_total_pages;

    if (count == 0) return 0;
    if (count == 1) return pmm_alloc_page();

    if (g_free_pages < count) {
        klog(LOG_ERROR, "PMM: richiesta %u pagine contigue, disponibili solo %u",
             count, g_free_pages);
        return 0;
    }

    if (tetto > PMM_PAGINE_4GB) tetto = PMM_PAGINE_4GB;

    i = pmm_cerca_contigue(fascia, tetto, count);
    if (i == tetto) {
        i = pmm_cerca_contigue(0, fascia, count);
        if (i == fascia) {
            klog(LOG_ERROR, "PMM: impossibile trovare %u pagine contigue", count);
            return 0;
        }
        klog(LOG_WARN, "PMM: %u pagine contigue solo nella fascia kernel "
             "(0x%08x): restano meno pile per i processi", count,
             page_to_addr(i));
    }

    /* Trovato blocco contiguo: marca tutto come usato */
    for (j = i; j < i + count; j++) {
        BITMAP_SET(j);
        g_free_pages--;
        g_used_pages++;
    }
    klog(LOG_DEBUG, "PMM: allocate %u pagine contigue a 0x%08x",
         count, page_to_addr(i));
    return page_to_addr(i);
}

/* ! BELOW 16 MB FOR THE ISA DMA CONTROLLER (kernel 0.388): the 8237 has 24
 * address bits. Since 0.287 pmm_alloc_pages starts above the kernel band, so
 * a Sound Blaster got its buffer at 66 MB and refused to play on every
 * machine with the RAM for it ("sopra i 16 MB"). From the bottom: a 64-128
 * KB buffer in the kernel band costs a stack or so, and there is no other
 * place it may go. */
#define PMM_PAGINE_16MB 0x1000u

static paddr_t pmm_alloc_pages_isa_dentro(uint32_t count)
{
    uint32_t tetto = g_total_pages < PMM_PAGINE_16MB ? g_total_pages : PMM_PAGINE_16MB;
    uint32_t i, j;

    if (count == 0) return 0;
    i = pmm_cerca_contigue(0, tetto, count);
    if (i == tetto) {
        klog(LOG_ERROR, "PMM: %u pagine contigue sotto i 16 MB non disponibili", count);
        return 0;
    }
    for (j = i; j < i + count; j++) {
        BITMAP_SET(j);
        g_free_pages--;
        g_used_pages++;
    }
    return page_to_addr(i);
}

/* =============================================================================
 * pmm_free_page — Libera una singola pagina fisica
 *
 * addr: indirizzo fisico della pagina (DEVE essere allineato a 4KB)
 * ============================================================================= */
#if defined(__x86_64__)
/* =============================================================================
 * RAM ABOVE 4 GB (64 bit only, @EXOS64-SPAZIO step 2, 16 October 2026)
 *
 * The pool above is the RAM below 4 GB, and much of the kernel relies on
 * that: page tables and kernel stacks live in the fascia, DMA buffers must
 * be reachable by 32-bit devices (DmaZona.fisico is 32 bits), the loaders
 * keep frames in uint32_t, and g_total_pages answers «is this address RAM or
 * a device?». So the RAM above 4 GB is a SECOND pool, given out by one call
 * only - pmm_alloc_page_utente, for the anonymous pages of programs (heap,
 * stack, mmap, file pages loaded on demand), which the kernel touches only
 * through the window. Even a 4 GB machine has some RAM above 4 GB: the BIOS
 * moves there what the PCI hole covers.
 *
 * One bit per page (1 = in use), in pages taken from the fascia. The pages
 * are not chosen for swapping (paging_vittima looks below 4 GB): when the
 * high pool is empty programs fall back to the low one, which swaps.
 *
 * ! AND ONE BYTE PER PAGE OF REFERENCES (5 November 2026, fork): until fork
 * these pages were never shared (libraries and shm use the low pool) and
 * pmm_ref_inc refused them. fork shares every page of the parent with the
 * child, copy-on-write, and most of a program's pages are up here: copying
 * them all at once would make fork cost the whole size of the parent. Same
 * rule as below 4 GB: the byte says how many beyond the first, past 255 the
 * table g_oltre. 1 MB per 4 GB of high RAM; without it (the fascia full)
 * pmm_ref_inc refuses, and fork copies those pages instead.
 * At most ALTA_MAX_GB above 4 GB are used (a bitmap of 1 MB per 32 GB).
 * ============================================================================= */
#define GB4_          0x100000000ull
#define ALTA_MAX_GB   60u
static uint8_t  *g_alta;                /* the bitmap, in the fascia */
static uint8_t  *g_alta_rif;            /* references beyond the first, 1 per page */
static uint32_t  g_alta_pagine;         /* pages from 4 GB up the bitmap covers */
static uint32_t  g_alta_libere, g_alta_ram;
static uint32_t  g_alta_cursore;

static void alta_init(BootInfo *info)
{
    /* ! THE E820 MAP IS COPIED FIRST: the bitmap's pages may be the very
     * ones Stage 2 left the map in (it is RAM nobody protects), and filling
     * the bitmap with 0xFF would wipe it. */
    uint64_t   rb[16], re[16];
    uint32_t   nr = 0;
    E820Entry *map;
    uint64_t   fine = GB4_, b, e, a, p;
    uint32_t   i, byte, pagine_bitmap;
    paddr_t    f;

    if (info->e820_count == 0 || info->e820_addr == 0) return;
    map = (E820Entry *)DA_FISICO(info->e820_addr);
    for (i = 0; i < info->e820_count && nr < 16; i++) {
        if (map[i].type != E820_TYPE_USABLE) continue;
        b = ((uint64_t)map[i].base_high << 32) | map[i].base_low;
        e = b + (((uint64_t)map[i].length_high << 32) | map[i].length_low);
        if (e <= GB4_) continue;
        if (b < GB4_) b = GB4_;
        rb[nr] = b; re[nr] = e; nr++;
        if (e > fine) fine = e;
    }
    if (nr == 0) {
        klog(LOG_INFO, "PMM: nessuna RAM oltre i 4 GB");
        return;
    }
    if (fine > GB4_ + (uint64_t)ALTA_MAX_GB * 0x40000000ull) {
        klog(LOG_WARN, "PMM: RAM oltre i 4 GB fino a %u MB: ne uso %u GB",
             (uint32_t)(fine >> 20), ALTA_MAX_GB);
        fine = GB4_ + (uint64_t)ALTA_MAX_GB * 0x40000000ull;
    }
    g_alta_pagine = (uint32_t)((fine - GB4_) / PAGE_SIZE);
    byte          = (g_alta_pagine + 7) / 8;
    pagine_bitmap = (byte + PAGE_SIZE - 1) / PAGE_SIZE;
    f = pmm_alloc_pages_kernel(pagine_bitmap);
    if (f == 0) {
        klog(LOG_ERROR, "PMM: niente posto per la bitmap della RAM alta (%u pagine)",
             pagine_bitmap);
        g_alta_pagine = 0;
        return;
    }
    g_alta = (uint8_t *)DA_FISICO(f);
    for (a = 0; a < (uint64_t)pagine_bitmap * PAGE_SIZE; a++) g_alta[a] = 0xFF;

    for (i = 0; i < nr; i++) {
        b = (rb[i] + PAGE_SIZE - 1) & ~(uint64_t)(PAGE_SIZE - 1);
        e = re[i] > fine ? fine : re[i];
        for (p = b; p + PAGE_SIZE <= e; p += PAGE_SIZE) {
            uint32_t k = (uint32_t)((p - GB4_) / PAGE_SIZE);

            g_alta[k / 8] &= (uint8_t)~(1u << (k % 8));
            g_alta_libere++;
        }
    }
    g_alta_ram = g_alta_libere;
    klog(LOG_INFO, "PMM: RAM oltre i 4 GB: %u MB in %u pagine (bitmap %u KB)",
         g_alta_ram / 256, g_alta_ram, pagine_bitmap * 4);

    /* the references (see above): zero = one owner */
    {
        uint32_t pr = (g_alta_pagine + PAGE_SIZE - 1) / PAGE_SIZE;
        paddr_t  fr = pmm_alloc_pages_kernel(pr);

        if (fr == 0) {
            klog(LOG_WARN, "PMM: niente posto per i riferimenti della RAM alta (%u pagine): "
                 "fork le copiera'", pr);
        } else {
            g_alta_rif = (uint8_t *)DA_FISICO(fr);
            for (a = 0; a < (uint64_t)pr * PAGE_SIZE; a++) g_alta_rif[a] = 0;
        }
    }
}

static int alta_dentro(paddr_t a)
{
    return g_alta && a >= GB4_ && a < GB4_ + (uint64_t)g_alta_pagine * PAGE_SIZE;
}

static paddr_t pmm_alloc_page_utente_dentro(void)
{
    uint32_t n, k;

    if (g_alta_libere == 0) return pmm_alloc_page();
    for (n = 0; n < g_alta_pagine; n++) {
        k = g_alta_cursore++;
        if (g_alta_cursore >= g_alta_pagine) g_alta_cursore = 0;
        if ((g_alta[k / 8] & (1u << (k % 8))) == 0) {
            g_alta[k / 8] |= (uint8_t)(1u << (k % 8));
            g_alta_libere--;
            return (paddr_t)(GB4_ + (uint64_t)k * PAGE_SIZE);
        }
    }
    g_alta_libere = 0;                  /* the count was wrong: say it is empty */
    return pmm_alloc_page();
}

static void alta_libera(paddr_t a)
{
    uint32_t k = (uint32_t)((a - GB4_) / PAGE_SIZE);

    if ((g_alta[k / 8] & (1u << (k % 8))) == 0) {
        klog(LOG_ERROR, "PMM: doppia liberazione della pagina alta 0x%x%08x",
             (uint32_t)(a >> 32), (uint32_t)a);
        return;
    }
    g_alta[k / 8] &= (uint8_t)~(1u << (k % 8));
    g_alta_libere++;
}

static int alta_usata(paddr_t a)
{
    uint32_t k = (uint32_t)((a - GB4_) / PAGE_SIZE);

    return (g_alta[k / 8] & (1u << (k % 8))) != 0;
}

/* The reference byte of a high page in use, NULL if there is none. */
static uint8_t *rif_alto(paddr_t a)
{
    if (g_alta_rif == NULL || !alta_dentro(a) || (a & (PAGE_SIZE - 1)) || !alta_usata(a))
        return NULL;
    return &g_alta_rif[(a - GB4_) / PAGE_SIZE];
}

int pmm_e_ram(paddr_t a)
{
    if (PMM_BUCO_VGA(a)) return 0;
    if (a < GB4_) return a < (paddr_t)g_total_pages * PAGE_SIZE;
    return alta_dentro(a);
}

uint32_t pmm_alta_libere(void) { return g_alta_libere; }
/* where the RAM above 4 GB ends (0 if there is none): the direct map covers
 * up to here (paging64.c, 0.316) */
uint64_t pmm_alta_fine(void)
{
    return g_alta_pagine ? GB4_ + (uint64_t)g_alta_pagine * PAGE_SIZE : 0;
}
uint32_t pmm_alta_totali(void) { return g_alta_ram; }
#endif

static void pmm_free_page_dentro(paddr_t addr)
{
    uint32_t page;

#if defined(__x86_64__)
    if (addr >= GB4_) {
        if (alta_dentro(addr)) {
            uint8_t *b = rif_alto(addr);

            /* shared (fork): one owner less, as below 4 GB */
            if (b != NULL && *b > 0) {
                if (!oltre_togli(addr)) (*b)--;
                return;
            }
            alta_libera(addr);
        }
        else klog(LOG_ERROR, "PMM: liberata una pagina oltre la RAM: 0x%x%08x",
                  (uint32_t)(addr >> 32), (uint32_t)addr);
        return;
    }
#endif

    if (addr == 0) {
        klog(LOG_WARN, "PMM: tentativo di liberare pagina 0 (NULL)");
        return;
    }

    if (addr % PAGE_SIZE != 0) {
        klog(LOG_ERROR, "PMM: indirizzo non allineato a pagina: 0x%08x", addr);
        return;
    }

    page = addr_to_page(addr);

    if (page >= g_total_pages) {
        klog(LOG_ERROR, "PMM: pagina fuori range: %u (max %u)", page, g_total_pages);
        return;
    }

    if (!BITMAP_TEST(page)) {
        klog(LOG_WARN, "PMM: doppia liberazione pagina 0x%08x (gia' libera)", addr);
        return;
    }

    /* ! LA PAGINA CONDIVISA NON TORNA AL SISTEMA: PERDE UN PROPRIETARIO.
     *
     * Qui passa OGNI liberazione — munmap, la morte di un processo, un errore
     * a meta' di elf_load — e nessuna di quelle sa che la condivisione esiste.
     * E' il punto in cui si spende il conteggio, e per questo il conteggio sta
     * nel PMM: una sola riga da scrivere bene invece di dieci da ricordare. */
    if (g_rif != NULL && g_rif[page] > 0) {
        if (!oltre_togli(addr)) g_rif[page]--;   /* the table first: see g_oltre */
        return;
    }

    BITMAP_CLR(page);
    g_free_pages++;
    g_used_pages--;

    /* Aggiorna hint per next-fit */
    if (page < g_last_alloc) g_last_alloc = page;
}

/* =============================================================================
 * pmm_ref_inc / pmm_ref_count — vedi kernel/include/pmm.h
 * ============================================================================= */
static int pmm_ref_inc_dentro(paddr_t addr)
{
    uint32_t page;

#if defined(__x86_64__)
    if (addr >= GB4_) {
        uint8_t *b = rif_alto(addr);

        if (b == NULL) {
            if (g_alta_rif != NULL)
                klog(LOG_ERROR, "PMM: ref_inc su una pagina alta libera o fuori RAM: 0x%x%08x",
                     (uint32_t)(addr >> 32), (uint32_t)addr);
            return -1;
        }
        if (*b < RIF_MAX) { (*b)++; return 0; }
        return oltre_aggiungi(addr);
    }
#endif
    if (g_rif == NULL) return -1;
    if (addr % PAGE_SIZE != 0) {
        klog(LOG_ERROR, "PMM: ref_inc su indirizzo non allineato: 0x%08x", addr);
        return -1;
    }

    page = addr_to_page(addr);

    /* ! FUORI DALLA RAM NON SI CONTA NIENTE, e non e' un errore da nascondere:
     * una finestra MMIO mappata in un driver sta sopra la RAM, non e' mai
     * stata allocata da noi e non va mai liberata. Chi prova a condividerla
     * sta chiedendo la cosa sbagliata. */
    if (page >= g_total_pages) {
        klog(LOG_ERROR, "PMM: ref_inc su pagina fuori RAM: 0x%08x", addr);
        return -1;
    }

    if (!BITMAP_TEST(page)) {
        klog(LOG_ERROR, "PMM: ref_inc su pagina LIBERA 0x%08x - "
             "qualcuno la condivide senza possederla", addr);
        return -1;
    }

    /* ! UN CONTEGGIO NON SI SATURA MAI. Un conteggio che si ferma a 255 e poi
     * non sale piu' fa liberare la pagina al 255esimo che se ne va, mentre
     * gli altri ce l'hanno ancora mappata: si perde la memoria di quanti
     * sono, ed e' il guasto peggiore che questo file possa produrre. Fino
     * alla fork era un rifiuto; adesso oltre il byte c'e' g_oltre, e il
     * rifiuto resta solo se manca la memoria per contare. */
    if (g_rif[page] < RIF_MAX) {
        g_rif[page]++;
        return 0;
    }
    return oltre_aggiungi(addr);
}

static uint32_t pmm_ref_count_dentro(paddr_t addr)
{
    uint32_t page;

#if defined(__x86_64__)
    if (addr >= GB4_) {
        uint8_t  *b = rif_alto(addr);
        RifOltre *r;

        if (b == NULL) return alta_dentro(addr) && alta_usata(addr) ? 1u : 0u;
        r = (*b == RIF_MAX) ? oltre_trova(addr) : NULL;
        return 1u + (uint32_t)*b + (r ? r->in_piu : 0u);
    }
#endif
    if (g_rif == NULL) return 0;
    page = addr_to_page(addr);
    if (page >= g_total_pages)   return 0;
    if (!BITMAP_TEST(page))      return 0;

    {
        RifOltre *r = (g_rif[page] == RIF_MAX) ? oltre_trova(addr) : NULL;

        return 1u + (uint32_t)g_rif[page] + (r ? r->in_piu : 0u);
    }
}

/* =============================================================================
 * pmm_free_pages — Libera N pagine fisiche contigue
 * ============================================================================= */
static void pmm_free_pages_dentro(paddr_t addr, uint32_t count)
{
    uint32_t i;
    for (i = 0; i < count; i++) {
        pmm_free_page(addr + i * PAGE_SIZE);
    }
}

/* =============================================================================
 * pmm_get_free_pages — Ritorna il numero di pagine fisiche libere
 * ============================================================================= */
uint32_t pmm_get_free_pages(void)  { return g_free_pages; }
uint32_t pmm_get_used_pages(void)  { return g_used_pages; }
uint32_t pmm_get_total_pages(void) { return g_total_pages; }

/* =============================================================================
 * pmm_is_page_free — Controlla se una pagina è libera
 * ============================================================================= */
static int pmm_is_page_free_dentro(paddr_t addr)
{
    uint32_t page = addr_to_page(addr);
    if (page >= g_total_pages) return 0;
    return !BITMAP_TEST(page);
}

/* =============================================================================
 * pmm_region_stat — pagine totali e libere in un intervallo fisico
 * Vedi pmm.h per il razionale.
 * ============================================================================= */
void pmm_region_stat(uint32_t base, uint32_t len,
                     uint32_t *out_total, uint32_t *out_free)
{
    uint32_t first = addr_to_page(base);
    uint32_t last  = addr_to_page(base + len - 1);   /* inclusivo */
    uint32_t page;
    uint32_t tot = 0, libere = 0;

    /* Fascia vuota, oppure PMM non ancora inizializzato: zero pagine.
     * Tronca inoltre alla RAM realmente presente, cosi' una fascia oltre
     * la memoria installata risulta vuota invece che piena di pagine
     * inesistenti. */
    if (len == 0 || g_total_pages == 0) {
        if (out_total) *out_total = 0;
        if (out_free)  *out_free  = 0;
        return;
    }

    if (last >= g_total_pages) {
        last = g_total_pages - 1;
    }

    for (page = first; page <= last; page++) {
        tot++;
        if (!BITMAP_TEST(page)) libere++;
    }

    if (out_total) *out_total = tot;
    if (out_free)  *out_free  = libere;
}

/* =============================================================================
 * pmm_dump — Stampa statistiche e primi N blocchi liberi (debug)
 * ============================================================================= */
void pmm_dump(void)
{
    uint32_t i;
    uint32_t runs       = 0;
    uint32_t run_start  = 0;
    int      in_run     = 0;
    uint32_t shown      = 0;

    klog(LOG_DEBUG, "PMM dump:");
    klog(LOG_DEBUG, "  Totale : %u pagine (%u MB)",
         g_total_pages, (g_total_pages * PAGE_SIZE) / (1024*1024));
    klog(LOG_DEBUG, "  Libere : %u pagine (%u KB)",
         g_free_pages, (g_free_pages * PAGE_SIZE) / 1024);
    klog(LOG_DEBUG, "  Usate  : %u pagine (%u KB)",
         g_used_pages, (g_used_pages * PAGE_SIZE) / 1024);
    klog(LOG_DEBUG, "  Bitmap : 0x%08x (%u byte)", (uint32_t)IN_NUMERO(g_bitmap), g_bitmap_size);

    /* Stampa i primi 8 blocchi liberi contigui */
    klog(LOG_DEBUG, "  Blocchi liberi (primi 8):");
    for (i = 0; i <= g_total_pages && shown < 8; i++) {
        int free = (i < g_total_pages) && !BITMAP_TEST(i);
        if (free && !in_run) {
            run_start = i;
            in_run    = 1;
        } else if (!free && in_run) {
            klog(LOG_DEBUG, "    [%u] 0x%08x - 0x%08x (%u pagine)",
                 runs,
                 page_to_addr(run_start),
                 page_to_addr(i) - 1,
                 i - run_start);
            runs++;
            shown++;
            in_run = 0;
        }
    }
}


/* =============================================================================
 * The public doors: interrupts off around each (analisi_kernel voce 2)
 *
 * ! THE SAME PAGE TO TWO OWNERS: the timer could switch process between the
 * bitmap test and the bit set, and the next one took the same page - the
 * worst damage there is, and it leaves no trace. IF goes back as it was:
 * these run at boot, from the page fault and from each other (nesting is
 * harmless).
 * ============================================================================= */

paddr_t pmm_alloc_page(void)
{
    uint32_t fl = read_eflags();
    paddr_t r;

    interrupts_disable();
    r = pmm_alloc_page_dentro();
    if (fl & 0x200u) interrupts_enable();
    return r;
}

paddr_t pmm_alloc_page_kernel(void)
{
    uint32_t fl = read_eflags();
    paddr_t r;

    interrupts_disable();
    r = pmm_alloc_page_kernel_dentro();
    if (fl & 0x200u) interrupts_enable();
    return r;
}

paddr_t pmm_alloc_pages_kernel(uint32_t count)
{
    uint32_t fl = read_eflags();
    paddr_t r;

    interrupts_disable();
    r = pmm_alloc_pages_kernel_dentro(count);
    if (fl & 0x200u) interrupts_enable();
    return r;
}

paddr_t pmm_alloc_pages(uint32_t count)
{
    uint32_t fl = read_eflags();
    paddr_t r;

    interrupts_disable();
    r = pmm_alloc_pages_dentro(count);
    if (fl & 0x200u) interrupts_enable();
    return r;
}

paddr_t pmm_alloc_pages_isa(uint32_t count)
{
    uint32_t fl = read_eflags();
    paddr_t r;

    interrupts_disable();
    r = pmm_alloc_pages_isa_dentro(count);
    if (fl & 0x200u) interrupts_enable();
    return r;
}

#if defined(__x86_64__)
paddr_t pmm_alloc_page_utente(void)
{
    uint32_t fl = read_eflags();
    paddr_t r;

    interrupts_disable();
    r = pmm_alloc_page_utente_dentro();
    if (fl & 0x200u) interrupts_enable();
    return r;
}
#endif

void pmm_free_page(paddr_t addr)
{
    uint32_t fl = read_eflags();

    interrupts_disable();
    pmm_free_page_dentro(addr);
    if (fl & 0x200u) interrupts_enable();
}

int pmm_ref_inc(paddr_t addr)
{
    uint32_t fl = read_eflags();
    int r;

    interrupts_disable();
    r = pmm_ref_inc_dentro(addr);
    if (fl & 0x200u) interrupts_enable();
    return r;
}

uint32_t pmm_ref_count(paddr_t addr)
{
    uint32_t fl = read_eflags();
    uint32_t r;

    interrupts_disable();
    r = pmm_ref_count_dentro(addr);
    if (fl & 0x200u) interrupts_enable();
    return r;
}

void pmm_free_pages(paddr_t addr, uint32_t count)
{
    uint32_t fl = read_eflags();

    interrupts_disable();
    pmm_free_pages_dentro(addr, count);
    if (fl & 0x200u) interrupts_enable();
}

int pmm_is_page_free(paddr_t addr)
{
    uint32_t fl = read_eflags();
    int r;

    interrupts_disable();
    r = pmm_is_page_free_dentro(addr);
    if (fl & 0x200u) interrupts_enable();
    return r;
}
