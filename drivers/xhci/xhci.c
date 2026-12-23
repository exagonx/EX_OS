/* =============================================================================
 * drivers/xhci/xhci.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * USB 3: il controller xHCI — la meta' «controller» dello stack
 *
 *     /dev/xhci.drv            trova il controller, lo avvia, dice cosa vede
 *     /dev/xhci.drv -v         dice tutto quello che vede
 *     /dev/xhci.drv -i         la sonda: dice se c'e' un xHCI, esce
 *     /dev/xhci.drv -uefi      only if the machine was started by UEFI
 *     /dev/xhci.drv -controller N   the Nth, from 0; the first one starts the others
 *
 * ! PERCHE' ESISTE, VISTO CHE C'E' GIA' uhci.drv. Perche' una scheda madre
 * davvero senza legacy non ha un UHCI: ha un xHCI e basta. Su quella macchina
 * uhci.drv non trova niente da guidare, e senza questo EX-OS non ha input.
 *
 * -----------------------------------------------------------------------------
 * ! COSA CAMBIA E COSA NO RISPETTO A UHCI
 *
 * Lo stack USB si divide in due meta' di dimensione molto diversa, ed e' il
 * motivo per cui UHCI e' venuto prima:
 *
 *   il controller     UHCI: porte I/O, una lista di frame, descrittori da 32
 *                     byte. xHCI: MMIO, anelli di comando e di evento,
 *                     contesti dei dispositivi. Mondi diversi — ed e' QUESTO
 *                     file.
 *   tutto il resto    enumerazione, indirizzi, descrittori, configurazioni,
 *                     classe HID, hub. IDENTICO su qualunque controller, gia'
 *                     scritto e provato in drivers/uhci/uhci.c.
 *
 * ! LA DIFFERENZA CHE SORPRENDE: L'INDIRIZZO NON LO ASSEGNA IL DRIVER.
 * Su UHCI si manda SET_ADDRESS e si tiene il conto a mano. Qui si chiede al
 * controller un «alloggiamento» (Enable Slot) e poi gli si dice «indirizza
 * quello che c'e' sulla porta N» (Address Device): l'indirizzo USB lo mette
 * lui e il driver non lo vede quasi mai. Da fuori il dispositivo si nomina
 * con il numero di alloggiamento, non con l'indirizzo.
 *
 * -----------------------------------------------------------------------------
 * ! I TRE SPAZI DI REGISTRI, e non sono a spiazzamenti fissi
 *
 * Una finestra MMIO sola, divisa in tre pezzi le cui posizioni si LEGGONO:
 *
 *   capacita'   all'inizio. Dice, fra l'altro, dove stanno gli altri due.
 *   operativi   a base + CAPLENGTH. Comando, stato, porte.
 *   runtime     a base + RTSOFF. Gli interrupter, cioe' gli anelli di evento.
 *   campanelli  a base + DBOFF. Si scrive li' per dire «ho messo qualcosa
 *               in un anello».
 *
 * ! SCRIVERE A SPIAZZAMENTI FISSI E' SBAGLIATO ANCHE QUANDO INDOVINA.
 * CAPLENGTH vale 0x40 sul qemu-xhci, 0x20 su altri, 0x80 su certi ferri: e'
 * un numero da LEGGERE, e la stessa cosa vale per RTSOFF e DBOFF. Un driver
 * che li da' per noti funziona sulla macchina su cui e' stato scritto.
 *
 * -----------------------------------------------------------------------------
 * ! IL DMA: ANELLI E CONTESTI STANNO TUTTI IN dma_alloc()
 *
 * L'xHCI e' un bus master come l'UHCI: legge gli anelli, i contesti e i
 * buffer agli indirizzi FISICI che gli si danno, senza passare dalla MMU.
 * In piu' pretende allineamenti a 64 byte per quasi tutto: dma_alloc rende
 * memoria allineata a pagina, quindi disponendo i pezzi a spiazzamenti
 * multipli di 4096 l'allineamento e' gratis.
 *
 * ! E VUOLE INDIRIZZI A 64 BIT. I registri dei puntatori sono larghi 64 bit
 * anche su una macchina a 32: si scrive la meta' bassa e SI AZZERA LA META'
 * ALTA. Lasciarla com'e' vuol dire dare al controller un indirizzo con
 * dentro i resti di quello che c'era prima — cioe' DMA in un punto a caso
 * della memoria fisica.
 * ============================================================================= */

#include "libc.h"
#include "pci_proto.h"
#include "kbd_proto.h"
#include "usb_comune.h"
#include "usb_massa.h"

/* +0.001 a ogni modifica: `xhci.drv -version` la stampa. Vedi
 * EX_VERSIONE in libc.h. */
EX_VERSIONE("xhci.drv", "0.012");   /* 0.012: naps that last what they say (voce 179 J); 0.011: 64 KB a command, no 10 ms naps (voce 196); 0.010: every device, not the first one; hot plug; stalls (voce 192) */
/* 0.009: registers above 4 GB (voce 192) */
/* 0.008: one mouse sum and wait per reader (voce 173, gpm) */

/* --- Registri di CAPACITA', dall'inizio della finestra -------------------- */
#define C_CAPLENGTH     0x00    /* 8 bit: quanto sono lunghi questi registri */
#define C_HCIVERSION    0x02    /* 16 bit */
#define C_HCSPARAMS1    0x04
#define C_HCSPARAMS2    0x08
#define C_HCCPARAMS1    0x10
#define C_DBOFF         0x14
#define C_RTSOFF        0x18

/* HCSPARAMS1 */
#define HCS1_MAXSLOTS(v)    ((v) & 0xFF)
#define HCS1_MAXPORTS(v)    (((v) >> 24) & 0xFF)
/* HCSPARAMS2: i buffer «di appoggio» che il controller pretende in prestito */
#define HCS2_SPB(v)         ((((v) >> 21) & 0x1F) | ((((v) >> 27) & 0x1F) << 5))
/* HCCPARAMS1 */
#define HCC1_CSZ            0x00000004u     /* contesti da 64 byte, non 32 */
#define HCC1_XECP(v)        (((v) >> 16) & 0xFFFF)   /* in DWORD dalla base */

/* --- Registri OPERATIVI, da base + CAPLENGTH ----------------------------- */
#define O_USBCMD        0x00
#define O_USBSTS        0x04
#define O_PAGESIZE      0x08
#define O_DNCTRL        0x14
#define O_CRCR          0x18    /* 64 bit */
#define O_DCBAAP        0x30    /* 64 bit */
#define O_CONFIG        0x38
#define O_PORTSC(p)     (0x400 + ((p) - 1) * 0x10)

#define CMD_RS          0x00000001u     /* corri */
#define CMD_HCRST       0x00000002u     /* azzera tutto il controller */
#define CMD_INTE        0x00000004u

#define STS_HCH         0x00000001u     /* fermo */
#define STS_HSE         0x00000004u     /* errore di sistema: DMA rifiutato */
#define STS_EINT        0x00000008u
#define STS_PCD         0x00000010u     /* una porta e' cambiata */
#define STS_CNR         0x00000800u     /* «non pronto»: non toccarmi */

/* PORTSC */
#define PSC_CCS         0x00000001u     /* c'e' qualcosa attaccato */
#define PSC_PED         0x00000002u     /* porta abilitata */
#define PSC_OCA         0x00000008u
#define PSC_PR          0x00000010u     /* azzera la porta */
#define PSC_PP          0x00000200u     /* alimentazione */
#define PSC_SPEED(v)    (((v) >> 10) & 0x0F)
#define PSC_CSC         0x00020000u
#define PSC_PEC         0x00040000u
#define PSC_WRC         0x00080000u
#define PSC_OCC         0x00100000u
#define PSC_PRC         0x00200000u
#define PSC_PLC         0x00400000u
#define PSC_CEC         0x00800000u
#define PSC_WPR         0x80000000u     /* reset «caldo», solo USB 3 */
/* ! I BIT DI CAMBIAMENTO SI AZZERANO SCRIVENDOCI 1, e stanno nello stesso
 * registro dei comandi. Scrivere PORTSC senza mascherarli vuol dire azzerare
 * per sbaglio dei cambiamenti che non si sono ancora guardati. */
#define PSC_CAMBI       (PSC_CSC | PSC_PEC | PSC_WRC | PSC_OCC | \
                         PSC_PRC | PSC_PLC | PSC_CEC)
/* I bit che scrivendoci 1 fanno qualcosa di irreversibile o indesiderato */
#define PSC_RW_MASK     0x0E01C3E0u

/* --- Registri di RUNTIME, da base + RTSOFF ------------------------------- */
#define R_IMAN(i)       (0x20 + (i) * 32 + 0x00)
#define R_IMOD(i)       (0x20 + (i) * 32 + 0x04)
#define R_ERSTSZ(i)     (0x20 + (i) * 32 + 0x08)
#define R_ERSTBA(i)     (0x20 + (i) * 32 + 0x10)   /* 64 bit */
#define R_ERDP(i)       (0x20 + (i) * 32 + 0x18)   /* 64 bit */

#define ERDP_EHB        0x00000008u     /* «ho svuotato»: si scrive 1 */

/* --- TRB: il mattone di tutti gli anelli, 16 byte ------------------------ */
#define TRB_C           0x00000001u     /* «ciclo»: dice di chi e' il TRB */
#define TRB_TC          0x00000002u     /* solo nel Link: gira il ciclo */
#define TRB_TIPO(t)     (((t) & 0x3F) << 10)
#define TRB_TIPO_DI(v)  (((v) >> 10) & 0x3F)

#define TRB_NORMALE     1
#define TRB_SETUP       2
#define TRB_DATI        3
#define TRB_STATO       4
#define TRB_LINK        6
#define TRB_NOOP_CMD    23
#define TRB_ENABLE_SLOT 9
#define TRB_DISABLE_SLOT 10
#define TRB_ADDR_DEV    11
#define TRB_CONFIG_EP   12
#define TRB_EVAL_CTX    13
#define TRB_RESET_EP    14
#define TRB_STOP_EP     15
#define TRB_SET_DEQ     16
#define TRB_EV_TRASF    32
#define TRB_EV_COMANDO  33
#define TRB_EV_PORTA    34

#define TRB_IOC         0x00000020u     /* «avvisami quando hai finito» */
#define TRB_IDT         0x00000040u     /* i dati stanno NEL TRB */
#define TRB_DIR_IN      0x00010000u

#define TRB_COD(v)      (((v) >> 24) & 0xFF)    /* codice di completamento */
#define TRB_SLOT(v)     (((v) >> 24) & 0xFF)
#define COD_OK          1
#define COD_CORTO       13      /* «pacchetto corto»: NON e' un errore */
#define COD_STALLO      6       /* l'endpoint e' bloccato: e' una RISPOSTA */
#define TRB_ISP         0x00000004u     /* avvisami anche se e' corto */
#define TRB_CH          0x00000010u     /* continua nel prossimo */

