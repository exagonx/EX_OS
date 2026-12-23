/* =============================================================================
 * drivers/ohci/ohci.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * USB 1.1: il controller OHCI — l'altra meta' delle macchine vere
 *
 *     /dev/ohci.drv            trova il controller, enumera, serve il disco
 *     /dev/ohci.drv -v         dice tutto quello che vede
 *     /dev/ohci.drv -i         la sonda: dice se c'e' un OHCI, esce
 *
 * ! PERCHE' SERVE, VISTO CHE C'E' GIA' L'EHCI. Perche' un EHCI da solo non
 * serve nessuno: le porte USB 1.1 sono fisicamente le STESSE prese, e chi le
 * guida e' il controller compagno. ehci.drv cede al compagno tutto cio' che
 * non e' ad alta velocita' — e se quel compagno non ha un driver, cedere
 * significa buttare via. Sul SiS 964 dell'Acer i compagni sono tre OHCI.
 *
 * E c'e' il caso che ha fatto nascere tutto: un lettore di dischetti USB e'
 * full speed. Dietro l'EHCI non ci arriva mai.
 *
 * ! UHCI E OHCI FANNO LA STESSA COSA IN DUE MODI DIVERSI, e non e' una
 * ripetizione: sono due standard concorrenti per lo stesso bus. Intel e VIA
 * hanno messo UHCI, tutti gli altri — SiS, ALi, NVIDIA, ATI, Apple — OHCI.
 * Una macchina ha l'uno o l'altro, mai tutti e due.
 *
 * -----------------------------------------------------------------------------
 * ! COM'E' FATTO, IN UNA FRASE PER PEZZO
 *
 *   HCCA        una pagina condivisa dove il controller scrive cosa ha finito.
 *   ED          la descrizione di un endpoint: indirizzo, numero, verso,
 *               pacchetto massimo. Ne teniamo tre — controllo, bulk IN, bulk
 *               OUT — e stanno in due liste che il controller percorre.
 *   TD          un pezzo di trasferimento: da dove a dove, quanti byte.
 *
 * Si appendono i TD all'ED, si dice al controller «la lista e' piena», e si
 * guarda il CODICE DI CONDIZIONE del TD: vale 0xF finche' nessuno l'ha
 * toccato, e diventa 0 quando e' andata bene. E' la stessa forma dell'attesa
 * dell'EHCI, ed e' il posto dove si sbaglia allo stesso modo — vedi il
 * commento su esegui().
 *
 * ! IL CONTO DEI PACCHETTI STA NELL'ED, non nel TD: bit 1 di HeadP. Percio'
 * riscrivendo HeadP quel bit va CONSERVATO, e azzerato solo quando lo azzera
 * anche il dispositivo — cioe' dopo una CLEAR_FEATURE(ENDPOINT_HALT).
 * ============================================================================= */

#include "libc.h"
#include "pci_proto.h"
#include "kbd_proto.h"
#include "usb_comune.h"
#include "usb_massa.h"

/* +0.001 a ogni modifica: `ohci.drv -version` la stampa. Vedi
 * EX_VERSIONE in libc.h. */
EX_VERSIONE("ohci.drv", "0.016");   /* 0.016: naps that last what they say (voce 179 J); 0.015: 64 KB a command, no 10 ms naps (voce 196); 0.014: shared USB code of xhci 0.010 (voce 192); 0.013: one mouse sum and wait per reader (voce 173, gpm) */

/* --- I registri, a spiazzamenti fissi (qui non si legge nessun CAPLENGTH) -- */
#define R_REVISION      0x00
#define R_CONTROL       0x04
#define R_CMDSTATUS     0x08
#define R_INTSTATUS     0x0C
#define R_INTENABLE     0x10
#define R_INTDISABLE    0x14
#define R_HCCA          0x18
#define R_CTRLHEADED    0x20
#define R_CTRLCURRED    0x24
#define R_BULKHEADED    0x28
#define R_BULKCURRED    0x2C
#define R_DONEHEAD      0x30
#define R_FMINTERVAL    0x34
#define R_FMNUMBER      0x3C
#define R_PERIODICSTART 0x40
#define R_RHDESCA       0x48
#define R_RHSTATUS      0x50
#define R_RHPORT(n)     (0x54 + (n) * 4)

#define CTRL_PLE        0x00000004u     /* lista periodica accesa */
#define CTRL_CLE        0x00000010u     /* lista di controllo accesa */
#define CTRL_BLE        0x00000020u     /* lista bulk accesa */
#define CTRL_HCFS       0x000000C0u     /* in che stato e' */
#define CTRL_OPERATIVO  0x00000080u     /* HCFS = 2 */
#define CTRL_IR         0x00000100u     /* le interruzioni vanno alla SMM */

#define CMD_HCR         0x00000001u     /* reset */
#define CMD_CLF         0x00000002u     /* «ho messo roba nella lista di controllo» */
#define CMD_BLF         0x00000004u     /* idem, bulk */
#define CMD_OCR         0x00000008u     /* «il controller lo voglio io» */

/* Le porte del root hub */
#define RH_CCS          0x00000001u     /* c'e' qualcosa attaccato */
#define RH_PES          0x00000002u     /* porta abilitata */
#define RH_PRS          0x00000010u     /* reset in corso */
#define RH_PPS          0x00000100u     /* alimentata */
#define RH_LSDA         0x00000200u     /* e' un dispositivo low speed */
#define RH_CSC          0x00010000u
#define RH_PRSC         0x00100000u
#define RH_LPSC         0x00010000u     /* in HcRhStatus: accendi tutte */

/* --- La memoria condivisa col controller ----------------------------------
 * ! GLI ALLINEAMENTI NON SONO UN DETTAGLIO: l'HCCA vuole 256 byte, ED e TD ne
 * vogliono 16. La zona DMA nasce allineata a pagina, quindi basta scegliere
 * spiazzamenti multipli di 256 e non ci si pensa piu'. */
#define DMA_BYTE        (OFF_BUF + MASSA_BYTE_MAX)

/* ! UNA HCCA PER CONTROLLER, e servono davvero. Un chipset SiS ne ha DUE di
 * OHCI, ognuno con le sue tre porte, e stanno accesi tutti e due insieme:
 * ognuno scrive il numero di trama dentro la propria area, quindi non si puo'
 * dargliene una sola. Gli ED e i TD invece si condividono — con un
 * dispositivo per volta, chi lavora e' sempre uno. */
#define OFF_HCCA(i)     ((i) * 0x100u)      /* 256 byte l'una, allineate */
#define OHCI_MAX        4

#define OFF_ED_CTRL     0x0400
#define OFF_ED_IN       0x0410
#define OFF_ED_OUT      0x0420
#define OFF_TD          0x0600      /* tre anelli da ANELLO_TD, da 16 byte l'uno */
#define OFF_SETUP       0x0580
/* L'endpoint di interruzione di un mouse o di una tastiera (8 ottobre 2026):
 * un ED suo, un TD suo e la sua coda, e otto byte per il rapporto. */
#define OFF_ED_INT      0x0440      /* tre da 0x40: ED, TD e coda ciascuno */
#define OFF_BUFI        0x0500
#define OFF_BUF         0x1000
#define BUF_MAX         4096

#define ANELLO_TD       16          /* ne usiamo al piu' 8 + quello di coda */
#define TD_BYTE         8192u       /* quanto porta un TD, da un inizio di pagina */

/* I controller trovati, e quello a cui stiamo parlando adesso.
 *
 * ! IL DISPOSITIVO PUO' STARE SULL'ALTRO, ed e' successo alla prima prova su
 * ferro vero: l'EHCI ha ceduto la porta 4 al compagno — «non e' alta
 * velocita'» — ma il compagno di QUELLA porta era il secondo OHCI, mentre il
 * driver ne guidava solo il primo. Il sintomo: «ohci: aspetto una chiavetta»
 * per sempre, con la chiavetta attaccata. */
