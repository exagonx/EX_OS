/* =============================================================================
 * kernel/block/ata.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Driver ATA/IDE. Vedi kernel/include/ata.h per il razionale sulle
 * capacita' dichiarate; qui sotto ci sono le trappole del protocollo.
 *
 * DUE STRADE, E LA SECONDA E' UN'OTTIMIZZAZIONE. Il trasferimento passa dal
 * DMA bus master quando il controller IDE si trova sul PCI, e ricade in PIO
 * quando non c'e' o quando fallisce — vedi il blocco «DMA BUS MASTER» piu'
 * avanti. Misurato dentro QEMU, 7,2 MB fra lettura e scrittura:
 *
 *     PIO   17,31 s        DMA   9,89 s        -43%
 *
 * (tre campioni per parte, scarto ±0,02 s; il DMA e' anche piu' regolare)
 *
 * SI USA IL POLLING, NON L'IRQ14/15. Gli stub ci sono gia'
 * (kernel/arch/x86/idt.c), ma il bit nIEN nel registro di controllo
 * disattiva gli interrupt del dispositivo e si aspetta leggendo lo stato.
 * E' la scelta piu' sicura per partire: niente handler da coordinare con
 * il driver FDC, e soprattutto niente dipendenza dal routing degli
 * interrupt su una macchina sconosciuta — che su questo stesso progetto ha
 * gia' fatto perdere un'intera sessione con l'IRQ6 del floppy.
 *
 * LE ATTESE SONO IN TEMPO REALE, NON A CONTEGGIO. E' la lezione gia'
 * pagata tre volte in questo progetto (loop di NOP dell'FDC, KBC_POLL_MAX,
 * usleep sotto il tick): un'attesa ancorata alla velocita' della CPU vale
 * tempi diversi su macchine diverse, e su hardware vero fallisce. Qui si
 * usa g_ticks, che e' il PIT.
 * ! (2/12/2026) Now the stopwatch of crono.h (TSC, or I/O reads without
 * one): g_ticks does not move with the interrupts off - inside a system
 * call - and a CD mount on an empty drive waited for ever there.
 *
 * TRAPPOLE DEL PROTOCOLLO ATA, e come sono trattate:
 *
 *  - Ritardo di 400 ns dopo aver selezionato l'unita' o scritto un
 *    comando: i registri non sono validi subito. Si ottiene leggendo
 *    QUATTRO volte lo stato alternato (0x3F6), che non consuma lo stato
 *    pendente come farebbe leggere 0x1F7.
 *  - Bus "flottante": se non c'e' nulla attaccato, lo stato legge 0xFF.
 *    Va riconosciuto PRIMA di aspettare qualunque cosa, o si aspetta a
 *    vuoto fino al timeout su ogni slot vuoto.
 *  - IDENTIFY su un ATAPI fallisce con ERR: la firma nei registri LBA
 *    mid/high (0x14/0xEB) dice che e' un lettore ottico. Va riconosciuto,
 *    altrimenti lo si scambia per un disco rotto.
 *  - Le stringhe di IDENTIFY sono a byte scambiati dentro ogni parola a
 *    16 bit. Senza de-swap il modello esce come "TSHIAB..." invece di
 *    "HITACHI...".
 *  - Il conteggio settori 0 significa 256 (LBA28) o 65536 (LBA48). Non si
 *    manda mai 0.
 *  - Con LBA48 i registri sono a due livelli: si scrive prima il byte
 *    ALTO poi quello BASSO sulla stessa porta. Invertire l'ordine da
 *    indirizzi silenziosamente sbagliati — cioe' letture della zona
 *    sbagliata del disco senza alcun errore segnalato.
 * ============================================================================= */

#include "kernel.h"
#include "ata.h"
#include "sched.h"      /* g_ticks */
#include "kmalloc.h"
#include "ahci.h"
#include "nvme.h"
#include "power.h"
#include "smp.h"      /* bkl_fai_passare: clock waits on processor 1 (0.320) */
#include "tsc.h"      /* the PIO copy yields by time (0.362) */
#include "discoirq.h"   /* the disk's interrupt (voce 194) */
#include "crono.h"    /* every wait of this file (2/12/2026) */

/* Le porte, gli offset dei registri e i bit di stato stanno in ata.h:
 * sono lo stesso bus che usa kernel/block/atapi.c, e una seconda copia
 * sarebbe una copia da tenere allineata a mano. */

/* Comandi */
#define ATA_CMD_READ_PIO        0x20
#define ATA_CMD_READ_PIO_EXT    0x24
#define ATA_CMD_WRITE_PIO       0x30
#define ATA_CMD_WRITE_PIO_EXT   0x34
#define ATA_CMD_FLUSH           0xE7
#define ATA_CMD_FLUSH_EXT       0xEA
#define ATA_CMD_IDENTIFY        0xEC
#define ATA_CMD_IDENTIFY_PACKET 0xA1    /* IDENTIFY per i dispositivi ATAPI */
#define ATA_CMD_READ_NATIVE     0xF8
#define ATA_CMD_READ_NATIVE_EXT 0x27
#define ATA_CMD_READ_DMA        0xC8
#define ATA_CMD_READ_DMA_EXT    0x25
#define ATA_CMD_WRITE_DMA       0xCA
#define ATA_CMD_WRITE_DMA_EXT   0x35

/* Scadenze reali, in millisecondi. Generose: uno spin-up puo' durare
 * secondi su un disco dell'epoca, e un timeout troppo corto si
 * presenterebbe come "disco assente". */
/* ! 30 s FOR BSY AND DMA (kernel 0.345, the user's choice of 2/11, voce 40):
 * what Linux gives every command. A broken disk is now found after 30 s
 * instead of 5; the waits yield meanwhile. */
#define ATA_TMO_BSY_MS      30000   /* attesa che il comando finisca */
#define ATA_TMO_DRQ_MS      3000    /* attesa dati pronti            */
/* ! IL DMA ASPETTA A TEMPO, E ASPETTA A LUNGO. Qui c'era un conto di GIRI —
 * duecentomila letture di porta, che il commento accanto chiamava «qualche
 * secondo» e sono meno di uno: quattro letture ISA per giro, un microsecondo
 * l'una. Un disco portatile del 2004 che ricalibra sotto sforzo, o che ritenta
 * un settore debole, sta fermo piu' di cosi'. Il 21 settembre 2026 sull'Acer
 * una lettura su circa milleottocento scadeva, sempre dopo qualche secondo di
 * lettura continua e in un punto diverso ogni volta — e il disco, provato
 * settore per settore, rispondeva da cima a fondo. Otto secondi sono la stessa
 * generosita' che gia' si da' a BSY, moltiplicata per il fatto che qui, se si
 * sbaglia, si butta via il DMA per tutta la sessione. */
#define ATA_TMO_DMA_MS      30000   /* un trasferimento DMA (0.345: era 8 s) */
#define ATA_TMO_IDENT_MS    3000
/* ! FLUSH CACHE HAS ITS OWN, LONGER DEADLINE (kernel 0.286). The disk writes
 * its whole write cache before it answers: on a real disk that can be tens
 * of seconds, and under QEMU it is the host's fdatasync of the image file.
 * With the 5 s of ATA_TMO_BSY_MS the first fsync after a 2 GB image had been
 * written on the host timed out (status 0xC0, BSY), fsync said EIO
 * (InnoDB: "fdatasync() returned 5", MariaDB stopped) and the next DMA was
 * started on a disk still busy with the flush. 30 s is what Linux's libata
 * gives a flush on its last try. */
#define ATA_TMO_FLUSH_MS    30000

/* Massimo settori per singolo comando. LBA28 usa un conteggio a 8 bit
 * (0 = 256, ma non lo usiamo), LBA48 a 16 bit. */
#define ATA_MAX_N28         255
#define ATA_MAX_N48         65535

static AtaDevice g_dev[ATA_MAX_DEVICES];
static int       g_trovati = 0;

/* Nomi brevi per l'uso interno: il resto del file era gia' scritto cosi'
 * e rinominare ogni chiamata avrebbe sporcato un diff che deve restare
 * leggibile.
 *
 * ! STANNO QUI E NON PIU' A META' FILE perche' adesso li usa anche il
 * blocco DMA qui sotto, che viene prima. Sono alias puri, senza
 * dipendenze: spostarli in alto non cambia niente per chi li usava gia'. */
#define base_io(c)      ata_base_io(c)
#define base_ctrl(c)    ata_base_ctrl(c)
#define ata_400ns(c)    ata_ritardo(c)

/* =============================================================================
 * DMA BUS MASTER — perche' esiste, e cosa NON fa
 *
 * In PIO ogni parola passa dalla CPU: `rep insw` e' una istruzione sola, ma
 * il processore resta a copiare 256 parole per settore. Con il bus master e'
 * il controller a scrivere in memoria da solo, e la CPU si limita a dire
 * dove e quanto.
 *
 * ! IL GUADAGNO SI VEDE SOPRATTUTTO SOTTO EMULAZIONE, ed e' bene dirlo
 * perche' e' il caso in cui si sviluppa: QEMU senza KVM emula ogni singola
 * `insw`, mentre un trasferimento DMA per lui e' una copia di memoria
 * dell'host. Su ferro vero il guadagno c'e' lo stesso, ma di meno.
 *
 * -----------------------------------------------------------------------------
 * ! IL KERNEL NON HA UN DRIVER PCI, E NON PUO' AVERLO QUI
 *
 * Il PCI di EX-OS e' un driver in spazio utente (drivers/pci/). Ma il
 * controller IDE serve PRIMA: il kernel legge il disco per CARICARE i
 * driver. Chiedere al driver PCI dove sia il bus master sarebbe un cerchio.
 *
 * Percio' qui sotto c'e' la lettura di configurazione PCI ridotta all'osso —
 * due porte, 0xCF8 e 0xCFC — che serve a una cosa sola: trovare la BAR4 del
 * controller IDE. Non e' un secondo driver PCI e non deve diventarlo.
 *
 * -----------------------------------------------------------------------------
 * ! SI PASSA SEMPRE DA UN BUFFER DI RIMBALZO, ANCHE QUANDO SEMBRA INUTILE
 *
 * Il controller scrive in memoria FISICA. Il buffer che arriva a ata_rw puo'
 * essere:
 *
 *   - memoria del kernel: e' identity-mapped (vedi paging_init), quindi
 *     virtuale == fisico e sarebbe usabile direttamente;
 *   - un buffer UTENTE: le sue pagine sono sparse per la RAM, e l'indirizzo
 *     virtuale non dice niente su dove stiano davvero. Darlo al controller
 *     vorrebbe dire scrivere in memoria di qualcun altro.
 *
 * Distinguere i due casi qui dentro vorrebbe dire fidarsi di chi chiama.
 * Rimbalzare sempre costa una copia in memoria — che e' comunque molto meno
 * di 256 `insw` per settore — e non ha un modo di sbagliare.
 *
 * ! IL BUFFER E' UN ARRAY STATICO, non kmalloc: cosi' sta nel BSS del
 * kernel, che e' identity-mapped e fisicamente contiguo per costruzione.
 * Un blocco dello heap potrebbe non esserlo, e il DMA non se ne accorgerebbe:
 * scriverebbe di seguito in memoria fisica leggendo pagine che appartengono
 * a qualcos'altro.
 *
 * ! ALLINEATO A 64 KB perche' una voce del PRDT NON PUO' ATTRAVERSARE un
 * confine di 64 KB. Allineandolo, i 64 KB del buffer sono esattamente una
 * voce sola e il caso di divisione non esiste.
 * ============================================================================= */

/* Registri del bus master IDE, offset dalla base letta in BAR4. Il canale
 * secondario sta 8 byte piu' avanti. */
#define BM_CMD          0x00        /* bit 0 = avvia, bit 3 = leggi          */
#define BM_STATUS       0x02        /* bit 0 = attivo, 1 = errore, 2 = irq   */
#define BM_PRDT         0x04        /* indirizzo fisico della tabella        */

#define BM_CMD_AVVIA    0x01
#define BM_CMD_LEGGI    0x08        /* dal disco verso la memoria            */
#define BM_ST_ATTIVO    0x01
#define BM_ST_ERRORE    0x02
#define BM_ST_IRQ       0x04

#define DMA_BUF_BYTE    65536u
#define DMA_MAX_SETT    (DMA_BUF_BYTE / ATA_SECTOR_SIZE)   /* 128 settori */

/* Una voce del PRDT: indirizzo fisico, quanti byte (0 = 65536), e il bit 15
 * dei flag che marca l'ultima voce. */
typedef struct {
    uint32_t indirizzo;
    uint16_t byte;
    uint16_t flags;
} __attribute__((packed)) Prd;

/* Il kernel non ha una memcpy comune: blk.c se ne scrive una uguale a questa,
 * poche righe accanto. Copiarla e' meno peggio che inventare qui una
 * dipendenza che nessuno degli altri driver di blocco ha. */