/* Le richieste USB, i descrittori e le classi stanno in usb_comune.h: sono
 * dello standard, non di questo controller. */

#define ANELLO_TRB      256     /* TRB per anello: 256 * 16 = una pagina */

/* -----------------------------------------------------------------------------
 * State
 * --------------------------------------------------------------------------- */
static volatile unsigned char *g_mmio = 0;  /* la finestra, base */
static volatile unsigned char *g_op   = 0;  /* + CAPLENGTH */
static volatile unsigned char *g_rt   = 0;  /* + RTSOFF */
static volatile unsigned char *g_db   = 0;  /* + DBOFF */

static unsigned int g_verboso  = 0;
static unsigned int g_porte    = 0;
static unsigned int g_slot_max = 0;
static unsigned int g_ctx64    = 0;     /* contesti da 64 byte invece di 32 */
static unsigned int g_versione = 0;     /* HCIVERSION: 0x100 = 1.0 */

/* The controller's own pages; each piece on a page of its own, so the 64-byte
 * alignment xHCI wants comes for free. */
static unsigned int g_dma_virt = 0, g_dma_fis = 0;
#define OFF_DCBAA   0x0000      /* (slot+1) * 8 byte */
#define OFF_CMD     0x1000      /* anello dei comandi */
#define OFF_EVT     0x2000      /* anello degli eventi, un segmento solo */
#define OFF_ERST    0x3000      /* la tabella dei segmenti: una riga */
#define OFF_IN_CTX  0x4000      /* contesto d'ingresso: cosa chiediamo */
#define OFF_BUF     0x5000      /* buffer dei trasferimenti di controllo */
#define OFF_BULK    0x6000      /* i dati di un trasferimento bulk, l'ultima cosa */
#define BULK_MAX    MASSA_BYTE_MAX
#define DMA_BYTE    (OFF_BULK + BULK_MAX)

#define VIRT(off)   ((volatile unsigned int *)(unsigned long)(g_dma_virt + (off)))
#define FIS(off)    (g_dma_fis + (off))

/* Gli anelli del controller, lato nostro */
static unsigned int g_cmd_i = 0, g_cmd_ciclo = 1;
static unsigned int g_evt_i = 0, g_evt_ciclo = 1;

/* A transfer ring: one page, a Link at the end */
typedef struct {
    unsigned int virt, fis;
    unsigned int i, ciclo;
} Anello;

/* One boot-protocol interface: a wireless receiver has two of them */
#define HID_MAX     4
typedef struct {
    unsigned int  proto;        /* USB_PROTO_MOUSE o USB_PROTO_TASTIERA */
    unsigned int  dci, maxp;
    unsigned int  errori;       /* in a row: at HID_ERRORI it is left alone */
    unsigned int  bottoni;
    unsigned char prima[8];     /* a keyboard's last report */
    Anello        a;
    unsigned int  buf_virt, buf_fis;
} HidVivo;
#define HID_ERRORI  16

/* =============================================================================
 * ! AS MANY DEVICES AS THERE ARE (0.010, voce 192). This driver used to serve
 * ONE device, the first it found: a UEFI board with no PS/2, started from a
 * stick, had its only keyboard ignored because the stick answered first. Damn
 * useless exactly where xHCI is all there is. Everything that was a global is
 * in here now, one per device, in a list; the pages of a device that left are
 * kept and given to the next one (there is no dma_free).
 * ========================================================================== */
typedef struct Disp {
    struct Disp   *poi;
    unsigned int   slot;
    unsigned int   radice;      /* porta del controller */
    unsigned int   percorso;    /* quattro bit per hub attraversato */
    unsigned int   livello;     /* 0 = attaccato alla radice */
    unsigned int   vel;         /* codice di velocita' dell'xHCI */
    unsigned int   tt_slot, tt_porta;
    unsigned int   maxp0;
    UsbDispositivo dev;
    unsigned int   dma_virt, dma_fis;   /* DISP_PAGINE pages */
    Anello         ep0;

    HidVivo        hid[HID_MAX];
    int            n_hid;

    int            massa;       /* MASSA_* */
    UsbMassa       m;
    int            blk;         /* what blk_offri answered */
    char           nome[12];    /* "usb0" */
    unsigned int   dci_in, dci_out;
    unsigned int   appena;      /* endpoints whose toggle a reset has cleared */
    int            guasto;      /* an HID endpoint had an error: hid_ripara() */
    Anello         bin, bout;

    unsigned int   porte_hub;   /* 0 = not a hub */
    unsigned int   viste;       /* hub ports already looked at, a bit each */
    unsigned int   staccato;    /* gone, but its disk is still mounted */
} Disp;

#define MASSA_NO        0
#define MASSA_SERVITA   1
#define MASSA_ESPULSA   2       /* taken off with eject, still plugged in */

/* the pages of a device */
#define DISP_CTX        0u      /* contesto, lo riempie il controller */
#define DISP_EP0        1u
#define DISP_ANELLI     2u      /* four: HID, or bulk IN and OUT */
#define DISP_BUF        6u      /* HID reports, 1 KB each */
#define DISP_PAGINE     7u

static Disp *g_disp = 0;
static Disp *g_liberi = 0;
static volatile int g_porte_mosse = 1;  /* a port changed: look at them */
static int   g_kbd_pid = -1;
static const char *velocita_nome(unsigned int s);
static int   g_mouse_aperto = 0;        /* 1 = service ours, -1 = someone else's */

/* (0.008) the sums and the waits are per reader, as kbd.drv's */
#include "mouse_lettori.h"

/* -----------------------------------------------------------------------------
 * Accesso ai registri
 *
 * ! `volatile` OVUNQUE E NIENTE VARIABILI D'APPOGGIO. Un registro cambia
 * senza che nessuno scriva, e un ciclo che aspetta un bit letto una volta
 * sola non finisce mai.
 * --------------------------------------------------------------------------- */
static unsigned int rd32(volatile unsigned char *b, unsigned int off)
{
    return *(volatile unsigned int *)(b + off);
}

static void wr32(volatile unsigned char *b, unsigned int off, unsigned int v)
{
    *(volatile unsigned int *)(b + off) = v;
}

/* ! LA META' ALTA SI AZZERA SEMPRE, ANCHE SE «TANTO SIAMO A 32 BIT». E'
 * proprio perche' siamo a 32 bit che nessuno la scriverebbe mai per caso: se
 * il BIOS o un reset ci ha lasciato dentro qualcosa, il controller legge un
 * indirizzo a 64 bit che non esiste e fa DMA nel vuoto — o peggio, non nel
 * vuoto. Si scrive prima la parte bassa e poi l'alta, perche' certi
 * controller campionano il registro alla scrittura della seconda meta'. */
static void wr64(volatile unsigned char *b, unsigned int off, unsigned int basso)
{
    *(volatile unsigned int *)(b + off)     = basso;
    *(volatile unsigned int *)(b + off + 4) = 0;
}

/* -----------------------------------------------------------------------------
 * Il TRB
 * --------------------------------------------------------------------------- */
static void trb_scrivi(volatile unsigned int *t, unsigned int p0, unsigned int p1,
                       unsigned int stato, unsigned int controllo)
{
    t[0] = p0;
    t[1] = p1;
    t[2] = stato;
    /* ! IL DWORD DI CONTROLLO PER ULTIMO, e non e' pedanteria: contiene il
     * bit di ciclo, cioe' il momento in cui il TRB passa di proprieta' al
     * controller. Scriverlo per primo vuol dire consegnargli un TRB di cui
     * non ha ancora letto il resto. */
    t[3] = controllo;
}

/* -----------------------------------------------------------------------------
 * Prendere il controller al BIOS
 *
 * ! SE NON SI FA, IL CONTROLLER E' DI QUALCUN ALTRO. Il firmware lo usa per
 * far funzionare tastiera e mouse USB prima che ci sia un sistema operativo,
 * e continua a usarlo finche' non gli si dice di smettere. Due padroni sullo
 * stesso hardware vuol dire registri che cambiano sotto le mani, e il sintomo
 * non somiglia a «il BIOS e' ancora attaccato»: somiglia a un controller che
 * a volte risponde e a volte no.
 *
 * ! E SI TROVA SCORRENDO UNA CATENA, non a uno spiazzamento fisso: le
 * capacita' estese sono una lista concatenata, ognuna dice quanto e' lontana
 * la prossima in DWORD. Un «prossimo» a zero e' la fine — e senza quel
 * controllo si gira per sempre sullo stesso elemento.
 * --------------------------------------------------------------------------- */
static void bios_via(void)
{
    unsigned int hcc = rd32(g_mmio, C_HCCPARAMS1);
    unsigned int off = HCC1_XECP(hcc) * 4;
    unsigned int giri;

    if (off == 0) return;   /* nessuna capacita' estesa: niente da togliere */

    for (giri = 0; giri < 64 && off; giri++) {
        unsigned int cap = rd32(g_mmio, off);
        unsigned int id  = cap & 0xFF;
        unsigned int nxt = (cap >> 8) & 0xFF;

        if (id == 1) {              /* USB Legacy Support */
            unsigned int t;

            if ((cap & 0x00010000u) == 0) {
                if (g_verboso) printf("xhci: il BIOS non lo teneva\n");
                return;
            }
            /* Si chiede: si accende il bit «e' del sistema operativo» e si
             * aspetta che il firmware spenga il proprio. */
            wr32(g_mmio, off, cap | 0x01000000u);
            for (t = 0; t < 200; t++) {
                cap = rd32(g_mmio, off);
                if ((cap & 0x00010000u) == 0) break;
                usleep(5000);
            }
            if (cap & 0x00010000u)
                printf("xhci: !  il BIOS non ha mollato il controller\n");
            else if (g_verboso)
                printf("xhci: controller tolto al BIOS\n");

            /* ! E SI ZITTISCONO I SUOI INTERRUPT DI EMULAZIONE. Restano
             * armati anche dopo il passaggio di consegne, e sono interrupt
             * che nessuno raccoglie piu'. */
            wr32(g_mmio, off + 4, 0);
            return;
        }
        if (nxt == 0) return;
        off += nxt * 4;
    }
}

/* -----------------------------------------------------------------------------
 * Fermare e azzerare
 *
 * ! PRIMA SI FERMA, POI SI AZZERA. Un HCRST dato mentre il controller corre
 * e' fuori specifica: si ottiene un reset «riuscito» e uno stato interno a
 * meta', che si manifesta molto dopo come un anello che non avanza.
 * --------------------------------------------------------------------------- */