typedef struct {
    volatile unsigned char *reg;
    unsigned int porte;
    unsigned int bus, slot, fn;
} Ohci;

static Ohci g_ohci[OHCI_MAX];
static int  g_n_ohci = 0;
static int  g_corrente = 0;

static volatile unsigned char *g_reg = 0;
static unsigned int g_dma_virt = 0, g_dma_fis = 0;
static unsigned int g_porte = 0;
static unsigned int g_verboso = 0;

/* ! SI PARLA SOLO SE QUALCUNO HA INFILATO QUALCOSA, e questa e' la correzione
 * del 14 settembre 2026. Il ciclo di attesa riprovava una porta ogni volta che
 * la vedeva scollegata e poi ricollegata — e a farla sparire per un attimo era
 * IL RESET CHE FACCIAMO NOI, il RH_PRS di porta_prepara(). Quindi si riarmava
 * da solo, e la console si riempiva di «trasferimento senza risposta» e «il
 * dispositivo non risponde» a ritmo di uno al secondo, per sempre, su una
 * macchina dove nessuno aveva infilato niente.
 *
 * ! IL SILENZIO QUI NON E' COSMETICO. Una console che scorre da sola non si
 * legge, e questo dischetto serve a leggere quel che dicono gli altri driver:
 * un guasto che parla troppo ne nasconde uno che parla una volta sola.
 *
 * La regola e' quella chiesta da chi ci lavora: si racconta l'INSERIMENTO, non
 * il sondaggio. Una porta gia' collegata all'accensione si prova lo stesso —
 * altrimenti una chiavetta lasciata dentro non si troverebbe mai — ma se non
 * ne esce niente tace, perche' nessuno ha appena fatto qualcosa e nessuno sta
 * aspettando una risposta. */
static unsigned int g_rumore = 0;

/* -avvio: lanciato da /boot/avvio.sh, dove una riga di lamentela per ogni
 * macchina che quel controller non ce l'ha e' rumore a ogni accensione. */
static unsigned int g_avvio = 0;
static unsigned int g_indirizzo = 0;
static unsigned int g_porta = 0;        /* la porta di cui ci si sta occupando */
static unsigned int g_low = 0;          /* il dispositivo e' low speed */
static UsbDispositivo g_dev;

#define VIRT(o)   ((volatile unsigned int *)(g_dma_virt + (o)))
#define FIS(o)    (g_dma_fis + (o))

static unsigned int rd(unsigned int off)
{
    return *(volatile unsigned int *)(g_reg + off);
}

static void wr(unsigned int off, unsigned int v)
{
    *(volatile unsigned int *)(g_reg + off) = v;
}

/* -----------------------------------------------------------------------------
 * TD ed ED
 * --------------------------------------------------------------------------- */
#define DP_SETUP    0u
#define DP_OUT      1u
#define DP_IN       2u

#define CC_DI(v)    (((v) >> 28) & 0xF)
#define CC_NIENTE   0xF     /* nessuno l'ha ancora toccato */
#define CC_OK       0x0
#define CC_STALLO   0x4
#define CC_MANCA    0x9     /* meno byte del previsto: non e' un guasto */

/* ! A LIST'S HEAD IS THE CONTROLLER'S, OURS IS ONLY THE TAIL (OHCI 1.0a, 5.2.8).
 * Until 0.014 every transfer wrote HeadP; the controller writes it back at the
 * end of its round, sometimes for an empty list too, and covered ours: the
 * transfer sat there until it timed out. The 10 ms naps kept the two apart,
 * and without them (voce 196) it happened within a dozen sectors.
 * So each ED has a ring of TDs: head and tail rest on the same empty one, the
 * new row starts from it and ends on another empty one, and moving the tail
 * there is the "go". The numbers i below count from the resting place. */
static unsigned int g_an;               /* the ring in use: 0 ctrl, 1 in, 2 out */
static unsigned int g_an_pos[3];

static void anello(unsigned int ed_off) { g_an = (ed_off - OFF_ED_CTRL) / 0x10; }

static unsigned int td_off(unsigned int i)
{
    return OFF_TD + (g_an * ANELLO_TD + (g_an_pos[g_an] + i) % ANELLO_TD) * 16;
}
static unsigned int td_fis(unsigned int i) { return FIS(td_off(i)); }
static volatile unsigned int *td(unsigned int i) { return VIRT(td_off(i)); }

/* Prepara un TD. `toggle`: 0 = quello dell'ED, 2 = DATA0, 3 = DATA1. */
static void td_prepara(unsigned int i, unsigned int dp,
                       unsigned int toggle, unsigned int buf_fis,
                       unsigned int len)
{
    volatile unsigned int *t = td(i);

    /* ! «BUFFER ROUNDING» ACCESO (bit 18): dice che un pacchetto piu' corto
     * del previsto NON e' un errore. Senza, ogni risposta corta — che nel
     * protocollo delle chiavette e' la norma — fermerebbe l'endpoint. */
    t[0] = (1u << 18) | (dp << 19) | (7u << 21) | (toggle << 24) |
           (CC_NIENTE << 28);
    t[1] = len ? buf_fis : 0;
    t[2] = td_fis(i + 1);
    t[3] = len ? (buf_fis + len - 1) : 0;
}

/* Quanti byte sono passati davvero. ! SE CBP E' ZERO SONO PASSATI TUTTI: e'
 * la convenzione dell'OHCI, e presa alla rovescia da' zero byte proprio nei
 * trasferimenti riusciti per intero. */
static unsigned int td_avuti(unsigned int i, unsigned int buf_fis,
                             unsigned int len)
{
    unsigned int cbp = td(i)[1];

    if (cbp == 0) return len;
    if (cbp < buf_fis) return 0;
    return cbp - buf_fis;
}

static void ed_prepara(unsigned int off, unsigned int indirizzo,
                       unsigned int ep, unsigned int dir, unsigned int maxp)
{
    volatile unsigned int *e = VIRT(off);

    e[0] = (indirizzo & 0x7F) | (ep << 7) | (dir << 11) |
           (g_low ? (1u << 13) : 0u) | (maxp << 16);
    anello(off);
    g_an_pos[g_an] = 0;
    e[1] = td_fis(0);               /* coda */
    e[2] = td_fis(0);               /* testa: lista vuota */
    e[3] = 0;
}

/* Cambia indirizzo, endpoint e pacchetto massimo senza toccare il resto. */
static void ed_indirizzo(unsigned int off, unsigned int indirizzo,
                         unsigned int ep, unsigned int dir, unsigned int maxp)
{
    volatile unsigned int *e = VIRT(off);

    e[0] = (e[0] & ~0x07FF07FFu) | (indirizzo & 0x7F) | (ep << 7) |
           (dir << 11) | (g_low ? (1u << 13) : 0u) | (maxp << 16);
}

/* Appende una catena di TD a un ED e aspetta.
 *
 * ! SI GUARDA IL CODICE DI CONDIZIONE DEI TD, NON L'ED, per la stessa ragione
 * per cui sull'EHCI si guardano i qTD e non la coda: l'ED lo prepariamo noi, e
 * un ED che il controller non ha mai visto ha l'aria di uno che ha finito. Il
 * codice di condizione invece nasce a 0xF — «nessuno l'ha toccato» — e quel
 * valore lo scriviamo apposta: se resta li', la risposta e' «non e' successo
 * niente», che e' la verita'.
 *
 * Rende 0, USB_MASSA_STALLO, oppure -1. Whatever it says, the caller
 * calls ed_posa(), looks at its TDs, and then calls anello_avanti(). */