/* ! A WORD AT A TIME (0.264): a byte loop moved the 64 KB of every DMA
 * transfer one byte per iteration, twice per byte read from the disk (here
 * and in blk.c). Transfers are whole sectors; the tail loop is for safety. */
static void dma_copia(uint8_t *dst, const uint8_t *src, uint32_t n)
{
    uintptr_t parole = n / 4u;

    __asm__ __volatile__("rep movsl"
                         : "+D"(dst), "+S"(src), "+c"(parole) : : "memory");
    n &= 3u;
    while (n--) *dst++ = *src++;
}

static uint8_t  g_dma_buf[DMA_BUF_BYTE] __attribute__((aligned(65536)));
static Prd      g_prdt[1]               __attribute__((aligned(8)));
static int      g_dma_rotto = 0;        /* 1 = DMA gia' fallito: non si ritenta piu'
                                          * per il resto della sessione. Senza questo
                                          * flag ogni ata_rw() successiva riprovava il
                                          * DMA da capo — su un bus master rilevato ma
                                          * non funzionante, questo vuol dire pagare il
                                          * timeout pieno (~200000 cicli, qualche
                                          * secondo) A OGNI lettura/scrittura, per
                                          * tutta la sessione: su hardware reale con
                                          * decine di accessi al boot il sistema
                                          * sembra bloccato, anche se in realta' sta
                                          * solo avanzando a passo di lumaca. */

/* --- lettura di configurazione PCI, il minimo indispensabile -------------- */
#define PCI_ADDR    0xCF8
#define PCI_DATA    0xCFC

static uint32_t pci_leggi32(uint8_t bus, uint8_t slot, uint8_t fn, uint8_t off)
{
    uint32_t ind = 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)slot << 11)
                 | ((uint32_t)fn << 8) | (off & 0xFCu);

    port_outl(PCI_ADDR, ind);
    return port_inl(PCI_DATA);
}

static void pci_scrivi32(uint8_t bus, uint8_t slot, uint8_t fn, uint8_t off,
                         uint32_t val)
{
    uint32_t ind = 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)slot << 11)
                 | ((uint32_t)fn << 8) | (off & 0xFCu);

    port_outl(PCI_ADDR, ind);
    port_outl(PCI_DATA, val);
}

/* Cerca il controller IDE (classe 01, sottoclasse 01), ne prende la BAR4 e
 * accende il bus master. Rende 0 se non c'e' niente da usare.
 *
 * ! SENZA IL BIT DI BUS MASTER NEL REGISTRO COMANDI il controller non puo'
 * scrivere in memoria: la tabella la legge, il trasferimento non parte, e lo
 * stato non dice «manca il permesso» — dice solo che non e' successo niente.
 * Su QEMU il bit e' spesso gia' acceso, il che rende la dimenticanza
 * invisibile proprio dove si prova. */
/* =============================================================================
 * I CANALI — i due di sempre, piu' quelli dei controller «nativi» (7 ottobre
 * 2026)
 *
 * Un canale IDE e' tre numeri: dove stanno i registri dei comandi, dove sta
 * quello di controllo, dove sta il suo bus master. Per quarant'anni i primi
 * due sono stati 0x1F0/0x3F6 e 0x170/0x376, e questo file li aveva scritti
 * dentro. Ma un controller PCI puo' dichiararsi in MODO NATIVO: le porte non
 * sono quelle, sono dove il BIOS ha messo i suoi BAR (0 e 1 il primo canale,
 * 2 e 3 il secondo, 4 il bus master). E' cosi' che si presentano quasi tutti
 * i controller SATA quando non sono in AHCI: sulla scheda NVIDIA MCP73 da cui
 * e' nato questo lavoro il disco sta a 0xd480, e a 0x1F0 c'e' solo il vecchio
 * connettore PATA — vuoto. Il kernel guardava li', e il disco non c'era.
 *
 * ! I REGISTRI SONO GLI STESSI, cambia solo dove stanno: tutto il resto del
 * file — IDENTIFY, PIO, DMA, i reset — passa gia' da ata_base_io() e
 * ata_base_ctrl(), e non ha dovuto sapere niente.
 *
 * ! IL REGISTRO DI CONTROLLO DI UN CANALE NATIVO STA A BAR + 2: il blocco di
 * controllo e' di quattro porte e quella buona e' la terza. Sui canali di
 * sempre 0x3F6 e' gia' «0x3F4 + 2», solo che nessuno lo scrive cosi'.
 * ============================================================================= */
typedef struct {
    uint16_t io;        /* i registri dei comandi (otto porte) */
    uint16_t ctl;       /* stato alternato / controllo */
    uint16_t bm;        /* il suo bus master, 0 = questo canale va in PIO */
    uint8_t  irq;       /* 14, 15, or the PCI line in native mode; 0 = none (voce 194) */
} AtaCanale;

static AtaCanale g_can[ATA_MAX_CANALI] = {
    { ATA_PRIMARY_IO,   ATA_PRIMARY_CTRL,   0, 0 },
    { ATA_SECONDARY_IO, ATA_SECONDARY_CTRL, 0, 0 },
};
static int g_n_can = 2;

static void canale_nativo(uint32_t bar_io, uint32_t bar_ctl, uint16_t bm,
                          unsigned bus, unsigned slot, unsigned fn)
{
    if (!(bar_io & 1u) || !(bar_ctl & 1u)) return;      /* non sono porte */
    bar_io &= 0xFFFCu; bar_ctl &= 0xFFFCu;
    if (bar_io == 0 || bar_ctl == 0) return;
    if (g_n_can >= ATA_MAX_CANALI) {
        klog(LOG_WARN, "ATA: troppi canali: quello a 0x%04x (PCI %u:%u.%u) resta fuori",
             bar_io, bus, slot, fn);
        return;
    }
    /* ! I CANALI NATIVI VANNO IN PIO, PER ORA (7 ottobre 2026). Sul primo
     * controller vero su cui sono stati provati — SATA NVIDIA MCP73 — il
     * disco si riconosce, ma ogni trasferimento DMA lo lascia occupato per
     * sempre: il bus master a BAR4 dice «finito» senza aver mosso un byte.
     * Il perche' non si sa ancora (su quei chipset il DMA vero passa
     * dall'AHCI); in PIO i registri sono gli stessi di IDENTIFY, che la'
     * funziona. Piu' lento, ma legge e scrive. Il bus master trovato si dice
     * nel log e non si usa. */
    (void)bm;
    g_can[g_n_can].io  = (uint16_t)bar_io;
    g_can[g_n_can].ctl = (uint16_t)(bar_ctl + 2);
    g_can[g_n_can].bm  = 0;
    klog(LOG_INFO, "ATA: canale nativo %d a 0x%04x/0x%04x, in PIO (bus master 0x%04x "
         "non usato; PCI %u:%u.%u)", g_n_can, bar_io, bar_ctl + 2, bm, bus, slot, fn);
    g_n_can++;
}

/* Cerca sul PCI i controller di dischi che parlano IDE: classe 01.01 (IDE),
 * e 01.04 (RAID) o 01.06 (SATA) quando NON sono in AHCI — in quel caso i
 * registri IDE non rispondono, e serve un altro driver.
 *
 * Per ciascuno: i canali in modo compatibile sono quelli di sempre, e gli si
 * da' il bus master; quelli in modo nativo si aggiungono all'elenco. Il byte
 * dell'interfaccia lo dice per la classe IDE (bit 0 il primo canale, bit 2 il
 * secondo); per RAID e SATA contano i BAR: se ci sono porte, sono native. */
static void ata_cerca_controller(void)
{
    uint16_t bus, slot, fn;
    int      trovato_bm = 0;

    for (bus = 0; bus < 256; bus++) {
        for (slot = 0; slot < 32; slot++) {
            for (fn = 0; fn < 8; fn++) {
                uint8_t  b = (uint8_t)bus, sl = (uint8_t)slot, f = (uint8_t)fn;
                uint32_t id = pci_leggi32(b, sl, f, 0x00);
                uint32_t classe, cmd, bar[5], bm;
                uint8_t  sotto, interf;
                int      nat1, nat2, k;

                if ((id & 0xFFFFu) == 0xFFFFu) continue;  /* niente qui */

                classe = pci_leggi32(b, sl, f, 0x08);
                if ((classe >> 24) != 0x01u) continue;    /* non e' un disco */
                sotto  = (uint8_t)(classe >> 16);
                interf = (uint8_t)(classe >> 8);
                if (sotto != 0x01 && sotto != 0x04 && sotto != 0x06) continue;
                if (sotto != 0x01 && interf == 0x01) {
                    klog(LOG_INFO, "ATA: controller AHCI in PCI %u:%u.%u: non e' "
                         "di questo driver", bus, slot, fn);
                    continue;
                }

                for (k = 0; k < 5; k++)
                    bar[k] = pci_leggi32(b, sl, f, (uint8_t)(0x10 + k * 4));
                bm = (bar[4] & 1u) ? (bar[4] & 0xFFFCu) : 0;

                if (sotto == 0x01) {
                    nat1 = (interf & 0x01) != 0;
                    nat2 = (interf & 0x04) != 0;
                } else {
                    nat1 = (bar[0] & 1u) && (bar[0] & 0xFFFCu);
                    nat2 = (bar[2] & 1u) && (bar[2] & 0xFFFCu);
                    if (!nat1 && !nat2) continue;         /* niente porte IDE */
                }

                /* Le porte e il bus master devono essere accesi. */
                cmd = pci_leggi32(b, sl, f, 0x04);
                if ((cmd & 0x0005u) != 0x0005u)
                    pci_scrivi32(b, sl, f, 0x04, cmd | 0x0005u);

                if (nat1) {
                    canale_nativo(bar[0], bar[1], (uint16_t)bm, bus, slot, fn);
                } else if (bm && g_can[0].bm == 0) {
                    g_can[0].bm = (uint16_t)bm;
                    trovato_bm  = 1;
                    klog(LOG_INFO, "ATA: bus master IDE a 0x%04x (PCI %u:%u.%u)",
                         (uint16_t)bm, bus, slot, fn);
                }
                if (nat2) {
                    canale_nativo(bar[2], bar[3], (uint16_t)(bm ? bm + 8 : 0),
                                  bus, slot, fn);
                } else if (bm && g_can[1].bm == 0) {
                    g_can[1].bm = (uint16_t)(bm + 8);
                }
            }
        }
    }
    if (!trovato_bm && g_n_can == 2)
        klog(LOG_INFO, "ATA: nessun bus master IDE sul PCI, si resta in PIO");
}

/* Un trasferimento DMA di al massimo DMA_MAX_SETT settori, dal/nel buffer di
 * rimbalzo. Rende 0, -1 se qualcosa non ha funzionato.
 *
 * ! SI ASPETTA GUARDANDO IL REGISTRO, NON UN INTERRUPT. Legare il DMA
 * all'IRQ 14 vorrebbe dire toccare la catena degli interrupt in un driver
 * che il kernel usa PRIMA che quella catena sia completa — e un
 * trasferimento che non si sveglia e' un avvio che si ferma senza dire
 * niente. Con l'attesa attiva il controller fa comunque tutto il lavoro di
 * copia: e' quello il guadagno, non il non-attendere.
 */
static void ata_cedi(uint32_t *giri);                /* see below (0.285) */

/* The control register for a command whose end we sleep on: the interrupt
 * on where the line is open, off as always elsewhere. */
static uint8_t ata_nien(int canale)
{
    disco_irq_prepara(g_can[canale].irq);
    return disco_irq_linea(g_can[canale].irq) ? 0 : ATA_CTRL_NIEN;
}

/* Is it this channel asking? The bus master latches INTRQ in its status;
 * reading the disk's status lowers it. ! THE ERROR BIT STAYS: writing 1 clears
 * it, and ata_dma_blocco has not read it yet. */
static int ata_servi(int canale)
{
    uint16_t bm = g_can[canale].bm;
    uint8_t  st = port_inb(bm + BM_STATUS);

    if (st == 0xFF || !(st & BM_ST_IRQ)) return 0;
    (void)port_inb(base_io(canale) + ATA_REG_STATUS);
    port_outb(bm + BM_STATUS, (uint8_t)((st & 0x60u) | BM_ST_IRQ));
    return 1;
}
static int ata_servi0(void) { return ata_servi(0); }
static int ata_servi1(void) { return ata_servi(1); }
static int ata_servi2(void) { return ata_servi(2); }
static int ata_servi3(void) { return ata_servi(3); }

/* The channels with a bus master and something on them: called once, before
 * disco_irq_avvia. */