static int hc_reset(void)
{
    unsigned int t, v;

    v = rd32(g_op, O_USBCMD);
    wr32(g_op, O_USBCMD, v & ~CMD_RS);

    for (t = 0; t < 200; t++) {
        if (rd32(g_op, O_USBSTS) & STS_HCH) break;
        usleep(1000);
    }
    if (!(rd32(g_op, O_USBSTS) & STS_HCH)) {
        printf("xhci: non si ferma\n");
        return 0;
    }

    wr32(g_op, O_USBCMD, CMD_HCRST);

    /* ! DUE ATTESE, NON UNA. Prima che HCRST si spenga da solo, e POI che
     * CNR — «controller non pronto» — si spenga. Fermarsi alla prima
     * significa scrivere DCBAAP e CRCR mentre il controller sta ancora
     * rimettendo a posto le proprie strutture: le scritture si perdono
     * senza dare errore. */
    for (t = 0; t < 1000; t++) {
        if (!(rd32(g_op, O_USBCMD) & CMD_HCRST)) break;
        usleep(1000);
    }
    if (rd32(g_op, O_USBCMD) & CMD_HCRST) {
        printf("xhci: il reset non finisce\n");
        return 0;
    }
    for (t = 0; t < 1000; t++) {
        if (!(rd32(g_op, O_USBSTS) & STS_CNR)) break;
        usleep(1000);
    }
    if (rd32(g_op, O_USBSTS) & STS_CNR) {
        printf("xhci: resta 'non pronto' dopo il reset\n");
        return 0;
    }
    return 1;
}

/* -----------------------------------------------------------------------------
 * I buffer di appoggio
 *
 * ! NON SONO NOSTRI E NON SI TOCCANO: sono memoria che il controller chiede
 * IN PRESTITO. Il numero lo dice lui in HCSPARAMS2: zero su QEMU, decine sul
 * ferro. (0.010) There were 15 at most, whatever it asked: a real one asking 32
 * would have scribbled over nothing we gave it. Now it gets what it asks.
 * --------------------------------------------------------------------------- */
static int appoggio_prepara(void)
{
    static DmaZona elenco, pagine;
    unsigned int   n = HCS2_SPB(rd32(g_mmio, C_HCSPARAMS2)), i;
    volatile unsigned int *e;

    if (n == 0) return 1;
    elenco.byte = n * 8;
    pagine.byte = n * 4096;
    if (dma_alloc(&elenco) != 0 || dma_alloc(&pagine) != 0) {
        printf("xhci: niente memoria per i %u buffer di appoggio del controller\n", n);
        return 0;
    }
    e = (volatile unsigned int *)(unsigned long)elenco.virt;
    for (i = 0; i < n; i++) {
        e[i * 2]     = pagine.fisico + i * 4096;
        e[i * 2 + 1] = 0;
    }
    /* ! LA VOCE 0 DEL DCBAA NON E' UNO SLOT: e' il puntatore a questo elenco,
     * ed e' il motivo per cui gli slot cominciano da 1. */
    VIRT(OFF_DCBAA)[0] = elenco.fisico;
    VIRT(OFF_DCBAA)[1] = 0;
    if (g_verboso) printf("xhci: %u buffer di appoggio\n", n);
    return 1;
}

/* -----------------------------------------------------------------------------
 * Gli anelli
 *
 * ! UN ANELLO NON E' UN CERCHIO: e' un pezzo di memoria dritto con in fondo
 * un TRB di tipo Link che rimanda all'inizio. E quel Link porta il bit
 * «gira il ciclo», che e' cio' che distingue i TRB di questo giro da quelli
 * del giro precedente — senza, al secondo giro il controller rieseguirebbe i
 * comandi vecchi credendoli nuovi.
 * --------------------------------------------------------------------------- */
static void anelli_prepara(void)
{
    volatile unsigned int *cmd = VIRT(OFF_CMD);
    volatile unsigned int *erst = VIRT(OFF_ERST);

    memset((void *)VIRT(OFF_CMD), 0, 4096);
    memset((void *)VIRT(OFF_EVT), 0, 4096);

    /* Il Link in fondo all'anello dei comandi */
    trb_scrivi(&cmd[(ANELLO_TRB - 1) * 4], FIS(OFF_CMD), 0, 0,
               TRB_TIPO(TRB_LINK) | TRB_TC);
    g_cmd_i = 0; g_cmd_ciclo = 1;

    /* ! L'ANELLO DEGLI EVENTI NON HA IL LINK, e non e' una dimenticanza: e'
     * il controller a scriverci, e sa dov'e' la fine perche' gliela dice la
     * tabella dei segmenti. Metterci un Link vorrebbe dire togliergli un
     * posto e non dirglielo. */
    g_evt_i = 0; g_evt_ciclo = 1;

    erst[0] = FIS(OFF_EVT);     /* base del segmento */
    erst[1] = 0;
    erst[2] = ANELLO_TRB;       /* quanti TRB ci stanno */
    erst[3] = 0;
}

/* Mette un TRB nell'anello dei comandi e suona il campanello 0.
 *
 * ! IL CAMPANELLO SI SUONA DOPO, SEMPRE. E' la scrittura che dice al
 * controller «vai a guardare»: farlo prima vuol dire mandarlo a leggere un
 * TRB che non c'e' ancora. */
static void comando(unsigned int p0, unsigned int p1, unsigned int stato,
                    unsigned int tipo, unsigned int extra)
{
    volatile unsigned int *t = VIRT(OFF_CMD + g_cmd_i * 16);

    /* `extra` sono i bit alti del dword di controllo: per quasi tutti i
     * comandi che riguardano un dispositivo, il numero di alloggiamento sta
     * in 31:24. Un Address Device senza quel campo si rivolge allo slot 0,
     * che non esiste. */
    trb_scrivi(t, p0, p1, stato,
               TRB_TIPO(tipo) | extra | (g_cmd_ciclo ? TRB_C : 0));

    g_cmd_i++;
    if (g_cmd_i == ANELLO_TRB - 1) {    /* siamo arrivati al Link */
        volatile unsigned int *l = VIRT(OFF_CMD + (ANELLO_TRB - 1) * 16);
        l[3] = TRB_TIPO(TRB_LINK) | TRB_TC | (g_cmd_ciclo ? TRB_C : 0);
        g_cmd_i = 0;
        g_cmd_ciclo ^= 1;
    }

    wr32(g_db, 0, 0);
}

/* One event, if there is one: 1 and the four words, else 0.
 *
 * ! SI RICONOSCE DAL BIT DI CICLO, NON DA UN CONTATORE. Il controller scrive i
 * TRB in fila e li marca con il ciclo corrente: uno il cui ciclo non combacia
 * e' del giro scorso, spazzatura che sembra un evento. */
static int evento_grezzo(unsigned int *out)
{
    volatile unsigned int *e = VIRT(OFF_EVT + g_evt_i * 16);
    unsigned int c = e[3];

    if ((c & TRB_C) != (g_evt_ciclo ? TRB_C : 0)) return 0;
    out[0] = e[0]; out[1] = e[1]; out[2] = e[2]; out[3] = c;

    g_evt_i++;
    if (g_evt_i == ANELLO_TRB) { g_evt_i = 0; g_evt_ciclo ^= 1; }

    /* ! SI DICE FIN DOVE SI E' LETTO, o l'anello si riempie e il controller
     * smette di consegnare. EHB si spegne scrivendoci 1. */
    wr64(g_rt, R_ERDP(0), FIS(OFF_EVT + g_evt_i * 16) | ERDP_EHB);
    return 1;
}

static int smista(const unsigned int *e);

/* Waits for an event that somebody is waiting FOR. A key, a mouse move and a
 * port change are dealt with here, whoever is waiting: a stick busy copying
 * must not freeze the pointer. 0 = nothing within ms. */
static int evento(unsigned int *out, unsigned int ms)
{
    UsbAttesa att;

    if (ms) usb_attesa(&att, ms);
    for (;;) {
        if (evento_grezzo(out)) {
            if (smista(out)) continue;
            return 1;
        }
        if (ms == 0 || !usb_aspetta(&att)) return 0;
    }
}

/* -----------------------------------------------------------------------------
 * Avvio
 * --------------------------------------------------------------------------- */
static int hc_init(void)
{
    unsigned int hcs1 = rd32(g_mmio, C_HCSPARAMS1);
    unsigned int hcc1 = rd32(g_mmio, C_HCCPARAMS1);

    g_porte    = HCS1_MAXPORTS(hcs1);
    g_slot_max = HCS1_MAXSLOTS(hcs1);
    g_ctx64    = (hcc1 & HCC1_CSZ) ? 1 : 0;

    if (g_porte == 0 || g_porte > 255) {
        printf("xhci: HCSPARAMS1 dice %u porte: non ha senso\n", g_porte);
        return 0;
    }

    bios_via();
    if (!hc_reset()) return 0;

    memset((void *)VIRT(0), 0, DMA_BYTE);
    if (!appoggio_prepara()) return 0;
    anelli_prepara();

    /* ! QUANTI SLOT SI USANO VA DICHIARATO, e il massimo non e' il valore
     * giusto: il controller alloca in base a questo numero. Ne chiediamo
     * quanti ne ha, che e' semplice e non costa niente su un emulatore; su
     * un ferro con 64 slot varra' la pena chiederne meno. */
    wr32(g_op, O_CONFIG, g_slot_max);

    wr64(g_op, O_DCBAAP, FIS(OFF_DCBAA));

    /* ! IL BIT 0 DI CRCR E' IL CICLO, NON UN PEZZO DELL'INDIRIZZO. L'anello
     * e' allineato a 64 byte, quindi i sei bit bassi sono liberi per i flag:
     * scriverci l'indirizzo nudo lascia il ciclo a 0 e il controller aspetta
     * dei comandi che, per lui, non sono ancora suoi. */
    wr64(g_op, O_CRCR, FIS(OFF_CMD) | 1);

    /* L'interrupter 0: la tabella dei segmenti, dove siamo arrivati a
     * leggere, e quante righe ha la tabella.
     *
     * ! ERSTSZ SI SCRIVE PRIMA DI ERSTBA. Scrivere la base con la dimensione
     * ancora a zero vuol dire dichiarare un anello di eventi lungo NIENTE, e
     * il controller non ha dove scrivere cio' che succede. */
    wr32(g_rt, R_ERSTSZ(0), 1);
    wr64(g_rt, R_ERDP(0), FIS(OFF_EVT));
    wr64(g_rt, R_ERSTBA(0), FIS(OFF_ERST));

    /* Si parte. */
    wr32(g_op, O_USBCMD, CMD_RS);

    {
        unsigned int t;
        for (t = 0; t < 200; t++) {
            if (!(rd32(g_op, O_USBSTS) & STS_HCH)) break;
            usleep(1000);
        }
        if (rd32(g_op, O_USBSTS) & STS_HCH) {
            printf("xhci: non parte (USBSTS 0x%x)\n", rd32(g_op, O_USBSTS));
            return 0;
        }
    }

    /* ! HSE VA GUARDATO SUBITO. «Host System Error» vuol dire che una
     * lettura DMA del controller e' stata rifiutata — cioe' che gli abbiamo
     * dato un indirizzo che non puo' leggere. E' l'errore che dice «hai
     * sbagliato un puntatore fisico», e senza guardarlo si passa un'ora a
     * cercarlo negli anelli. */
    if (rd32(g_op, O_USBSTS) & STS_HSE) {
        printf("xhci: HSE: il controller non riesce a leggere la nostra memoria\n");
        return 0;
    }

    return 1;
}

