/* =============================================================================
 * kernel/arch/x86/smp.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Piu' processori — tappe 1 e 2 (7 ottobre 2026): trovarli, accenderli, e
 * dare a ciascuno il suo APIC locale con un timer e i messaggi dagli altri.
 * Che cosa fa e che cosa NON fa ogni tappa sta in smp.h.
 *
 * -----------------------------------------------------------------------------
 * DOVE STA SCRITTO QUANTI PROCESSORI CI SONO
 *
 * In due posti, di due epoche:
 *
 *   ACPI, tabella MADT    ogni macchina dal 2000 in poi. Si arriva dal «RSD
 *                         PTR » nel BIOS, poi RSDT, poi la tabella «APIC». E'
 *                         l'unica che elenca anche i processori logici
 *                         (HyperThreading) e i nuclei.
 *   tabella MP 1.4        le schede a due e quattro processori degli anni
 *                         Novanta: doppio Pentium, doppio Pentium Pro, doppio
 *                         Pentium II. Si arriva dal «_MP_».
 *
 * Si guarda prima l'ACPI perche' dove ci sono tutte e due e' quella tenuta
 * aggiornata, e la tabella MP di una macchina moderna, quando c'e', elenca un
 * processore per zoccolo e basta.
 *
 * ! LE TABELLE SI LEGGONO ATTRAVERSO fis_copia(), MAI CON UN PUNTATORE. Quelle
 * dell'ACPI stanno in cima alla RAM, fuori da cio' che il kernel ha mappato
 * per identita': dereferenziare l'indirizzo sarebbe un page fault in ring 0.
 *
 * -----------------------------------------------------------------------------
 * COME SI SVEGLIA UN PROCESSORE
 *
 * E' l'algoritmo dell'appendice B.4 della MP Specification, lo stesso che usano
 * tutti: un INIT attraverso l'APIC locale, poi — sugli APIC integrati, cioe'
 * dal Pentium in poi — due messaggi di avvio (SIPI) col numero di pagina da cui
 * cominciare. Per gli APIC esterni 82489DX, che il SIPI non lo conoscono, si
 * prepara anche la strada vecchia: il codice 0x0A nel byte di spegnimento del
 * CMOS e l'indirizzo nel vettore di riavvio a caldo (0x467), cosi' il BIOS del
 * processore appena inizializzato salta li'.
 *
 * Si sveglia UN processore alla volta: il trampolino ha una sola casella per
 * la pila, e un processore che non risponde non deve confondersi con quello
 * dopo.
 * ============================================================================= */

#include "kernel.h"
#include "acpi.h"
#include "smp.h"
#include "idt.h"
#include "paging.h"
#include "pmm.h"
#include "sched.h"      /* g_ticks */
#include "gdt.h"        /* gdt_installa_cpu: la tappa 3 */
#include "power.h"      /* guardia_controlla */
#include "isr.h"        /* the edge lines, for the lock's wait (0.324) */
#include "kmalloc.h"    /* the list and the per-processor tables, as long as needed (0.319) */
#include "tsc.h"        /* how long the lock was held (0.360) */
#include "tempofine.h"  /* the fine timer (0.409) */

/* ! UGUALE A SMP_TRAMP_BASE di smp_tramp.asm. E' la pagina 0x8000-0x8FFF, che
 * pmm_init tiene fuori dal giro perche' ci ha lavorato Stage 2: qui la si
 * prende in prestito e la si rimette com'era. */
#define TRAMP_BASE          0x8000u

#ifdef __x86_64__
#define MSR_EFER            0xC0000080u
#endif

#define APIC_ID             0x020
#define APIC_VERSIONE       0x030
#define APIC_PRIORITA       0x080   /* TPR: which vectors may come in */
#define APIC_FATTO          0x0B0   /* conferma di fine interrupt (EOI) */
#define APIC_SPURIO         0x0F0
#define APIC_LVT_TIMER      0x320
#define APIC_TIMER_INIZIO   0x380
#define APIC_TIMER_ADESSO   0x390
#define APIC_TIMER_DIVIDE   0x3E0
#define APIC_ERRORI         0x280
#define APIC_ICR_BASSO      0x300
#define APIC_ICR_ALTO       0x310

#define APIC_SPURIO_ACCESO  0x100u
#define VETTORE_SPURIO      0xFFu
#define VETTORE_BATTITO     0xF0u   /* il timer dell'APIC, sui processori in piu' */
#define VETTORE_MESSAGGIO   0xF1u   /* un messaggio da un altro processore */
#define VETTORE_TLB         0xF2u   /* drop your TLB (0.321): smp_tlb_spazio */

#define VETTORE_FINE        0xF3u   /* the fine timer of the boot processor (0.409) */

#define APIC_LVT_LINT0      0x350
#define APIC_LVT_LINT1      0x360
#define LVT_EXTINT          0x700u
#define LVT_NMI             0x400u
#define LVT_MASCHERATO      0x00010000u
#define LVT_PERIODICO       0x00020000u
#define TIMER_DIVIDE_16     0x3u

#define ICR_INIT            0x00000500u
#define ICR_AVVIO           0x00000600u
#define ICR_LIVELLO         0x00008000u
#define ICR_ALZATO          0x00004000u
#define ICR_IN_VOLO         0x00001000u

#define MSR_APIC_BASE       0x1Bu
#define APIC_BASE_ACCESO    (1u << 11)
#define APIC_BASE_X2        (1u << 10)

#define APIC_PREDEFINITO    0xFEE00000u

extern uint8_t  smp_tramp_inizio[], smp_tramp_fine[];
extern uint8_t  smp_tramp_gdt[], smp_tramp_idt[];
extern uint32_t smp_tramp_cr0, smp_tramp_cr3, smp_tramp_cr4;
extern uint32_t smp_tramp_esp, smp_tramp_entra;
#ifdef __x86_64__
extern uint32_t smp_tramp_efer;
#else
extern void     smp_spurio(void);
extern void     smp_isr_battito(void);
extern void     smp_isr_messaggio(void);
extern void     smp_irq_tlb(void);
extern void     smp_irq_fine(void);
#endif

/* The list starts with one entry, the processor we boot on, in static
 * memory: there is always one, and smp_info() is read before smp_init. */
static SmpCpu            g_cpu_avvio[1];
static SmpInfo           g_smp = { .cpu = g_cpu_avvio };
static uint32_t          g_cpu_spazio = 1;  /* entries g_smp.cpu has room for */
static uint32_t          g_posti = 1;       /* per-processor slots (smp_posti) */
static volatile uintptr_t g_apic;           /* indirizzo dell'APIC locale mappato */
static volatile uint32_t g_ap_risposto;     /* lo alza il processore svegliato */
static SmpCpu           *g_ap_voce;         /* la voce di quello in corso d'avvio */
static uint8_t           g_voce_di[256];    /* numero dell'APIC -> indice in g_smp.cpu */
static uint32_t          g_mp_avvio = 0xFFFFFFFFu;  /* APIC del processore d'avvio secondo la tabella MP */

const SmpInfo *smp_info(void) { g_smp.tick = g_ticks; return &g_smp; }
uint32_t smp_posti(void) { return g_posti; }
static uint32_t g_lavorano;     /* below, with the lock */
uint32_t smp_al_lavoro(void) { return g_smp_lavora ? 1u + g_lavorano : 1u; }

/* -----------------------------------------------------------------------------
 * Leggere la memoria fisica
 * ----------------------------------------------------------------------------- */

/* Copia `n` byte dall'indirizzo FISICO `fis`. Sotto il megabyte (BIOS, EBDA)
 * la memoria e' mappata per identita' e si legge; sopra si passa dalla
 * finestra, una pagina alla volta. */
static void fis_copia(paddr_t fis, void *dove, uint32_t n)
{
    uint8_t *d = (uint8_t *)dove;

    while (n > 0) {
        uint32_t in_pagina = PAGE_SIZE - (uint32_t)(fis & (PAGE_SIZE - 1));
        uint32_t quanti    = n < in_pagina ? n : in_pagina, i;

        if (fis + quanti <= 0x100000u) {
            const uint8_t *s = (const uint8_t *)(uintptr_t)fis;
            for (i = 0; i < quanti; i++) d[i] = s[i];
        } else {
            const uint8_t *s = (const uint8_t *)paging_finestra_apri(fis);
            for (i = 0; i < quanti; i++) d[i] = s[i];
            paging_finestra_chiudi();
        }
        d += quanti; fis += quanti; n -= quanti;
    }
}

static uint8_t fis_somma(paddr_t fis, uint32_t n)
{
    uint8_t buf[64], somma = 0;

    while (n > 0) {
        uint32_t quanti = n < sizeof(buf) ? n : sizeof(buf), i;

        fis_copia(fis, buf, quanti);
        for (i = 0; i < quanti; i++) somma = (uint8_t)(somma + buf[i]);
        fis += quanti; n -= quanti;
    }
    return somma;
}