/* The head may be written by us only with the controller out of the ED: the
 * sKip bit on, and two frames gone by. `toggle`: 0 = DATA0, 2 = what it was. */
#define ED_SALTA    (1u << 14)

static void ed_testa(volatile unsigned int *e, unsigned int testa, unsigned int toggle)
{
    unsigned int f;
    UsbAttesa    att;

    e[0] |= ED_SALTA;
    f = rd(R_FMNUMBER);
    usb_attesa(&att, 20);
    while (((rd(R_FMNUMBER) - f) & 0xFFFF) < 2 && usb_aspetta(&att)) ;
    e[2] = testa | (e[2] & toggle);
    e[0] &= ~ED_SALTA;
}

/* The row is over. Done to the end, the head gets to the tail by itself, a
 * little after the last TD; stopped (halted, short, given up) it is taken there.
 * ! THE BYTE COUNTS ARE READ ONLY AFTER THIS: the condition code is the first
 * word of a TD and CBP the second, and whoever ran in between counted 0 bytes
 * of a good transfer. The head is written when the TD is all there. */
static void ed_posa(volatile unsigned int *e, unsigned int coda)
{
    unsigned int fine = td_fis(coda);
    UsbAttesa    att;

    usb_attesa(&att, 3);
    while (!(e[2] & 1u) && (e[2] & ~0xFu) != fine && usb_aspetta(&att)) ;
    if ((e[2] & ~0xEu) != fine) ed_testa(e, fine, 2u);
}

/* The TDs have been read: the resting place is now where the tail is. */
static void anello_avanti(unsigned int coda)
{
    g_an_pos[g_an] = (g_an_pos[g_an] + coda) % ANELLO_TD;
}

static int esegui(unsigned int ed_off, unsigned int ultimo,
                  unsigned int quale_lista, unsigned int ms)
{
    volatile unsigned int *e = VIRT(ed_off);
    unsigned int i, cc;
    UsbAttesa    att;

    e[1] = td_fis(ultimo + 1);          /* via: see anello() */

    /* «C'e' roba da fare»: senza questo il controller puo' non riguardare la
     * lista fino al prossimo giro. */
    wr(R_CMDSTATUS, quale_lista);

    usb_attesa(&att, ms);
    for (;;) {
        int finito = 1;

        for (i = 0; i <= ultimo; i++) {
            cc = CC_DI(td(i)[0]);
            if (cc == CC_NIENTE) { finito = 0; break; }
            if (cc == CC_STALLO) {
                if (g_verboso) printf("ohci: endpoint fermato\n");
                return USB_MASSA_STALLO;
            }
            /* shorter than asked, and not the last: the ED stopped here (no
             * rounding on this TD), the others will not be looked at */
            if (cc == CC_MANCA && ed_off != OFF_ED_CTRL) return 0;
            if (cc != CC_OK && cc != CC_MANCA) {
                /* Detto sempre, non solo con -v: e' il numero che distingue
                 * un dispositivo muto (5), un errore di linea (1, 2, 3), un
                 * pacchetto troppo lungo o troppo corto (8, 9). */
                if (g_verboso || g_rumore)
                    printf("ohci:   TD %u, condizione %x\n", i, cc);
                return -1;
            }
        }
        if (finito) return 0;
        if (!usb_aspetta(&att)) break;
    }

    /* «Senza risposta» vuol dire che il controller il TD non l'ha nemmeno
     * toccato: allora quel che conta e' in che stato e' LUI, e lo si dice. */
    if (g_rumore) {
        unsigned int f1 = rd(R_FMNUMBER) & 0xFFFF;

        usleep(20000);
        printf("ohci: trasferimento senza risposta: controllo %08x comandi %08x "
               "interruzioni %08x trame %u -> %u, ED %08x %08x %08x\n",
               rd(R_CONTROL), rd(R_CMDSTATUS), rd(R_INTSTATUS), f1,
               rd(R_FMNUMBER) & 0xFFFF, e[0], e[1], e[2]);
    }
    return -1;
}

/* -----------------------------------------------------------------------------
 * Il trasferimento di controllo — la cucitura con usb_comune.c
 * --------------------------------------------------------------------------- */
static int controllo(unsigned int dev, unsigned int rt, unsigned int req,
                     unsigned int val, unsigned int idx,
                     void *dati, unsigned int len, int in)
{
    volatile unsigned char *s = (volatile unsigned char *)(g_dma_virt + OFF_SETUP);
    unsigned int ultimo;
    int r;

    (void)dev;
    if (len > BUF_MAX) return -1;

    s[0] = (unsigned char)rt;
    s[1] = (unsigned char)req;
    s[2] = (unsigned char)(val & 0xFF);
    s[3] = (unsigned char)(val >> 8);
    s[4] = (unsigned char)(idx & 0xFF);
    s[5] = (unsigned char)(idx >> 8);
    s[6] = (unsigned char)(len & 0xFF);
    s[7] = (unsigned char)(len >> 8);

    if (!in && len > 0)
        memcpy((void *)(g_dma_virt + OFF_BUF), dati, len);

    anello(OFF_ED_CTRL);
    /* SETUP e' sempre DATA0; i dati cominciano da DATA1; lo stato e' DATA1 e
     * va nel verso opposto ai dati. */
    if (len > 0) {
        td_prepara(0, DP_SETUP, 2, FIS(OFF_SETUP), 8);
        td_prepara(1, in ? DP_IN : DP_OUT, 3, FIS(OFF_BUF), len);
        td_prepara(2, in ? DP_OUT : DP_IN, 3, 0, 0);
        ultimo = 2;
    } else {
        td_prepara(0, DP_SETUP, 2, FIS(OFF_SETUP), 8);
        td_prepara(1, DP_IN, 3, 0, 0);
        ultimo = 1;
    }

    r = esegui(OFF_ED_CTRL, ultimo, CMD_CLF, USB_MS_CONTROLLO);
    ed_posa(VIRT(OFF_ED_CTRL), ultimo + 1);

    if (r == 0 && in && len > 0) {
        unsigned int avuti = td_avuti(1, FIS(OFF_BUF), len);
        if (avuti > len) avuti = len;
        memcpy(dati, (void *)(g_dma_virt + OFF_BUF), avuti);
    }
    anello_avanti(ultimo + 1);

    return r == 0 ? 0 : -1;
}

/* -----------------------------------------------------------------------------
 * Il trasferimento bulk — la cucitura con usb_massa.c
 * --------------------------------------------------------------------------- */
static int bulk_ohci(unsigned int dev, unsigned int ep, void *dati,
                     unsigned int len, int in)
{
    unsigned int ed = in ? OFF_ED_IN : OFF_ED_OUT;
    unsigned int avuti, n, i;
    int r;

    (void)dev; (void)ep;

    if (len > MASSA_BYTE_MAX) return -1;
    if (!in && len > 0) memcpy((void *)(g_dma_virt + OFF_BUF), dati, len);
    n = len ? (len + TD_BYTE - 1) / TD_BYTE : 1;

    /* Toggle 0 = «quello dell'ED»: il conto se lo tiene il controller, come
     * vuole il protocollo per gli endpoint bulk. */
    /* ! ROUNDING ONLY ON THE LAST: with it a short answer is a success and
     * the next TD would eat the status that follows. Without, the ED stops
     * there with CC_MANCA, which is what we want; esegui() starts it again. */
    anello(ed);
    for (i = 0; i < n; i++) {
        td_prepara(i, in ? DP_IN : DP_OUT, 0,
                   FIS(OFF_BUF) + i * TD_BYTE, i + 1 < n ? TD_BYTE : len - i * TD_BYTE);
        if (i + 1 < n) td(i)[0] &= ~(1u << 18);
    }

    r = esegui(ed, n - 1, CMD_BLF, USB_MS_BULK);
    ed_posa(VIRT(ed), n);

    for (avuti = 0, i = 0; i < n && r == 0; i++) {
        unsigned int q = i + 1 < n ? TD_BYTE : len - i * TD_BYTE;
        unsigned int k = td_avuti(i, FIS(OFF_BUF) + i * TD_BYTE, q);

        avuti += k > q ? q : k;
        if (k < q) break;
    }
    anello_avanti(n);
    if (r == USB_MASSA_STALLO) return USB_MASSA_STALLO;
    if (r != 0) return -1;

    if (in && avuti > 0) memcpy(dati, (void *)(g_dma_virt + OFF_BUF), avuti);

    return (int)avuti;
}