/* -----------------------------------------------------------------------------
 * La prova che gli anelli funzionano: un comando che non fa niente
 *
 * ! UN «NO OP» NON E' UNA PROVA INUTILE, E' L'UNICA PROVA PULITA. Fa il giro
 * completo — noi scriviamo un TRB, suoniamo il campanello, il controller lo
 * legge, esegue e scrive un evento che noi rileggiamo — senza che ci sia di
 * mezzo un dispositivo che possa essere lui quello rotto. Se questo passa,
 * anello dei comandi, campanello, anello degli eventi e bit di ciclo sono
 * tutti a posto; se non passa, non ha senso guardare piu' in la'.
 * --------------------------------------------------------------------------- */
static int prova_anelli(void)
{
    unsigned int e[4];

    comando(0, 0, 0, TRB_NOOP_CMD, 0);

    if (!evento(e, 1000)) {
        printf("xhci: nessun evento dopo un comando nullo: gli anelli non girano\n");
        return 0;
    }
    if (TRB_TIPO_DI(e[3]) != TRB_EV_COMANDO) {
        printf("xhci: atteso un evento di comando, arrivato il tipo %u\n",
               TRB_TIPO_DI(e[3]));
        return 0;
    }
    if (TRB_COD(e[2]) != COD_OK) {
        printf("xhci: comando nullo fallito, codice %u\n", TRB_COD(e[2]));
        return 0;
    }
    return 1;
}

/* -----------------------------------------------------------------------------
 * Un comando, e la sua risposta. Others' leftovers are skipped, not taken for
 * the answer: a transfer event of a device just unplugged comes any time.
 * --------------------------------------------------------------------------- */
static int comando_risposta(unsigned int p0, unsigned int p1, unsigned int stato,
                            unsigned int tipo, unsigned int extra, unsigned int *e)
{
    comando(p0, p1, stato, tipo, extra);
    while (evento(e, USB_MS_CONTROLLO))
        if (TRB_TIPO_DI(e[3]) == TRB_EV_COMANDO) return 1;
    return 0;
}

/* A command that must succeed; `cosa` is what it was for, in the message */
static int comando_ok(unsigned int p0, unsigned int tipo, unsigned int extra,
                      const char *cosa)
{
    unsigned int e[4];

    if (!comando_risposta(p0, 0, 0, tipo, extra, e)) {
        printf("xhci: %s: nessuna risposta\n", cosa);
        return 0;
    }
    if (TRB_COD(e[2]) != COD_OK) {
        printf("xhci: %s: codice %u\n", cosa, TRB_COD(e[2]));
        return 0;
    }
    return 1;
}

/* -----------------------------------------------------------------------------
 * The transfer rings
 *
 * ! IL TRB DI LINK VA AL BYTE 255*16, NON AL BYTE 255*4 (9 settembre 2026):
 * sbagliato, non si vede finche' l'anello non fa un giro intero, e allora il
 * controller va a leggere l'indirizzo 0.
 * --------------------------------------------------------------------------- */
static volatile unsigned int *anello_trb(const Anello *a, unsigned int i)
{
    return (volatile unsigned int *)(unsigned long)(a->virt + i * 16);
}

static void anello_pulisci(Anello *a)
{
    memset((void *)(unsigned long)a->virt, 0, 4096);
    trb_scrivi(anello_trb(a, ANELLO_TRB - 1), a->fis, 0, 0, TRB_TIPO(TRB_LINK) | TRB_TC);
    a->i = 0;
    a->ciclo = 1;
}

/* Puts a TRB; gives back its physical address, the event will name it */
static unsigned int anello_metti(Anello *a, unsigned int p0, unsigned int p1,
                                 unsigned int stato, unsigned int ctl)
{
    unsigned int fis = a->fis + a->i * 16;

    trb_scrivi(anello_trb(a, a->i), p0, p1, stato, ctl | (a->ciclo ? TRB_C : 0));
    if (++a->i == ANELLO_TRB - 1) {
        /* in the middle of a chain the link is part of it */
        anello_trb(a, a->i)[3] = TRB_TIPO(TRB_LINK) | TRB_TC | (ctl & TRB_CH) | (a->ciclo ? TRB_C : 0);
        a->i = 0;
        a->ciclo ^= 1;
    }
    return fis;
}

/* The transfer event of (slot, endpoint) for a TRB between `da` and the ring's
 * present place. A late answer to a request given up is not this one's. */
static int evento_trasf(const Disp *d, unsigned int dci, const Anello *a,
                        unsigned int da, unsigned int *e, unsigned int ms)
{
    unsigned int fino = a->fis + a->i * 16;

    while (evento(e, ms)) {
        if (TRB_TIPO_DI(e[3]) != TRB_EV_TRASF || TRB_SLOT(e[3]) != d->slot ||
            ((e[3] >> 16) & 0x1F) != dci) continue;
        if (e[0] == 0) return 1;
        if (da < fino ? (e[0] >= da && e[0] < fino) : (e[0] >= da || e[0] < fino)) return 1;
    }
    return 0;
}

/* =============================================================================
 * ! AN ENDPOINT THAT STALLED IS DEAD UNTIL TOLD OTHERWISE (0.010). On UHCI a
 * CLEAR_FEATURE to the device was enough; here the CONTROLLER halts its own
 * half too, and nothing ever passes again. This driver never knew: a mouse that
 * refuses SET_IDLE - they love to - lost its endpoint 0 for good, and a stick
 * died at its first unreadable sector. Reset Endpoint wakes it, Set TR Dequeue
 * tells it to start from where WE are, past the TRB that went to hell.
 * `fermo`: the endpoint did not halt, the request timed out: Stop Endpoint.
 * ========================================================================== */
static void ep_rimetti(Disp *d, unsigned int dci, const Anello *a, int fermo)
{
    unsigned int e[4], chi = (d->slot << 24) | (dci << 16);

    if (!comando_risposta(0, 0, 0, fermo ? TRB_STOP_EP : TRB_RESET_EP, chi, e)) return;
    comando_risposta((a->fis + a->i * 16) | (a->ciclo & 1), 0, 0, TRB_SET_DEQ, chi, e);
    if (!fermo) d->appena |= 1u << dci;
}

/* the codes after which the controller has halted the endpoint */
static int cod_ferma(unsigned int cod)
{
    return cod == COD_STALLO || cod == 3 /* babble */ || cod == 4 /* transazione */;
}

/* -----------------------------------------------------------------------------
 * Azzerare una porta della radice
 *
 * ! SERVE SOLO ALLE PORTE USB 2: su USB 3 il collegamento si addestra da solo.
 * Se una USB 3 e' rimasta a meta', il reset «caldo» (WPR) la fa ripartire.
 * --------------------------------------------------------------------------- */
static int porta_reset(unsigned int p)
{
    unsigned int v = rd32(g_op, O_PORTSC(p)), t, colpo = PSC_PR;

    for (;;) {
        if (v & PSC_PED) return 1;
        wr32(g_op, O_PORTSC(p), (v & PSC_RW_MASK) | colpo);
        /* ! SI ASPETTA PRC, NON PED: e' quello che dice che ha finito. */
        for (t = 0; t < 500; t++) {
            v = rd32(g_op, O_PORTSC(p));
            if (v & (PSC_PRC | PSC_WRC)) break;
            usleep(1000);
        }
        wr32(g_op, O_PORTSC(p), (v & PSC_RW_MASK) | (v & (PSC_PRC | PSC_WRC)));
        usleep(20000);                  /* USB 2: 10 ms before talking to it, at least */
        v = rd32(g_op, O_PORTSC(p));
        if (v & PSC_PED) return 1;
        if (colpo == PSC_WPR || PSC_SPEED(v) < 4 || !(v & PSC_CCS)) break;
        colpo = PSC_WPR;
    }
    printf("xhci: porta %u: il reset non la abilita\n", p);
    return 0;
}

#define CTX_B   (g_ctx64 ? 64u : 32u)
#define DCTX(d, n) ((volatile unsigned int *)(unsigned long)((d)->dma_virt + DISP_CTX * 4096u + CTX_B * (n)))
#define ICTX(n)    VIRT(OFF_IN_CTX + CTX_B * (n))     /* 0 = control, 1 = slot, dci + 1 */

static unsigned int maxp_da_velocita(unsigned int s)
{
    switch (s) {
    case 4: case 5: return 512;     /* super speed */
    case 3:         return 64;      /* high speed */
    default:        return 8;       /* full e low: si parte da 8 per specifica */
    }
}

/* -----------------------------------------------------------------------------
 * Un dispositivo nuovo: le sue pagine, il suo alloggiamento, il suo indirizzo
 *
 * ! QUI STA LA DIFFERENZA VERA CON UHCI. Non si manda SET_ADDRESS: si compila
 * un «contesto d'ingresso» e si chiede al controller di indirizzarlo lui. Da
 * qui in poi il dispositivo si nomina con il numero di alloggiamento.
 * --------------------------------------------------------------------------- */
static Disp *disp_nuovo(void)
{
    Disp   *d = g_liberi;
    DmaZona z;
    unsigned int i;

    if (d) {
        unsigned int v = d->dma_virt, f = d->dma_fis;

        g_liberi = d->poi;
        memset(d, 0, sizeof(*d));
        d->dma_virt = v; d->dma_fis = f;
        memset((void *)(unsigned long)v, 0, DISP_PAGINE * 4096u);
    } else {
        z.byte = DISP_PAGINE * 4096u;
        d = (Disp *)calloc(1, sizeof(*d));
        if (!d || dma_alloc(&z) != 0) {
            printf("xhci: niente memoria per un altro dispositivo\n");
            free(d);
            return 0;
        }
        d->dma_virt = z.virt; d->dma_fis = z.fisico;
    }
    d->ep0.virt = d->dma_virt + DISP_EP0 * 4096u;
    d->ep0.fis  = d->dma_fis  + DISP_EP0 * 4096u;
    anello_pulisci(&d->ep0);
    for (i = 0; i < HID_MAX; i++) {
        d->hid[i].a.virt   = d->dma_virt + (DISP_ANELLI + i) * 4096u;
        d->hid[i].a.fis    = d->dma_fis  + (DISP_ANELLI + i) * 4096u;
        d->hid[i].buf_virt = d->dma_virt + DISP_BUF * 4096u + i * 1024u;
        d->hid[i].buf_fis  = d->dma_fis  + DISP_BUF * 4096u + i * 1024u;
    }
    d->bin = d->hid[0].a;               /* a stick has no HID: same pages */
    d->bout = d->hid[1].a;
    d->blk = -1;
    return d;
}

/* Il numero lo da' il controller, e sta nell'EVENTO, non nel comando. */
static int enable_slot(Disp *d)
{
    unsigned int e[4], s;

    if (!comando_risposta(0, 0, 0, TRB_ENABLE_SLOT, 0, e) || TRB_COD(e[2]) != COD_OK) {
        printf("xhci: il controller non da' un altro alloggiamento\n");
        return 0;
    }
    s = TRB_SLOT(e[3]);
    if (s == 0 || s > g_slot_max) {
        printf("xhci: alloggiamento %u fuori intervallo\n", s);
        return 0;
    }
    d->slot = s;
    return 1;
}