void ata_irq_prepara(void)
{
    static const DiscoServi servi[] = { ata_servi0, ata_servi1, ata_servi2, ata_servi3 };
    static const char *const nome[] = { "IDE 0", "IDE 1", "IDE 2", "IDE 3" };
    int c, i;

    for (c = 0; c < g_n_can && c < 4; c++) {
        int uso = 0;

        for (i = 0; i < ATA_MAX_DEVICES; i++) {
            const AtaDevice *d = ata_get_device(i);
            if (d != NULL && d->presente && !d->ahci && !d->nvme && d->canale == c && d->tipo == ATA_TYPE_ATA) uso = 1;
        }
        if (!uso || g_can[c].bm == 0) continue;
        if (g_can[c].irq == 0 && c < 2) g_can[c].irq = (uint8_t)(14 + c);
        if (disco_irq_aggiungi(g_can[c].irq, servi[c], nome[c]) != 0) g_can[c].irq = 0;
    }
}
static int  ata_attendi_non_bsy_cedendo(int canale, uint32_t timeout_ms);

static int ata_dma_blocco(int canale, int unita, uint64_t lba, uint32_t n,
                          int usa48, int scrivi)
{
    uint16_t io = base_io(canale);
    uint16_t bm = g_can[canale].bm;
    Cronometro cr_dma;
    uint8_t  st;
    uint32_t giri = 0;

    if (n == 0 || n > DMA_MAX_SETT) return -1;

    /* La tabella: una voce sola, tutta il trasferimento, ultima della lista.
     * `byte` a 0 significherebbe 65536 — e con n = DMA_MAX_SETT e' proprio
     * quello che serve, quindi il troncamento a 16 bit fa la cosa giusta. */
    g_prdt[0].indirizzo = (uint32_t)(uintptr_t)g_dma_buf;
    g_prdt[0].byte      = (uint16_t)(n * ATA_SECTOR_SIZE);
    g_prdt[0].flags     = 0x8000u;

    /* Fermo, poi pulisco errore e irq scrivendoci sopra 1: sono bit che si
     * azzerano scrivendo, e lasciarli sporchi fa sembrare fallito il
     * trasferimento successivo. */
    port_outb(bm + BM_CMD, 0);
    port_outb(bm + BM_STATUS,
              (uint8_t)(port_inb(bm + BM_STATUS) | BM_ST_ERRORE | BM_ST_IRQ));
    port_outl(bm + BM_PRDT, (uint32_t)(uintptr_t)g_prdt);
    port_outb(bm + BM_CMD, (uint8_t)(scrivi ? 0 : BM_CMD_LEGGI));

    /* Il comando al disco, esattamente come in PIO ma con l'opcode DMA. */
    port_outb(base_ctrl(canale), ata_nien(canale));

    if (usa48) {
        port_outb(io + ATA_REG_DRIVE, (uint8_t)(0x40 | (unita ? 0x10 : 0)));
        ata_400ns(canale);
        port_outb(io + ATA_REG_SECCOUNT, (uint8_t)((n >> 8) & 0xFF));
        port_outb(io + ATA_REG_LBA0,     (uint8_t)((lba >> 24) & 0xFF));
        port_outb(io + ATA_REG_LBA1,     (uint8_t)((lba >> 32) & 0xFF));
        port_outb(io + ATA_REG_LBA2,     (uint8_t)((lba >> 40) & 0xFF));
        port_outb(io + ATA_REG_SECCOUNT, (uint8_t)(n & 0xFF));
        port_outb(io + ATA_REG_LBA0,     (uint8_t)(lba & 0xFF));
        port_outb(io + ATA_REG_LBA1,     (uint8_t)((lba >> 8) & 0xFF));
        port_outb(io + ATA_REG_LBA2,     (uint8_t)((lba >> 16) & 0xFF));
        port_outb(io + ATA_REG_COMMAND,
                  scrivi ? ATA_CMD_WRITE_DMA_EXT : ATA_CMD_READ_DMA_EXT);
    } else {
        port_outb(io + ATA_REG_DRIVE,
                  (uint8_t)(0xE0 | (unita ? 0x10 : 0) | ((lba >> 24) & 0x0F)));
        ata_400ns(canale);
        port_outb(io + ATA_REG_SECCOUNT, (uint8_t)n);
        port_outb(io + ATA_REG_LBA0, (uint8_t)(lba & 0xFF));
        port_outb(io + ATA_REG_LBA1, (uint8_t)((lba >> 8) & 0xFF));
        port_outb(io + ATA_REG_LBA2, (uint8_t)((lba >> 16) & 0xFF));
        port_outb(io + ATA_REG_COMMAND,
                  scrivi ? ATA_CMD_WRITE_DMA : ATA_CMD_READ_DMA);
    }

    ata_400ns(canale);

    /* Adesso si accende il motore: prima del comando non avrebbe niente da
     * trasferire, dopo il comando il disco aspetta noi. */
    port_outb(bm + BM_CMD,
              (uint8_t)((scrivi ? 0 : BM_CMD_LEGGI) | BM_CMD_AVVIA));

    crono_via(&cr_dma);

    for (;;) {
        st = port_inb(bm + BM_STATUS);

        if (st & BM_ST_ERRORE) break;
        /* Finito: il bit ATTIVO cade. L'IRQ si alza anche quando il
         * trasferimento e' andato bene, quindi da solo non basta a dire
         * «finito» — ma la coppia (non piu' attivo) e' il segnale buono. */
        if (!(st & BM_ST_ATTIVO)) break;

        /* ============================================================
         * ! QUI NON SI GUARDA LO STATO DEL DISCO, E VA SPIEGATO PERCHE'.
         *
         * Il 21 settembre 2026 ci si e' provato: se il disco alza ERR e abbassa
         * BSY, ragionava il codice, ha abortito il trasferimento e aspettare la
         * scadenza e' tempo buttato. In QEMU filava. Sulla macchina vera OGNI
         * LETTURA FALLIVA, dal settore 0: appena dopo il comando il registro di
         * stato non e' ancora quello di QUESTO comando — c'e' una finestra in
         * cui si legge lo stato di prima — e il controllo scattava sempre.
         *
         * ! UN GUASTO CHE SI VEDE SOLO SUL FERRO E NON IN QEMU E' LA REGOLA DI
         * QUESTO FILE, non l'eccezione: l'emulatore risponde subito e a
         * comando, il silicio no. Se si riprova, il controllo va fatto DOPO
         * aver visto BSY salire almeno una volta — cioe' dopo che il disco ha
         * davvero preso il comando — e provato la' prima che qui.
         *
         * Quel che il disco ha da dire lo si chiede DOPO il ciclo, dove si e'
         * sempre fatto, e nella scadenza qui sotto, che adesso lo stampa.
         * ============================================================ */

        /* ! A TEMPO, COME OGNI ALTRA ATTESA DI QUESTO FILE, e non a giri:
         * quanto valga un giro dipende da quanto e' lento il bus, cioe' la
         * scadenza cambiava da macchina a macchina senza che nessuno lo
         * dicesse. Vedi ATA_TMO_DMA_MS. */
        if (crono_ms(&cr_dma) > ATA_TMO_DMA_MS) {
            /* ! E SI STAMPA ANCHE COSA DICE IL DISCO, perche' «fermo» da solo
             * non distingue un disco che sta ancora lavorando (BSY alto) da uno
             * che ha gia' risposto di no (ERR) da uno che non c'e' piu' (0xFF).
             * Sono tre diagnosi diverse e costano una lettura di porta. */
            uint8_t sd  = port_inb(base_ctrl(canale));
            uint8_t err = port_inb(io + ATA_REG_ERROR);

            klog(LOG_ERROR, "ATA: DMA fermo a lba=%u dopo %u ms "
                 "(disco: stato=0x%02x errore=0x%02x, bm=0x%02x)",
                 (uint32_t)lba, ATA_TMO_DMA_MS, sd, err, st);
            port_outb(bm + BM_CMD, 0);
            /* ! E IL CANALE VA RIMESSO IN PIEDI PRIMA DI TORNARE: senza, il
             * disco resta BSY e il ripiego in PIO scade su ogni settore.
             * Vedi ata_reset_canale(). */
            ata_reset_canale(canale);

            /* =============================================================
             * ! BSY ANCORA ALTO DOPO OTTO SECONDI VUOL DIRE «QUEL SETTORE»,
             * NON «QUESTO CANALE», e stavolta il numero c'e'.
             *
             * Misurato sull'Acer il 21 settembre 2026: stato=0xd0 — BSY e
             * DRDY, ERR a zero. Il disco non ha rifiutato: sta ancora
             * grattando su quel settore, e lo fa da otto secondi. Nessun disco
             * sano impiega otto secondi a leggere 32 KB; quello che ci mette
             * tanto sta ritentando sul suo supporto, cioe' e' il SUPPORTO.
             *
             * Il canale, dopo il reset, e' sano — e infatti il blocco dopo si
             * legge. Percio' non si degrada la sessione: si dice che QUEL
             * blocco non e' tornato e si va avanti in DMA. Prima, invece, si
             * spegneva il DMA per tutta la sessione e si ripiegava in PIO, che
             * su quegli stessi settori scade a sua volta — un disco da 57 GB
             * letto alla velocita' del 1994 per colpa di una manciata di
             * settori.
             *
             * ! E QUESTO CONTROLLO E' AL SICURO DALL'ERRORE DI PRIMA: scatta
             * DOPO la scadenza, cioe' dopo otto secondi, quando il disco il
             * comando l'ha preso da un pezzo. Quello ritirato stamattina
             * guardava lo stato appena dato il comando, quando il registro
             * ancora racconta il comando di prima.
             * ============================================================= */
            if (sd != 0xFF && (sd & ATA_SR_BSY)) return -2;
            return -1;
        }
        ata_400ns(canale);
        ata_cedi(&giri);        /* the disk is copying: let others run */
    }

    port_outb(bm + BM_CMD, 0);
    port_outb(bm + BM_STATUS,
              (uint8_t)(port_inb(bm + BM_STATUS) | BM_ST_ERRORE | BM_ST_IRQ));

    if (st & BM_ST_ERRORE) {
        klog(LOG_ERROR, "ATA: DMA errore del bus master a lba=%u",
             (uint32_t)lba);
        ata_reset_canale(canale);
        return -1;
    }

    /* ! E POI SI GUARDA ANCHE IL DISCO. Il bus master dice se la COPIA e'
     * andata; se il disco ha trovato un settore illeggibile lo dice lui, con
     * ERR nel proprio registro di stato, e il bus master puo' non
     * accorgersene. Fidarsi di uno solo dei due vuol dire restituire dati
     * sbagliati senza errore. */
    {
        int s = ata_attendi_non_bsy_cedendo(canale, ATA_TMO_BSY_MS);

        if (s < 0 || ((uint8_t)s & (ATA_SR_ERR | ATA_SR_DF))) {
            klog(LOG_ERROR, "ATA: DMA, il disco segnala errore a lba=%u "
                 "(stato=0x%02x)", (uint32_t)lba, (uint8_t)s);
            /* ! UN DISCO RIMASTO OCCUPATO VA RESETTATO, O NON SI RIPRENDE PIU'
             * (7 ottobre 2026, dal PC vero col controller SATA NVIDIA). Il
             * bus master dice «finito» ma il disco resta in BSY (stato 0xd0):
             * il comando DMA non e' mai partito davvero, e lui aspetta ancora.
             * Senza reset anche il PIO che viene dopo trova il disco occupato,
             * e ogni lettura finisce in un «timeout BSY» a un settore diverso. */
            if (s < 0) ata_reset_canale(canale);
            return -1;
        }
    }

    return 0;
}

/* =============================================================================
 * Helper di basso livello
 * ============================================================================= */

uint16_t ata_base_io(int canale)
{
    return (canale >= 0 && canale < g_n_can) ? g_can[canale].io : ATA_PRIMARY_IO;
}

uint16_t ata_base_ctrl(int canale)
{
    return (canale >= 0 && canale < g_n_can) ? g_can[canale].ctl : ATA_PRIMARY_CTRL;
}

/* =============================================================================
 * ! DOPO UN COMANDO SCADUTO IL CANALE SI RESETTA, E PRIMA NON SI FACEVA.
 *
 * Un comando che scade lascia il disco con BSY alto e un trasferimento a
 * meta': ogni comando dopo trova 0xD0 — BSY piu' DRDY — e scade a sua volta.
 * Il sintomo non e' «un settore illeggibile», e' «da quel momento il disco non
 * si legge piu'», e somiglia tutto a un disco rotto.
 *
 * Visto sull'Acer il 21 settembre 2026: UN timeout del DMA a lba=1787906, e da
 * li' in poi ogni lettura PIO scaduta con stato 0xD0, con chkdsk che trovava
 * errori dappertutto su un filesystem che il sistema installato legge tutti i
 * giorni. Un guasto solo, moltiplicato per ogni richiesta successiva.
 *
 * Il ripristino e' quello dello standard: SRST alto per almeno 5 microsecondi,
 * poi basso, poi si aspetta che BSY cada.
 *
 * ! L'ATTESA SI FA A LETTURE DI PORTA, NON COL PIT. Questa funzione la chiama
 * anche chi gira a interrupt spenti: un'attesa ancorata a g_ticks li' non
 * finirebbe mai, e il rimedio sarebbe peggio del guasto.
 *
 * ! E DOPO UN RESET IL DISCO SELEZIONATO E' IL PRIMO. Non e' un problema qui —
 * ogni comando riscrive il registro DRIVE prima di partire — ma chi
 * aggiungesse un comando che si fida della selezione precedente lo scoprirebbe
 * nel modo peggiore.
 * ============================================================================= */