/* ! QEMU'S OHCI DECLARES ITSELF DEAD (UnrecoverableError) AT THE 33rd OUT PACKET
 * OF ONE QUEUE IN ONE FRAME: a guard against endless lists. The wire carries 19
 * at most, so a real controller never gets there; the emulated one, which has no
 * wire, always did with a write over 2 KB (voce 196). */
#define OUT_PACCHETTI   32u

static int bulk_a_pezzi(unsigned int dev, unsigned int ep, void *dati,
                        unsigned int len, int in)
{
    unsigned int pezzo = OUT_PACCHETTI * g_dev.ep_out_maxp, fatti = 0;
    int r;

    if (in || len <= pezzo) return bulk_ohci(dev, ep, dati, len, in);
    while (fatti < len) {
        unsigned int q = len - fatti < pezzo ? len - fatti : pezzo;

        r = bulk_ohci(dev, ep, (unsigned char *)dati + fatti, q, 0);
        if (r < 0) return r;
        fatti += (unsigned int)r;
        if ((unsigned int)r < q) break;
    }
    return (int)fatti;
}

/* Dopo una CLEAR_FEATURE(ENDPOINT_HALT) il dispositivo riparte da DATA0: qui
 * si azzera il bit 1 di HeadP, che e' dove l'OHCI tiene lo stesso conto. E si
 * azzera anche il bit 0, «fermato», che quella richiesta ha appena tolto dalla
 * parte del dispositivo ma non da questa. */
static void toggle_azzera(unsigned int dev, unsigned int ep, int in)
{
    unsigned int ed = in ? OFF_ED_IN : OFF_ED_OUT;

    (void)dev; (void)ep;
    anello(ed);
    ed_testa(VIRT(ed), td_fis(0), 0);
}

/* -----------------------------------------------------------------------------
 * Accensione
 * --------------------------------------------------------------------------- */

/* ! ANCHE QUI IL CONTROLLER PUO' NON ESSERE NOSTRO, ma la stretta di mano e'
 * diversa da quella dell'EHCI: non si passa dallo spazio di configurazione, si
 * chiede al controller stesso. Se le interruzioni sono instradate alla SMM
 * (bit IR), c'e' un driver di sistema nascosto che lo sta usando: si alza OCR
 * e si aspetta che IR si spenga. */
static int prendi_dal_bios(void)
{
    unsigned int giri;

    if (!(rd(R_CONTROL) & CTRL_IR)) return 1;

    printf("ohci: il controller e' della SMM, glielo chiedo\n");
    wr(R_CMDSTATUS, CMD_OCR);

    for (giri = 0; giri < 100; giri++) {
        if (!(rd(R_CONTROL) & CTRL_IR)) {
            printf("ohci: l'ha lasciato\n");
            return 1;
        }
        usleep(10000);
    }

    printf("ohci: la SMM non risponde - vado avanti\n");
    return 1;
}

static int hc_avvia(void)
{
    unsigned int fminterval, giri;

    /* L'intervallo di trama va salvato e rimesso: il reset lo azzera, e un
     * controller con FrameInterval a zero non genera nessun frame — cioe' non
     * fa niente, in un modo che somiglia a un guasto. */
    fminterval = rd(R_FMINTERVAL);

    wr(R_CMDSTATUS, CMD_HCR);
    for (giri = 0; giri < 100; giri++) {
        if (!(rd(R_CMDSTATUS) & CMD_HCR)) break;
        usleep(1000);
    }
    if (rd(R_CMDSTATUS) & CMD_HCR) {
        printf("ohci: il controller non finisce il reset\n");
        return 0;
    }

    if ((fminterval & 0x3FFF) == 0) fminterval = 0x2EDF;    /* 11999 */
    wr(R_FMINTERVAL, fminterval | (0x2778u << 16));
    wr(R_PERIODICSTART, (fminterval & 0x3FFF) * 9 / 10);

    memset((void *)(g_dma_virt + OFF_HCCA(g_corrente)), 0, 256);

    ed_prepara(OFF_ED_CTRL, 0, 0, 0, 8);
    ed_prepara(OFF_ED_IN,   0, 0, 2, 64);
    ed_prepara(OFF_ED_OUT,  0, 0, 1, 64);

    wr(R_HCCA, FIS(OFF_HCCA(g_corrente)));
    wr(R_CTRLHEADED, FIS(OFF_ED_CTRL));
    wr(R_BULKHEADED, FIS(OFF_ED_IN));
    VIRT(OFF_ED_IN)[3] = FIS(OFF_ED_OUT);   /* le due bulk in fila */
    wr(R_CTRLCURRED, 0);
    wr(R_BULKCURRED, 0);
    wr(R_INTDISABLE, 0xFFFFFFFFu);          /* niente interruzioni: si guarda */

    wr(R_CONTROL, CTRL_OPERATIVO | CTRL_CLE | CTRL_BLE);

    /* Accende tutte le porte e aspetta: un dispositivo su una porta appena
     * alimentata non risponde subito. */
    wr(R_RHSTATUS, RH_LPSC);
    usleep(100000);

    return 1;
}

/* Solo la domanda «c'e' qualcosa?», senza toccare niente: la usa l'attesa. */
static int porta_collegata(unsigned int p)
{
    return (rd(R_RHPORT(p)) & RH_CCS) ? 1 : 0;
}

static int porta_prepara(unsigned int p)
{
    unsigned int v = rd(R_RHPORT(p));
    unsigned int giri;

    if (!(v & RH_CCS)) return 0;

    if (!(v & RH_PPS)) {
        wr(R_RHPORT(p), RH_PPS);
        usleep(50000);
    }

    wr(R_RHPORT(p), RH_PRS);

    for (giri = 0; giri < 100; giri++) {
        v = rd(R_RHPORT(p));
        if (v & RH_PRSC) break;
        usleep(2000);
    }
    wr(R_RHPORT(p), RH_PRSC);       /* il cambiamento si azzera scrivendoci 1 */

    /* ! CENTO MILLISECONDI, NON VENTI. La specifica ne chiede dieci dopo il
     * reset, e venti sembravano abbondanti; su ferro vero un lettore di
     * dischetti USB attaccato a questo controller non rispondeva al primo
     * descrittore — «trasferimento senza risposta» — mentre la chiavetta sulla
     * stessa macchina andava. Un dispositivo lento a svegliarsi non da' un
     * errore: tace, e tacere somiglia a un guasto del driver. */
    usleep(100000);

    v = rd(R_RHPORT(p));
    if (!(v & RH_PES)) {
        if (g_rumore) printf("ohci: porta %u: non si abilita\n", p + 1);
        return 0;
    }

    g_low = (v & RH_LSDA) ? 1 : 0;
    if (g_rumore)
        printf("ohci: porta %u: dispositivo %s speed\n",
               p + 1, g_low ? "low" : "full");
    return 1;
}

/* -----------------------------------------------------------------------------
 * Il dispositivo
 * --------------------------------------------------------------------------- */