static int indirizza(Disp *d)
{
    volatile unsigned int *ic, *sc, *ep0;

    memset((void *)VIRT(OFF_IN_CTX), 0, 4096);
    ic = ICTX(0); sc = ICTX(1); ep0 = ICTX(2);

    ic[1] = 0x3;                        /* slot and endpoint 0: both count */

    /* ! LA «STRINGA DI PERCORSO»: e' il controller a instradare i pacchetti, e
     * deve sapere da quale porta di quale hub si arriva, quattro bit per
     * livello. */
    sc[0] = (1u << 27) | ((d->vel & 0xF) << 20) | (d->percorso & 0xFFFFF);
    sc[1] = (d->radice & 0xFF) << 16;
    /* Chi va piano dietro un hub veloce parla attraverso il suo «transaction
     * translator». */
    sc[2] = (d->tt_slot & 0xFF) | ((d->tt_porta & 0xFF) << 8);

    /* ! IL BIT 0 DEL PUNTATORE E' IL CICLO, come in CRCR. */
    d->maxp0 = maxp_da_velocita(d->vel);
    ep0[1] = (3u << 1) | (4u << 3) | (d->maxp0 << 16);
    ep0[2] = d->ep0.fis | 1;
    ep0[4] = 8;

    VIRT(OFF_DCBAA)[d->slot * 2]     = d->dma_fis + DISP_CTX * 4096u;
    VIRT(OFF_DCBAA)[d->slot * 2 + 1] = 0;

    if (!comando_ok(FIS(OFF_IN_CTX), TRB_ADDR_DEV, d->slot << 24, "indirizzamento")) return 0;
    usleep(20000);                      /* the device's time to take it: the book says 2 ms, a real PC wanted more */
    return 1;
}

/* ! SERVE A FULL SPEED: si parte da un endpoint 0 da 8 byte, si legge il
 * descrittore e poi si CORREGGE. */
static int valuta_maxp0(Disp *d, unsigned int maxp)
{
    volatile unsigned int *ep0, *vero = DCTX(d, 1);
    unsigned int k;

    memset((void *)VIRT(OFF_IN_CTX), 0, 4096);
    ep0 = ICTX(2);
    ICTX(0)[1] = 0x2;
    for (k = 0; k < 5; k++) ep0[k] = vero[k];
    ep0[1] = (ep0[1] & 0x0000FFFFu) | (maxp << 16);
    if (!comando_ok(FIS(OFF_IN_CTX), TRB_EVAL_CTX, d->slot << 24, "Evaluate Context")) return 0;
    d->maxp0 = maxp;
    return 1;
}

/* the slot context as the controller has it, with `voci` entries */
static volatile unsigned int *slot_copia(Disp *d, unsigned int voci)
{
    volatile unsigned int *sc, *vero = DCTX(d, 0);

    memset((void *)VIRT(OFF_IN_CTX), 0, 4096);
    sc = ICTX(1);
    sc[0] = (vero[0] & 0x07FFFFFFu) | (voci << 27);
    sc[1] = vero[1];
    sc[2] = vero[2];
    sc[3] = vero[3];
    return sc;
}

/* ! SE NON GLIELO SI DICE CHE E' UN HUB, RIFIUTA CIO' CHE STA DIETRO. From xHCI
 * 0.96 on it is Configure Endpoint that takes the hub bit: Evaluate Context
 * says "fine" and ignores it, the bastard. */
static int hub_dichiara(Disp *d)
{
    volatile unsigned int *sc = slot_copia(d, 1);

    ICTX(0)[1] = 0x1;
    sc[0] |= 1u << 26;
    sc[1] = (sc[1] & 0x00FFFFFFu) | ((d->porte_hub & 0xFF) << 24);
    return comando_ok(FIS(OFF_IN_CTX), g_versione > 0x95 ? TRB_CONFIG_EP : TRB_EVAL_CTX,
                      d->slot << 24, "l'hub al controller");
}

static Disp *disp_di_slot(unsigned int slot)
{
    Disp *d;

    for (d = g_disp; d; d = d->poi) if (d->slot == slot) return d;
    return 0;
}

/* -----------------------------------------------------------------------------
 * Un trasferimento di controllo: setup, dati, stato
 *
 * ! LA FIRMA E' QUELLA DI UsbControllo: la cucitura con la meta' comune. `dev`
 * qui e' il numero di ALLOGGIAMENTO.
 * --------------------------------------------------------------------------- */
static int controllo(unsigned int dev, unsigned int rt, unsigned int req,
                     unsigned int val, unsigned int idx,
                     void *dati, unsigned int len, int in)
{
    Disp        *d = disp_di_slot(dev);
    unsigned int e[4], da, cod;

    if (!d || len > 4096) return -1;
    if (len) memset((void *)VIRT(OFF_BUF), 0, len);     /* a short answer leaves zeros */
    if (!in && len && dati) memcpy((void *)VIRT(OFF_BUF), dati, len);

    /* TRT (17:16): 0 = niente dati, 2 = IN, 3 = OUT */
    da = anello_metti(&d->ep0, rt | (req << 8) | (val << 16), idx | (len << 16), 8,
                      TRB_TIPO(TRB_SETUP) | TRB_IDT |
                      (len ? (in ? (2u << 16) : (3u << 16)) : 0));
    if (len)
        anello_metti(&d->ep0, FIS(OFF_BUF), 0, len,
                     TRB_TIPO(TRB_DATI) | (in ? TRB_DIR_IN : 0));
    /* ! LO STATO VA NEL VERSO OPPOSTO AI DATI */
    anello_metti(&d->ep0, 0, 0, 0,
                 TRB_TIPO(TRB_STATO) | TRB_IOC | (len && in ? 0 : TRB_DIR_IN));
    wr32(g_db, dev * 4, 1);

    if (!evento_trasf(d, 1, &d->ep0, da, e, USB_MS_CONTROLLO)) {
        if (g_verboso) printf("xhci: il trasferimento di controllo non risponde\n");
        ep_rimetti(d, 1, &d->ep0, 1);
        return -1;
    }
    /* ! «PACCHETTO CORTO» NON E' UN ERRORE: chiedendone 255 ne arrivano 18. */
    cod = TRB_COD(e[2]);
    if (cod != COD_OK && cod != COD_CORTO) {
        if (g_verboso) printf("xhci: controllo %02x/%02x: codice %u\n", rt, req, cod);
        if (cod_ferma(cod)) ep_rimetti(d, 1, &d->ep0, 0);
        return -1;
    }
    if (in && dati && len) memcpy(dati, (void *)VIRT(OFF_BUF), len);
    return 0;
}

/* L'xHCI numera gli endpoint a modo suo: N in ingresso e' 2N+1, in uscita 2N. */
#define DCI_IN(n)   ((n) * 2u + 1u)
#define DCI_OUT(n)  ((n) * 2u)

/* ! L'INTERVALLO NON E' IL bInterval DEL DESCRITTORE: l'xHCI vuole il LOGARITMO
 * in base 2 dei microframe, il descrittore full/low dice MILLISECONDI. */
static unsigned int intervallo_xhci(unsigned int vel, unsigned int b)
{
    unsigned int e = 3, v = b ? b : 1;

    if (vel >= 3) return (v > 16 ? 16 : v) - 1;     /* high, super: gia' log2 */
    while (v > 1) { v >>= 1; e++; }
    return e > 10 ? 10 : e;                         /* 3..10 (tabella 6-12) */
}

static void ep_scrivi(unsigned int dci, unsigned int tipo, unsigned int maxp,
                      unsigned int intervallo, const Anello *a)
{
    volatile unsigned int *ec = ICTX(dci + 1);

    ec[0] = intervallo << 16;
    ec[1] = (3u << 1) | (tipo << 3) | (maxp << 16);
    ec[2] = a->fis | 1;
    ec[3] = 0;
    /* periodic ones also say how much they move per interval: 0 there and a
     * real controller reserves no bandwidth at all */
    ec[4] = maxp | (tipo == 7 ? maxp << 16 : 0);
}

/* -----------------------------------------------------------------------------
 * The HID half: keyboards and mice, all of them
 * --------------------------------------------------------------------------- */
static void hid_arma(Disp *d, HidVivo *h)
{
    anello_metti(&h->a, h->buf_fis, 0, h->maxp, TRB_TIPO(TRB_NORMALE) | TRB_IOC | TRB_ISP);
    wr32(g_db, d->slot * 4, h->dci);
}

static unsigned int topi(unsigned int *bottoni)
{
    unsigned int n = 0, b = 0;
    Disp *d;
    int   k;

    for (d = g_disp; d; d = d->poi)
        for (k = 0; k < d->n_hid; k++)
            if (d->hid[k].proto == USB_PROTO_MOUSE) { n++; b |= d->hid[k].bottoni; }
    if (bottoni) *bottoni = b;
    return n;
}

/* the device's half of an answer; mouse_lettori.h does the sums */
static void ml_base(MouseStato *s)
{
    s->presente = topi(&s->bottoni) != 0;
    s->modificatori = 0;
}

/* The controller has something from an HID endpoint */
static void hid_evento(Disp *d, HidVivo *h, const unsigned int *e)
{
    unsigned char r[8];
    unsigned int  cod = TRB_COD(e[2]), resto = e[2] & 0x00FFFFFF;
    unsigned int  n = resto <= h->maxp ? h->maxp - resto : 0;

    if (d->staccato) return;
    if (cod != COD_OK && cod != COD_CORTO) {
        /* 26, 27: stopped by us. The rest is an error, and listening goes on -
         * but not for ever: a pulled plug errors as fast as it can. */
        if (cod == 26 || cod == 27 || ++h->errori >= HID_ERRORI) return;
        d->guasto = 1;                  /* the main loop puts it right */
        return;
    }
    h->errori = 0;
    memset(r, 0, sizeof(r));
    if (n > sizeof(r)) n = sizeof(r);
    memcpy(r, (void *)(unsigned long)h->buf_virt, n);
    hid_arma(d, h);

    if (h->proto == USB_PROTO_TASTIERA) {
        if (n == 8) usb_tastiera_di(r, h->prima, g_kbd_pid);
    } else if (g_mouse_aperto == 1 && n >= 3) {
        int dx = 0, dy = 0;

        if (usb_mouse_rapporto(r, n, &dx, &dy, &h->bottoni)) {
            ml_muovi(dx, dy, usb_mouse_wheel(r, n));
            ml_servi();
        }
    }
}