void ata_reset_canale(int canale)
{
    uint16_t ctl = ata_base_ctrl(canale);
    int      i;

    port_outb(ctl, (uint8_t)(ATA_CTRL_NIEN | ATA_CTRL_SRST));
    for (i = 0; i < 40; i++) ata_ritardo(canale);      /* >= 5 us */

    port_outb(ctl, ATA_CTRL_NIEN);
    disco_irq_prepara(0);
    for (i = 0; i < 5000; i++) ata_ritardo(canale);    /* i 2 ms dello standard */

    ata_attendi_non_bsy_cedendo(canale, ATA_TMO_BSY_MS);  /* 30 s: yield */
}

/* Ritardo di ~400 ns: quattro letture dello stato ALTERNATO.
 * Va letto 0x3F6 e non 0x1F7 perche' lo stato alternato non ha effetti
 * collaterali, mentre leggere il registro di stato normale azzera
 * l'interrupt pendente. */
void ata_ritardo(int canale)
{
    uint16_t c = ata_base_ctrl(canale);
    port_inb(c); port_inb(c); port_inb(c); port_inb(c);
}

/* Attesa in millisecondi ancorata al PIT. Serve ai lettori ottici, che
 * dopo l'inserimento di un disco rispondono "non ancora pronto" per
 * qualche secondo e vanno risondati a intervalli, non a raffica. */
void ata_attesa_ms(uint32_t ms)
{
    Cronometro c;

    /* ! NOT g_ticks (2/12/2026): with the interrupts off it never moved and
     * the 250 ms of an empty CD drive lasted for ever */
    crono_via(&c);
    while (crono_ms(&c) < ms) bkl_fai_passare();
}

/* Aspetta che BSY si abbassi, entro una scadenza REALE.
 * Ritorna lo stato letto, o -1 su timeout. */
/* =============================================================================
 * ata_cedi - the disk is still working: let the other threads run (0.285)
 *
 * The waits of this file read the status register in a loop (polling: see
 * the top of the file for why not IRQ 14). On one CPU every microsecond of
 * that loop was taken from everyone: while the disk wrote a 32 KB run or
 * emptied its cache (a FLUSH CACHE costs the host an fdatasync), no other
 * thread of the system ran. Measured on 28 October 2026, MariaDB with a
 * flush at every commit: 343 statements/s against Linux's 1764 (voce 34).
 *
 * After ATA_GIRI_PRIMA_DI_CEDERE readings the waiting thread yields: the
 * others run, the scheduler comes back to it, it reads the register again.
 * The disk lock stays held, so whoever wants the disk queues on it as
 * before; the deadlines are in ticks, not in rounds, so they do not change.
 * ! ONLY WITH A PROCESS: at boot (no current process) there is no one to
 * yield to, and the loop spins as it always did.
 * ============================================================================= */
#define ATA_GIRI_PRIMA_DI_CEDERE 64u
#define ATA_PIO_SETT_CEDI        8u     /* without a TSC: 4 KB, about 0.35 ms on the .253 */
#define ATA_PIO_US_CEDI          1000u  /* with one: every millisecond of copy (0.362) */

static void ata_cedi(uint32_t *giri)
{
    if (++*giri < (disco_irq_atteso() ? DISCO_GIRI_IRQ : ATA_GIRI_PRIMA_DI_CEDERE)) return;
    if (disco_irq_dormi()) return;                      /* until the interrupt (voce 194) */
    if (proc_get_current() != NULL) sched_yield();
}

/* The BSY timeout, said with what it takes to find out who and why: the
 * milliseconds really waited, the caller (addr2line on kernel-intero.elf),
 * the pid running and the disk lock's holder. 17/11 (voce 70): the same
 * "timeout BSY" with 5 s and with 30 s - was it a slow disk or a command
 * that would never end? The message could not tell. */
static uint32_t ata_detentore_ora(void);
static void ata_tmo_bsy_dici(int canale, uint8_t st, uint32_t ms, void *chi)
{
    Process *p = proc_get_current();

    klog(LOG_ERROR, "ATA: timeout BSY sul canale %d (stato=0x%02x) dopo %u ms, "
                    "chiamato da %x, pid %u, disco preso da %u",
         canale, st, ms, (uint32_t)(uintptr_t)chi,
         p != NULL ? p->pid : 0u, ata_detentore_ora());
}

/* ata_attendi_non_bsy, yielding while it waits: for the commands that take
 * the disk's time (end of a DMA run, FLUSH CACHE). */
static int ata_attendi_non_bsy_cedendo(int canale, uint32_t timeout_ms)
{
    uint16_t   io    = base_io(canale);
    Cronometro c;
    uint32_t   giri  = 0, ms;
    uint8_t    st;

    crono_via(&c);
    for (;;) {
        st = port_inb(io + ATA_REG_STATUS);
        if (st == 0xFF) return -1;
        if (!(st & ATA_SR_BSY)) return (int)st;
        if ((ms = crono_ms(&c)) > timeout_ms) {
            ata_tmo_bsy_dici(canale, st, ms, __builtin_return_address(0));
            return -1;
        }
        ata_cedi(&giri);
    }
}

int ata_attendi_non_bsy(int canale, uint32_t timeout_ms)
{
    uint16_t   io    = base_io(canale);
    Cronometro c;
    uint32_t   ms;
    uint8_t    st;

    crono_via(&c);
    for (;;) {
        st = port_inb(io + ATA_REG_STATUS);

        /* Bus flottante: nessun dispositivo. Non ha senso attendere. */
        if (st == 0xFF) return -1;

        if (!(st & ATA_SR_BSY)) return (int)st;

        if ((ms = crono_ms(&c)) > timeout_ms) {
            ata_tmo_bsy_dici(canale, st, ms, __builtin_return_address(0));
            return -1;
        }
    }
}

/* Aspetta DRQ (dati pronti) dopo che BSY si e' abbassato, SENZA stampare
 * nulla. Ritorna 0, -1 su timeout o bus assente, -2 se il dispositivo ha
 * alzato ERR/DF. Vedi ata.h per il motivo per cui la variante muta e'
 * quella di base: su ATAPI un ERR e' spesso "vassoio vuoto", cioe' una
 * risposta, non un guasto. */
int ata_attendi_drq_muto(int canale, uint32_t timeout_ms, uint8_t *stato_out)
{
    uint16_t   io   = base_io(canale);
    Cronometro c;
    uint32_t   giri = 0;
    /* ! THE SEEK OF A PIO READ IS WAITED YIELDING (kernel 0.360, voce 117),
     * as the end of a run already was: BSY stays up milliseconds per
     * command, and spinning here kept the kernel's lock and the processor
     * from everyone. Only with interrupts on (sched_yield turns them on). */
    int      cede = (read_eflags() & 0x200u) != 0;

    crono_via(&c);
    for (;;) {
        uint8_t st = port_inb(io + ATA_REG_STATUS);

        if (stato_out) *stato_out = st;

        if (st == 0xFF) return -1;

        /* ! WHILE BSY IS SET THE OTHER STATUS BITS MEAN NOTHING (ATA spec),
         * and they are not always zero: on the user's MCP77 laptop the status
         * read 0xd1 - BSY with an ERR left over from the READ NATIVE MAX the
         * disk had just refused (error 0x04). Looking at ERR first, the next
         * command - the boot-time read of the partition table - "failed" at
         * its first status read, the disk was registered with no partitions
         * and a system installed on it found no root (14 October 2026). */
        if (st & ATA_SR_BSY) {
            if (crono_ms(&c) > timeout_ms) return -1;
            if (cede) ata_cedi(&giri);
            continue;
        }

        /* ERR e DF vanno controllati PRIMA di DRQ: un comando fallito
         * puo' non alzare mai DRQ, e aspettarlo significherebbe restare
         * fino al timeout invece di riportare subito l'errore vero. */
        if (st & (ATA_SR_ERR | ATA_SR_DF)) return -2;

        if (!(st & ATA_SR_BSY) && (st & ATA_SR_DRQ)) return 0;

        if (crono_ms(&c) > timeout_ms) return -1;
    }
}

int ata_attendi_drq(int canale, uint32_t timeout_ms)
{
    uint8_t st = 0;
    int     r  = ata_attendi_drq_muto(canale, timeout_ms, &st);

    if (r == -2) {
        uint8_t err = port_inb(base_io(canale) + ATA_REG_ERROR);
        klog(LOG_ERROR, "ATA: errore canale %d (stato=0x%02x errore=0x%02x)",
             canale, st, err);
        return -1;
    }
    if (r == -1 && st != 0xFF) {
        klog(LOG_ERROR, "ATA: timeout DRQ sul canale %d (stato=0x%02x)",
             canale, st);
    }
    return (r < 0) ? -1 : 0;
}

/* Seleziona master/slave. Il ritardo dopo la selezione non e' opzionale:
 * i registri dell'unita' appena selezionata non sono validi prima. */
void ata_seleziona(int canale, int unita, uint8_t testa_o_lba)
{
    uint16_t io = base_io(canale);
    port_outb(io + ATA_REG_DRIVE,
              (uint8_t)(0xA0 | (unita ? 0x10 : 0x00) | (testa_o_lba & 0x0F)));
    ata_400ns(canale);
}

/* Copia una stringa IDENTIFY de-swappando i byte dentro ogni parola. */
static void ata_stringa(const uint16_t *id, int prima_parola, int n_parole,
                        char *out)
{
    int i;
    int j = 0;

    for (i = 0; i < n_parole; i++) {
        uint16_t w = id[prima_parola + i];
        out[j++] = (char)((w >> 8) & 0xFF);
        out[j++] = (char)(w & 0xFF);
    }
    out[j] = '\0';

    /* Toglie gli spazi finali: IDENTIFY riempie con spazi, non con NUL. */
    while (j > 0 && (out[j - 1] == ' ' || out[j - 1] == '\0')) {
        out[--j] = '\0';
    }
}

/* =============================================================================
 * READ NATIVE MAX ADDRESS — la capacita' di fabbrica
 *
 * E' il comando che smaschera lo spazio nascosto. Ritorna l'LBA PIU' ALTO
 * indirizzabile, quindi il numero di settori e' quel valore + 1 — un
 * fuori-di-uno qui significherebbe sbagliare di un settore la dimensione
 * del disco, ed e' esattamente il genere di errore che in un programma di
 * partizionamento si paga caro.
 * ============================================================================= */
static uint64_t ata_native_max(int canale, int unita, int lba48)
{
    uint16_t io = base_io(canale);
    int      st;

    if (lba48) {
        ata_seleziona(canale, unita, 0);
        port_outb(io + ATA_REG_DRIVE, (uint8_t)(0x40 | (unita ? 0x10 : 0)));
        ata_400ns(canale);
        port_outb(io + ATA_REG_COMMAND, ATA_CMD_READ_NATIVE_EXT);
    } else {
        port_outb(io + ATA_REG_DRIVE, (uint8_t)(0xE0 | (unita ? 0x10 : 0)));
        ata_400ns(canale);
        port_outb(io + ATA_REG_COMMAND, ATA_CMD_READ_NATIVE);
    }

    ata_400ns(canale);
    st = ata_attendi_non_bsy(canale, ATA_TMO_BSY_MS);

    /* Non tutti i dischi supportano questo comando: se fallisce si
     * ritorna 0 e il chiamante usa la sola IDENTIFY. Non e' un errore
     * fatale, e' un'informazione che non si e' potuta ottenere. */
    if (st < 0 || ((uint8_t)st & (ATA_SR_ERR | ATA_SR_DF))) return 0;

    if (lba48) {
        uint64_t lo, hi;
        /* Il registro va letto due volte: prima il byte basso, poi
         * riletto con HOB=1 nel registro di controllo per quello alto. */
        lo  = (uint64_t)port_inb(io + ATA_REG_LBA0);
        lo |= (uint64_t)port_inb(io + ATA_REG_LBA1) << 8;
        lo |= (uint64_t)port_inb(io + ATA_REG_LBA2) << 16;

        port_outb(base_ctrl(canale), 0x80 | ATA_CTRL_NIEN);   /* HOB=1 */
        ata_400ns(canale);
        hi  = (uint64_t)port_inb(io + ATA_REG_LBA0) << 24;
        hi |= (uint64_t)port_inb(io + ATA_REG_LBA1) << 32;
        hi |= (uint64_t)port_inb(io + ATA_REG_LBA2) << 40;
        port_outb(base_ctrl(canale), ATA_CTRL_NIEN);          /* HOB=0 */

        return (lo | hi) + 1;
    } else {
        uint32_t lba;
        lba  = (uint32_t)port_inb(io + ATA_REG_LBA0);
        lba |= (uint32_t)port_inb(io + ATA_REG_LBA1) << 8;
        lba |= (uint32_t)port_inb(io + ATA_REG_LBA2) << 16;
        lba |= (uint32_t)(port_inb(io + ATA_REG_DRIVE) & 0x0F) << 24;
        return (uint64_t)lba + 1;
    }
}