static int conosci(void)
{
    int giro;

    /* ! L'ED DI CONTROLLO TORNA A ZERO PRIMA DI PARLARE CON UNO SCONOSCIUTO.
     * Il perche' per esteso sta nello stesso punto di ehci.c: un dispositivo
     * appena infilato risponde solo all'indirizzo 0, e dopo aver servito una
     * chiavetta questo descrittore e' rimasto puntato sull'1. Si vede solo da
     * quando `eject` rimanda il driver a guardare le porte — cioe' esattamente
     * quando serve. */
    ed_indirizzo(OFF_ED_CTRL, 0, 0, 0, 8);
    g_indirizzo = 0;

    /* ! TRE TENTATIVI, E NON E' PIGRIZIA. Il primo descrittore e' la prima
     * parola che si scambia con un dispositivo appena resettato: se arriva un
     * attimo troppo presto non risponde, e rinunciare li' vuol dire dichiarare
     * assente qualcosa che c'e'. Fra un tentativo e l'altro si aspetta. */
    for (giro = 0; giro < 3; giro++) {
        if (usb_desc_corto(controllo, 0, &g_dev)) break;
        if (giro == 2) {
            if (g_rumore)
                printf("ohci: il dispositivo non risponde al primo "
                       "descrittore\n");
            return 0;
        }
        usleep(100000);
    }

    ed_indirizzo(OFF_ED_CTRL, 0, 0, 0, g_dev.maxp0);

    /* ! UN INDIRIZZO PER PORTA, NON «1» PER TUTTI (9 ottobre 2026). Un
     * dispositivo a cui si rinuncia — un lettore di schede vuoto — resta sul
     * bus col suo indirizzo, e dare lo stesso al successivo vuol dire averne
     * due che rispondono insieme: sul PC di prova il ricevitore di tastiera e
     * mouse, provato dopo il lettore di schede, dava «condizione 6» a ogni
     * trasferimento. La porta piu' uno e' unico per costruzione. */
    g_indirizzo = g_porta + 1;
    if (controllo(0, 0x00, USB_REQ_SET_ADDR, g_indirizzo, 0, 0, 0, 0) != 0) {
        if (g_rumore) printf("ohci: SET_ADDRESS rifiutata\n");
        return 0;
    }
    usleep(50000);      /* la specifica dice 2 ms; un PC vero ne ha voluti di piu' */
    ed_indirizzo(OFF_ED_CTRL, g_indirizzo, 0, 0, g_dev.maxp0);

    if (!usb_desc_lungo(controllo, g_indirizzo, &g_dev)) {
        if (g_rumore) usb_desc_dice("ohci");
        return 0;
    }

    printf("ohci: dispositivo  USB %x.%02x  venditore %04x prodotto %04x\n",
           (g_dev.versione >> 8) & 0xFF, g_dev.versione & 0xFF,
           g_dev.venditore, g_dev.prodotto);
    return 1;
}

static int massa_prepara(void)
{
    UsbMassa m;
    char     nome[40];

    if (!usb_configura_massa(controllo, g_indirizzo, &g_dev, g_verboso))
        return 0;

    ed_indirizzo(OFF_ED_IN,  g_indirizzo, g_dev.ep_in,  2, g_dev.ep_in_maxp);
    ed_indirizzo(OFF_ED_OUT, g_indirizzo, g_dev.ep_out, 1, g_dev.ep_out_maxp);
    toggle_azzera(0, 0, 1);
    toggle_azzera(0, 0, 0);

    memset(&m, 0, sizeof(m));
    m.ctl           = controllo;
    m.bulk          = bulk_a_pezzi;
    m.toggle_azzera = toggle_azzera;
    m.dev           = g_indirizzo;
    m.ep_in         = g_dev.ep_in;
    m.ep_out        = g_dev.ep_out;
    m.interfaccia   = g_dev.interfaccia;
    m.verboso       = g_verboso;

    if (!usb_massa_pronta(&m)) return 0;

    if (usb_massa_nome(&m, nome, sizeof(nome)) && nome[0])
        printf("ohci: %s\n", nome);

    if (!usb_massa_capacita(&m)) {
        printf("ohci: il supporto non dice quanto e' grande\n");
        return 0;
    }

    printf("ohci: %u blocchi da %u byte\n", m.blocchi, m.byte_blocco);

    usb_massa_servi(&m, "usb0");        /* non torna finche' c'e' */
    return 1;
}

/* =============================================================================
 * MOUSE E TASTIERA (HID «boot») — 8 ottobre 2026
 *
 * ! SENZA QUESTO, SU MEZZE LE SCHEDE MADRI UN MOUSE USB NON ESISTE. Un mouse e'
 * a bassa velocita', e un controller EHCI le porte a bassa velocita' le cede
 * al compagno: su Intel e VIA e' un UHCI, e li' il mouse c'era gia'; su
 * NVIDIA, SiS e ALi e' un OHCI, e questo driver sapeva solo di chiavette. Sul
 * PC di prova (MCP73) il sistema cercava un mouse PS/2 con un mouse USB
 * attaccato.
 *
 * L'endpoint di interruzione sta nella lista PERIODICA: le 32 caselle della
 * HCCA puntano tutte allo stesso ED, che quindi viene servito a ogni trama. Il
 * suo TD resta li' finche' il dispositivo non ha qualcosa da dire; il driver
 * non manda niente sul bus, guarda il codice di condizione del TD.
 *
 * ! UN DISPOSITIVO PER VOLTA, come il resto di questo file: trovato un mouse
 * (o una tastiera) il driver lo serve e non guarda piu' le altre porte. Le
 * chiavette veloci stanno sull'EHCI e non ne risentono.
 * ============================================================================= */
static unsigned int g_bottoni = 0;
/* (0.013) the sums and the waits are per reader, as kbd.drv's */
#include "mouse_lettori.h"

/* ! PIU' DI UN'INTERFACCIA, E SERVONO TUTTE. Sul PC di prova c'e' un ricevitore
 * senza fili (046d:c534): UN dispositivo, che e' tastiera E mouse, con
 * un'interfaccia e un endpoint per ciascuno. La prima versione si fermava alla
 * prima, serviva la tastiera, e il mouse non esisteva. Ogni interfaccia ha il
 * suo ED, il suo TD e i suoi otto byte; gli ED stanno in fila nella lista
 * periodica. */
#define HID_MAX         3
#define HID_PASSO       0x40
#define H_ED(k)         (OFF_ED_INT + (k) * HID_PASSO)
#define H_TD(k)         (OFF_ED_INT + (k) * HID_PASSO + 0x10)
#define H_CODA(k)       (OFF_ED_INT + (k) * HID_PASSO + 0x20)
#define H_BUF(k)        (OFF_BUFI + (k) * 0x10)

static UsbHid g_hid[HID_MAX];
static int    g_n_hid = 0;

static unsigned int hid_len(int k)
{
    unsigned int len = g_hid[k].ep_maxp ? g_hid[k].ep_maxp : 8;

    return len > 8 ? 8 : len;
}

static void int_arma(int k)
{
    volatile unsigned int *t = VIRT(H_TD(k));
    volatile unsigned int *e = VIRT(H_ED(k));

    t[0] = (1u << 18) | (DP_IN << 19) | (7u << 21) | (CC_NIENTE << 28);
    t[1] = FIS(H_BUF(k));
    t[2] = FIS(H_CODA(k));
    t[3] = FIS(H_BUF(k)) + hid_len(k) - 1;

    /* Il bit 1 della testa e' il toggle e si conserva; il bit 0, «fermato»,
     * si azzera: e' cosi' che un endpoint ripartirebbe dopo uno stallo. */
    e[1] = FIS(H_CODA(k));
    e[2] = FIS(H_TD(k)) | (e[2] & 0x2u);
}