/* Un indirizzo della memoria bassa (dati del BIOS). Passa da una variabile
 * volatile perche' al compilatore un puntatore fatto con un numero piccolo
 * sembra un accesso fuori da ogni oggetto, e lo dice a ogni riga. */
static void *bassa(uint32_t indirizzo)
{
    volatile uintptr_t a = indirizzo;

    return (void *)a;
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int uguali(const uint8_t *a, const char *b, uint32_t n)
{
    uint32_t i;

    for (i = 0; i < n; i++) if (a[i] != (uint8_t)b[i]) return 0;
    return 1;
}

/* Cerca una firma ogni 16 byte in [da, a). Rende l'indirizzo o 0. */
static uint32_t cerca_firma(uint32_t da, uint32_t a, const char *firma, uint32_t lung)
{
    uint32_t p;

    if (da == 0 || a > 0x100000u || da >= a) return 0;
    for (p = da & ~15u; p + 16 <= a; p += 16)
        if (uguali((const uint8_t *)(uintptr_t)p, firma, lung)) return p;
    return 0;
}

/* I tre posti dove il BIOS puo' aver lasciato una tabella: il primo kilobyte
 * dell'EBDA, l'ultimo della memoria base, la ROM. `valida` scarta le firme
 * capitate per caso. */
static uint32_t cerca_nel_bios(const char *firma, uint32_t lung, uint32_t rom_da,
                               int (*valida)(uint32_t))
{
    uint32_t ebda = (uint32_t)(*(const uint16_t *)bassa(0x40E)) << 4;
    uint32_t base = (uint32_t)(*(const uint16_t *)bassa(0x413)) * 1024u;
    uint32_t zone[3][2], i;

    zone[0][0] = (ebda >= 0x80000u && ebda < 0xA0000u) ? ebda : 0;
    zone[0][1] = zone[0][0] + 1024;
    zone[1][0] = (base >= 0x80000u && base <= 0xA0000u) ? base - 1024 : 0;
    zone[1][1] = zone[1][0] + 1024;
    zone[2][0] = rom_da;
    zone[2][1] = 0x100000u;

    for (i = 0; i < 3; i++) {
        uint32_t da = zone[i][0];

        while (da != 0) {
            uint32_t p = cerca_firma(da, zone[i][1], firma, lung);
            if (p == 0) break;
            if (valida(p)) return p;
            da = p + 16;
        }
    }
    return 0;
}

/* -----------------------------------------------------------------------------
 * L'elenco
 * ----------------------------------------------------------------------------- */

static void aggiungi_cpu(uint8_t apic_id, uint8_t ver, uint32_t firma, uint32_t capacita)
{
    uint32_t i;

    for (i = 0; i < g_smp.n; i++)
        if (g_smp.cpu[i].apic_id == apic_id) return;    /* elencato due volte */
    if (g_smp.n >= g_cpu_spazio) {
        /* the list grows: twice as long, copied, the old one given back
         * (unless it is the static one of the boot processor) */
        uint32_t spazio = g_cpu_spazio * 2;
        SmpCpu  *nuova  = (SmpCpu *)kmalloc(spazio * sizeof(SmpCpu));
        uint8_t *b;

        if (nuova == NULL) { g_smp.troppi++; return; }
        b = (uint8_t *)nuova;
        for (i = 0; i < spazio * sizeof(SmpCpu); i++) b[i] = 0;
        for (i = 0; i < g_smp.n; i++) nuova[i] = g_smp.cpu[i];
        if (g_smp.cpu != g_cpu_avvio) kfree(g_smp.cpu);
        g_smp.cpu    = nuova;
        g_cpu_spazio = spazio;
    }

    g_smp.cpu[g_smp.n].apic_id  = apic_id;
    g_smp.cpu[g_smp.n].numero   = SMP_SENZA_NUMERO;
    g_smp.cpu[g_smp.n].stato    = SMP_CPU_LASCIATO;
    g_smp.cpu[g_smp.n].apic_ver = ver;
    g_smp.cpu[g_smp.n].firma    = firma;
    g_smp.cpu[g_smp.n].capacita = capacita;
    g_smp.n++;
}

static void aggiungi_ioapic(uint32_t indirizzo)
{
    if (g_smp.n_ioapic == 0) g_smp.ioapic = indirizzo;
    g_smp.n_ioapic++;
}

static void elenco_vuoto(void)
{
    g_smp.n = 0; g_smp.troppi = 0; g_smp.n_ioapic = 0; g_smp.ioapic = 0;
    g_smp.apic_locale = 0;
}

/* --- ACPI -------------------------------------------------------------------- */

static int rsdp_valido(uint32_t p)
{
    return fis_somma(p, 20) == 0;
}

/* the MADT the BIOS way: RSDP in low memory, RSDT */
static paddr_t madt_dal_bios(uint32_t *madt_lung)
{
    uint8_t  t[36];
    uint32_t rsdp, rsdt, lung, n, i;

    rsdp = cerca_nel_bios("RSD PTR ", 8, 0xE0000u, rsdp_valido);
    if (rsdp == 0) return 0;

    rsdt = le32((const uint8_t *)(uintptr_t)rsdp + 16);
    if (rsdt == 0) return 0;
    fis_copia(rsdt, t, 36);
    lung = le32(t + 4);
    if (!uguali(t, "RSDT", 4) || lung < 36 || lung > 0x4000u) return 0;
    if (fis_somma(rsdt, lung) != 0) {
        klog(LOG_WARN, "SMP: la RSDT dell'ACPI ha la somma di controllo sbagliata");
        return 0;
    }

    n = (lung - 36) / 4;
    for (i = 0; i < n; i++) {
        uint8_t  v[4];
        uint32_t tab;

        fis_copia(rsdt + 36 + i * 4, v, 4);
        tab = le32(v);
        if (tab == 0) continue;
        fis_copia(tab, t, 8);
        if (uguali(t, "APIC", 4)) { *madt_lung = le32(t + 4); return tab; }
    }
    return 0;
}

static int da_acpi(void)
{
    uint8_t  t[44];
    uint32_t madt_lung = 0, p;
    paddr_t  madt;

    if (g_uefi) {
        /* voce 192: the RSDT may be missing there, the XSDT is the law */
        madt = (paddr_t)acpi_tabella("APIC");
        if (madt) { fis_copia(madt, t, 8); madt_lung = le32(t + 4); }
    } else madt = madt_dal_bios(&madt_lung);
    if (madt == 0 || madt_lung < 44 || madt_lung > 0x10000u) return 0;

    elenco_vuoto();
    fis_copia(madt, t, 44);
    g_smp.apic_locale = le32(t + 36);

    for (p = 44; p + 2 <= madt_lung; ) {
        uint8_t  v[16];
        uint32_t quanti;

        fis_copia(madt + p, v, 2);
        if (v[1] < 2 || p + v[1] > madt_lung) break;
        quanti = v[1] < sizeof(v) ? v[1] : sizeof(v);
        fis_copia(madt + p, v, quanti);

        if (v[0] == 0 && quanti >= 8) {             /* APIC locale di un processore */
            if (le32(v + 4) & 1u) aggiungi_cpu(v[3], 0, 0, 0);
        } else if (v[0] == 1 && quanti >= 8) {      /* I/O APIC */
            aggiungi_ioapic(le32(v + 4));
        } else if (v[0] == 5 && quanti >= 12) {     /* l'APIC locale sta altrove */
            if (le32(v + 8) == 0) g_smp.apic_locale = le32(v + 4);
        }
        p += v[1];
    }

    if (g_smp.n == 0) return 0;
    g_smp.fonte = SMP_FONTE_ACPI;
    return 1;
}

/* --- tabella MP -------------------------------------------------------------- */

static int mp_valido(uint32_t p)
{
    const uint8_t *f = (const uint8_t *)(uintptr_t)p;

    return f[8] == 1 && fis_somma(p, 16) == 0;
}

static int da_mp(void)
{
    const uint8_t *f;
    uint8_t  t[44];
    uint32_t fp, tab, lung, voci, p, i;

    if (g_uefi) return 0;                   /* no BIOS, no _MP_ */
    fp = cerca_nel_bios("_MP_", 4, 0xF0000u, mp_valido);
    if (fp == 0) return 0;
    f = (const uint8_t *)(uintptr_t)fp;

    elenco_vuoto();

    /* Byte 11 diverso da zero: niente tabella, vale una delle configurazioni
     * predefinite della specifica. Sono tutte «due processori, APIC 0 e 1». */
    if (f[11] != 0) {
        g_smp.apic_locale = APIC_PREDEFINITO;
        aggiungi_cpu(0, 0, 0, 0);
        aggiungi_cpu(1, 0, 0, 0);
        aggiungi_ioapic(0xFEC00000u);
        g_smp.fonte = SMP_FONTE_MP_FISSA;
        return 1;
    }

    tab = le32(f + 4);
    if (tab == 0) return 0;
    fis_copia(tab, t, 44);
    lung = (uint32_t)t[4] | ((uint32_t)t[5] << 8);
    voci = (uint32_t)t[34] | ((uint32_t)t[35] << 8);
    if (!uguali(t, "PCMP", 4) || lung < 44) return 0;
    if (fis_somma(tab, lung) != 0) {
        klog(LOG_WARN, "SMP: la tabella MP ha la somma di controllo sbagliata");
        return 0;
    }
    g_smp.apic_locale = le32(t + 36);

    for (p = 44, i = 0; i < voci && p < lung; i++) {
        uint8_t v[20];

        fis_copia(tab + p, v, 1);
        if (v[0] == 0) {                            /* processore: 20 byte */
            if (p + 20 > lung) break;
            fis_copia(tab + p, v, 20);
            if (v[3] & 1u) aggiungi_cpu(v[1], v[2], le32(v + 4), le32(v + 8));
            if ((v[3] & 3u) == 3u) g_mp_avvio = v[1];
            p += 20;
        } else if (v[0] <= 4) {                     /* bus, I/O APIC, interrupt: 8 */
            if (p + 8 > lung) break;
            fis_copia(tab + p, v, 8);
            if (v[0] == 2 && (v[3] & 1u)) aggiungi_ioapic(le32(v + 4));
            p += 8;
        } else {
            break;                                  /* voce che non conosciamo */
        }
    }

    if (g_smp.n == 0) return 0;
    g_smp.fonte = SMP_FONTE_MP;
    return 1;
}

/* -----------------------------------------------------------------------------
 * L'APIC locale
 * ----------------------------------------------------------------------------- */

static uint32_t apic_leggi(uint32_t reg)
{
    return *(volatile uint32_t *)(g_apic + reg);
}

static void apic_scrivi(uint32_t reg, uint32_t valore)
{
    *(volatile uint32_t *)(g_apic + reg) = valore;
}

static void aspetta_tick(uint32_t n)
{
    uint32_t da = g_ticks;

    while (g_ticks - da < n) __asm__ volatile ("pause");
}

/* Aspetta che l'APIC abbia spedito il messaggio. 0 se e' partito. */
static int icr_spedito(void)
{
    uint32_t da = g_ticks;

    while (apic_leggi(APIC_ICR_BASSO) & ICR_IN_VOLO) {
        if (g_ticks - da >= 3) return -1;
        __asm__ volatile ("pause");
    }
    return 0;
}

static void cmos_scrivi(uint8_t reg, uint8_t valore)
{
    port_outb(0x70, reg);
    io_delay();
    port_outb(0x71, valore);
    io_delay();
}

/* -----------------------------------------------------------------------------
 * I due interrupt dei processori in piu' (da smp_tramp.asm)
 *
 * ! SCRIVONO SOLO NELLA PROPRIA VOCE E NEL PROPRIO APIC. Niente klog, niente
 * scheduler, niente g_ticks: quelle sono cose del processore d'avvio, e senza
 * un lucchetto sul kernel (tappa 3) due processori dentro lo stesso codice
 * sono un guasto che si vede una volta su mille.
 *
 * Chi sono lo dice l'APIC locale: il registro dell'identita' e' diverso su
 * ogni processore pur stando allo stesso indirizzo.
 * ----------------------------------------------------------------------------- */
static SmpCpu *io_sono(void)
{
    return &g_smp.cpu[g_voce_di[apic_leggi(APIC_ID) >> 24]];
}

#ifndef __x86_64__
void smp_ap_battito(void)
{
    io_sono()->battiti++;
    apic_scrivi(APIC_FATTO, 0);
}

void smp_ap_messaggio(void)
{
    io_sono()->messaggi++;
    apic_scrivi(APIC_FATTO, 0);
}
#endif

/* =============================================================================
 * Il lucchetto del kernel (tappa 3): la regola sta in smp.h
 *
 * ! SI PRENDE E SI LASCIA A INTERRUPT SPENTI. Fra «ho il lucchetto» e «ho
 * scritto che ce l'ho» non deve passare un interrupt: il suo gestore
 * leggerebbe «non ce l'ho», proverebbe a prenderlo e aspetterebbe se stesso
 * per sempre. Lo stesso lasciandolo, a rovescio. La chiamata di sistema entra
 * a interrupt ACCESI (e' una porta di tipo trappola), quindi qui si spengono
 * e si rimettono come erano.
 * ========================================================================== */
/* ! E' UN LUCCHETTO A NUMERI, COME DAL FORNAIO, E NON «CHI ARRIVA PRIMO».
 * Con un lucchetto semplice (prova a prenderlo, se e' occupato riprova) vince
 * chi riprova piu' in fretta: un programma che entra e esce dal kernel in
 * continuazione - una shell che aspetta un figlio - lo riprendeva sempre un
 * attimo dopo averlo lasciato, e l'altro processore, fermo ad aspettarlo al
 * suo battito con gli interrupt spenti, restava fuori per decine di
 * millisecondi. Misurato con smpprova: un programma solo andava a un decimo.
 * Qui chi arriva prende un numero e si serve in ordine: chi lascia e
 * rientra va in coda dietro chi stava aspettando. */
static volatile uint32_t g_bkl_coda  = 0;   /* il prossimo numero da dare */
static volatile uint32_t g_bkl_turno = 0;   /* il numero che si sta servendo */
static volatile uint8_t  g_bkl_tiene_1[1];
static volatile uint8_t *g_bkl_tiene = g_bkl_tiene_1;  /* one per slot (smp_posti) */

/* A request to drop the TLB, one per slot (smp_tlb_spazio, below): 1 = the
 * holder of the lock is waiting for this processor to do it. */
static volatile uint8_t  g_tlb_chiesto_1[1];
static volatile uint8_t *g_tlb_chiesto = g_tlb_chiesto_1;

static inline void tlb_butta_qui(void) { write_cr3(read_cr3()); }

/* =============================================================================
 * PROCESSOR 0 WAITS WITH THE EDGE LINES OPEN (0.324, voce 98)
 *
 * The 8259 talks to processor 0 only. Spinning here with interrupts off it
 * was deaf while the other CPU held the kernel: two parallel port edges
 * became one (297/300 in QEMU), and a datasette sends one every 180-500 us.
 *
 * ! INTERRUPTS ON, BUT ONLY FOR STUFF THAT NEVER TAKES THE LOCK. Anything
 * entering the lock from inside this wait takes a later ticket and waits for
 * itself forever - fucked. So for the wait: the 8259 gets only the edge lines
 * (pic_attesa; the rest stays pending in IRR), the APIC priority goes over
 * every vector (ExtINT ignores it), and g_bkl_aspetta0 tells irq_prima to go
 * straight back; the owner is told once we hold the lock.
 *
 * ! ONLY WHILE SOME LINE IS IN EDGE MODE. Otherwise the old wait, to the
 * instruction: only the parallel port driver pays for this.
 * ========================================================================== */
static volatile uint32_t g_bkl_aspetta0;

int bkl_aspetta_qui(void)
{
    return g_bkl_aspetta0 && cpu_n() == 0;
}

static void bkl_aspetta_aperto(uint32_t mio)
{
    uint32_t priorita = 0;

    if (g_apic) {
        priorita = apic_leggi(APIC_PRIORITA);
        apic_scrivi(APIC_PRIORITA, 0xF0u);
    }
    pic_attesa(1, irq_fronti_linee());
    g_bkl_aspetta0 = 1;
    __asm__ volatile ("sti" ::: "memory");
    while (g_bkl_turno != mio) {
        /* the TLB request as in bkl_entra: its message is held by the
         * priority, so it is answered from here */
        if (g_tlb_chiesto[0]) { tlb_butta_qui(); g_tlb_chiesto[0] = 0; }
        __asm__ volatile ("pause");
        guardia_controlla();
    }
    __asm__ volatile ("cli" ::: "memory");
    g_bkl_aspetta0 = 0;
    pic_attesa(0, 0);
    if (g_apic) apic_scrivi(APIC_PRIORITA, priorita);
}

/* ! WHO HOLDS THE LOCK LONG IS WRITTEN DOWN (kernel 0.360, voce 117): while
 * Firefox started, every other program stood still 0.4 s with ticks still
 * coming, i.e. one processor kept the kernel. The TSC when it was taken; at
 * release, over BKL_TROPPO_MS, the longest so far is kept, and the clock's
 * interrupt says it (bkl_dici_lungo, from sched.c: klog is not for here,
 * interrupts off and the lock half given). */
#define BKL_TROPPO_MS 100u
static uint64_t          g_bkl_dal;
static uint32_t          g_bkl_dal_pid, g_bkl_dal_sc, g_bkl_dal_da;   /* who took it (0.362) */
static volatile uint32_t g_bkl_lungo_ms, g_bkl_lungo_pid, g_bkl_da_dire, g_bkl_lungo_cpu, g_bkl_lungo_sc;

/* ! AND EVERY SECOND, THE HOLDS OVER BKL_SEC_MS (0.362, voce 117): the one
 * above is said once, the longest of the session, and on the .253 the boot's
 * 198 ms hid the 10-30 ms holds of a PIO read that cost 30-90 ms of clock a
 * second. Said by processor 0 only, when they add up to BKL_SEC_DIRE_MS. */
#define BKL_SEC_MS      10u
#define BKL_SEC_DIRE_MS 50u
static volatile uint32_t g_bkl_sec_n, g_bkl_sec_tot, g_bkl_sec_max, g_bkl_sec_sc, g_bkl_sec_pid;
static volatile uint32_t g_bkl_sec_epid, g_bkl_sec_esc, g_bkl_sec_eda;
static uint32_t          g_bkl_sec_tick;

static void bkl_dici_secondo(void)
{
    if (cpu_n() != 0 || g_ticks - g_bkl_sec_tick < 100u) return;
    g_bkl_sec_tick = g_ticks;
    if (g_bkl_sec_tot >= BKL_SEC_DIRE_MS)
        klog(LOG_WARN, "BKL 1s: %u >%ums, %u ms, max %u: preso pid %u sc 0x%x da %x, lasciato pid %u sc 0x%x",
             g_bkl_sec_n, BKL_SEC_MS, g_bkl_sec_tot, g_bkl_sec_max, g_bkl_sec_epid,
             g_bkl_sec_esc, g_bkl_sec_eda, g_bkl_sec_pid, g_bkl_sec_sc);
    g_bkl_sec_n = g_bkl_sec_tot = g_bkl_sec_max = 0;
}

void bkl_dici_lungo(void)
{
    bkl_dici_secondo();
    if (!g_bkl_da_dire) return;
    g_bkl_da_dire = 0;
    klog(LOG_WARN, "SMP: lucchetto del kernel tenuto %u ms dal processore %u (PID %u all'uscita, "
         "ultima chiamata 0x%x)", g_bkl_lungo_ms, g_bkl_lungo_cpu, g_bkl_lungo_pid, g_bkl_lungo_sc);
}

void bkl_entra(void)
{
    uintptr_t eflags;
    uint32_t n;

    if (!g_smp_lavora) return;
    __asm__ volatile ("pushf; pop %0; cli" : "=r"(eflags));
    n = cpu_n();
    if (!g_bkl_tiene[n]) {
        uint32_t mio = __sync_fetch_and_add(&g_bkl_coda, 1);

        if (n == 0 && g_bkl_turno != mio && irq_fronti_linee() != 0)
            bkl_aspetta_aperto(mio);
        while (g_bkl_turno != mio) {
            /* ! THE ONE HOLDING THE LOCK MAY BE WAITING FOR US (0.321): it
             * changed a page of the space we run and asked every processor
             * running it to drop its TLB. Interrupts are off here, so its
             * message waits in the APIC: the request is answered from this
             * loop, or the two would wait for each other for ever. The
             * message arrives later anyway and drops the TLB once more. */
            if (g_tlb_chiesto[n]) { tlb_butta_qui(); g_tlb_chiesto[n] = 0; }
            __asm__ volatile ("pause");
            guardia_controlla();    /* a kernel stuck on this lock stops the timer */
        }
        g_bkl_tiene[n] = 1;
        if (tsc_c_e()) g_bkl_dal = tsc_leggi();
        {
            Process *p = proc_get_current();

            g_bkl_dal_pid = p != NULL ? p->pid : 0u;
            g_bkl_dal_sc  = p != NULL ? p->sc_ultima : 0u;
            g_bkl_dal_da  = (uint32_t)(uintptr_t)__builtin_return_address(0);
        }
        irq_fronti_rimandati();     /* edges taken during the wait (0.324) */
    }
    if (eflags & 0x200u) __asm__ volatile ("sti");
}

void bkl_lascia(void)
{
    uintptr_t eflags;
    uint32_t n;

    if (!g_smp_lavora) return;
    __asm__ volatile ("pushf; pop %0; cli" : "=r"(eflags));
    n = cpu_n();
    if (g_bkl_tiene[n]) {
        if (g_bkl_dal && tsc_c_e()) {
            uint32_t ms = tsc_ms(tsc_leggi() - g_bkl_dal);

            if (ms >= BKL_SEC_MS) {
                g_bkl_sec_n++;
                g_bkl_sec_tot += ms;
                if (ms > g_bkl_sec_max) {
                    Process *p = proc_get_current();

                    g_bkl_sec_max = ms;
                    g_bkl_sec_epid = g_bkl_dal_pid;
                    g_bkl_sec_esc  = g_bkl_dal_sc;
                    g_bkl_sec_eda  = g_bkl_dal_da;
                    g_bkl_sec_sc  = p != NULL ? p->sc_ultima : 0u;
                    g_bkl_sec_pid = p != NULL ? p->pid : 0u;
                }
            }
            if (ms > BKL_TROPPO_MS && ms > g_bkl_lungo_ms) {
                Process *p = proc_get_current();

                g_bkl_lungo_ms  = ms;
                g_bkl_lungo_cpu = n;
                g_bkl_lungo_pid = p != NULL ? p->pid : 0u;
                g_bkl_lungo_sc  = p != NULL ? p->sc_ultima : 0u;
                g_bkl_da_dire   = 1;
            }
        }
        g_bkl_tiene[n] = 0;
        g_bkl_turno++;                  /* lo scrive solo chi ce l'ha */
    }
    if (eflags & 0x200u) __asm__ volatile ("sti");
}

void bkl_ozio(void) { bkl_lascia(); }

/* For sched_sonda: reads only, from a machine that may be stuck. `chi` is
 * the number of the processor that holds the lock plus one, 0 = nobody (up
 * to 0.318 a mask of 16 bits: with no ceiling it would not fit). */
void bkl_stato(uint32_t *coda, uint32_t *turno, uint32_t *chi)
{
    uint32_t i, m = 0;

    for (i = 0; i < g_posti; i++) if (g_bkl_tiene[i]) { m = i + 1; break; }
    *coda = g_bkl_coda; *turno = g_bkl_turno; *chi = m;
}

/* All'uscita da ogni gestore, a interrupt spenti (lo stub ha fatto cli e
 * restano spenti fino a iret). Se si torna in ring 3: prima si guarda se
 * qualcuno ha chiesto a questo processo di finire, poi si lascia il kernel. */
void bkl_esci(const void *frame)
{
    const InterruptFrame *f = (const InterruptFrame *)frame;

    /* ! ONLY ON THE WAY TO RING 3: put back on the way out of the very fault
     * that had turned WP off, the same write faulted again for ever, with the
     * kernel's lock held. One read() into a PROT_READ page and the whole
     * machine was fucked, from any user, since 0.313. */
    if ((f->cs & 3) != 3) return;
    paging_wp_rimetti();            /* CR0.WP back, if a fault turned it off (0.313) */
    sched_uscita_ring3();           /* da_finire, a kill, a better one ready (0.386) */
    if (!g_smp_lavora) return;
    bkl_lascia();
}

/* =============================================================================
 * TLB SHOOTDOWN (0.321, voce 92 b: two threads of one program on two
 * processors at the same time)
 *
 * A processor keeps the translations it has used in its TLB, and does not
 * look at the tables again until it is told to. When the kernel takes a
 * page away from a space (munmap, the swap), makes it read-only (mprotect,
 * fork's copy-on-write) or moves it to another frame (copy-on-write), the
 * processor doing it forgets its own copy with invlpg - and every OTHER
 * processor running that space must forget its copy too, or it goes on
 * reading and writing a frame that by now may be someone else's.
 *
 * So: for every other processor whose current task runs `pd`
 * (sched_spazio_su), a flag in g_tlb_chiesto and a message on VETTORE_TLB;
 * the receiver reloads CR3 (the whole TLB but the kernel's global pages)
 * and clears its flag; the sender waits until every flag is clear.
 *
 * ! THE RECEIVER DOES NOT TAKE THE KERNEL'S LOCK. The sender holds it (it is
 * in the kernel changing tables) and waits: a receiver queueing for the lock
 * would wait for the sender, the sender for it. Its entry (smp_irq_tlb in
 * isr_stubs.asm, isr64_tlb in isr64.asm) saves the registers and calls
 * smp_tlb_ricevi, nothing else: it touches only its own flag and its own
 * APIC.
 *
 * ! WHO CAN BE TARGET, AND WHY THE WAIT ENDS. Only the holder of the lock
 * sends, so every other processor is in ring 3 (the message arrives at
 * once), idle in hlt with interrupts on (it wakes), queueing for the lock
 * with interrupts off (bkl_entra answers the flag from its loop), or in the
 * few instructions of an entry or exit (the message waits for the iret, or
 * the entry reaches bkl_entra). A processor that switches space meanwhile
 * cannot exist: switching happens in the kernel, under the lock.
 *
 * ! ONLY THE PROCESSORS RUNNING `pd` NOW. One that ran it before and moved
 * to another space reloaded CR3 then (context_switch: under smp = 2 at 32
 * bit always, at 64 bit whenever the space changes), and its TLB has nothing
 * left of `pd`. A program with one thread never sends anything.
 * ========================================================================== */
static volatile uint32_t g_tlb_mandati  = 0;    /* messages sent */
static volatile uint32_t g_tlb_ricevuti = 0;    /* requests answered */
static volatile uint32_t g_tlb_tardi    = 0;    /* waits given up */

/* The APIC of the processor numbered `c` (cpu_n), -1 if none works with
 * that number. */
static int apic_del_numero(uint32_t c)
{
    uint32_t i;

    for (i = 0; i < g_smp.n; i++) {
        const SmpCpu *k = &g_smp.cpu[i];

        if (c == 0 ? k->stato == SMP_CPU_AVVIO
                   : (k->stato == SMP_CPU_LAVORA && k->numero == c))
            return k->apic_id;
    }
    return -1;
}

/* From the entry of VETTORE_TLB, interrupts off, WITHOUT the lock. */
void smp_tlb_ricevi(void)
{
    uint32_t n = cpu_n();

    tlb_butta_qui();                        /* mov to CR3 serializes */
    if (n < g_posti && g_tlb_chiesto[n]) {
        g_tlb_chiesto[n] = 0;
        __sync_fetch_and_add(&g_tlb_ricevuti, 1);
    }
    apic_scrivi(APIC_FATTO, 0);
}

void smp_tlb_spazio(const void *pd)
{
    uint32_t  me, c, chiesti = 0;
    uintptr_t flag;

    if (!g_smp_lavora || pd == NULL || g_apic == 0) return;

    /* ! INTERRUPTS OFF FOR THE WHOLE ROUND: an interrupt here would enter
     * the kernel again on this processor (the lock is already ours) and
     * could change a table and send its own round over this one. */
    flag = read_eflags();
    interrupts_disable();
    me = cpu_n();
    for (c = 0; c < g_posti; c++) {
        int      apic;
        uint32_t giri = 100000;

        if (c == me || !sched_spazio_su(c, pd)) continue;
        apic = apic_del_numero(c);
        if (apic < 0) continue;
        g_tlb_chiesto[c] = 1;
        __sync_synchronize();
        apic_scrivi(APIC_ICR_ALTO, (uint32_t)apic << 24);
        apic_scrivi(APIC_ICR_BASSO, VETTORE_TLB);
        while ((apic_leggi(APIC_ICR_BASSO) & ICR_IN_VOLO) && --giri)
            __asm__ volatile ("pause");
        chiesti++;
    }
    if (chiesti != 0) {
        g_tlb_mandati += chiesti;
        for (c = 0; c < g_posti; c++) {
            /* a few seconds of pause on any machine: far beyond any real
             * answer (microseconds), short of a hang */
            uint32_t giri = 0;

            while (g_tlb_chiesto[c]) {
                __asm__ volatile ("pause");
                guardia_controlla();
                if (++giri == 200000000u) {
                    /* ! SAID, NOT HIDDEN: a processor that does not answer
                     * keeps a stale TLB. Going on is better than a machine
                     * stopped for ever; the line says where to look. */
                    g_tlb_tardi++;
                    klog(LOG_ERROR, "SMP: il processore %u non risponde alla richiesta "
                         "di svuotare il TLB (spazio 0x%08x): si prosegue",
                         c, (uint32_t)(uintptr_t)pd);
                    break;
                }
            }
        }
    }
    if (flag & 0x200u) interrupts_enable();
}

void smp_tlb_conti(uint32_t *mandati, uint32_t *ricevuti, uint32_t *tardi)
{
    if (mandati)  *mandati  = g_tlb_mandati;
    if (ricevuti) *ricevuti = g_tlb_ricevuti;
    if (tardi)    *tardi    = g_tlb_tardi;
}

/* Quanti processori in piu' eseguono processi, e l'ordine di cominciare dato
 * a uno che era parcheggiato (smp_accendi_lavoro): il suo numero e la pila
 * del suo ozio, per voce di g_smp.cpu. */
static uint32_t          g_lavorano = 0;
static volatile uint32_t g_ordine_1[2];
static volatile uint32_t *g_ordine_n = &g_ordine_1[0], *g_ordine_pila = &g_ordine_1[1];
extern void smp_ap_salta(uintptr_t pila, uintptr_t funzione);

static volatile uint32_t g_fine_scatti;
static int               g_fine_c_e;

uint32_t smp_fine_scatti(void) { return g_fine_scatti; }

/* Timer e messaggi di un processore in piu', dagli stub di isr_stubs.asm:
 * possono arrivare mentre gira un programma, quindi col telaio intero e il
 * lucchetto gia' preso. */
void smp_ap_irq(InterruptFrame *f)
{
    if (f->int_no == VETTORE_BATTITO) {
        io_sono()->battiti++;
        /* ! «FATTO» PRIMA DI SCEGLIERE: se lo scheduler cambia processo non
         * si torna qui per un pezzo, e senza questo il timer non batterebbe
         * piu' su questo processore. */
        apic_scrivi(APIC_FATTO, 0);
        /* Solo se questo processore il kernel ce l'ha davvero: un battito
         * arrivato un attimo prima che il lucchetto si accendesse e' entrato
         * senza prenderlo, e non deve toccare lo scheduler. */
        if (g_smp_lavora && g_bkl_tiene[cpu_n()]) sched_battito_cpu();
    } else if (f->int_no == VETTORE_FINE) {
        g_fine_scatti++;
        apic_scrivi(APIC_FATTO, 0);
        /* before the scheduler starts, only smp_fine_avvia's own shot; from
         * another processor, "arm it": tempo_guarda does both */
        if (g_fine_c_e && !sched_fermo()) tempo_guarda();
    } else {
        SmpCpu  *io = io_sono();
        uint32_t i  = (uint32_t)(io - g_smp.cpu);

        io->messaggi++;
        apic_scrivi(APIC_FATTO, 0);

        /* L'ordine di cominciare a lavorare, a un processore parcheggiato:
         * la sua GDT, la FPU in ordine, e via sulla pila del suo ozio. Il
         * telaio di questo interrupt si abbandona: non si torna. */
        if (g_ordine_n[i] != 0 && io->stato == SMP_CPU_FERMO) {
            gdt_installa_cpu(g_ordine_n[i]);
            __asm__ volatile ("fninit");
            io->numero = (uint8_t)g_ordine_n[i];
            io->stato  = SMP_CPU_LAVORA;
            smp_ap_salta(g_ordine_pila[i], (uintptr_t)sched_cpu_entra);
        }
    }
}

/* -----------------------------------------------------------------------------
 * Il processore svegliato arriva qui, dal trampolino
 *
 * Scrive chi e' nella propria voce, accende il proprio APIC, fa partire il
 * proprio timer a 100 Hz (se quello d'avvio e' riuscito a misurarne la
 * velocita') e resta in attesa: `hlt` a interrupt ACCESI, da cui lo svegliano
 * il suo timer e i messaggi degli altri.
 *
 * ! IL TIMER PARTE DOPO «CI SONO»: il processore d'avvio aspetta quella
 * risposta per passare al successivo, e la casella della pila nel trampolino
 * e' una sola.
 * ----------------------------------------------------------------------------- */
/* Tappa 3: il numero (1..) e la pila d'ozio del processore che si sta
 * svegliando; 0 = lo si parcheggia come alle tappe 1 e 2. */
static volatile uint32_t g_ap_lavora_n = 0, g_ap_lavora_pila = 0;
extern void smp_irq_battito(void);
extern void smp_irq_messaggio(void);

static void smp_ap_entra(void)
{
    uint32_t a = 0, b = 0, c = 0, d = 0;

    /* Il PAT e' per processore: questo deve vedere il framebuffer WC come il
     * BSP (mtrr.c, pat_imposta). */
    pat_imposta();

    cpuid(1, &a, &b, &c, &d);
    g_ap_voce->firma    = a;
    g_ap_voce->capacita = d;

    apic_scrivi(APIC_SPURIO, APIC_SPURIO_ACCESO | VETTORE_SPURIO);
    g_ap_voce->apic_ver = (uint8_t)apic_leggi(APIC_VERSIONE);
    if (g_smp.timer_per_tick != 0) {
        apic_scrivi(APIC_TIMER_DIVIDE, TIMER_DIVIDE_16);
        apic_scrivi(APIC_LVT_TIMER, VETTORE_BATTITO | LVT_PERIODICO);
        apic_scrivi(APIC_TIMER_INIZIO, g_smp.timer_per_tick);
    }
    if (g_ap_lavora_n != 0) {
        /* Tappa 3: questo processore esegue processi. La sua GDT e il suo TSS,
         * la FPU in ordine, e da qui e' il suo compito d'ozio, sulla pila di
         * quello (smp_ap_salta non torna). «Ci sono» si dice dopo aver
         * caricato la GDT: da quel momento cpu_n() dice il vero. */
        uint32_t n = g_ap_lavora_n, pila = g_ap_lavora_pila;

        gdt_installa_cpu(n);
        __asm__ volatile ("fninit");
        g_ap_voce->numero = (uint8_t)n;
        g_ap_voce->stato  = SMP_CPU_LAVORA;
        g_ap_risposto = 1;
        smp_ap_salta(pila, (uintptr_t)sched_cpu_entra);
    }
    g_ap_risposto = 1;

    for (;;) __asm__ volatile ("sti; hlt");
}

/* Quanti conteggi fa il timer dell'APIC in un tick del PIT (10 ms), col
 * divisore a 16. Il timer dell'APIC conta col clock del bus, che cambia da
 * scheda a scheda: va misurato. Si misura su questo processore e vale per gli
 * altri, che stanno sullo stesso bus. Il timer di QUESTO processore dopo
 * resta spento: lui ha il PIT. */
static uint32_t misura_timer(void)
{
    uint32_t da, fatti;

    apic_scrivi(APIC_TIMER_DIVIDE, TIMER_DIVIDE_16);
    apic_scrivi(APIC_LVT_TIMER, LVT_MASCHERATO | VETTORE_BATTITO);

    for (da = g_ticks; g_ticks == da; ) __asm__ volatile ("pause");   /* un bordo */
    apic_scrivi(APIC_TIMER_INIZIO, 0xFFFFFFFFu);
    for (da = g_ticks; g_ticks - da < 5; ) __asm__ volatile ("pause");
    fatti = 0xFFFFFFFFu - apic_leggi(APIC_TIMER_ADESSO);
    apic_scrivi(APIC_TIMER_INIZIO, 0);

    return fatti / 5;
}

/* Un messaggio a ogni processore in attesa. Le due scritture nel registro
 * (destinatario, poi comando) non devono essere separate da un altro che fa
 * la stessa cosa: su un processore solo basta spegnere gli interrupt. */
void smp_chiama_tutti(void)
{
    uint32_t i, flag;

    if (g_apic == 0) return;
    for (i = 0; i < g_smp.n; i++) {
        if (g_smp.cpu[i].stato != SMP_CPU_FERMO) continue;
        flag = read_eflags();
        interrupts_disable();
        apic_scrivi(APIC_ICR_ALTO, (uint32_t)g_smp.cpu[i].apic_id << 24);
        apic_scrivi(APIC_ICR_BASSO, VETTORE_MESSAGGIO);
        {   /* a giri e non a tick: qui gli interrupt sono spenti */
            uint32_t giri = 100000;
            while ((apic_leggi(APIC_ICR_BASSO) & ICR_IN_VOLO) && --giri)
                __asm__ volatile ("pause");
        }
        if (flag & 0x200u) interrupts_enable();
    }
}

/* Sveglia il processore `c`. 1 se ha risposto. */
static int sveglia(SmpCpu *c, uint32_t pila)
{
    uint32_t id = (uint32_t)c->apic_id << 24, da;
    int      integrato = (apic_leggi(APIC_VERSIONE) & 0xF0u) != 0;
    int      giro;

    g_ap_voce     = c;
    g_ap_risposto = 0;
    *(uint32_t *)((uintptr_t)TRAMP_BASE + ((uint8_t *)&smp_tramp_esp - smp_tramp_inizio)) =
        pila + PAGE_SIZE;

    if (integrato) { apic_scrivi(APIC_ERRORI, 0); (void)apic_leggi(APIC_ERRORI); }

    apic_scrivi(APIC_ICR_ALTO, id);
    apic_scrivi(APIC_ICR_BASSO, ICR_INIT | ICR_LIVELLO | ICR_ALZATO);
    (void)icr_spedito();
    aspetta_tick(1);
    apic_scrivi(APIC_ICR_ALTO, id);
    apic_scrivi(APIC_ICR_BASSO, ICR_INIT | ICR_LIVELLO);
    (void)icr_spedito();
    aspetta_tick(2);                    /* la specifica chiede 10 ms */

    for (giro = 0; integrato && giro < 2 && !g_ap_risposto; giro++) {
        apic_scrivi(APIC_ERRORI, 0); (void)apic_leggi(APIC_ERRORI);
        apic_scrivi(APIC_ICR_ALTO, id);
        apic_scrivi(APIC_ICR_BASSO, ICR_AVVIO | (TRAMP_BASE >> 12));
        (void)icr_spedito();
        aspetta_tick(2);                /* ne bastano 200 microsecondi */
    }

    for (da = g_ticks; !g_ap_risposto && g_ticks - da < 50; )
        __asm__ volatile ("pause");

    return g_ap_risposto != 0;
}

/* Prepara la copia del trampolino sotto il megabyte. */
static void trampolino_prepara(void)
{
    uint32_t lung = (uint32_t)(smp_tramp_fine - smp_tramp_inizio), i;
    uint8_t *dove = (uint8_t *)bassa(TRAMP_BASE);
#define NELLA_COPIA(x) ((uintptr_t)TRAMP_BASE + (uintptr_t)((uint8_t *)(x) - smp_tramp_inizio))

    for (i = 0; i < lung; i++) dove[i] = smp_tramp_inizio[i];

    __asm__ volatile ("sgdt (%0)" : : "r"(NELLA_COPIA(smp_tramp_gdt)) : "memory");
    __asm__ volatile ("sidt (%0)" : : "r"(NELLA_COPIA(smp_tramp_idt)) : "memory");
    *(uint32_t *)NELLA_COPIA(&smp_tramp_cr0)   = read_cr0();
    *(uint32_t *)NELLA_COPIA(&smp_tramp_cr3)   = (uint32_t)(uintptr_t)paging_get_kernel_directory();
    *(uint32_t *)NELLA_COPIA(&smp_tramp_cr4)   = read_cr4();
    *(uint32_t *)NELLA_COPIA(&smp_tramp_entra) = (uint32_t)(uintptr_t)smp_ap_entra;
#ifdef __x86_64__
    {
        uint32_t basso, alto;

        __asm__ volatile ("rdmsr" : "=a"(basso), "=d"(alto) : "c"(MSR_EFER));
        (void)alto;
        /* LMA is set by the processor itself: only what it can be told. */
        *(uint32_t *)NELLA_COPIA(&smp_tramp_efer) = basso & ~(1u << 10);
    }
#endif
#undef NELLA_COPIA
}

static const char *nome_fonte(uint32_t f)
{
    switch (f) {
    case SMP_FONTE_ACPI:     return "ACPI (MADT)";
    case SMP_FONTE_MP:       return "tabella MP";
    case SMP_FONTE_MP_FISSA: return "configurazione MP predefinita";
    default:                 return "nessuna tabella";
    }
}

/* Every per-processor table to `posti` slots: this file's, then the other
 * files' (smp.h). Called once, by smp_init, with only this processor
 * running. 0 = done. */
static int posti_cresci(uint32_t posti)
{
    volatile uint8_t  *tiene, *tlb;
    volatile uint32_t *ordine;
    uint32_t           i;
    uintptr_t          flag;

    if (posti <= g_posti) return 0;
    tiene  = (volatile uint8_t *)kmalloc(posti);
    ordine = (volatile uint32_t *)kmalloc(2u * posti * sizeof(uint32_t));
    tlb    = (volatile uint8_t *)kmalloc(posti);
    if (tiene == NULL || ordine == NULL || tlb == NULL) {
        if (tiene)  kfree((void *)tiene);
        if (ordine) kfree((void *)ordine);
        if (tlb)    kfree((void *)tlb);
        return -1;
    }
    for (i = 0; i < posti; i++) { tiene[i] = 0; tlb[i] = 0; }
    for (i = 0; i < 2u * posti; i++) ordine[i] = 0;
    if (gdt_posti(posti) != 0 || sched_posti(posti) != 0 || paging_posti(posti) != 0 ||
        irq_posti(posti) != 0)
        return -1;

    flag = read_eflags();
    interrupts_disable();
    tiene[0]      = g_bkl_tiene[0];
    g_bkl_tiene   = tiene;
    g_tlb_chiesto = tlb;
    g_ordine_n    = ordine;
    g_ordine_pila = ordine + posti;
    g_posti       = posti;
    if (flag & 0x200u) interrupts_enable();
    return 0;
}

/* =============================================================================
 * smp_accendi_lavoro — i processori parcheggiati cominciano a lavorare, ADESSO
 *
 * ! ESISTE PER PROVARE SENZA RISCHIARE L'AVVIO. `smp = 2` in kernel.cfg li
 * mette al lavoro dall'accensione: se su una scheda vera qualcosa non andasse,
 * la macchina non arriverebbe al prompt, e per togliere la riga servirebbe un
 * altro disco da cui partire. Da qui invece si parte normali, si da' il
 * comando (`smpprova -accendi`), e se la macchina si ferma basta riavviarla:
 * torna com'era. E' la stessa strada del comando `ahci` prima di `ahci = 1`.
 *
 * La chiama una chiamata di sistema, quindi il processore d'avvio, dentro il
 * kernel. Rende quanti processori in piu' lavorano dopo (0 = nessuno).
 * ========================================================================== */
int smp_accendi_lavoro(void)
{
    uint32_t i, da, nuovi = 0;

    if (g_smp_lavora) return (int)g_lavorano;
    if (g_apic == 0 || g_smp.timer_per_tick == 0) return 0;

    for (i = 0; i < g_smp.n; i++) {
        uint32_t pila;

        if (g_smp.cpu[i].stato != SMP_CPU_FERMO || g_ordine_n[i] != 0) continue;
        if (g_lavorano + 1 >= g_posti) break;
        pila = sched_cpu_prepara(g_lavorano + 1);
        if (pila == 0) break;
        g_ordine_pila[i] = pila;
        g_ordine_n[i]    = g_lavorano + 1;
        g_lavorano++;
        nuovi++;
    }
    if (nuovi == 0) return 0;

    smp_chiama_tutti();
    for (da = g_ticks; g_ticks - da < 100; ) {          /* un secondo al piu' */
        uint32_t pronti = 0;

        for (i = 0; i < g_smp.n; i++)
            if (g_ordine_n[i] != 0 && g_smp.cpu[i].stato == SMP_CPU_LAVORA) pronti++;
        if (pronti >= nuovi) break;
        __asm__ volatile ("pause");
    }

    /* Come in fondo a smp_init: il kernel e' gia' «preso» da chi scrive. */
    interrupts_disable();
    g_bkl_turno    = 0;
    g_bkl_coda     = 1;
    g_bkl_tiene[0] = 1;
    g_smp_lavora   = 1;
    interrupts_enable();

    klog(LOG_INFO, "SMP: %u processori in piu' messi al lavoro a macchina avviata", g_lavorano);
    return (int)g_lavorano;
}

void smp_init(int accendi)
{
    static uint8_t salvata[PAGE_SIZE];      /* la pagina del trampolino, com'era */
    uint32_t a = 0, b = 0, c = 0, d = 0, i, famiglia, mio;
    uint8_t  cmos_prima;
    uint32_t vettore_prima;

    /* Il processore su cui siamo: c'e' sempre, anche senza tabelle. */
    g_smp.n = 1;
    g_smp.cpu[0].stato  = SMP_CPU_AVVIO;
    g_smp.cpu[0].numero = 0;

    /* Senza CPUID (386, 486 dei primi) o senza APIC locale non c'e' modo di
     * parlare a un altro processore, e nessuna scheda del genere ne ha due. */
    if (!cpuid_disponibile() || cpuid_max() < 1) return;
    cpuid(1, &a, &b, &c, &d);
    g_smp.cpu[0].firma    = a;
    g_smp.cpu[0].capacita = d;
    if (!(d & (1u << 9))) return;
    famiglia = (a >> 8) & 0xF;

    if (!da_acpi() && !da_mp()) {
        g_smp.n = 1;
        g_smp.fonte = SMP_FONTE_NESSUNA;
        g_smp.cpu[0].apic_id  = (uint8_t)(b >> 24);
        g_smp.cpu[0].stato    = SMP_CPU_AVVIO;
        g_smp.cpu[0].firma    = a;
        g_smp.cpu[0].capacita = d;
        return;
    }
    if (g_smp.apic_locale == 0) g_smp.apic_locale = APIC_PREDEFINITO;

    /* Quale delle voci siamo noi. Lo dice l'APIC, che si legge piu' sotto se
     * si arriva a mapparlo. Senza: la tabella MP segna il processore d'avvio;
     * CPUID porta il numero dell'APIC solo dal Pentium 4 (sul Pentium Pro quel
     * byte e' zero, ed e' per questo che viene per ultimo). */
    mio = (g_smp.fonte == SMP_FONTE_MP && g_mp_avvio != 0xFFFFFFFFu) ? g_mp_avvio
                                                                     : (b >> 24);

    /* Le attese qui sotto contano i tick: a interrupt spenti non finirebbero
     * mai. Non succede (vedi dove kernel_main chiama smp_init), ma un avvio
     * che si ferma in silenzio e' il guasto peggiore che questo file possa
     * dare, e il controllo costa una riga. */
    if (!(read_eflags() & 0x200u)) accendi = 0;

    if (g_smp.n >= 2 && accendi) {
        /* Il registro che dice se l'APIC e' acceso, e come, esiste dal
         * Pentium Pro: sul Pentium leggerlo e' un'eccezione. */
        if (famiglia >= 6 && (d & (1u << 5))) {
            uint32_t basso, alto;

            __asm__ volatile ("rdmsr" : "=a"(basso), "=d"(alto) : "c"(MSR_APIC_BASE));
            (void)alto;
            if (basso & APIC_BASE_X2)           g_smp.motivo = SMP_MOTIVO_X2APIC;
            else if (!(basso & APIC_BASE_ACCESO)) g_smp.motivo = SMP_MOTIVO_SPENTO;
            else g_smp.apic_locale = basso & 0xFFFFF000u;
        }
    } else if (g_smp.n >= 2) {
        g_smp.motivo = SMP_MOTIVO_CFG;
    }

    /* ! L'APIC SI MAPPA SOLO SE CI SONO PROCESSORI DA SVEGLIARE, nella sua
     * pagina fissa: e' in una tabella che ogni spazio di indirizzamento
     * condivide, quindi da qui in poi lo si raggiunge da qualunque processo e
     * da ogni processore. Vedi PAGING_APIC_VIRT in paging.h. */
    if (g_smp.n >= 2 && accendi && g_smp.motivo == SMP_MOTIVO_NESSUNO) {
        g_apic = (uintptr_t)paging_mappa_apic(g_smp.apic_locale);
        mio    = apic_leggi(APIC_ID) >> 24;
    }

    for (i = 0; i < g_smp.n; i++) {
        if (g_smp.cpu[i].apic_id == mio) {
            g_smp.cpu[i].stato    = SMP_CPU_AVVIO;
            g_smp.cpu[i].numero   = 0;
            g_smp.cpu[i].firma    = a;
            g_smp.cpu[i].capacita = d;
            if (g_apic) g_smp.cpu[i].apic_ver = (uint8_t)apic_leggi(APIC_VERSIONE);
        }
    }

    if (g_apic == 0) {
        if (g_smp.n >= 2)
            klog(LOG_INFO, "SMP: %u processori (%s), quelli in piu' non svegliati",
                 g_smp.n, nome_fonte(g_smp.fonte));
        return;
    }

    /* --- si svegliano ------------------------------------------------------ */

    /* L'APIC di questo processore deve essere acceso per spedire. Il vettore
     * degli interrupt spuri punta a un `iret`: non ne devono arrivare, ma se
     * ne arrivasse uno senza voce nella IDT sarebbe un doppio fault. */
#ifndef __x86_64__
    idt_set_gate(VETTORE_SPURIO,    (uint32_t)smp_spurio,        0x08, 0x8E);
    /* Gli stub col telaio intero e il lucchetto (isr_stubs.asm): servono da
     * quando un processore in piu' puo' essere in ring 3 all'arrivo del suo
     * timer. Per uno parcheggiato fanno lo stesso lavoro di prima. */
    idt_set_gate(VETTORE_BATTITO,   (uint32_t)smp_irq_battito,   0x08, 0x8E);
    idt_set_gate(VETTORE_MESSAGGIO, (uint32_t)smp_irq_messaggio, 0x08, 0x8E);
    /* without the lock: see TLB SHOOTDOWN above */
    idt_set_gate(VETTORE_TLB,       (uint32_t)smp_irq_tlb,       0x08, 0x8E);
#endif  /* at 64 bit every vector already has its entry: idt64.c */
    apic_scrivi(APIC_SPURIO, APIC_SPURIO_ACCESO | VETTORE_SPURIO);

    for (i = 0; i < g_smp.n; i++) g_voce_di[g_smp.cpu[i].apic_id] = (uint8_t)i;

    /* ! THE PER-PROCESSOR TABLES GROW HERE, BEFORE ANYONE ELSE RUNS: one
     * processor, so slot 0 can move to the longer table without a lock. */
    if (posti_cresci(g_smp.n) != 0) {
        g_smp.motivo = SMP_MOTIVO_MEMORIA;
        klog(LOG_WARN, "SMP: niente memoria per le tabelle di %u processori: "
             "lavora quello d'avvio", g_smp.n);
        return;
    }
    g_smp.timer_per_tick = misura_timer();
    if (g_smp.timer_per_tick == 0)
        klog(LOG_WARN, "SMP: il timer dell'APIC locale non conta: i processori "
                       "in piu' restano senza il loro timer");

    for (i = 0; i < PAGE_SIZE; i++) salvata[i] = ((uint8_t *)bassa(TRAMP_BASE))[i];
#if defined(__x86_64__)
    paging_trampolino(1);
#endif
    trampolino_prepara();

    port_outb(0x70, 0x0F); io_delay();
    cmos_prima    = port_inb(0x71);
    vettore_prima = *(uint32_t *)bassa(0x467);
    cmos_scrivi(0x0F, 0x0A);
    *(uint16_t *)bassa(0x467) = 0;
    *(uint16_t *)bassa(0x469) = (uint16_t)(TRAMP_BASE >> 4);

    for (i = 0; i < g_smp.n; i++) {
        SmpCpu  *cpu = &g_smp.cpu[i];
        uint32_t pila;

        if (cpu->stato == SMP_CPU_AVVIO) continue;
        pila = pmm_alloc_page_kernel();
        if (pila == 0) { g_smp.motivo = SMP_MOTIVO_MEMORIA; break; }

        /* Tappa 3: gli si prepara l'ozio. Se il timer dell'APIC non conta
         * resta parcheggiato: senza battito non avrebbe uno scheduler. */
        g_ap_lavora_n = 0;
        if (accendi >= 2 && g_smp.timer_per_tick != 0 && g_lavorano + 1 < g_posti) {
            g_ap_lavora_pila = sched_cpu_prepara(g_lavorano + 1);
            if (g_ap_lavora_pila != 0) g_ap_lavora_n = g_lavorano + 1;
        }

        if (sveglia(cpu, pila)) {
            if (g_ap_lavora_n != 0) g_lavorano++;     /* lo stato l'ha scritto lui */
            else cpu->stato = SMP_CPU_FERMO;
            g_smp.fermi++;
            /* La pila resta sua: e' in attesa li' sopra. */
        } else {
            cpu->stato = SMP_CPU_MUTO;
            /* ! LA PILA NON SI RENDE: un processore che non ha risposto in
             * mezzo secondo puo' rispondere dopo, e la userebbe. Una pagina
             * persa per ogni processore muto e' il prezzo giusto. */
            klog(LOG_WARN, "SMP: il processore con APIC %u non ha risposto",
                 cpu->apic_id);
        }
    }

    cmos_scrivi(0x0F, cmos_prima);
    *(uint32_t *)bassa(0x467) = vettore_prima;

    /* ! IL TRAMPOLINO SI TOGLIE SOLO SE HANNO RISPOSTO TUTTI: un processore
     * muto che partisse piu' tardi troverebbe al suo posto i dati di prima, e
     * li eseguirebbe. */
    if (g_smp.fermi + 1 == g_smp.n) {
        for (i = 0; i < PAGE_SIZE; i++) ((uint8_t *)bassa(TRAMP_BASE))[i] = salvata[i];
#if defined(__x86_64__)
        paging_trampolino(0);
#endif
    }

    /* ! IL LUCCHETTO SI ACCENDE QUI, CON IL KERNEL GIA' «PRESO» DA CHI SCRIVE:
     * questo processore e' dentro il kernel in questo momento, e lo lascera'
     * come tutti - andando in ring 3 o fermandosi nell'ozio. I processori in
     * piu' da adesso aspettano il loro turno al primo battito. */
    if (g_lavorano > 0) {
        interrupts_disable();
        g_bkl_turno    = 0;             /* il numero 0 e' di chi scrive */
        g_bkl_coda     = 1;
        g_bkl_tiene[0] = 1;
        g_smp_lavora   = 1;
        interrupts_enable();
    }

    klog(LOG_INFO, "SMP: %u processori (%s), %u in piu' accesi, %u dei quali lavorano",
         g_smp.n, nome_fonte(g_smp.fonte), g_smp.fermi, g_lavorano);
}

/* =============================================================================
 * THE FINE TIMER'S SHOT (0.409, voce 179 J; who uses it: sched/tempofine.c)
 *
 * The boot processor's own APIC timer, idle since its speed was measured, in
 * one-shot mode. With several processors smp_init has already turned that APIC
 * on; with one it is done here, and the PIC must keep coming through it.
 * ============================================================================= */

/* The local APIC with a single processor. 0 = done. */
static int apic_solo(void)
{
    uint32_t a = 0, b = 0, c = 0, d = 0, basso, alto, l0, l1, sp, da;
    uint64_t t0;

    if (!cpuid_disponibile() || cpuid_max() < 1) return -1;
    cpuid(1, &a, &b, &c, &d);
    /* ! FROM THE PENTIUM PRO: the Pentium has no register that says where the
     * APIC is, and its writes come with an erratum of their own. */
    if (!(d & (1u << 9)) || !(d & (1u << 5)) || ((a >> 8) & 0xFu) < 6u) return -1;
    __asm__ volatile ("rdmsr" : "=a"(basso), "=d"(alto) : "c"(MSR_APIC_BASE));
    if (!(basso & APIC_BASE_ACCESO) || (basso & APIC_BASE_X2) || (alto & 0xFu)) return -1;
    g_apic = (uintptr_t)paging_mappa_apic(basso & 0xFFFFF000u);
    sp = apic_leggi(APIC_SPURIO);
#ifndef __x86_64__
    idt_set_gate(VETTORE_SPURIO, (uint32_t)smp_spurio, 0x08, 0x8E);
#endif
    if (sp & APIC_SPURIO_ACCESO) return 0;      /* the BIOS did it: the PIC passes already */

    /* ! TURNED ON, THE APIC MASKS ITS TWO PINS, and the PIC sits behind the
     * first: put back at once, interrupts off, or not one key comes in. */
    interrupts_disable();
    apic_scrivi(APIC_SPURIO, APIC_SPURIO_ACCESO | VETTORE_SPURIO);
    l0 = apic_leggi(APIC_LVT_LINT0);
    l1 = apic_leggi(APIC_LVT_LINT1);
    apic_scrivi(APIC_LVT_LINT0, LVT_EXTINT);
    apic_scrivi(APIC_LVT_LINT1, LVT_NMI);
    interrupts_enable();

    /* does the clock still beat? Measured with the TSC: g_ticks is the accused */
    for (da = g_ticks, t0 = tsc_leggi(); g_ticks - da < 2 && tsc_ms(tsc_leggi() - t0) < 100u; )
        __asm__ volatile ("pause");
    if (g_ticks - da >= 2) return 0;
    interrupts_disable();
    apic_scrivi(APIC_LVT_LINT0, l0);
    apic_scrivi(APIC_LVT_LINT1, l1);
    apic_scrivi(APIC_SPURIO, sp);
    g_apic = 0;
    interrupts_enable();
    klog(LOG_WARN, "TEMPO: con l'APIC acceso l'orologio si ferma: rimesso com'era");
    return -1;
}

void smp_fine_avvia(void)
{
    static const char *const male = "TEMPO: %s, le attese finiscono al battito di 10 ms";
    uint32_t per_tick, da;

    if (!tsc_c_e())                          { klog(LOG_INFO, male, "niente TSC"); return; }
    if (!(read_eflags() & 0x200u))           return;
    if (g_apic == 0 && apic_solo() != 0)     { klog(LOG_INFO, male, "niente APIC locale"); return; }
    per_tick = g_smp.timer_per_tick;
    if (per_tick == 0) per_tick = misura_timer();
    if (per_tick < 100u)                     { klog(LOG_WARN, male, "il timer dell'APIC non conta"); return; }
    g_smp.timer_per_tick = per_tick;

#ifndef __x86_64__
    idt_set_gate(VETTORE_FINE, (uint32_t)smp_irq_fine, 0x08, 0x8E);
#endif
    apic_scrivi(APIC_PRIORITA, 0);
    apic_scrivi(APIC_TIMER_DIVIDE, TIMER_DIVIDE_16);
    apic_scrivi(APIC_LVT_TIMER, VETTORE_FINE);      /* one shot */
    apic_scrivi(APIC_TIMER_INIZIO, per_tick / 10u);
    for (da = g_ticks; g_fine_scatti == 0 && g_ticks - da < 5; ) __asm__ volatile ("pause");
    if (g_fine_scatti == 0) {
        apic_scrivi(APIC_LVT_TIMER, LVT_MASCHERATO | VETTORE_FINE);
        klog(LOG_WARN, male, "lo scatto dell'APIC non arriva");
        return;
    }
    g_fine_c_e = 1;
    klog(LOG_INFO, "TEMPO: attese al microsecondo, timer dell'APIC a %u conteggi per ms", per_tick / 10u);
}

/* Interrupts off. */
void smp_fine_arma(uint32_t us)
{
    if (!g_fine_c_e) return;                        /* the next beat will do */
    if (cpu_n() != 0) {
        uint32_t i, giri = 100000;

        /* its APIC, not ours: "come and look" */
        for (i = 0; i < g_smp.n && g_smp.cpu[i].stato != SMP_CPU_AVVIO; i++) ;
        if (i >= g_smp.n) return;
        apic_scrivi(APIC_ICR_ALTO, (uint32_t)g_smp.cpu[i].apic_id << 24);
        apic_scrivi(APIC_ICR_BASSO, VETTORE_FINE);
        while ((apic_leggi(APIC_ICR_BASSO) & ICR_IN_VOLO) && --giri)
            __asm__ volatile ("pause");
        return;
    }
    if (us > 10000u) us = 10000u;
    apic_scrivi(APIC_TIMER_INIZIO,
                (uint32_t)tempo_dividi((uint64_t)us * g_smp.timer_per_tick, 10000u, NULL) + 1u);
}