/* Events nobody waits for: 1 = dealt with */
static int smista(const unsigned int *e)
{
    unsigned int tipo = TRB_TIPO_DI(e[3]), dci;
    Disp *d;
    int   k;

    if (tipo == TRB_EV_PORTA) { g_porte_mosse = 1; return 1; }
    if (tipo != TRB_EV_TRASF) return 0;
    dci = (e[3] >> 16) & 0x1F;
    d = disp_di_slot(TRB_SLOT(e[3]));
    if (!d) return 1;                   /* unplugged meanwhile */
    for (k = 0; k < d->n_hid; k++)
        if (d->hid[k].dci == dci) { hid_evento(d, &d->hid[k], e); return 1; }
    return 0;
}

/* endpoints an error has halted: out of the event path, commands wait on it */
static void hid_ripara(Disp *d)
{
    int k;

    if (!d->guasto) return;
    d->guasto = 0;
    for (k = 0; k < d->n_hid; k++) {
        HidVivo *h = &d->hid[k];

        if (h->errori == 0 || h->errori >= HID_ERRORI) continue;
        if ((DCTX(d, h->dci)[0] & 7) == 2) {    /* halted */
            controllo(d->slot, 0x02, 1, 0, (h->dci >> 1) | 0x80, 0, 0, 0);
            ep_rimetti(d, h->dci, &h->a, 0);
        }
        hid_arma(d, h);
    }
}

static int hid_prepara(Disp *d)
{
    UsbHid       v[HID_MAX];
    unsigned int voci = 0, bit = 1;
    int          n, k;

    n = usb_configura_hid_tutte(controllo, d->slot, &d->dev, v, HID_MAX, g_verboso);
    if (n <= 0) return 0;

    for (k = 0; k < n; k++) if (DCI_IN(v[k].ep) > voci) voci = DCI_IN(v[k].ep);
    slot_copia(d, voci);
    for (k = 0; k < n; k++) {
        HidVivo *h = &d->hid[k];

        h->proto = v[k].proto;
        h->dci   = DCI_IN(v[k].ep);
        h->maxp  = v[k].ep_maxp > 1024 ? 1024 : v[k].ep_maxp;
        anello_pulisci(&h->a);
        ep_scrivi(h->dci, 7, h->maxp, intervallo_xhci(d->vel, v[k].ep_intervallo), &h->a);
        bit |= 1u << h->dci;
    }
    ICTX(0)[1] = bit;
    if (!comando_ok(FIS(OFF_IN_CTX), TRB_CONFIG_EP, d->slot << 24, "gli endpoint HID")) return 0;

    for (k = 0; k < n; k++) {
        if (v[k].proto == USB_PROTO_TASTIERA) {
            /* ! NON SI REGISTRA IL SERVIZIO "kbd": si mandano SCANCODE a chi lo
             * serve gia'. La ragione per esteso sta in usb_comune.c. */
            unsigned int t;

            for (t = 0; g_kbd_pid < 0 && t < 50; t++) {
                g_kbd_pid = ipc_lookup(KBD_SERVICE_NAME);
                if (g_kbd_pid < 0) usleep(100000);
            }
            if (g_kbd_pid < 0)
                printf("xhci: il servizio '%s' non c'e': a chi consegno i tasti?\n", KBD_SERVICE_NAME);
            printf("xhci: tastiera USB, endpoint %u\n", v[k].ep);
        } else {
            if (g_mouse_aperto == 0) {
                g_mouse_aperto = ipc_register(MOUSE_SERVICE_NAME) < 0 ? -1 : 1;
                /* the controller is the mouse now: root and who sits at a console */
                if (g_mouse_aperto == 1) ipc_filtro(IPC_FILTRO_CONSOLE);
            }
            printf("xhci: mouse USB, endpoint %u%s\n", v[k].ep,
                   g_mouse_aperto == 1 ? "" : " (ma c'e' gia' un altro mouse: non lo servo)");
        }
    }
    d->n_hid = n;                       /* from here on its events are taken */
    for (k = 0; k < n; k++) hid_arma(d, &d->hid[k]);
    if (topi(0)) ml_cambiato();
    usb_porta_stato(v[0].proto == USB_PROTO_TASTIERA ? USB_P_TASTIERA : USB_P_MOUSE);
    return 1;
}

/* -----------------------------------------------------------------------------
 * The storage half: sticks and disks, all of them
 *
 * Un trasferimento bulk, chiamato da usb_massa.c attraverso il suo puntatore.
 * ! IL BUFFER DEL CHIAMANTE NON PUO' ANDARE AL CONTROLLER COSI' COM'E': il
 * controller legge indirizzi FISICI, si copia dalla pagina DMA. E ISP va
 * acceso, o una risposta corta non genera nessun evento.
 * --------------------------------------------------------------------------- */
static int bulk_xhci(unsigned int dev, unsigned int ep, void *dati,
                     unsigned int len, int in)
{
    Disp        *d = disp_di_slot(dev);
    Anello      *a;
    unsigned int e[4], dci, da, cod, resto, avuti, primo, due = 0;

    (void)ep;                           /* il verso dice gia' quale */
    if (!d || d->staccato || len > BULK_MAX || d->dci_in == 0) return -1;
    a   = in ? &d->bin : &d->bout;
    dci = in ? d->dci_in : d->dci_out;
    d->appena &= ~(1u << dci);

    if (!in && len > 0) memcpy((void *)VIRT(OFF_BULK), dati, len);
    primo = 0x10000u - (FIS(OFF_BULK) & 0xFFFFu);       /* up to the border */
    if (primo >= len) {
        da = anello_metti(a, FIS(OFF_BULK), 0, len, TRB_TIPO(TRB_NORMALE) | TRB_IOC | TRB_ISP);
    } else {
        unsigned int mp = in ? d->dev.ep_in_maxp : d->dev.ep_out_maxp;
        unsigned int td = mp ? (len - primo + mp - 1) / mp : 1;     /* packets still to come */

        da  = anello_metti(a, FIS(OFF_BULK), 0, primo | ((td > 31 ? 31 : td) << 17),
                           TRB_TIPO(TRB_NORMALE) | TRB_ISP | TRB_CH);
        due = anello_metti(a, FIS(OFF_BULK) + primo, 0, len - primo,
                           TRB_TIPO(TRB_NORMALE) | TRB_IOC | TRB_ISP);
    }
    wr32(g_db, dev * 4, dci);

    if (!evento_trasf(d, dci, a, da, e, USB_MS_BULK)) {
        printf("xhci: trasferimento bulk senza risposta\n");
        ep_rimetti(d, dci, a, 1);
        return -1;
    }
    cod = TRB_COD(e[2]);
    if (cod_ferma(cod)) ep_rimetti(d, dci, a, 0);
    if (cod == COD_STALLO) return USB_MASSA_STALLO;
    if (cod != COD_OK && cod != COD_CORTO) {
        if (g_verboso) printf("xhci: bulk, codice %u\n", cod);
        return -1;
    }
    resto = e[2] & 0x00FFFFFFu;
    /* the residue is the TRB's the event names, not the whole transfer's */
    avuti = (due && e[0] == da) ? primo : len;
    avuti = (resto <= avuti) ? (avuti - resto) : 0;
    if (in && avuti > 0) memcpy(dati, (void *)VIRT(OFF_BULK), avuti);
    return (int)avuti;
}

/* I due endpoint insieme, con un comando solo; il numero di voci dello slot e'
 * il DCI piu' alto. `togli`: the endpoints to take away first - it is the way
 * to a fresh toggle on an endpoint that is not halted. */
static int bulk_configura(Disp *d, unsigned int quali, unsigned int togli)
{
    slot_copia(d, d->dci_in > d->dci_out ? d->dci_in : d->dci_out);
    if (quali & (1u << d->dci_in)) {
        anello_pulisci(&d->bin);
        ep_scrivi(d->dci_in, 6, d->dev.ep_in_maxp, 0, &d->bin);
    }
    if (quali & (1u << d->dci_out)) {
        anello_pulisci(&d->bout);
        ep_scrivi(d->dci_out, 2, d->dev.ep_out_maxp, 0, &d->bout);
    }
    ICTX(0)[0] = togli;
    ICTX(0)[1] = 1u | quali;
    return comando_ok(FIS(OFF_IN_CTX), TRB_CONFIG_EP, d->slot << 24, "gli endpoint bulk");
}

/* The device has zeroed its packet count: ours must follow. Reset Endpoint has
 * done it already if the endpoint had halted. */
static void bulk_toggle(unsigned int dev, unsigned int ep, int in)
{
    Disp        *d = disp_di_slot(dev);
    unsigned int e[4], dci;

    (void)ep;
    if (!d || d->staccato) return;
    dci = in ? d->dci_in : d->dci_out;
    if (d->appena & (1u << dci)) { d->appena &= ~(1u << dci); return; }
    comando_risposta(0, 0, 0, TRB_STOP_EP, (d->slot << 24) | (dci << 16), e);
    bulk_configura(d, 1u << dci, 1u << dci);
}

static int massa_offri(Disp *d)
{
    char nome[40];

    if (!usb_massa_pronta(&d->m)) { usb_porta_stato(USB_P_NON_PRONTA); return 0; }
    if (usb_massa_nome(&d->m, nome, sizeof(nome)) && nome[0]) {
        printf("xhci: %s\n", nome);
        usb_porta_nomi(nome, NULL);
    }
    if (!usb_massa_capacita(&d->m)) {
        printf("xhci: il supporto non dice quanto e' grande\n");
        return 0;
    }
    d->blk = usb_massa_offri(&d->m, "usb0", d->nome, sizeof(d->nome));
    if (d->blk < 0) return 0;
    d->massa = MASSA_SERVITA;
    return 1;
}

/* ! SI PROVA PRIMA DELL'HID: usb_configura_massa() non tocca niente finche'
 * non ha trovato i due endpoint bulk. */
static int massa_prepara(Disp *d)
{
    if (!usb_configura_massa(controllo, d->slot, &d->dev, g_verboso)) return 0;
    d->dci_in  = DCI_IN(d->dev.ep_in);
    d->dci_out = DCI_OUT(d->dev.ep_out);
    if (!bulk_configura(d, (1u << d->dci_in) | (1u << d->dci_out), 0)) return 0;

    memset(&d->m, 0, sizeof(d->m));
    d->m.ctl           = controllo;
    d->m.bulk          = bulk_xhci;
    d->m.toggle_azzera = bulk_toggle;
    d->m.dev           = d->slot;
    d->m.ep_in         = d->dev.ep_in;
    d->m.ep_out        = d->dev.ep_out;
    d->m.interfaccia   = d->dev.interfaccia;
    d->m.verboso       = g_verboso;
    d->massa = MASSA_ESPULSA;           /* until it is offered */
    massa_offri(d);
    return 1;
}

/* -----------------------------------------------------------------------------
 * Come and go
 * --------------------------------------------------------------------------- */

/* Is x behind h (or h itself)? The route's low nibbles are the way there. */
static int dietro(const Disp *x, const Disp *h)
{
    return x->radice == h->radice && x->livello >= h->livello &&
           (x->percorso & ((1u << (h->livello * 4)) - 1)) == h->percorso;
}