static void int_installa(void)
{
    volatile unsigned int *h = VIRT(OFF_HCCA(g_corrente));
    unsigned int i;
    int k;

    for (k = 0; k < g_n_hid; k++) {
        volatile unsigned int *e = VIRT(H_ED(k));
        unsigned int maxp = g_hid[k].ep_maxp ? g_hid[k].ep_maxp : 8;

        e[0] = (g_indirizzo & 0x7F) | (g_hid[k].ep << 7) | (2u << 11) |
               (g_low ? (1u << 13) : 0u) | (maxp << 16);
        e[1] = FIS(H_CODA(k));
        e[2] = FIS(H_CODA(k));
        e[3] = (k + 1 < g_n_hid) ? FIS(H_ED(k + 1)) : 0;    /* il prossimo in fila */
        int_arma(k);
    }

    for (i = 0; i < 32; i++) h[i] = FIS(H_ED(0));
    wr(R_CONTROL, rd(R_CONTROL) | CTRL_PLE);
}

/* Rende i byte del rapporto, 0 se non e' arrivato niente, -1 su un errore. */
static int leggi_rapporto(int k, unsigned char *out, unsigned int max)
{
    volatile unsigned int  *t   = VIRT(H_TD(k));
    volatile unsigned char *buf = (volatile unsigned char *)(g_dma_virt + H_BUF(k));
    unsigned int cc = CC_DI(t[0]), n, i;

    if (cc == CC_NIENTE) return 0;              /* il dispositivo tace */

    if (cc != CC_OK && cc != CC_MANCA) {
        int_arma(k);
        return -1;
    }
    n = t[1] ? (t[1] - FIS(H_BUF(k))) : hid_len(k);     /* CBP a zero = tutti */
    if (n > max) n = max;
    for (i = 0; i < n; i++) out[i] = buf[i];
    int_arma(k);
    return (int)n;
}

/* the device's half of an answer; mouse_lettori.h does the sums */
static void ml_base(MouseStato *s)
{
    s->bottoni = g_bottoni;
    s->presente = 1;
    s->modificatori = 0;
}

/* Se il dispositivo appena conosciuto e' un mouse, una tastiera, o tutti e
 * due, lo serve e NON TORNA. Rende 0 se non lo e'. */
static int hid_servi(void)
{
    int kbd_pid = -1, c_e_mouse = 0, k;

    g_n_hid = usb_configura_hid_tutte(controllo, g_indirizzo, &g_dev, g_hid,
                                      HID_MAX, g_verboso);
    if (g_n_hid <= 0) return 0;

    for (k = 0; k < g_n_hid; k++) {
        if (g_hid[k].proto == USB_PROTO_TASTIERA) {
            if (kbd_pid < 0) kbd_pid = ipc_lookup(KBD_SERVICE_NAME);
            if (kbd_pid < 0)
                printf("ohci: tastiera USB, ma il servizio '%s' non c'e'\n", KBD_SERVICE_NAME);
            else
                printf("ohci: tastiera USB (interfaccia %u) -> scancode al servizio '%s'\n",
                       g_hid[k].interfaccia, KBD_SERVICE_NAME);
        } else if (!c_e_mouse) {
            if (ipc_register(MOUSE_SERVICE_NAME) < 0) {
                printf("ohci: mouse USB, ma il servizio '%s' c'e' gia'\n", MOUSE_SERVICE_NAME);
            } else {
                c_e_mouse = 1;
                ipc_filtro(IPC_FILTRO_CONSOLE);  /* root and the console (0.359) */
                printf("ohci: servizio '%s' attivo (mouse USB, interfaccia %u)\n",
                       MOUSE_SERVICE_NAME, g_hid[k].interfaccia);
            }
        }
    }

    int_installa();
    /* Cosa E' il dispositivo, anche se il servizio 'mouse' era gia' preso. */
    for (k = 0; k < g_n_hid && g_hid[k].proto == USB_PROTO_TASTIERA; k++) { }
    usb_porta_stato(k < g_n_hid ? USB_P_MOUSE : USB_P_TASTIERA);

    for (;;) {
        IpcMessage    meta;
        unsigned char payload[64];
        unsigned char rap[8];
        static unsigned int giri;

        for (k = 0; k < g_n_hid; k++) {
            int n = leggi_rapporto(k, rap, sizeof(rap));

            if (g_hid[k].proto == USB_PROTO_TASTIERA) {
                if (n >= 8 && kbd_pid >= 0) usb_tastiera_rapporto(rap, kbd_pid);
                continue;
            }
            int mdx = 0, mdy = 0;     /* this report's motion, for every reader */
            if (c_e_mouse && n >= 3 &&
                usb_mouse_rapporto(rap, (unsigned int)n, &mdx, &mdy, &g_bottoni)) {
                ml_muovi(mdx, mdy, usb_mouse_wheel(rap, (unsigned int)n));
                ml_servi();
            }
        }

        if (!c_e_mouse) {
            usleep(10000);
            /* Solo la tastiera: lo sportello si guarda ogni ~200 ms. */
            if (++giri % 20 == 0) usb_sportello_guarda(IPC_SUBITO);
            continue;
        }

        /* Un battito: con una tastiera accanto non si puo' restare di piu'
         * senza guardarla. */
        if (ipc_recv_timeout(&meta, payload, sizeof(payload), 8) < 0) continue;

        if (meta.tipo == MOUSE_MSG_LEGGI) {
            unsigned int attendi = 0;

            if (meta.len >= sizeof(unsigned int))
                memcpy(&attendi, payload, sizeof(unsigned int));
            ml_leggi(meta.sender_pid, attendi, 1);
        } else {
            usb_sportello_rispondi(&meta);   /* usb -status */
        }
    }
}

/* -----------------------------------------------------------------------------
 * Il controller sul bus
 * --------------------------------------------------------------------------- */
/* Riempie bar[] con i BAR di tutti gli OHCI trovati. Rende quanti. */
static int cerca_ohci(unsigned int *bar)
{
    PciRichiesta   r;
    PciDispositivo d;
    IpcMessage     meta;
    unsigned char  buf[IPC_MSG_MAX_DATA];
    int pid = -1, ord;
    unsigned int attesa;

    for (attesa = 0; attesa < 50; attesa++) {
        pid = ipc_lookup(PCI_SERVIZIO);
        if (pid >= 0) break;
        usleep(100000);
    }
    if (pid < 0) {
        printf("ohci: il servizio PCI non c'e'. Avvialo:  /dev/pci.drv &\n");
        return 0;
    }

    for (ord = 0; ord < 16; ord++) {
        int t, avuto = 0;

        r.ordinale    = (unsigned int)ord;
        r.classe      = 0x0C;
        r.sottoclasse = 0x03;
        r.venditore   = PCI_QUALUNQUE;
        r.dispositivo = PCI_QUALUNQUE;

        /* ! SI RENDE QUANTI SE NE SONO TROVATI, NON ZERO. Qui prima c'era
         * `return 0` — copiato da un driver che si fermava al primo — e
         * bastava che il servizio PCI dicesse «finito» perche' tutti i
         * controller gia' raccolti sparissero. Il sintomo era perfetto nel
         * suo genere: due righe «controller in 00:04.0, 00:05.0» e subito
         * dopo «nessun controller OHCI su questa macchina». */
        if (ipc_send((unsigned int)pid, PCI_MSG_CERCA, &r, sizeof(r)) < 0)
            return g_n_ohci;

        for (t = 0; t < 8; t++) {
            if (ipc_recv_timeout(&meta, buf, sizeof(buf), 2000) < 0)
                return g_n_ohci;
            if ((int)meta.sender_pid != pid) continue;
            if (meta.tipo == PCI_MSG_FINE) return g_n_ohci;
            if (meta.tipo == PCI_MSG_DISPOSITIVO && meta.len >= sizeof(d)) {
                memcpy(&d, buf, sizeof(d));
                avuto = 1;
            }
            break;
        }
        if (!avuto) return g_n_ohci;

        if (d.interfaccia != 0x10) continue;     /* 0x10 = OHCI */

        if (d.bar[0] == 0 || d.bar_io[0]) {
            printf("ohci: BAR0 non e' memoria: non so dove sono i registri\n");
            continue;
        }

        if (g_n_ohci >= OHCI_MAX) break;

        g_ohci[g_n_ohci].reg   = 0;
        g_ohci[g_n_ohci].porte = 0;
        g_ohci[g_n_ohci].bus   = d.bus;
        g_ohci[g_n_ohci].slot  = d.slot;
        g_ohci[g_n_ohci].fn    = d.funzione;
        bar[g_n_ohci]          = d.bar[0];
        g_n_ohci++;

        printf("ohci: controller in %02x:%02x.%u, registri a 0x%x, IRQ %u\n",
               d.bus, d.slot, d.funzione, d.bar[0], d.irq_linea);

        {
            PciAzione a;
            a.bus = d.bus; a.slot = d.slot; a.funzione = d.funzione;
            a.riservato = 0; a.offset = 0;
            a.bit = PCI_ABIL_MEMORIA | PCI_ABIL_BUSMASTER;
            ipc_send((unsigned int)pid, PCI_MSG_ABILITA, &a, sizeof(a));
            (void)ipc_recv_timeout(&meta, buf, sizeof(buf), 2000);
        }
    }

    /* ! SI PRENDONO TUTTI, NON IL PRIMO. Vedi il commento accanto a g_ohci. */
    return g_n_ohci;
}