/* =============================================================================
 * Rilevamento di una singola unita'
 * ============================================================================= */
static void ata_rileva(int idx, int canale, int unita)
{
    uint16_t   io = base_io(canale);
    AtaDevice *d  = &g_dev[idx];
    uint16_t   id[256];
    int        st, i;
    uint8_t    cl, ch;

    d->presente = 0;
    d->tipo     = ATA_TYPE_NONE;
    d->canale   = (uint8_t)canale;
    d->unita    = (uint8_t)unita;

    /* Interrupt del dispositivo disabilitati: si lavora in polling. */
    port_outb(base_ctrl(canale), ATA_CTRL_NIEN);
    disco_irq_prepara(0);

    ata_seleziona(canale, unita, 0);

    /* Bus flottante: slot vuoto, si esce subito senza aspettare nulla. */
    st = port_inb(io + ATA_REG_STATUS);
    if (st == 0xFF || st == 0x00) return;

    /* Azzera i registri prima di IDENTIFY: alcuni dispositivi rispondono
     * male se contengono residui di un comando precedente. */
    port_outb(io + ATA_REG_SECCOUNT, 0);
    port_outb(io + ATA_REG_LBA0, 0);
    port_outb(io + ATA_REG_LBA1, 0);
    port_outb(io + ATA_REG_LBA2, 0);

    port_outb(io + ATA_REG_COMMAND, ATA_CMD_IDENTIFY);
    ata_400ns(canale);

    st = port_inb(io + ATA_REG_STATUS);
    if (st == 0) return;    /* niente qui */

    if (ata_attendi_non_bsy(canale, ATA_TMO_IDENT_MS) < 0) return;

    /* Un ATAPI rifiuta IDENTIFY con ERR, ma lascia la propria firma nei
     * registri LBA mid/high. Senza questo controllo un lettore CD
     * sembrerebbe un disco guasto. */
    cl = port_inb(io + ATA_REG_LBA1);
    ch = port_inb(io + ATA_REG_LBA2);

    if (cl == 0x14 && ch == 0xEB) {
        d->presente = 1;
        d->tipo     = ATA_TYPE_ATAPI;

        /* IDENTIFY PACKET DEVICE: le stringhe stanno nelle stesse parole
         * di IDENTIFY, ma il comando e' un altro perche' l'unita' ha
         * appena RIFIUTATO quello normale. Senza questo passaggio il
         * lettore comparirebbe in `disk` come una riga vuota, e un
         * dispositivo senza nome e' indistinguibile da uno non
         * riconosciuto.
         *
         * Un fallimento qui non toglie il dispositivo: resta un ATAPI, e
         * lo si dira' senza il modello. La capacita' NON si chiede qui —
         * un lettore la conosce solo quando ha un disco dentro, e la
         * risposta cambia a ogni inserimento: la chiede atapi.c, ogni
         * volta che serve. */
        port_outb(io + ATA_REG_SECCOUNT, 0);
        port_outb(io + ATA_REG_LBA0, 0);
        port_outb(io + ATA_REG_LBA1, 0);
        port_outb(io + ATA_REG_LBA2, 0);
        port_outb(io + ATA_REG_COMMAND, ATA_CMD_IDENTIFY_PACKET);
        ata_400ns(canale);

        if (ata_attendi_drq_muto(canale, ATA_TMO_IDENT_MS, NULL) == 0) {
            for (i = 0; i < 256; i++) id[i] = port_inw(io + ATA_REG_DATA);

            ata_stringa(id, 27, 20, d->modello);
            ata_stringa(id, 10, 10, d->seriale);
            ata_stringa(id, 23,  4, d->firmware);
        }

        klog(LOG_INFO, "ATA: canale %d %s: lettore ottico ATAPI%s%s",
             canale, unita ? "slave" : "master",
             d->modello[0] ? " " : "", d->modello);
        return;
    }
    if (cl != 0x00 || ch != 0x00) {
        d->presente = 1;
        d->tipo     = ATA_TYPE_UNKNOWN;
        klog(LOG_WARN, "ATA: canale %d %s: firma sconosciuta (0x%02x 0x%02x)",
             canale, unita ? "slave" : "master", cl, ch);
        return;
    }

    if (ata_attendi_drq(canale, ATA_TMO_IDENT_MS) < 0) return;

    for (i = 0; i < 256; i++) {
        id[i] = port_inw(io + ATA_REG_DATA);
    }

    d->presente = 1;
    d->tipo     = ATA_TYPE_ATA;

    ata_stringa(id, 27, 20, d->modello);
    ata_stringa(id, 10, 10, d->seriale);
    ata_stringa(id, 23,  4, d->firmware);

    /* Parola 83 bit 10: comandi a 48 bit supportati.
     * Parola 82 bit 10: Host Protected Area supportata. */
    d->lba48 = (id[83] & (1 << 10)) ? 1 : 0;
    d->hpa   = (id[82] & (1 << 10)) ? 1 : 0;

    /* Capacita' dichiarata: parole 60-61 (28 bit) oppure 100-103 (48 bit).
     * Con LBA48 le 60-61 restano valide ma SATURANO a 0x0FFFFFFF, quindi
     * per un disco grande darebbero 128 GiB qualunque sia la dimensione
     * vera: e' una delle strade classiche per cui un sistema "vede meno
     * disco di quanto ce n'e'". */
    if (d->lba48) {
        d->settori = (uint64_t)id[100]
                   | ((uint64_t)id[101] << 16)
                   | ((uint64_t)id[102] << 32)
                   | ((uint64_t)id[103] << 48);
    } else {
        d->settori = 0;
    }

    if (d->settori == 0) {
        d->settori = (uint64_t)id[60] | ((uint64_t)id[61] << 16);
    }

    /* Capacita' di fabbrica, per scoprire lo spazio nascosto. */
    d->settori_nativi = ata_native_max(canale, unita, d->lba48);

    d->clippato = (d->settori_nativi > d->settori) ? 1 : 0;

    klog(LOG_INFO, "ATA: canale %d %s: '%s' %u MB%s%s",
         canale, unita ? "slave" : "master", d->modello,
         (uint32_t)(d->settori / 2048),
         d->lba48 ? " LBA48" : " LBA28",
         d->clippato ? " [SPAZIO NASCOSTO]" : "");

    /* ! THE HEADS PARKED (0.365, voce 117): on the .253 one 4 KB read takes
     * 360 ms after a pause, with the VFS lock held. A laptop disk under
     * APM below 128 unloads its heads when idle. Said, not changed: first
     * the measure. Words 83/86 bit 3 = supported/on, 91 = the level. */
    if (id[83] & (1u << 3))
        klog(LOG_INFO, "ATA: canale %d %s: APM %s, livello %u (1-127 parcheggia "
             "le testine, 254 mai)", canale, unita ? "slave" : "master",
             (id[86] & (1u << 3)) ? "acceso" : "spento", (unsigned)(id[91] & 0xFFu));

    if (d->clippato) {
        klog(LOG_WARN, "ATA: il disco dichiara %u MB ma di fabbrica ne ha %u "
             "- HPA attiva o jumper di limitazione",
             (uint32_t)(d->settori / 2048),
             (uint32_t)(d->settori_nativi / 2048));
    }
}

/* =============================================================================
 * ata_dma_spegni — il PIO per scelta, non per fallimento
 *
 * ! FINO AL 21 SETTEMBRE 2026 IN PIO CI SI FINIVA SOLO SBAGLIANDO: era lo stato
 * in cui il driver cadeva dopo un trasferimento DMA scaduto. Su un disco con
 * dei settori andati pero' il PIO e' la strada GIUSTA, e sceglierla in anticipo
 * e' diverso dal caderci: il PIO chiede un settore per volta e l'errore torna
 * sul settore, mentre un DMA che il disco non porta a termine lascia il bus
 * master ad aspettare e si esce solo a scadenza — otto secondi per blocco.
 *
 * La chiede `atadma = 0` in /boot/kernel.cfg, e la usa il dischetto di
 * soccorso, che di mestiere legge dischi malandati.
 * ============================================================================= */
/* Un disco AHCI nel posto `idx`: gli stessi campi che ata_rileva() ricava da
 * IDENTIFY, dalle stesse parole. */
static void ahci_riempi(int idx, int k)
{
    AtaDevice      *d  = &g_dev[idx];
    const uint16_t *id = ahci_identify(k);

    d->presente = 1;
    d->tipo     = ahci_e_lettore(k) ? ATA_TYPE_ATAPI : ATA_TYPE_ATA;  /* 0.362 */
    d->canale   = 0;
    d->unita    = 0;
    d->ahci     = (uint8_t)(k + 1);
    d->solo_ahci = 1;
    ata_stringa(id, 27, 20, d->modello);
    ata_stringa(id, 10, 10, d->seriale);
    ata_stringa(id, 23,  4, d->firmware);
    d->lba48 = (id[83] & (1 << 10)) ? 1 : 0;
    d->hpa   = (id[82] & (1 << 10)) ? 1 : 0;
    d->settori        = ahci_settori(k);
    d->settori_nativi = d->settori;
    d->clippato       = 0;
}

static void ata_testo(char *d, const char *s, uint32_t max)
{
    while (max > 1 && *s) { *d++ = *s++; max--; }
    *d = '\0';
}

void ata_dma_spegni(void)
{
    if (g_dma_rotto) return;
    g_dma_rotto = 1;
    klog(LOG_INFO, "ATA: DMA spento per scelta (atadma = 0): si legge in PIO");
}