/* Everything from `h` outwards is gone. A disk still mounted stays, answering
 * errors, until somebody unmounts it: massa_guarda() finishes the job. */
static void stacca(const Disp *h)
{
    Disp       **p = &g_disp, *d;
    Disp         capo = *h;             /* h itself may go */
    unsigned int e[4], aveva_topi = topi(0);
    static const unsigned char zero[8];
    int          k;

    while ((d = *p) != 0) {
        if (d->staccato || !dietro(d, &capo)) { p = &d->poi; continue; }
        printf("xhci: staccato  %04x:%04x\n", d->dev.venditore, d->dev.prodotto);
        for (k = 0; k < d->n_hid; k++)  /* a key held while the plug is pulled */
            if (d->hid[k].proto == USB_PROTO_TASTIERA)
                usb_tastiera_di(zero, d->hid[k].prima, g_kbd_pid);
        d->n_hid = 0;
        d->porte_hub = 0;
        if (d->slot) {
            comando_risposta(0, 0, 0, TRB_DISABLE_SLOT, d->slot << 24, e);
            VIRT(OFF_DCBAA)[d->slot * 2] = 0;
            d->slot = 0;
        }
        if (d->massa == MASSA_SERVITA && blk_espelli(d->nome) != 0) {
            printf("xhci: %s e' ancora montato: le letture daranno errore\n", d->nome);
            d->staccato = 1;
            p = &d->poi;
            continue;
        }
        *p = d->poi;
        d->poi = g_liberi;
        g_liberi = d;
    }
    if (aveva_topi) ml_cambiato();
}

/* Legge i descrittori e corregge l'endpoint 0 dichiarato a scatola chiusa. */
static int conosci(Disp *d)
{
    if (!usb_desc_corto(controllo, d->slot, &d->dev)) {
        printf("xhci: il dispositivo non risponde al primo descrittore\n");
        return 0;
    }
    /* ! A SUPER SPEED QUEL NUMERO NON E' UNA MISURA, E' UN ESPONENTE (sempre 9,
     * cioe' 512). Si guarda la velocita', non il valore. */
    if (d->vel >= 4 && d->dev.maxp0 < 16) d->dev.maxp0 = 1u << d->dev.maxp0;
    if (d->dev.maxp0 != d->maxp0 && !valuta_maxp0(d, d->dev.maxp0)) return 0;

    if (!usb_desc_lungo(controllo, d->slot, &d->dev)) {
        usb_desc_dice("xhci");
        return 0;
    }
    printf("xhci: dispositivo  USB %x.%02x  %04x:%04x  %s, porta %u%s\n",
           (d->dev.versione >> 8) & 0xFF, d->dev.versione & 0xFF,
           d->dev.venditore, d->dev.prodotto, velocita_nome(d->vel), d->radice,
           d->livello ? " dietro un hub" : "");
    return 1;
}

static int hub_prepara(Disp *d)
{
    unsigned int porte = 0, attesa = 0;

    /* ! THE USB 3 HALF OF A HUB speaks another dialect (descriptor 0x2A, other
     * bits in the port status) and there is none in QEMU to try it on. Its USB 2
     * half is a device of its own and is served: keyboards and mice are there. */
    if (d->vel >= 4) {
        printf("xhci: la meta' USB 3 di un hub: non la servo (la sua meta' USB 2 si')\n");
        return 0;
    }
    if (d->livello >= 5) { printf("xhci: troppi hub in fila\n"); return 0; }
    if (controllo(d->slot, 0x00, USB_REQ_SET_CONF, 1, 0, 0, 0, 0) != 0 ||
        !usb_hub_descrittore(controllo, d->slot, &porte, &attesa)) {
        printf("xhci: l'hub non risponde\n");
        return 0;
    }
    if (porte > 15) porte = 15;         /* a route has four bits per hub */
    d->porte_hub = porte;
    if (!hub_dichiara(d)) { d->porte_hub = 0; return 0; }
    usb_hub_accendi(controllo, d->slot, porte, attesa);
    printf("xhci: hub con %u porte\n", porte);
    usb_porta_stato(USB_P_ALTRO);
    g_porte_mosse = 1;                  /* look behind it */
    return 1;
}

/* A new device: `su` is the hub it hangs from (0 = the root), `porta` where */
static void attacca(const Disp *su, unsigned int porta, unsigned int vel)
{
    Disp        *d = disp_nuovo(), **p;
    unsigned int e[4];

    if (!d) return;
    d->vel    = vel;
    d->radice = porta;
    if (su) {
        d->radice   = su->radice;
        d->livello  = su->livello + 1;
        d->percorso = su->percorso | (porta << (su->livello * 4));
        if (vel < 3 && su->vel == 3) { d->tt_slot = su->slot; d->tt_porta = porta; }
        else if (vel < 3)            { d->tt_slot = su->tt_slot; d->tt_porta = su->tt_porta; }
    }
    /* for usb -status: the root port, a hub's shows the last thing found on it */
    usb_porta(0, d->radice - 1, su ? USB_P_ALTRO : USB_P_ERRORE);

    /* at the end of the list: controllo() finds it by its slot */
    for (p = &g_disp; *p; p = &(*p)->poi) ;
    *p = d;
    if (enable_slot(d)) {
        if (indirizza(d) && conosci(d)) {
            if (!su) usb_porta_dispositivo(&d->dev);
            if (d->dev.classe == USB_CLASSE_HUB) hub_prepara(d);
            else if (!massa_prepara(d) && !hid_prepara(d)) {
                usb_porta_stato(USB_P_ALTRO);
                if (g_verboso) printf("xhci: non e' roba per questo driver\n");
            }
            return;                     /* known, even if of no use: not tried again */
        }
        comando_risposta(0, 0, 0, TRB_DISABLE_SLOT, d->slot << 24, e);
        VIRT(OFF_DCBAA)[d->slot * 2] = 0;
    }
    for (p = &g_disp; *p != d; p = &(*p)->poi) ;
    *p = d->poi;
    d->poi = g_liberi;
    g_liberi = d;
}

static const char *velocita_nome(unsigned int s)
{
    switch (s) {
    case 1:  return "full (12 Mbit)";
    case 2:  return "low (1,5 Mbit)";
    case 3:  return "high (480 Mbit)";
    case 4:  return "super (5 Gbit)";
    case 5:  return "super+ (10 Gbit)";
    default: return "velocita' sconosciuta";
    }
}

/* Le velocita' comuni, nei numeri dell'xHCI */
static unsigned int vel_xhci(unsigned int v)
{
    switch (v) {
    case USB_VEL_LOW:  return 2;
    case USB_VEL_HIGH: return 3;
    default:           return 1;    /* full */
    }
}

static Disp *disp_in(unsigned int radice, unsigned int percorso, unsigned int livello)
{
    Disp *d;

    for (d = g_disp; d; d = d->poi)
        if (!d->staccato && d->radice == radice && d->livello == livello &&
            d->percorso == percorso) return d;
    return 0;
}

/* The root ports: who came, who left. `rifai`: usb -refresh, the ports that
 * failed are tried again. */
static unsigned char g_provata[256];

static void porte_giro(int rifai)
{
    unsigned int p;

    for (p = 1; p <= g_porte; p++) {
        unsigned int v = rd32(g_op, O_PORTSC(p));
        Disp *d = disp_in(p, 0, 0);

        if (!(v & PSC_PP)) {            /* accendere la corrente */
            wr32(g_op, O_PORTSC(p), (v & PSC_RW_MASK) | PSC_PP);
            usleep(20000);
            v = rd32(g_op, O_PORTSC(p));
        }
        /* I cambiamenti visti si azzerano, o non ne arrivano altri. */
        if (v & PSC_CAMBI)
            wr32(g_op, O_PORTSC(p), (v & PSC_RW_MASK) | (v & PSC_CAMBI));

        /* gone, or gone and back between two looks (CSC with somebody there) */
        if (d && (!(v & PSC_CCS) || (v & PSC_CSC))) { stacca(d); d = 0; }
        if (!(v & PSC_CCS)) {
            if (g_provata[p] || usb_porta_vale(0, p - 1) != USB_P_VUOTA)
                usb_porta(0, p - 1, USB_P_VUOTA);
            g_provata[p] = 0;
            continue;
        }
        if (d || (g_provata[p] && !rifai && !(v & PSC_CSC))) continue;
        g_provata[p] = 1;
        usleep(100000);                 /* contacts bounce: 100 ms, says the book */
        if (!porta_reset(p)) { usb_porta(0, p - 1, USB_P_ERRORE); continue; }
        attacca(0, p, PSC_SPEED(rd32(g_op, O_PORTSC(p))));
    }
}

/* The ports of the hubs. There is no recursion: a hub found here is appended to
 * the list, and this same walk gets to it. */
static void hub_giro(void)
{
    Disp *h;

    for (h = g_disp; h; h = h->poi) {
        unsigned int p;

        for (p = 1; p <= h->porte_hub; p++) {
            unsigned char st[4] = { 0, 0, 0, 0 };
            unsigned int  vel = USB_VEL_FULL, bit = 1u << p;
            Disp         *d;

            if (controllo(h->slot, 0xA3, 0, 0, p, st, 4, 1) != 0) break;
            d = disp_in(h->radice, h->percorso | (p << (h->livello * 4)), h->livello + 1);
            if (st[2] & 1) controllo(h->slot, 0x23, 1, USB_HUB_F_C_CONNECT, p, 0, 0, 0);
            if (d && (!(st[0] & 1) || (st[2] & 1))) stacca(d);
            if (!(st[0] & 1) || (st[2] & 1)) h->viste &= ~bit;
            if (!(st[0] & 1) || (h->viste & bit)) continue;
            h->viste |= bit;
            usleep(100000);
            if (!usb_hub_porta_pronta(controllo, h->slot, p, &vel)) continue;
            usleep(20000);              /* reset recovery, as on the root */
            attacca(h, p, vel_xhci(vel));
        }
    }
}

/* Disks ejected, or gone for good. `rifai`: offer the ejected ones again. */
static void massa_guarda(int rifai)
{
    Disp   **p = &g_disp, *d;

    while ((d = *p) != 0) {
        if (d->massa == MASSA_SERVITA) {
            if (d->staccato) blk_espelli(d->nome);      /* unmounted by now? */
            if (!usb_massa_c_e(d->nome)) {
                d->massa = MASSA_ESPULSA;
                if (d->livello == 0 && !d->staccato) {
                    usb_porta(0, d->radice - 1, USB_P_ESPULSA);
                    usb_porta_nomi(NULL, "");
                }
                printf("xhci: %s e' stato espulso: la chiavetta si puo' togliere.\n", d->nome);
            }
        }
        if (d->staccato && d->massa == MASSA_ESPULSA) {
            *p = d->poi;
            d->poi = g_liberi;
            g_liberi = d;
            continue;
        }
        if (rifai && d->massa == MASSA_ESPULSA) {
            if (d->livello == 0) usb_porta(0, d->radice - 1, USB_P_COLLEGATA);
            massa_offri(d);
        }
        p = &d->poi;
    }
}