/* =============================================================================
 * ASPETTARE CHE LA CHIAVETTA ARRIVI
 *
 * ! SENZA QUESTO, LA RIGA IN /boot/avvio.sh NON SERVE A NIENTE. All'accensione
 * la chiavetta non c'e' quasi mai: si accende la macchina e POI si infila. Un
 * driver che guarda le porte una volta sola e se ne va lascia il sorvegliante
 * senza niente da montare, per sempre — e l'unico rimedio sarebbe ricordarsi
 * di lanciarlo a mano dopo, che e' esattamente cio' che il montaggio
 * automatico doveva togliere di mezzo.
 *
 * ! UNA PORTA GIA' PROVATA NON SI RIPROVA, o un dispositivo che non e' una
 * memoria di massa — un mouse, un hub — verrebbe enumerato ogni secondo per
 * sempre. Il segno si cancella quando quella porta torna vuota: cosi' la
 * stessa presa, staccata e riattaccata, viene riguardata.
 * ============================================================================= */
/* ! E «TORNATA VUOTA» VUOL DIRE VUOTA PER TRE SECONDI, non per un istante, ed
 * e' la correzione del 14 settembre 2026. Il segno si cancellava alla prima
 * lettura che diceva «scollegata», e a produrne una era IL RESET CHE FACCIAMO
 * NOI: porta_prepara() alza RH_PRS, la porta sparisce per un attimo, al giro
 * dopo il segno e' sparito e si ricomincia. Una porta con attaccato qualcosa
 * che non e' una memoria di massa — o niente del tutto — veniva risondata ogni
 * secondo, per sempre, stampando ogni volta le stesse tre righe.
 *
 * Tre letture consecutive a un secondo l'una: uno scollegamento vero le supera
 * tutte, un reset nostro no.
 *
 * ! E DA LI' SI SA ANCHE QUANDO PARLARE. Una porta che passa da vuota a piena
 * mentre stiamo guardando e' QUALCUNO CHE HA INFILATO QUALCOSA, e quello si
 * racconta: chi ha appena spinto una chiavetta sta aspettando una risposta.
 * Una porta gia' piena all'accensione si prova lo stesso — altrimenti una
 * chiavetta lasciata dentro non si troverebbe — ma in silenzio, perche' li'
 * non sta succedendo niente e non c'e' nessuno da informare. Vedi g_rumore. */
#define ASSENZE_PER_SCOLLEGATA 3

/* ! DA QUI NON SI TORNA PIU', E DA OGGI E' VERO SUL SERIO. Prima la via
 * d'uscita era una sola — «servita una chiavetta, esco» — e adesso non c'e'
 * nemmeno quella: una chiavetta espulsa riporta il driver QUI, a guardare le
 * porte. Un driver che aspetta e' l'unica cosa che ha senso: se esce, la presa
 * non la guarda piu' nessuno. Percio' la funzione non rende niente. */
static void aspetta_e_servi(const char *chi)
{
    unsigned char provata[OHCI_MAX][16];
    unsigned char assenze[OHCI_MAX][16];
    unsigned char inserita[OHCI_MAX][16];
    unsigned char massa_dopo[OHCI_MAX][16];
    unsigned char rumore_dopo[OHCI_MAX][16];
    unsigned int  p;
    int           c, detto = 0;

    for (c = 0; c < OHCI_MAX; c++)
        for (p = 0; p < 16; p++) {
            provata[c][p]  = 0;
            inserita[c][p] = 0;
            massa_dopo[c][p] = 0;
            rumore_dopo[c][p] = 0;
            /* ! SI PARTE DA ZERO ASSENZE, NON DA TRE: una porta gia' piena
             * all'accensione non deve sembrare un inserimento appena fatto. */
            assenze[c][p]  = 0;
        }

    for (;;) {
        /* ! SI GIRA SU TUTTI I CONTROLLER, non solo sul primo. Le porte di
         * una macchina sono divise fra loro, e la chiavetta finisce su quello
         * che capita: guardarne uno solo vuol dire trovarla una volta su due
         * e aspettare per sempre l'altra. */
        for (c = 0; c < g_n_ohci; c++) {
            g_corrente = c;
            g_reg      = g_ohci[c].reg;
            g_porte    = g_ohci[c].porte;

            for (p = 0; p < g_porte && p < 16; p++) {
                if (!porta_collegata(p)) {
                    if (assenze[c][p] < 255) assenze[c][p]++;
                    if (assenze[c][p] >= ASSENZE_PER_SCOLLEGATA) {
                        provata[c][p]  = 0;   /* si potra' riguardare */
                        inserita[c][p] = 0;
                        usb_porta((unsigned int)c, p, USB_P_VUOTA);
                    }
                    continue;
                }

                /* C'e' qualcosa. Se prima era via abbastanza a lungo da
                 * contare come scollegata, allora QUALCUNO L'HA INFILATA
                 * ADESSO, e da qui in poi si parla. */
                if (assenze[c][p] >= ASSENZE_PER_SCOLLEGATA)
                    inserita[c][p] = 1;
                assenze[c][p] = 0;

                if (provata[c][p]) continue;
                provata[c][p] = 1;

                g_rumore = inserita[c][p] || g_verboso;

                g_porta = p;
                usb_porta((unsigned int)c, p, USB_P_COLLEGATA);
                if (!porta_prepara(p) || !conosci()) {
                    usb_porta_stato(USB_P_ERRORE);
                    continue;
                }
                usb_porta_dispositivo(&g_dev);

                /* ! PRIMA MOUSE E TASTIERA, SU TUTTE LE PORTE; LE MEMORIE
                 * DOPO (9 ottobre 2026). Questo driver serve un dispositivo
                 * per volta, e una memoria servita non torna: con un lettore
                 * di schede sulla porta 1 e il ricevitore del mouse sulla 5,
                 * come sul PC di prova, il mouse non veniva mai guardato.
                 * Se e' un mouse o una tastiera, da qui non si torna. */
                (void)hid_servi();
                massa_dopo[c][p] = 1;
                rumore_dopo[c][p] = (unsigned char)g_rumore;
            }
        }

        /* Nessun mouse e nessuna tastiera in questo giro: ora le memorie. */
        for (c = 0; c < g_n_ohci; c++) {
            for (p = 0; p < 16; p++) {
                if (!massa_dopo[c][p]) continue;
                massa_dopo[c][p] = 0;

                g_corrente = c;
                g_reg      = g_ohci[c].reg;
                g_porte    = g_ohci[c].porte;
                g_porta    = p;
                g_rumore   = rumore_dopo[c][p];

                usb_porta((unsigned int)c, p, USB_P_COLLEGATA);
                if (!porta_prepara(p) || !conosci()) {
                    usb_porta_stato(USB_P_ERRORE);
                    continue;
                }

                /* Se torna, e' stata espulsa: si torna a guardare le porte.
                 * Vedi il commento uguale in ehci.c. */
                if (massa_prepara()) continue;

                if (usb_porta_vale((unsigned int)c, p) == USB_P_COLLEGATA)
                    usb_porta_stato(USB_P_ALTRO);

                if (g_rumore)
                    printf("%s: controller %d porta %u: non e' una memoria "
                           "di massa.\n", chi, c + 1, p + 1);
            }
        }

        /* Solo con -v o verboseboot = 1: vedi ehci.c. */
        if (!detto && usb_chiacchiera(g_verboso))
            printf("%s: aspetto una chiavetta su %d controller.\n",
                   chi, g_n_ohci);
        detto = 1;

        /* Il secondo d'attesa e' anche quello dello sportello; un «riprova»
         * riguarda le porte occupate (vedi ehci.c). */
        if (usb_sportello_guarda(1000)) {
            for (c = 0; c < g_n_ohci; c++)
                for (p = 0; p < 16; p++)
                    if (usb_porta_vale((unsigned int)c, p) != USB_P_VUOTA) {
                        provata[c][p]  = 0;
                        inserita[c][p] = 1;
                    }
        }
    }
}