int ata_init(void)
{
    int canale, unita, idx = 0;

    g_trovati = 0;

    for (idx = 0; idx < ATA_MAX_DEVICES; idx++) {
        g_dev[idx].presente = 0;
        g_dev[idx].tipo     = ATA_TYPE_NONE;
        g_dev[idx].ahci     = 0;
        g_dev[idx].solo_ahci = 0;
        g_dev[idx].nvme     = 0;
        g_dev[idx].sh       = 0;
    }

    /* ! IL BUS MASTER SI CERCA PRIMA DEL RILEVAMENTO, non dopo: ata_rileva()
     * legge gia' dai dischi, e trovare il DMA solo alla fine vorrebbe dire
     * fare in PIO proprio le letture dell'avvio — che sono quelle che
     * l'utente vede come "quanto ci mette ad accendersi". */
    ata_cerca_controller();

    klog(LOG_INFO, "ATA: rilevamento unita' sui canali primario e secondario...");

    idx = 0;
    for (canale = 0; canale < 2; canale++) {
        for (unita = 0; unita < 2; unita++) {
            ata_rileva(idx, canale, unita);
            if (g_dev[idx].tipo == ATA_TYPE_ATA) g_trovati++;
            idx++;
        }
    }

    /* ! I DISCHI DEI CANALI NATIVI PRENDONO I POSTI LIBERI FRA I QUATTRO DI
     * SEMPRE, e non un quinto e un sesto. hd0..hd3 restano quel che erano —
     * primario e secondario, master e slave — su ogni macchina che ha i dischi
     * li'; ma una scheda col disco sul SATA ha quasi sempre quei posti vuoti,
     * e dargli hd4 vorrebbe dire rifare `disk`, `fdisk` e l'installatore, che
     * contano fino a quattro. Il posto e' un nome: quale canale e' davvero lo
     * dice g_dev[].canale, che e' cio' che usa tutto il resto del file. */
    for (canale = 2; canale < g_n_can; canale++) {
        for (unita = 0; unita < 2; unita++) {
            for (idx = 0; idx < ATA_MAX_DEVICES; idx++)
                if (g_dev[idx].tipo == ATA_TYPE_NONE) break;
            if (idx == ATA_MAX_DEVICES) {
                klog(LOG_WARN, "ATA: i quattro posti sono presi: il canale nativo "
                     "%d non si guarda oltre", canale);
                break;
            }
            ata_rileva(idx, canale, unita);
            if (g_dev[idx].tipo == ATA_TYPE_ATA) {
                g_trovati++;
                klog(LOG_INFO, "ATA: hd%d e' sul canale nativo %d (0x%04x), unita' %d",
                     idx, canale, g_can[canale].io, unita);
            }
        }
    }

    /* ! E I CONTROLLER CHE SI DICHIARANO AHCI (9 ottobre 2026): quelli il
     * driver IDE li ha saltati, e i loro dischi non hanno un'altra strada.
     * Prendono anche loro un posto libero fra hd0..hd3. */
    {
        int n = ahci_cerca(0), k;

        for (k = 0; k < n; k++) {
            for (idx = 0; idx < ATA_MAX_DEVICES; idx++)
                if (g_dev[idx].tipo == ATA_TYPE_NONE) break;
            if (idx == ATA_MAX_DEVICES) {
                klog(LOG_WARN, "ATA: i quattro posti sono presi: un disco AHCI resta fuori");
                break;
            }
            ahci_riempi(idx, k);
            if (g_dev[idx].tipo == ATA_TYPE_ATAPI) {
                klog(LOG_INFO, "ATA: lettore ottico sul controller AHCI: '%s'",
                     g_dev[idx].modello);
                continue;
            }
            g_trovati++;
            klog(LOG_INFO, "ATA: hd%d e' sul controller AHCI: '%s' %u MB", idx,
                 g_dev[idx].modello, (uint32_t)(g_dev[idx].settori / 2048));
        }
    }

    /* And NVMe's, the only ones in many a PC made for UEFI: a free place
     * too. No IDENTIFY words here: name and size come from their own. */
    {
        int n = nvme_cerca(), k;

        for (k = 0; k < n; k++) {
            AtaDevice *d;

            for (idx = 0; idx < ATA_MAX_DEVICES; idx++)
                if (g_dev[idx].tipo == ATA_TYPE_NONE) break;
            if (idx == ATA_MAX_DEVICES) {
                klog(LOG_WARN, "ATA: i quattro posti sono presi: un disco NVMe resta fuori");
                break;
            }
            d = &g_dev[idx];
            d->presente = 1;
            d->tipo     = ATA_TYPE_ATA;
            d->canale   = 0;
            d->unita    = 0;
            d->nvme     = (uint8_t)(k + 1);
            d->lba48    = 1;
            d->sh       = (uint8_t)nvme_sh(k);
            d->hpa      = 0;
            d->clippato = 0;
            d->settori  = d->settori_nativi = nvme_settori(k);
            ata_testo(d->modello,  nvme_modello(k),  sizeof(d->modello));
            ata_testo(d->seriale,  nvme_seriale(k),  sizeof(d->seriale));
            ata_testo(d->firmware, nvme_firmware(k), sizeof(d->firmware));
            g_trovati++;
            klog(LOG_INFO, "ATA: hd%d e' NVMe: '%s' %u MB", idx, d->modello,
                 (uint32_t)(d->settori / 2048));
        }
    }

    if (g_trovati == 0) {
        klog(LOG_INFO, "ATA: nessun disco rigido trovato");
    }

    return g_trovati;
}

/* =============================================================================
 * ata_passa_ad_ahci — lo stesso disco, dalla porta giusta
 *
 * ! SI PARTE DAI REGISTRI IDE E SI PASSA ALL'AHCI DOPO, e l'ordine non e' una
 * comodita'. Certi controller (NVIDIA MCP73 in modo «RAID») offrono i dischi
 * due volte: dai registri IDE, dove qui funziona solo il PIO, e dall'AHCI a
 * BAR5. Scegliere l'AHCI lo chiede kernel.cfg (`ahci = 1`), e kernel.cfg sta
 * SUL disco: per leggerlo il disco bisogna gia' averlo. Percio' si avvia come
 * sempre, e a configurazione letta il disco gia' noto cambia strada: stesso
 * hdN, stesse partizioni, altro modo di parlargli. Si riconosce dal numero di
 * serie. Se l'AHCI non parte, resta tutto com'era.
 * ============================================================================= */
static int g_passati = 0;       /* quanti dischi sono passati all'AHCI finora */
/* 1 = this channel's IDE registers are not to be used: its controller speaks
 * AHCI now (ata_prova_ahci, ata_passa_ad_ahci) */
static uint8_t g_canale_ceduto[8];

/* 0 = niente da passare; 1 = c'e' un disco che potrebbe passare all'AHCI e
 * sta ancora sui registri IDE; 2 = almeno uno e' gia' passato. La domanda
 * la fa l'installatore (SYS_AHCI_PASSA con 2), e non cambia niente. */
int ata_ahci_stato(void)
{
    if (g_passati > 0) return 2;
    return ahci_candidati() ? 1 : 0;
}

int ata_passa_ad_ahci(void)
{
    int prima = ahci_dischi(), n = ahci_cerca(1), k, idx, passati = 0;

    for (k = prima; k < n; k++) {
        const uint16_t *id = ahci_identify(k);
        char seriale[21];
        int  tipo = ahci_e_lettore(k) ? ATA_TYPE_ATAPI : ATA_TYPE_ATA;

        ata_stringa(id, 10, 10, seriale);
        for (idx = 0; idx < ATA_MAX_DEVICES; idx++) {
            int j = 0;

            if (g_dev[idx].tipo != tipo || g_dev[idx].ahci || g_dev[idx].nvme) continue;
            while (seriale[j] && seriale[j] == g_dev[idx].seriale[j]) j++;
            if (seriale[j] || g_dev[idx].seriale[j]) continue;

            g_dev[idx].ahci = (uint8_t)(k + 1);
            passati++;
            if (tipo == ATA_TYPE_ATAPI)
                klog(LOG_INFO, "ATA: il lettore ottico ('%s') passa all'AHCI",
                     g_dev[idx].modello);
            else
                klog(LOG_INFO, "ATA: hd%d ('%s') passa all'AHCI: da qui si legge e "
                     "si scrive da li'", idx, g_dev[idx].modello);
            break;
        }
        if (idx == ATA_MAX_DEVICES)
            klog(LOG_WARN, "AHCI: un disco (seriale '%s') non era fra quelli gia' "
                 "visti: resta fuori", seriale);
    }
    /* ! THE IDE REGISTERS OF A CONTROLLER NOW IN AHCI ARE NOT ASKED AGAIN
     * (0.362). On the .253 the optical drive's channel answered BSY for ever
     * after the switch, and the boot's mount waited 5 s on it with the VFS
     * lock held. A drive that passed goes through AHCI; one that did not is
     * gone until the next boot, said once here instead of a timeout. */
    if (passati > 0) {
        for (idx = 0; idx < ATA_MAX_DEVICES; idx++) {
            int c = g_dev[idx].canale;

            if (!g_dev[idx].presente || !g_dev[idx].ahci || c < 0 || c >= 8) continue;
            g_canale_ceduto[c]     = 1;
            g_canale_ceduto[c ^ 1] = 1;     /* the pair: same controller */
        }
        for (idx = 0; idx < ATA_MAX_DEVICES; idx++)
            if (g_dev[idx].presente && !g_dev[idx].ahci && !g_dev[idx].nvme && g_dev[idx].canale < 8 &&
                g_canale_ceduto[g_dev[idx].canale])
                klog(LOG_WARN, "ATA: %s sul canale %d resta fuori: il controller "
                     "parla AHCI e da li' non si e' presentato",
                     g_dev[idx].tipo == ATA_TYPE_ATAPI ? "il lettore" : "il disco",
                     g_dev[idx].canale);
    }
    if (n == prima)
        klog(LOG_INFO, "ATA: ahci = 1, ma nessun controller ha dischi da passare all'AHCI");
    g_passati += passati;
    return passati;
}

/* =============================================================================
 * ata_prova_ahci - the pass to AHCI with an HBA reset, verified (ahci -t)
 *
 * ! NOTHING IS WRITTEN AFTER A FAILURE (31 October 2026). The MCP77 laptop
 * works in PIO at 5 MB/s, and its controller answers only after an HBA reset,
 * which also takes the IDE registers away: there is no going back. So the
 * samples are read through IDE first, then the pass, then the same sectors
 * through AHCI. If anything differs the machine resets itself, without a
 * sync. The whole thing runs with interrupts off (a system call that polls),
 * so no process can reach the disk halfway through.
 *
 * Writing is tried on one sector only, and only if it is free: the one just
 * before the first partition, when it is all zeros and the disk is MBR.
 * ============================================================================= */
static int ata_rw(int indice, uint64_t lba, uint32_t n, void *buf, int scrivi);
static int ata_flush_nl(int indice);

#define PROVA_CAMPIONI  8
#define PROVA_SETTORI   128u

static NORETURN void prova_fallita(const char *perche, uint64_t lba)
{
    kprintf("\n  ahci -t FALLITA: %s (lba %u)\n", perche, (uint32_t)lba);
    kprintf("  Il disco non si tocca piu'. Riavvio tra 60 secondi, senza\n"
            "  sincronizzare: fotografa questa schermata.\n");
    klog(LOG_ERROR, "ATA: ahci -t fallita: %s (lba %u)", perche, (uint32_t)lba);
    {
        uint32_t i;

        for (i = 0; i < 60000000u; i++) (void)port_inb(0x80);   /* ~1 us each */
    }
    power_reset_ora();
}