/* Il ciclo di servizio: porte, tasti, dischi e chi chiede. */
static void servi(void)
{
    unsigned int prossimo = 0;

    for (;;) {
        unsigned int  e[4], ora, attesa;
        int           dischi = 0, vivi = 0, rifai = usb_sportello_riprova();
        IpcMessage    meta;
        unsigned char payload[64];
        Disp         *d;

        while (evento_grezzo(e)) smista(e);

        ora = uptime_ms();
        if (g_porte_mosse || rifai) {
            g_porte_mosse = 0;
            porte_giro(rifai);
            hub_giro();
            massa_guarda(rifai);
        } else if ((int)(ora - prossimo) >= 0) {        /* once a second */
            hub_giro();
            massa_guarda(0);
            prossimo = ora + 1000;
        }

        for (d = g_disp; d; d = d->poi) {
            hid_ripara(d);
            vivi += d->n_hid;
            dischi += d->massa == MASSA_SERVITA;
        }

        /* ! SI ASPETTA POCO CON UNA TASTIERA O UN MOUSE; with none of them
         * nobody is in a hurry, a new plug can wait a fifth of a second. */
        attesa = vivi ? 10 : 200;
        if (dischi) {
            BlkRichiesta r;

            if (usb_massa_attendi(&r, attesa) == 0) {
                for (d = g_disp; d; d = d->poi)
                    if (d->massa == MASSA_SERVITA && d->blk == (int)r.quale) break;
                if (d && !d->staccato) usb_massa_richiesta(&d->m, &r);
                else                   blk_risposta(&r, -EIO);
            }
            attesa = IPC_SUBITO;
        }
        while (ipc_recv_timeout(&meta, payload, sizeof(payload), attesa) >= 0) {
            attesa = IPC_SUBITO;
            if (meta.tipo == MOUSE_MSG_LEGGI) {
                unsigned int attendi = 0;

                if (meta.len >= sizeof(unsigned int)) memcpy(&attendi, payload, sizeof(unsigned int));
                ml_leggi(meta.sender_pid, attendi, topi(0) != 0);
            } else {
                usb_sportello_rispondi(&meta);          /* usb -status */
            }
        }
    }
}

/* -----------------------------------------------------------------------------
 * Trovare il controller sul PCI
 *
 * ! LA CLASSE E' LA STESSA DELL'UHCI: cambia l'INTERFACCIA. 0x0C/0x03 vuol
 * dire «un controller USB», e il terzo byte dice quale: 0x00 UHCI, 0x10 OHCI,
 * 0x20 EHCI, 0x30 xHCI. Cercare per classe e prendere il primo che capita
 * vuol dire guidare un UHCI credendolo un xHCI.
 * --------------------------------------------------------------------------- */
/* `quale`: the Nth of the bus. A board of today has two or three. */
static int cerca_xhci(unsigned int quale, unsigned int *irq, unsigned long long *bar)
{
    PciRichiesta   r;
    PciDispositivo d;
    IpcMessage     meta;
    unsigned char  buf[IPC_MSG_MAX_DATA];
    int pid = -1, ord;
    unsigned int attesa;

    /* Si aspetta il servizio PCI invece di pretenderlo pronto: questo driver
     * deve poter partire come modulo all'avvio, e i moduli partono tutti
     * insieme. Stessa ragione scritta in uhci.c. */
    for (attesa = 0; attesa < 50; attesa++) {
        pid = ipc_lookup(PCI_SERVIZIO);
        if (pid >= 0) break;
        usleep(100000);
    }
    if (pid < 0) {
        printf("xhci: il servizio PCI non c'e'. Avvialo:  /dev/pci.drv &\n");
        return 0;
    }

    for (ord = 0; ; ord++) {
        int t, avuto = 0;

        r.ordinale    = (unsigned int)ord;
        r.classe      = 0x0C;
        r.sottoclasse = 0x03;
        r.venditore   = PCI_QUALUNQUE;
        r.dispositivo = PCI_QUALUNQUE;

        if (ipc_send((unsigned int)pid, PCI_MSG_CERCA, &r, sizeof(r)) < 0) return 0;

        for (t = 0; t < 8; t++) {
            if (ipc_recv_timeout(&meta, buf, sizeof(buf), 2000) < 0) return 0;
            if ((int)meta.sender_pid != pid) continue;
            if (meta.tipo == PCI_MSG_FINE) return 0;
            if (meta.tipo == PCI_MSG_DISPOSITIVO && meta.len >= sizeof(d)) {
                memcpy(&d, buf, sizeof(d));
                avuto = 1;
            }
            break;
        }
        if (!avuto) return 0;

        if (d.interfaccia != 0x30) continue;     /* 0x30 = xHCI */
        if (quale-- > 0) continue;

        /* ! I REGISTRI STANNO IN MEMORIA, NON NELLE PORTE, ed e' tutta la
         * differenza con l'UHCI: si cerca un BAR di MEMORIA (bar_io == 0).
         * Un xHCI non ha nessun BAR di I/O, quindi cercare come fa uhci.c
         * non troverebbe niente e sembrerebbe «controller assente». */
        if (pci_bar_mem(&d, 0) == 0) {
            printf("xhci: BAR0 non e' memoria: non so dove sono i registri\n");
            return 0;
        }

        *bar = pci_bar_mem(&d, 0);
        *irq = d.irq_linea;
        printf("xhci: controller in %02x:%02x.%u, registri a 0x%llx, IRQ %u\n",
               d.bus, d.slot, d.funzione, *bar, d.irq_linea);
        return 1;
    }
    return 0;
}

/* -----------------------------------------------------------------------------
 * main
 * --------------------------------------------------------------------------- */
int main(int argc, char **argv)
{
    unsigned int irq = 0, solo_sonda = 0, quale = 0, uno = 0;
    unsigned long long bar = 0, altro = 0;
    MmioZona m;
    DmaZona  z;
    int i;

    /* voce 24: -install / -remove (driver_installa in libc) */
    if (argc == 2 && (strcmp(argv[1], "-install") == 0 || strcmp(argv[1], "-remove") == 0))
        return driver_installa("xhci.drv", "# L'USB 3 (xHCI): mouse, tastiere e chiavette sulle sue prese.\n"
                               "# `xhci.drv -remove` toglie questo blocco.\n"
                               "xhci.drv &\n", argv[1][1] == 'r');

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-v") == 0) g_verboso = 1;
        else if (strcmp(argv[i], "-i") == 0) solo_sonda = 1;
        else if (strcmp(argv[i], "-uefi") == 0) {
            /* ! A BIOS EMULATES a PS/2 keyboard with the USB one until somebody
             * takes the controller away from it: there it is the user who
             * decides. UEFI has let go already, and without us no key comes. */
            if (access("/proc/uefi", F_OK) != 0) return 0;
        } else if (strcmp(argv[i], "-controller") == 0 && i + 1 < argc) {
            quale = (unsigned int)atoi(argv[++i]);
            uno = 1;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("uso: xhci.drv [-v] [-i] [-uefi] [-controller N] [-install] [-remove]\n");
            printf("  -v     dice tutto quello che vede\n");
            printf("  -i     dice se c'e' un xHCI ed esce\n");
            printf("  -uefi  parte solo se la macchina e' stata avviata da UEFI:\n");
            printf("         e' la forma che serve a /boot/avvio.sh\n");
            printf("  -controller N  solo l'ennesimo, da 0 (di serie: tutti)\n");
            return 0;
        }
    }

    if (!cerca_xhci(quale, &irq, &bar)) {
        printf("xhci: nessun controller xHCI su questa macchina\n");
        return 1;
    }
    if (solo_sonda) return 0;

    /* ! ONE PROCESS PER CONTROLLER: two of them share nothing, and a stick busy
     * on one does not slow the other. */
    if (!uno) {
        for (quale = 1; cerca_xhci(quale, &irq, &altro); quale++) {
            char  n[12];
            char *a[5];
            int   k = 0;

            snprintf(n, sizeof(n), "%u", quale);
            a[k++] = argv[0]; a[k++] = "-controller"; a[k++] = n;
            if (g_verboso) a[k++] = "-v";
            a[k] = NULL;
            if (spawn("/dev/xhci.drv", a) < 0) printf("xhci: il controller %u non parte\n", quale);
        }
    }

    /* ! LA FINESTRA SI CHIEDE GRANDE QUANTO SERVE, e «quanto serve» non si
     * sa prima di averla mappata: le porte stanno a 0x400 + n*0x10 nei
     * registri operativi, che cominciano dopo CAPLENGTH. 64 KB coprono
     * qualunque xHCI reale con margine, e mapparne di piu' non costa niente
     * perche' non e' RAM. */
    m.byte   = 0x10000;
    if (mmio_map_a(&m, bar) != 0) {
        printf("xhci: mmio_map rifiutata. Il file dev'essere un .drv\n");
        return 1;
    }
    g_mmio = (volatile unsigned char *)(unsigned long)m.virt;

    {
        unsigned int caplen = rd32(g_mmio, C_CAPLENGTH) & 0xFF;
        unsigned int vers   = (rd32(g_mmio, C_CAPLENGTH) >> 16) & 0xFFFF;

        /* ! SE CAPLENGTH E' 0 O 0xFF LA FINESTRA NON E' QUELLA GIUSTA, e
         * conviene dirlo qui invece di leggere registri che non esistono:
         * 0xFF..FF e' quello che si legge da un indirizzo che nessuno
         * decodifica, e da li' in poi ogni valore sembrerebbe plausibile. */
        if (caplen == 0 || caplen == 0xFF) {
            printf("xhci: CAPLENGTH vale 0x%x: la finestra non risponde\n", caplen);
            return 1;
        }
        g_versione = vers;
        g_op = g_mmio + caplen;
        g_rt = g_mmio + (rd32(g_mmio, C_RTSOFF) & ~0x1Fu);
        g_db = g_mmio + (rd32(g_mmio, C_DBOFF)  & ~0x03u);

        printf("xhci: versione %u.%u%u, registri operativi a +0x%x\n",
               (vers >> 8) & 0xFF, (vers >> 4) & 0xF, vers & 0xF, caplen);
    }

    z.byte = DMA_BYTE;
    if (dma_alloc(&z) != 0) {
        printf("xhci: dma_alloc rifiutata\n");
        return 1;
    }
    g_dma_virt = z.virt;
    g_dma_fis  = z.fisico;

    if (!hc_init()) return 1;

    printf("xhci: %u porte, %u alloggiamenti, contesti da %u byte\n",
           g_porte, g_slot_max, g_ctx64 ? 64 : 32);

    if (!prova_anelli()) return 1;
    printf("xhci: anelli di comando e di evento a posto\n");

    /* Dopo un reset i dispositivi si ripresentano: 100 ms, poi si guarda. Chi
     * arriva dopo lo dice un evento di porta. */
    usleep(100000);
    usb_sportello_apri("xhci", 1, g_porte);
    servi();
    return 0;
}