int main(int argc, char **argv)
{
    unsigned int bar[OHCI_MAX], solo_sonda = 0, solo_stato = 0;
    MmioZona m;
    DmaZona  z;
    int i;

    /* voce 24: -install / -remove (driver_installa in libc) */
    if (argc == 2 && (strcmp(argv[1], "-install") == 0 || strcmp(argv[1], "-remove") == 0))
        return driver_installa("ohci.drv", "# Le chiavette su USB 1.1 (OHCI). Con -avvio esce zitto se il\n"
                               "# controller non c'e'. `ohci.drv -remove` toglie questo blocco.\n"
                               "ohci.drv -avvio &\n", argv[1][1] == 'r');

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-v") == 0) g_verboso = 1;
        else if (strcmp(argv[i], "-i") == 0) solo_sonda = 1;
        else if (strcmp(argv[i], "-avvio") == 0) g_avvio = 1;
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("uso: ohci.drv [-v] [-i] [-avvio] [-install] [-remove]\n");
            printf("  -v      dice tutto quello che vede\n");
            printf("  -i      dice se c'e' un OHCI ed esce\n");
            printf("  -d      i registri dei controller e le porte, senza toccarli\n");
            printf("  -avvio  se non c'e' niente da fare, esce in silenzio:\n");
            printf("          e' la forma che serve a /boot/avvio.sh\n");
            return 0;
        }
    }

    for (i = 1; i < argc; i++) if (strcmp(argv[i], "-d") == 0) solo_stato = 1;

    if (cerca_ohci(bar) == 0) {
        if (!g_avvio)
            printf("ohci: nessun controller OHCI su questa macchina\n");
        return 1;
    }
    if (solo_sonda) return 0;

    /* -d: i registri di ogni controller, SENZA TOCCARE NIENTE. Si puo' dare
     * mentre un altro ohci.drv e' in servizio: e' cosi' che si guarda da
     * lontano perche' un dispositivo non risponde. */
    if (solo_stato) {
        for (i = 0; i < g_n_ohci; i++) {
            unsigned int p, np, f1;

            m.fisico = bar[i];
            m.byte   = 0x1000;
            if (mmio_map(&m) != 0) { printf("ohci: mmio_map rifiutata\n"); return 1; }
            g_reg = (volatile unsigned char *)m.virt;
            f1 = rd(R_FMNUMBER) & 0xFFFF;
            usleep(20000);
            printf("ohci: controller %d a 0x%08x\n", i + 1, bar[i]);
            printf("  controllo %08x (stato %u: 0 reset, 1 ripresa, 2 operativo, 3 sospeso)\n",
                   rd(R_CONTROL), (rd(R_CONTROL) >> 6) & 3);
            printf("  comandi %08x  interruzioni %08x  abilitate %08x\n",
                   rd(R_CMDSTATUS), rd(R_INTSTATUS), rd(R_INTENABLE));
            printf("  trame %u -> %u in 20 ms  intervallo %08x  periodico %08x\n",
                   f1, rd(R_FMNUMBER) & 0xFFFF, rd(R_FMINTERVAL), rd(R_PERIODICSTART));
            printf("  HCCA %08x  lista controllo %08x (ora %08x)  bulk %08x  fatti %08x\n",
                   rd(R_HCCA), rd(R_CTRLHEADED), rd(R_CTRLCURRED), rd(R_BULKHEADED),
                   rd(R_DONEHEAD));
            printf("  hub: A %08x  stato %08x  emulazione (0x100) %08x\n",
                   rd(R_RHDESCA), rd(R_RHSTATUS), rd(0x100));
            np = rd(R_RHDESCA) & 0xFF;
            if (np > 15) np = 15;
            for (p = 0; p < np; p++) {
                unsigned int v = rd(R_RHPORT(p));

                if (v & RH_CCS)
                    printf("  porta %u: %08x  %s%s%s\n", p + 1, v,
                           (v & RH_LSDA) ? "bassa velocita'" : "piena velocita'",
                           (v & RH_PES) ? ", abilitata" : ", NON abilitata",
                           (v & RH_PPS) ? "" : ", senza corrente");
            }
        }
        return 0;
    }

    z.byte = DMA_BYTE;
    if (dma_alloc(&z) != 0) {
        printf("ohci: dma_alloc rifiutata\n");
        return 1;
    }
    g_dma_virt = z.virt;
    g_dma_fis  = z.fisico;
    memset((void *)g_dma_virt, 0, DMA_BYTE);

    /* Ognuno si mappa, si prende dal BIOS e si accende per conto suo: hanno
     * registri diversi e una HCCA ciascuno. */
    for (i = 0; i < g_n_ohci; i++) {
        m.fisico = bar[i];
        m.byte   = 0x1000;
        if (mmio_map(&m) != 0) {
            printf("ohci: mmio_map rifiutata per il controller %d\n", i + 1);
            return 1;
        }

        g_corrente     = i;
        g_reg          = (volatile unsigned char *)m.virt;
        g_ohci[i].reg  = g_reg;

        if (g_verboso)
            printf("ohci: controller %d, revisione %u.%u\n", i + 1,
                   (rd(R_REVISION) >> 4) & 0xF, rd(R_REVISION) & 0xF);

        if (!prendi_dal_bios()) return 1;
        if (!hc_avvia()) return 1;

        g_porte = rd(R_RHDESCA) & 0xFF;
        if (g_porte == 0 || g_porte > 15) g_porte = 2;
        g_ohci[i].porte = g_porte;

        printf("ohci: controller %d acceso, %u porte\n", i + 1, g_porte);
    }

    {
        unsigned int tot = 0;

        for (i = 0; i < g_n_ohci; i++) tot += g_ohci[i].porte;
        usb_sportello_apri("ohci", (unsigned int)g_n_ohci, tot);
    }
    aspetta_e_servi("ohci");
    return 0;                  /* non ci si arriva: vedi aspetta_e_servi */
}