static int prova_uguali(const uint8_t *a, const uint8_t *b, uint32_t n)
{
    uint32_t i;

    for (i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static uint64_t prova_lba(const AtaDevice *d, int c)
{
    uint64_t lba;

    if (c == 0) return 0;
    if (c == 1) return 2048;
    lba = (d->settori / PROVA_CAMPIONI) * (uint64_t)(c - 1);
    if (lba + PROVA_SETTORI > d->settori) lba = d->settori - PROVA_SETTORI;
    return lba;
}

/* The free sector just before the first partition, or 0 if there is none. */
static uint64_t prova_settore_libero(const uint8_t *mbr)
{
    uint32_t e, primo = 0;

    if (mbr[510] != 0x55 || mbr[511] != 0xAA) return 0;
    for (e = 0; e < 4; e++) {
        const uint8_t *v = mbr + 446 + e * 16;
        uint32_t ini = v[8] | (v[9] << 8) | (v[10] << 16) | ((uint32_t)v[11] << 24);

        if (v[4] == 0xEE) return 0;             /* GPT: that gap is not free */
        if (v[4] != 0 && ini != 0 && (primo == 0 || ini < primo)) primo = ini;
    }
    return primo >= 3 ? (uint64_t)primo - 1 : 0;
}

static int g_col_reset = 0;

int ata_ahci_col_reset(void) { return g_col_reset; }

/* ! AFTER THE RESET NOBODY TOUCHES THOSE IDE REGISTERS (31 October 2026). On the
 * laptop the DVD reader, on the same controller, was still polled through them:
 * "timeout BSY sul canale 2" came first, and then the disk stopped answering. */

int ata_canale_ceduto(int canale)
{
    return canale >= 0 && canale < 8 && g_canale_ceduto[canale];
}

int ata_prova_ahci(void)
{
    static uint8_t settore[512], letto[512];
    uint8_t *prima, *dopo;
    uint64_t libero[ATA_MAX_DEVICES];
    uint32_t tutto = PROVA_CAMPIONI * PROVA_SETTORI * 512u;
    int idx, c, n, dischi = 0;

    if (g_passati > 0) return 0;
    if (!ahci_candidati()) return 0;

    for (idx = 0; idx < ATA_MAX_DEVICES; idx++) {
        libero[idx] = 0;
        if (g_dev[idx].presente && g_dev[idx].tipo == ATA_TYPE_ATA) dischi++;
    }
    if (dischi != 1) {
        klog(LOG_WARN, "ATA: ahci -t lavora su un disco solo, qui sono %d", dischi);
        return -1;
    }

    prima = (uint8_t *)kmalloc(tutto);
    dopo  = (uint8_t *)kmalloc(tutto);
    if (prima == NULL || dopo == NULL) {
        if (prima) kfree(prima);
        if (dopo) kfree(dopo);
        return -1;
    }

    /* Everything through IDE, before touching the controller. A failure here
     * changes nothing: the system goes on as it was. */
    for (idx = 0; idx < ATA_MAX_DEVICES; idx++) {
        const AtaDevice *d = &g_dev[idx];

        if (!d->presente || d->tipo != ATA_TYPE_ATA) continue;
        for (c = 0; c < PROVA_CAMPIONI; c++) {
            if (ata_rw(idx, prova_lba(d, c), PROVA_SETTORI,
                       prima + (uint32_t)c * PROVA_SETTORI * 512u, 0) != 0) {
                kfree(prima);
                kfree(dopo);
                klog(LOG_WARN, "ATA: ahci -t: lettura IDE fallita, non tocco niente");
                return -1;
            }
        }
        libero[idx] = prova_settore_libero(prima);
        if (libero[idx] != 0) {
            uint32_t i;

            if (ata_rw(idx, libero[idx], 1, settore, 0) != 0) libero[idx] = 0;
            for (i = 0; i < 512; i++) if (settore[i]) libero[idx] = 0;
        }
    }

    ahci_chiedi_reset(1);
    n = ata_passa_ad_ahci();
    ahci_chiedi_reset(0);
    if (n != dischi) prova_fallita("il disco non e' passato all'AHCI", 0);

    for (idx = 0; idx < ATA_MAX_DEVICES; idx++) {
        const AtaDevice *d = &g_dev[idx];
        uint32_t i;

        if (!d->presente || d->tipo != ATA_TYPE_ATA) continue;
        for (c = 0; c < PROVA_CAMPIONI; c++) {
            uint32_t off = (uint32_t)c * PROVA_SETTORI * 512u;

            if (ata_rw(idx, prova_lba(d, c), PROVA_SETTORI, dopo + off, 0) != 0)
                prova_fallita("lettura AHCI fallita", prova_lba(d, c));
            if (!prova_uguali(prima + off, dopo + off, PROVA_SETTORI * 512u))
                prova_fallita("dati diversi da IDE", prova_lba(d, c));
        }
        klog(LOG_INFO, "ATA: ahci -t: %d campioni da %u settori uguali a IDE",
             PROVA_CAMPIONI, PROVA_SETTORI);

        if (libero[idx] == 0) {
            klog(LOG_WARN, "ATA: ahci -t: nessun settore libero, scrittura NON provata");
            n = 1;
            continue;
        }
        for (i = 0; i < 512; i++) settore[i] = (uint8_t)(i * 7 + 0xA5);
        if (ata_rw(idx, libero[idx], 1, settore, 1) != 0 || ata_flush_nl(idx) != 0)
            prova_fallita("scrittura AHCI fallita", libero[idx]);
        if (ata_rw(idx, libero[idx], 1, letto, 0) != 0 ||
            !prova_uguali(settore, letto, 512))
            prova_fallita("la scrittura non si rilegge", libero[idx]);
        for (i = 0; i < 512; i++) settore[i] = 0;
        if (ata_rw(idx, libero[idx], 1, settore, 1) != 0 || ata_flush_nl(idx) != 0 ||
            ata_rw(idx, libero[idx], 1, letto, 0) != 0 ||
            !prova_uguali(settore, letto, 512))
            prova_fallita("il settore di prova non torna a zero", libero[idx]);
        klog(LOG_INFO, "ATA: ahci -t: scrittura provata sul settore libero %u",
             (uint32_t)libero[idx]);
        n = 2;
    }
    kfree(prima);
    kfree(dopo);
    g_col_reset = 1;
    for (idx = 0; idx < ATA_MAX_DEVICES; idx++) {
        int k = g_dev[idx].canale;

        if (g_dev[idx].ahci && k >= 0 && k < 8) {
            g_canale_ceduto[k]     = 1;
            g_canale_ceduto[k ^ 1] = 1;     /* the pair: same controller */
        }
    }
    return n;       /* 2: letture e scrittura a posto; 1: solo le letture */
}

const AtaDevice *ata_get_device(int indice)
{
    if (indice < 0 || indice >= ATA_MAX_DEVICES) return NULL;
    return &g_dev[indice];
}

/* =============================================================================
 * Trasferimento
 *
 * Un solo punto per lettura e scrittura: e' la stessa lezione imparata sul
 * driver FDC, dove due copie quasi identiche avevano fatto sopravvivere a
 * lungo un baco corretto solo in una delle due.
 * ============================================================================= */
static int ata_rw(int indice, uint64_t lba, uint32_t n, void *buf, int scrivi)
{
    const AtaDevice *d;
    uint16_t  io;
    int       canale, unita, usa48, cede;
    uint8_t  *p = (uint8_t *)buf;
    uint32_t  s;
    uint64_t  dal;

    d = ata_get_device(indice);
    if (d == NULL || !d->presente || d->tipo != ATA_TYPE_ATA) return -1;
    if (n == 0) return -1;

    /* CONTROLLO DI LIMITE — non e' una formalita'.
     * Una lettura oltre la fine del disco ritorna un errore; una
     * SCRITTURA oltre la fine, su un disco che la accettasse per
     * troncamento dell'indirizzo, andrebbe a finire da un'altra parte. Il
     * controllo va fatto qui, una volta, dove passano tutti. */
    if (lba + n > d->settori || lba + n < lba /* overflow */) {
        klog(LOG_ERROR, "ATA: accesso fuori disco (lba=%u+%u, settori=%u)",
             (uint32_t)lba, n, (uint32_t)d->settori);
        return -1;
    }

    /* Un disco dell'AHCI non passa dai registri IDE: da qui in giu' e' tutto
     * per gli altri. */
    if (d->ahci) return ahci_rw(d->ahci - 1, lba, n, buf, scrivi);
    if (d->nvme) return nvme_rw(d->nvme - 1, lba, n, buf, scrivi);

    canale = d->canale;
    unita  = d->unita;
    io     = base_io(canale);

    /* LBA48 se serve davvero (oltre i 2^28 settori indirizzabili o piu' di
     * 255 settori per comando) e se il disco lo supporta. */
    usa48 = d->lba48 && ((lba + n) > 0x0FFFFFFFull || n > ATA_MAX_N28);

    if (!usa48 && (lba + n) > 0x0FFFFFFFull) {
        klog(LOG_ERROR, "ATA: LBA oltre i 28 bit ma il disco non supporta LBA48");
        return -1;
    }

    /* =====================================================================
     * La strada veloce: bus master, se c'e'.
     *
     * ! SE FALLISCE SI RIPIEGA SU PIO invece di rendere errore, e la scelta
     * e' deliberata: il DMA e' un'ottimizzazione, non una funzione. Un
     * controller che non collabora — o una macchina virtuale con
     * un'emulazione parziale — deve rendere il sistema piu' lento, non
     * inavviabile. Il ripiego si dice una volta sola nel log e poi si tace,
     * perche' su un disco lento sarebbe una riga per settore.
     *
     * ! UNA VOLTA ROTTO, RESTA ROTTO — non si ritenta il DMA a ogni
     * chiamata. Un bus master rilevato sul PCI ma non funzionante davvero
     * (capita su hardware reale, non solo in emulazione) faceva pagare il
     * timeout pieno di ata_dma_blocco() — qualche secondo — a OGNI lettura
     * e scrittura per tutta la sessione: con le decine di accessi al disco
     * del solo avvio, il sistema restava utilizzabile in teoria e bloccato
     * in pratica. g_dma_rotto lo impedisce: il primo fallimento lo marca, e
     * da li' in poi si va dritti in PIO senza riprovare. */
    if (g_can[canale].bm != 0 && !g_dma_rotto) {
        uint64_t   l = lba;
        uint32_t   r = n;
        uint8_t   *q = p;
        int        ok = 1;
        int        supporto = 0;   /* il guasto e' del disco, non del canale */

        while (r > 0 && ok) {
            uint32_t b = (r > DMA_MAX_SETT) ? DMA_MAX_SETT : r;
            uint32_t byte = b * ATA_SECTOR_SIZE;
            int      c48 = d->lba48 && (l + b) > 0x0FFFFFFFull;

            if (scrivi) dma_copia(g_dma_buf, q, byte);

            /* ! SI RITENTA PRIMA DI BUTTARE VIA IL DMA PER TUTTA LA SESSIONE.
             * Un trasferimento che scade non vuol dire che il canale non sappia
             * fare DMA: puo' essere il disco che ha avuto un momento suo — una
             * ricalibrazione, un settore ritentato — e il canale, dopo il
             * reset, e' pulito. Arrendersi al primo intoppo significa leggere
             * in PIO per tutto il resto della sessione, cioe' pagare un
             * secondo di disco con un'ora di lentezza. Tre tentativi, e poi
             * si ripiega davvero. */
            {
                int tentativi = 3, esito = -1;

                while (tentativi-- > 0) {
                    esito = ata_dma_blocco(canale, unita, l, b, c48, scrivi);
                    if (esito == 0) break;
                    /* ! UN SETTORE SU CUI IL DISCO GRATTA NON SI RITENTA: ha
                     * gia' ritentato lui per otto secondi, e ogni nostro giro
                     * ne costa altri otto. Su una scansione fatta di decine di
                     * blocchi andati, e' la differenza fra mezz'ora e un
                     * pomeriggio. */
                    if (esito == -2) break;
                    klog(LOG_WARN, "ATA: DMA a lba=%u non riuscito, ritento",
                         (uint32_t)l);
                }
                if (esito != 0) {
                    ok = 0;
                    supporto = (esito == -2);
                    break;
                }
            }

            if (!scrivi) dma_copia(q, g_dma_buf, byte);

            q += byte;
            l += b;
            r -= b;
        }

        if (ok) return 0;

        /* ! IL SUPPORTO NON E' IL CANALE. Si rende errore a chi ha chiesto —
         * sara' lui a dire quale indirizzo non e' tornato — e il DMA resta
         * acceso per tutto il resto. */
        if (supporto) return -1;

        g_dma_rotto = 1;
        klog(LOG_ERROR, "ATA: il DMA non funziona, si continua in PIO "
             "(non si ritentera' piu' in questa sessione)");
        /* ! E SI RIPARTE DA CAPO, non da dove il DMA si e' fermato: una
         * parte del buffer potrebbe essere gia' stata riempita a meta' da un
         * trasferimento interrotto, e ripetere una lettura non costa niente
         * mentre fidarsi di dati parziali costa tutto. */
    }

    /* sched_yield turns interrupts on: only where they already were, and with
     * a process to yield (not at boot) */
    cede = (read_eflags() & 0x200u) != 0 && proc_get_current() != NULL;
    dal  = tsc_c_e() ? tsc_leggi() : 0;
    if (!cede && proc_get_current() != NULL) {
        static int detto = 0;

        if (!detto) {
            detto = 1;
            klog(LOG_WARN, "ATA: PIO a interrupt spenti, non si cede (chiamato da %x)",
                 (uint32_t)(uintptr_t)__builtin_return_address(0));
        }
    }

    while (n > 0) {
        uint32_t blocco = n;
        uint32_t max    = usa48 ? ATA_MAX_N48 : ATA_MAX_N28;
        int      st;

        if (blocco > max) blocco = max;

        port_outb(base_ctrl(canale), ATA_CTRL_NIEN);
        disco_irq_prepara(0);

        if (usa48) {
            port_outb(io + ATA_REG_DRIVE, (uint8_t)(0x40 | (unita ? 0x10 : 0)));
            ata_400ns(canale);

            /* ORDINE OBBLIGATORIO: prima il byte ALTO, poi quello BASSO
             * sulla stessa porta. Il dispositivo tiene due livelli e
             * invertirli produce indirizzi sbagliati SENZA errore. */
            port_outb(io + ATA_REG_SECCOUNT, (uint8_t)((blocco >> 8) & 0xFF));
            port_outb(io + ATA_REG_LBA0,     (uint8_t)((lba >> 24) & 0xFF));
            port_outb(io + ATA_REG_LBA1,     (uint8_t)((lba >> 32) & 0xFF));
            port_outb(io + ATA_REG_LBA2,     (uint8_t)((lba >> 40) & 0xFF));

            port_outb(io + ATA_REG_SECCOUNT, (uint8_t)(blocco & 0xFF));
            port_outb(io + ATA_REG_LBA0,     (uint8_t)(lba & 0xFF));
            port_outb(io + ATA_REG_LBA1,     (uint8_t)((lba >> 8) & 0xFF));
            port_outb(io + ATA_REG_LBA2,     (uint8_t)((lba >> 16) & 0xFF));

            port_outb(io + ATA_REG_COMMAND,
                      scrivi ? ATA_CMD_WRITE_PIO_EXT : ATA_CMD_READ_PIO_EXT);
        } else {
            port_outb(io + ATA_REG_DRIVE,
                      (uint8_t)(0xE0 | (unita ? 0x10 : 0) | ((lba >> 24) & 0x0F)));
            ata_400ns(canale);

            port_outb(io + ATA_REG_SECCOUNT, (uint8_t)blocco);
            port_outb(io + ATA_REG_LBA0, (uint8_t)(lba & 0xFF));
            port_outb(io + ATA_REG_LBA1, (uint8_t)((lba >> 8) & 0xFF));
            port_outb(io + ATA_REG_LBA2, (uint8_t)((lba >> 16) & 0xFF));

            port_outb(io + ATA_REG_COMMAND,
                      scrivi ? ATA_CMD_WRITE_PIO : ATA_CMD_READ_PIO);
        }

        ata_400ns(canale);

        /* Un settore alla volta: il dispositivo alza DRQ per OGNI settore
         * del blocco, non una volta sola. Trasferire tutto dopo un solo
         * DRQ e' un errore classico che funziona finche' il blocco e' di
         * un settore e poi corrompe i dati. */
        for (s = 0; s < blocco; s++) {
            if (ata_attendi_drq(canale, ATA_TMO_DRQ_MS) < 0) {
                /* Stessa ragione del DMA: si torna con l'errore, ma il canale
                 * si lascia pulito per chi viene dopo. */
                ata_reset_canale(canale);
                return -1;
            }

            /* ! UNA ISTRUZIONE, NON UN CICLO. Fino ad agosto 2026 qui
             * c'era un ciclo che chiamava port_inw 256 volte per settore:
             * duemila istruzioni per 512 byte, ed e' da li' che venivano
             * gli 0,75 MB/s misurati — non dal controller e non dal disco.
             *
             * L'ordine dei byte in memoria e' lo stesso che il ciclo
             * componeva a mano (basso, poi alto): su x86 `rep insw` fa
             * esattamente quello, quindi i dati sul disco non cambiano. */
            if (scrivi) port_outsw(io + ATA_REG_DATA, p, ATA_SECTOR_SIZE / 2);
            else        port_insw (io + ATA_REG_DATA, p, ATA_SECTOR_SIZE / 2);
            p += ATA_SECTOR_SIZE;

            /* ! THE COPY ITSELF IS THE WAIT IN PIO (0.362, voce 117). Every
             * word crosses the bus: 12 MB/s on the .253, where a 256 KB piece
             * kept the kernel's lock 21 ms and processor 0, deaf while it waits
             * for it, lost 30-90 ms of clock a second; in QEMU each insw is a
             * VM exit, a sector 1-2 ms. So by time, not by sectors: after
             * ATA_PIO_US_CEDI of copy the others get the lock, as in BSY. */
            if (cede) {
                if (tsc_c_e()) {
                    uint64_t ora = tsc_leggi();

                    if (tsc_us(ora - dal) >= ATA_PIO_US_CEDI) {
                        sched_yield();
                        dal = tsc_leggi();
                    }
                } else if (((s + 1) % ATA_PIO_SETT_CEDI) == 0) {
                    sched_yield();
                }
            }
        }

        /* Dopo una scrittura il dispositivo puo' restare occupato: va
         * atteso prima del comando successivo. */
        st = ata_attendi_non_bsy_cedendo(canale, ATA_TMO_BSY_MS);  /* 30 s: yield */
        if (st < 0 || ((uint8_t)st & (ATA_SR_ERR | ATA_SR_DF))) {
            klog(LOG_ERROR, "ATA: %s fallita a lba=%u (stato=0x%02x)",
                 scrivi ? "scrittura" : "lettura", (uint32_t)lba, (uint8_t)st);
            /* ! SOLO SE E' SCADUTO, NON SE IL DISCO HA DETTO «ERRORE». Un
             * settore illeggibile e' una risposta, e il disco e' sano e
             * pronto: resettarlo li' vorrebbe dire buttare via il resto della
             * lettura per un settore solo. BSY ancora alto invece vuol dire
             * che nessuno ha risposto. */
            if (st < 0) ata_reset_canale(canale);
            return -1;
        }

        lba += blocco;
        n   -= blocco;
    }

    return 0;
}

/* =============================================================================
 * THE DISK LOCK - see ata.h. Modelled on the VFS lock (kernel/fs/vfs.c,
 * fs_prendi_n): the holder is a PID, waiters are blocked (not spinning: an
 * idle-priority holder would never run again), the idle task yields, and
 * outside a process (the boot) there is nobody to wait for.
 *
 * ! RE-ENTRANT, AND SAID WHEN IT GOES DEEPER THAN EXPECTED. blk.c -> ata is
 * two levels. A third means the holder came back to the disk from inside a
 * disk operation - a page fault on a buffer being filled, which would then
 * reuse the bounce buffer under the copy still in progress. Blocking there
 * would hang the process for ever; it goes on, and the log says it once.
 * ============================================================================= */
#define DISCO_SENZA_PROCESSO 0xFFFFFFFFu

static uint32_t g_disco_detentore = 0;      /* 0 = free */
static uint32_t g_disco_livelli   = 0;
static uint32_t *g_disco_attesa;            /* g_proc_max entries (0.282) */
static uint32_t g_disco_n_attesa  = 0;
static int      g_disco_detto     = 0;

/* For sched_sonda (0.322): where the lock was taken the first time, the
 * processor and the kernel addresses found on the stack of whoever took it
 * (addr2line on kernel-intero.elf). Written only by the holder. */
extern char _kernel_start[], _kernel_end[];
static uint32_t  g_disco_preso_cpu;
static uintptr_t g_disco_preso_da[6];

static void disco_ricorda(const Process *p)
{
    uintptr_t base = (uintptr_t)__builtin_frame_address(0);
    const uintptr_t *s = (const uintptr_t *)base;
    uint32_t k, n = 0;

    g_disco_preso_cpu = cpu_n();
    for (k = 0; k < 6; k++) g_disco_preso_da[k] = 0;
    for (k = 0; k < 96 && n < 6; k++) {
        if (p != NULL && p->kernel_stack_top != 0 &&
            (uintptr_t)&s[k] + sizeof(uintptr_t) > (uintptr_t)p->kernel_stack_top) break;
        if (s[k] >= (uintptr_t)_kernel_start && s[k] < (uintptr_t)_kernel_end)
            g_disco_preso_da[n++] = s[k];
    }
}

static uint32_t ata_detentore_ora(void) { return g_disco_detentore; }

void ata_sonda_lucchetto(void)
{
    klog(LOG_WARN, "SONDA: disco preso su cpu %u da %x %x %x %x %x %x",
         g_disco_preso_cpu, (uint32_t)g_disco_preso_da[0], (uint32_t)g_disco_preso_da[1],
         (uint32_t)g_disco_preso_da[2], (uint32_t)g_disco_preso_da[3],
         (uint32_t)g_disco_preso_da[4], (uint32_t)g_disco_preso_da[5]);
}

void ata_prendi(void)
{
    uint32_t fl_if = read_eflags();   /* IF given back as found (voce 54) */
    Process *p  = proc_get_current();
    uint32_t io = (p != NULL) ? p->pid : DISCO_SENZA_PROCESSO;

    if (g_disco_attesa == NULL && p != NULL) {
        uint32_t *a = (uint32_t *)kmalloc(g_proc_max * sizeof(uint32_t));

        if (a != NULL && !__sync_bool_compare_and_swap(&g_disco_attesa, (uint32_t *)0, a))
            kfree(a);
    }
    for (;;) {
        interrupts_disable();

        if (g_disco_detentore == 0 || g_disco_detentore == io) {
            g_disco_detentore = io;
            if (g_disco_livelli++ == 0) disco_ricorda(p);
            if (fl_if & 0x200u) interrupts_enable();
            /* three is normal since 24 October 2026: a page coming back
             * from the swap holds it around blk_read, which takes it around
             * ata_read */
            if (g_disco_livelli > 3u && !g_disco_detto) {
                g_disco_detto = 1;
                klog(LOG_WARN, "ATA: disk lock taken %u levels deep by pid %u "
                               "(a fault inside a disk operation?)",
                     g_disco_livelli, io);
            }
            return;
        }

        if (p == NULL) { if (fl_if & 0x200u) interrupts_enable(); return; }

        /* a dead holder: taken over, as fs_prendi_n does (analisi voce 6) */
        if (g_disco_detentore != DISCO_SENZA_PROCESSO) {
            Process *d = proc_get_by_pid(g_disco_detentore);

            if (d == NULL || d->state == PROC_ZOMBIE) {
                uint32_t morto = g_disco_detentore, liv = g_disco_livelli;

                g_disco_detentore = 0;
                g_disco_livelli   = 0;
                if (fl_if & 0x200u) interrupts_enable();
                klog(LOG_ERROR, "ATA: disk lock held by dead pid %u (%u levels): taken over",
                     morto, liv);
                continue;
            }
        }

        if (p->priority == PRIO_IDLE) {
            if (fl_if & 0x200u) interrupts_enable();
            sched_yield();
            continue;
        }

        if (g_disco_attesa != NULL && g_disco_n_attesa < g_proc_max)
            g_disco_attesa[g_disco_n_attesa++] = io;
        sched_block(PROC_BLOCKED);
    }
}

void ata_lascia(void)
{
    uint32_t fl_if = read_eflags();   /* IF given back as found (voce 54) */
    Process *p  = proc_get_current();
    uint32_t io = (p != NULL) ? p->pid : DISCO_SENZA_PROCESSO;
    uint32_t i, n;

    interrupts_disable();

    /* The boot's unlocked path above took nothing: nothing to give back. */
    if (g_disco_detentore != io || g_disco_livelli == 0) {
        static int detto_altri = 0;

        if (g_disco_livelli != 0 && io != DISCO_SENZA_PROCESSO && !detto_altri) {
            detto_altri = 1;
            klog(LOG_WARN, "ATA: disk lock given back by pid %u on cpu %u, but pid %u "
                           "holds it (%u levels)", io, cpu_n(), g_disco_detentore,
                 g_disco_livelli);
        }
        if (fl_if & 0x200u) interrupts_enable();
        return;
    }
    if (--g_disco_livelli > 0) {
        if (fl_if & 0x200u) interrupts_enable();
        return;
    }

    g_disco_detentore = 0;
    n = g_disco_n_attesa;
    g_disco_n_attesa = 0;
    for (i = 0; i < n; i++) sched_unblock_locked(g_disco_attesa[i]);

    if (fl_if & 0x200u) interrupts_enable();
}

void ata_stato_lucchetto(uint32_t *chi, uint32_t *livelli, uint32_t *attesa)
{
    *chi = g_disco_detentore; *livelli = g_disco_livelli; *attesa = g_disco_n_attesa;
}

int ata_read(int indice, uint64_t lba, uint32_t n, void *buf)
{
    int r;

    ata_prendi();
    r = ata_rw(indice, lba, n, buf, 0);
    ata_lascia();
    return r;
}

int ata_write(int indice, uint64_t lba, uint32_t n, const void *buf)
{
    int r;

    /* Il cast toglie il const: ata_rw non modifica il buffer quando
     * scrivi != 0, ma condividere una sola funzione vale il cast. */
    ata_prendi();
    r = ata_rw(indice, lba, n, (void *)buf, 1);
    ata_lascia();
    return r;
}

static int ata_flush_nl(int indice);

int ata_flush(int indice)
{
    int r;

    ata_prendi();
    r = ata_flush_nl(indice);
    ata_lascia();
    return r;
}

/* One FLUSH CACHE, no retry. */
static int ata_flush_uno(const AtaDevice *d)
{
    uint16_t io;
    int      st;

    if (d->ahci) return ahci_flush(d->ahci - 1);
    if (d->nvme) return nvme_flush(d->nvme - 1);

    io = base_io(d->canale);

    port_outb(io + ATA_REG_DRIVE, (uint8_t)(0xE0 | (d->unita ? 0x10 : 0)));
    ata_400ns(d->canale);
    port_outb(base_ctrl(d->canale), ata_nien(d->canale));
    port_outb(io + ATA_REG_COMMAND, d->lba48 ? ATA_CMD_FLUSH_EXT : ATA_CMD_FLUSH);
    ata_400ns(d->canale);

    st = ata_attendi_non_bsy_cedendo(d->canale, ATA_TMO_FLUSH_MS);
    port_outb(base_ctrl(d->canale), ATA_CTRL_NIEN);
    disco_irq_prepara(0);
    if (st < 0 || ((uint8_t)st & (ATA_SR_ERR | ATA_SR_DF))) return -1;

    return 0;
}

/* ! A FAILED FLUSH IS TRIED ONCE MORE, AFTER A RESET (kernel 0.345, the
 * user's choice of 17/11): what Linux's libata does (ata_eh_maybe_retry_flush).
 * A flush that ran out of time used to be an EIO at the first go, and a mount
 * that flushes turned the volume read-only: "Profile Missing" in QEMU while
 * the host was still writing a fresh 1.1 GB image (60 s, voce 70). The disk
 * keeps writing its cache meanwhile, so the second try usually finds it done.
 * AHCI already restarts the port when a command times out (porta_riprendi). */
static int ata_flush_nl(int indice)
{
    const AtaDevice *d = ata_get_device(indice);

    if (d == NULL || !d->presente || d->tipo != ATA_TYPE_ATA) return -1;
    if (ata_flush_uno(d) == 0) return 0;

    klog(LOG_WARN, "ATA: FLUSH CACHE fallito sul disco %d: azzero e ci riprovo una volta",
         indice);
    if (!d->ahci && !d->nvme) ata_reset_canale(d->canale);
    if (ata_flush_uno(d) == 0) {
        klog(LOG_INFO, "ATA: FLUSH CACHE riuscito al secondo tentativo sul disco %d", indice);
        return 0;
    }
    klog(LOG_ERROR, "ATA: FLUSH CACHE fallito due volte sul disco %d", indice);
    return -1;
}
