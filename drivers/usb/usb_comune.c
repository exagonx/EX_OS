/* =============================================================================
 * drivers/usb/usb_comune.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * USB: la meta' che non dipende dal controller — vedi usb_comune.h per il
 * perche' esiste e per come e' cucita ai driver.
 *
 * ! QUESTO FILE NON DEVE MAI NOMINARE UN CONTROLLER. Ne' un registro, ne' un
 * TRB, ne' un TD, ne' un #ifdef che distingua i due. Se un giorno serve
 * saperlo, vuol dire che la cucitura e' nel posto sbagliato e va spostata —
 * non che ci vuole un'eccezione.
 * ============================================================================= */

#include "libc.h"
#include "kbd_proto.h"
#include "usb_comune.h"

/* =============================================================================
 * I DESCRITTORI
 * ========================================================================== */

int usb_desc_corto(UsbControllo ctl, unsigned int dev, UsbDispositivo *d)
{
    unsigned char b[8];

    /* ! SI PARTE DA 8 E NON DA QUELLO CHE SI SPERA. Finche' non si e' letto
     * questo descrittore, l'unica dimensione di pacchetto che la specifica
     * garantisce e' 8: chiederne di piu' spezza il trasferimento in modo che
     * non somiglia a un errore di dimensione. */
    d->maxp0 = 8;

    if (ctl(dev, 0x80, USB_REQ_GET_DESC, (USB_DESC_DEVICE << 8), 0, b, 8, 1) != 0)
        return 0;

    d->maxp0 = b[7] ? b[7] : 8;
    return 1;
}

/* =============================================================================
 * ! TRE TENTATIVI, E SI RICORDA COM'E' ANDATO L'ULTIMO (7 ottobre 2026).
 *
 * Su un PC vero, con piu' di un modello di chiavetta, questo passo falliva al
 * primo colpo e il driver diceva «descrittore di dispositivo non credibile» e
 * basta: non si sapeva se il trasferimento era fallito o se erano arrivati
 * byte sbagliati, cioe' se guardare il controller o il dispositivo.
 *
 * E' la prima domanda che si fa al dispositivo al suo indirizzo NUOVO, e la
 * specifica gli da' tempo per abituarcisi: qualcuno se ne prende di piu'.
 * Si riprova, con una pausa, e quel che e' successo resta in usb_desc_esito e
 * usb_desc_byte per chi deve dirlo (usb_desc_dice).
 * ============================================================================= */
int           usb_desc_esito;       /* quel che ha reso l'ultimo trasferimento */
unsigned char usb_desc_byte[18];    /* e i byte che c'erano nel tampone */

void usb_desc_dice(const char *chi)
{
    printf("%s: descrittore di dispositivo non credibile\n", chi);
    if (usb_desc_esito != 0)
        printf("%s:   il trasferimento e' fallito (esito %d) in tutti e tre i "
               "tentativi\n", chi, usb_desc_esito);
    else
        printf("%s:   trasferimento riuscito, ma i byte non sono un descrittore: "
               "%02x %02x %02x %02x %02x %02x %02x %02x\n", chi,
               usb_desc_byte[0], usb_desc_byte[1], usb_desc_byte[2], usb_desc_byte[3],
               usb_desc_byte[4], usb_desc_byte[5], usb_desc_byte[6], usb_desc_byte[7]);
}

int usb_desc_lungo(UsbControllo ctl, unsigned int dev, UsbDispositivo *d)
{
    unsigned char b[18];
    int giro, k, buono = 0;

    for (giro = 0; giro < 3 && !buono; giro++) {
        if (giro) usleep(50000);
        for (k = 0; k < 18; k++) b[k] = 0;
        usb_desc_esito = ctl(dev, 0x80, USB_REQ_GET_DESC, (USB_DESC_DEVICE << 8), 0, b, 18, 1);
        for (k = 0; k < 18; k++) usb_desc_byte[k] = b[k];
        buono = (usb_desc_esito == 0 && b[0] >= 18 && b[1] == USB_DESC_DEVICE);
    }
    if (!buono) return 0;

    d->versione  = (unsigned int)b[2] | ((unsigned int)b[3] << 8);
    d->classe    = b[4];
    d->maxp0     = b[7] ? b[7] : d->maxp0;
    d->venditore = (unsigned int)b[8]  | ((unsigned int)b[9]  << 8);
    d->prodotto  = (unsigned int)b[10] | ((unsigned int)b[11] << 8);
    return 1;
}

/* =============================================================================
 * LA CONFIGURAZIONE, E LA CATENA CHE SI SCORRE CON LE LUNGHEZZE
 * ========================================================================== */

int usb_configura_hid(UsbControllo ctl, unsigned int dev, UsbDispositivo *d,
                      unsigned int verboso)
{
    /* (debug/bug_USB001) 256 as usb_configura_hid_tutte: a composite keyboard
     * puts its boot interface past the 64th byte */
    static unsigned char b[256];
    unsigned int  tot, i, i_if = 0, trovato = 0;

    d->proto = 0;
    d->ep    = 0;

    /* Prima i 9 byte di testa, che dicono quanto e' lunga tutta la catena. */
    if (ctl(dev, 0x80, USB_REQ_GET_DESC, (USB_DESC_CONFIG << 8), 0, b, 9, 1) != 0)
        return 0;

    tot     = (unsigned int)b[2] | ((unsigned int)b[3] << 8);
    d->conf = b[5];
    if (tot > sizeof(b)) tot = sizeof(b);
    if (tot < 9) return 0;
    for (i = 0; i < sizeof(b); i++) b[i] = 0;   /* a short answer leaves zeros */

    if (ctl(dev, 0x80, USB_REQ_GET_DESC, (USB_DESC_CONFIG << 8), 0, b, tot, 1) != 0)
        return 0;

    /* ! SI SCORRE LA CATENA CON LA LUNGHEZZA DI OGNI PEZZO, NON A PASSI FISSI.
     * Una configurazione e' una fila di blocchi di misura diversa —
     * interfacce, endpoint, roba di classe che non ci riguarda — e saltare di
     * misura fissa vuol dire leggere campi a caso appena un dispositivo ne
     * infila uno in mezzo. */
    i = 9;
    while (i + 2 <= tot) {
        unsigned int len = b[i], tipo = b[i + 1];

        /* ! (debug/bug_USB001) A FIELD ONLY IF len HOLDS IT AND THE
         * DESCRIPTOR FITS: "i + 6 <= tot" then b[i + 6] read one byte past
         * the buffer when a device built the chain to end there. */
        if (len < 2 || len > tot - i) break;

        if (tipo == 4 && len >= 9) {                /* INTERFACE */
            i_if = b[i + 2];
            if (b[i + 5] == USB_CLASSE_HID && b[i + 6] == USB_SUB_BOOT &&
                (b[i + 7] == USB_PROTO_MOUSE || b[i + 7] == USB_PROTO_TASTIERA)) {
                d->proto = b[i + 7];
                trovato  = 1;
            } else {
                trovato = 0;    /* un'altra interfaccia: i suoi endpoint non
                                 * sono i nostri */
            }
        } else if (tipo == 5 && trovato && len >= 7) {      /* ENDPOINT */
            /* IN, e di tipo interruzione. */
            if ((b[i + 2] & 0x80) && (b[i + 3] & 0x03) == 3) {
                d->ep            = b[i + 2] & 0x0F;
                d->ep_maxp       = (unsigned int)b[i + 4] |
                                   (((unsigned int)b[i + 5] & 0x07) << 8);
                d->ep_intervallo = b[i + 6];
                break;
            }
        }
        i += len;
    }

    if (!trovato || d->ep == 0) {
        if (verboso) printf("usb: non e' un HID 'boot'\n");
        return 0;
    }

    d->interfaccia = i_if;

    if (ctl(dev, 0x00, USB_REQ_SET_CONF, d->conf, 0, 0, 0, 0) != 0) return 0;

    /* Protocollo «boot»: rapporti di forma fissa e nota. */
    if (ctl(dev, 0x21, USB_REQ_SET_PROTO, 0, i_if, 0, 0, 0) != 0) return 0;

    /* ! SET_IDLE PUO' FALLIRE, E NON E' UN GUASTO. Certi dispositivi non la
     * implementano; serve solo a dire «non ripetermi il rapporto se non
     * cambia niente», e senza si riceve qualche rapporto in piu'. */
    (void)ctl(dev, 0x21, USB_REQ_SET_IDLE, 0, i_if, 0, 0, 0);

    return 1;
}

/* Tutte le interfacce HID «boot» di un dispositivo (8 ottobre 2026): vedi
 * usb_comune.h. La catena della configurazione di un ricevitore con due o tre
 * interfacce passa i 64 byte: qui se ne leggono fino a 256. */
int usb_configura_hid_tutte(UsbControllo ctl, unsigned int dev, UsbDispositivo *d,
                            UsbHid *out, int max, unsigned int verboso)
{
    static unsigned char b[256];
    unsigned int tot, i;
    int n = 0, dentro = -1, k;

    if (ctl(dev, 0x80, USB_REQ_GET_DESC, (USB_DESC_CONFIG << 8), 0, b, 9, 1) != 0)
        return 0;
    tot     = (unsigned int)b[2] | ((unsigned int)b[3] << 8);
    d->conf = b[5];
    if (tot > sizeof(b)) tot = sizeof(b);
    if (tot < 9) return 0;
    for (i = 0; i < sizeof(b); i++) b[i] = 0;   /* a short answer leaves zeros */
    if (ctl(dev, 0x80, USB_REQ_GET_DESC, (USB_DESC_CONFIG << 8), 0, b, tot, 1) != 0)
        return 0;

    i = 9;
    while (i + 2 <= tot) {
        unsigned int len = b[i], tipo = b[i + 1];

        /* ! (debug/bug_USB001) A FIELD ONLY IF len HOLDS IT AND THE
         * DESCRIPTOR FITS: "i + 6 <= tot" then b[i + 6] read one byte past
         * the buffer when a device built the chain to end there. */
        if (len < 2 || len > tot - i) break;
        if (tipo == 4 && len >= 9) {                /* INTERFACE */
            dentro = -1;
            if (n < max && b[i + 5] == USB_CLASSE_HID && b[i + 6] == USB_SUB_BOOT &&
                (b[i + 7] == USB_PROTO_MOUSE || b[i + 7] == USB_PROTO_TASTIERA)) {
                dentro = n;
                out[n].proto       = b[i + 7];
                out[n].interfaccia = b[i + 2];
                out[n].ep          = 0;
                out[n].ep_maxp     = 8;
            }
        } else if (tipo == 5 && dentro >= 0 && len >= 7) {      /* ENDPOINT */
            if ((b[i + 2] & 0x80) && (b[i + 3] & 0x03) == 3 && out[dentro].ep == 0) {
                out[dentro].ep      = b[i + 2] & 0x0F;
                out[dentro].ep_intervallo = b[i + 6];
                out[dentro].ep_maxp = (unsigned int)b[i + 4] |
                                      (((unsigned int)b[i + 5] & 0x07) << 8);
                n = dentro + 1;
            }
        }
        i += len;
    }

    if (n == 0) {
        if (verboso) printf("usb: non e' un HID 'boot'\n");
        return 0;
    }

    if (ctl(dev, 0x00, USB_REQ_SET_CONF, d->conf, 0, 0, 0, 0) != 0) return 0;
    for (k = 0; k < n; k++) {
        (void)ctl(dev, 0x21, USB_REQ_SET_PROTO, 0, out[k].interfaccia, 0, 0, 0);
        (void)ctl(dev, 0x21, USB_REQ_SET_IDLE, 0, out[k].interfaccia, 0, 0, 0);
    }
    d->proto       = out[0].proto;
    d->interfaccia = out[0].interfaccia;
    d->ep          = out[0].ep;
    d->ep_maxp     = out[0].ep_maxp;
    return n;
}

/* =============================================================================
 * LA MEMORIA DI MASSA — trovare i due endpoint bulk
 *
 * ! E' LA STESSA PASSEGGIATA DI usb_configura_hid, e sarebbe stato comodo
 * fonderle in una sola con un parametro «cosa cerchi». Non si fa: quella cerca
 * UN endpoint e si ferma al primo, questa ne vuole DUE e deve andare avanti
 * finche' non li ha entrambi; e la parte che segue — SET_PROTOCOL e SET_IDLE
 * di la', niente di la' qui — non ha niente in comune. Una funzione sola con
 * due comportamenti si sarebbe letta peggio di due funzioni che si somigliano.
 *
 * ! GLI ENDPOINT SI PRENDONO SOLO DALL'INTERFACCIA GIUSTA. Un disco esterno
 * con anche un lettore di schede espone piu' interfacce, e prendere il primo
 * endpoint bulk che passa vuol dire parlare al lettore di schede credendo di
 * parlare al disco. `trovato` si spegne a ogni interfaccia che non e' la
 * nostra, esattamente come nell'HID.
 * ============================================================================= */
int usb_configura_massa(UsbControllo ctl, unsigned int dev, UsbDispositivo *d,
                        unsigned int verboso)
{
    static unsigned char b[256];                /* (debug/bug_USB001) was 128 */
    unsigned int  tot, i, i_if = 0, trovato = 0;

    d->ep_in  = 0;  d->ep_in_maxp  = 0;
    d->ep_out = 0;  d->ep_out_maxp = 0;

    if (ctl(dev, 0x80, USB_REQ_GET_DESC, (USB_DESC_CONFIG << 8), 0, b, 9, 1) != 0)
        return 0;

    tot     = (unsigned int)b[2] | ((unsigned int)b[3] << 8);
    d->conf = b[5];
    if (tot > sizeof(b)) tot = sizeof(b);
    if (tot < 9) return 0;
    for (i = 0; i < sizeof(b); i++) b[i] = 0;   /* a short answer leaves zeros */

    if (ctl(dev, 0x80, USB_REQ_GET_DESC, (USB_DESC_CONFIG << 8), 0, b, tot, 1) != 0)
        return 0;

    i = 9;
    while (i + 2 <= tot) {
        unsigned int len = b[i], tipo = b[i + 1];

        /* ! (debug/bug_USB001) A FIELD ONLY IF len HOLDS IT AND THE
         * DESCRIPTOR FITS: "i + 6 <= tot" then b[i + 6] read one byte past
         * the buffer when a device built the chain to end there. */
        if (len < 2 || len > tot - i) break;

        if (tipo == 4 && len >= 9) {                    /* INTERFACE */
            i_if    = b[i + 2];
            trovato = (b[i + 5] == USB_CLASSE_MASSA &&
                       b[i + 6] == USB_SUB_SCSI &&
                       b[i + 7] == USB_PROTO_BULK);

            if (!trovato && verboso && b[i + 5] == USB_CLASSE_MASSA)
                printf("usb: memoria di massa %02x/%02x/%02x: non e' SCSI "
                       "bulk-only, la lascio stare\n",
                       b[i + 5], b[i + 6], b[i + 7]);

        } else if (tipo == 5 && trovato && len >= 7) {      /* ENDPOINT */
            unsigned int ind  = b[i + 2];
            unsigned int attr = b[i + 3] & 0x03;
            unsigned int maxp = (unsigned int)b[i + 4] |
                                (((unsigned int)b[i + 5] & 0x07) << 8);

            if (attr == 2) {                                /* bulk */
                if (ind & 0x80) { d->ep_in  = ind & 0x0F; d->ep_in_maxp  = maxp; }
                else            { d->ep_out = ind & 0x0F; d->ep_out_maxp = maxp; }
            }
            if (d->ep_in && d->ep_out) break;
        }
        i += len;
    }

    if (d->ep_in == 0 || d->ep_out == 0) {
        if (verboso)
            printf("usb: nessuna interfaccia di massa SCSI bulk-only\n");
        return 0;
    }

    d->interfaccia = i_if;

    if (ctl(dev, 0x00, USB_REQ_SET_CONF, d->conf, 0, 0, 0, 0) != 0) return 0;

    if (verboso)
        printf("usb: massa: interfaccia %u, bulk IN %u (%u), OUT %u (%u)\n",
               i_if, d->ep_in, d->ep_in_maxp, d->ep_out, d->ep_out_maxp);

    return 1;
}

/* =============================================================================
 * GLI HUB — le porte che non stanno sul controller
 * ========================================================================== */

int usb_hub_descrittore(UsbControllo ctl, unsigned int dev,
                        unsigned int *porte, unsigned int *attesa_ms)
{
    unsigned char b[16];

    if (ctl(dev, 0xA0, USB_REQ_GET_DESC, (USB_DESC_HUB << 8), 0, b, 8, 1) != 0)
        return 0;

    *porte = b[2];
    if (*porte == 0) return 0;
    if (*porte > 15) *porte = 15;   /* quante ne guardiamo, non quante ne ha */

    /* Il quinto byte e' in unita' da 2 ms. */
    *attesa_ms = (unsigned int)b[5] * 2u;
    return 1;
}

void usb_hub_accendi(UsbControllo ctl, unsigned int dev,
                     unsigned int porte, unsigned int attesa_ms)
{
    unsigned int i;

    for (i = 1; i <= porte; i++)
        (void)ctl(dev, 0x23, 0x03, USB_HUB_F_POWER, i, 0, 0, 0);

    /* I 100 ms in piu' non sono superstizione: sono il tempo che la specifica
     * concede a un dispositivo per presentarsi dopo che ha corrente. */
    usleep(attesa_ms * 1000u + 100000u);
}

int usb_hub_porta_pronta(UsbControllo ctl, unsigned int dev, unsigned int p,
                         unsigned int *velocita)
{
    unsigned char st[4];
    unsigned int  giri;

    if (ctl(dev, 0xA3, 0x00, 0, p, st, 4, 1) != 0) return 0;
    if (!(st[0] & 0x01)) return 0;                  /* niente attaccato */

    (void)ctl(dev, 0x23, 0x01, USB_HUB_F_C_CONNECT, p, 0, 0, 0);

    if (ctl(dev, 0x23, 0x03, USB_HUB_F_RESET, p, 0, 0, 0) != 0) return 0;

    /* ! SI ASPETTA CHE IL RESET FINISCA DAVVERO, invece di contare i
     * millisecondi: l'hub lo dice nel proprio stato, e chiederglielo costa
     * meno che indovinare un'attesa buona per ogni hub del mondo. */
    for (giri = 0; giri < 20; giri++) {
        usleep(20000);
        if (ctl(dev, 0xA3, 0x00, 0, p, st, 4, 1) != 0) break;
        if (st[2] & 0x10) break;                    /* C_PORT_RESET */
    }
    (void)ctl(dev, 0x23, 0x01, USB_HUB_F_C_RESET, p, 0, 0, 0);

    if (ctl(dev, 0xA3, 0x00, 0, p, st, 4, 1) != 0) return 0;
    if (!(st[0] & 0x02)) return 0;                  /* non abilitata */

    /* I bit 9 e 10 dello stato della porta. Nessuno dei due acceso vuol dire
     * full speed, che e' il caso di gran lunga piu' comune. */
    if      (st[1] & 0x02) *velocita = USB_VEL_LOW;
    else if (st[1] & 0x04) *velocita = USB_VEL_HIGH;
    else                   *velocita = USB_VEL_FULL;
    return 1;
}

/* =============================================================================
 * IL MOUSE
 * ========================================================================== */

int usb_mouse_rapporto(const unsigned char *r, unsigned int n,
                       int *dx, int *dy, unsigned int *bottoni)
{
    unsigned int b = 0;

    if (n < 3) return 0;

    if (r[0] & 0x01) b |= MOUSE_BTN_SIN;
    if (r[0] & 0x02) b |= MOUSE_BTN_DES;
    if (r[0] & 0x04) b |= MOUSE_BTN_CEN;
    /* Somebody is using the machine (kernel 0.312, /dev/dpms.drv, voce 78 b).
     * ! ONLY A REPORT THAT SAYS SOMETHING: a mouse may repeat the same report
     * with nothing moved, and that must not keep the screen on all night. */
    if (b != *bottoni || r[1] || r[2] || (n >= 4 && r[3])) attivita_tocca();
    *bottoni = b;

    /* ! SI SOMMA, NON SI SOSTITUISCE. La mailbox IPC e' profonda quattro
     * messaggi: un mouse che mandasse un evento per movimento la riempirebbe
     * in un decimo di secondo. Sommando, un client lento riceve MENO messaggi
     * ma lo spostamento GIUSTO — che per un puntatore e' cio' che conta. */
    *dx += (int)(signed char)r[1];
    *dy += (int)(signed char)r[2];
    return 1;
}

/* The wheel of a USB mouse: notches since the last report, POSITIVE TOWARDS
 * THE USER ("the page goes down"), the convention of MouseStato.dz.
 *
 * In boot protocol a mouse report is three bytes - buttons, X, Y - and has no
 * wheel. But nearly every wheel mouse sends a fourth byte even then, and it
 * is the wheel: the drivers ask for up to eight bytes, so when four or more
 * arrive the fourth is read. HID counts a notch away from the user as
 * positive, hence the minus. A mouse that really sends three bytes keeps
 * giving 0, as before; one with another layout would need its report
 * descriptor read, which nobody does yet. (10 October 2026) */
int usb_mouse_wheel(const unsigned char *r, unsigned int n)
{
    if (n < 4) return 0;
    return -(int)(signed char)r[3];
}

/* =============================================================================
 * LA TASTIERA — da uso HID a scancode del set 1
 *
 * ! NON SI REGISTRA IL SERVIZIO "kbd": SI MANDANO SCANCODE A CHI LO SERVE
 * GIA'. Rifare qui le mappe di tastiera, l'editing di riga, il modo raw,
 * l'eco e la commutazione con Alt+Fn vorrebbe dire riscrivere meta' di kbd.c
 * — la meta' sottile. Traducendo, tutto quello continua a funzionare senza
 * sapere che l'USB esista. E' anche cio' che fa il firmware di una scheda
 * madre quando emula il legacy, solo che qui si vede invece di succedere di
 * nascosto in SMM.
 *
 * La tabella e' indicizzata per USO HID; il bit 0x80 vuol dire «esteso»,
 * cioe' preceduto da 0xE0 come sull'AT.
 * ========================================================================== */
#define EXT 0x80

static const unsigned char hid2set1[0x68] = {
    /* 00 */ 0,0,0,0,
    /* 04 a..z */ 0x1E,0x30,0x2E,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,
                  0x32,0x31,0x18,0x19,0x10,0x13,0x1F,0x14,0x16,0x2F,0x11,0x2D,
                  0x15,0x2C,
    /* 1E 1..0 */ 0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x0B,
    /* 28 */ 0x1C,0x01,0x0E,0x0F,0x39,
    /* 2D */ 0x0C,0x0D,0x1A,0x1B,0x2B,0x2B,0x27,0x28,0x29,0x33,0x34,0x35,0x3A,
    /* 3A F1..F12 */ 0x3B,0x3C,0x3D,0x3E,0x3F,0x40,0x41,0x42,0x43,0x44,0x57,0x58,
    /* 46 */ 0,0x46,0,
    /* 49 Ins Home PgUp Del End PgDn -> tutti estesi */
             0x52|EXT,0x47|EXT,0x49|EXT,0x53|EXT,0x4F|EXT,0x51|EXT,
    /* 4F frecce */ 0x4D|EXT,0x4B|EXT,0x50|EXT,0x48|EXT,
    /* 53 */ 0x45,0x35|EXT,0x37,0x4A,0x4E,0x1C|EXT,
    /* 59 tastierino 1..9,0,. */ 0x4F,0x50,0x51,0x4B,0x4C,0x4D,0x47,0x48,0x49,
             0x52,0x53
};

/* I modificatori stanno nel primo byte, un bit per tasto. */
static const unsigned char mod2set1[8] = {
    0x1D, 0x2A, 0x38, 0x5B|EXT,     /* Ctrl, Shift, Alt, Gui  sinistri */
    0x1D|EXT, 0x36, 0x38|EXT, 0x5C|EXT   /*                    destri  */
};

static unsigned char g_rap_prec[8];

/* Aggiunge make o break di un codice alla scorta da mandare. */
static unsigned int accoda(unsigned char *out, unsigned int n,
                           unsigned char cod, int premuto)
{
    if (cod == 0 || n + 2 >= 32) return n;

    if (cod & EXT) out[n++] = 0xE0;
    out[n++] = (unsigned char)((cod & 0x7F) | (premuto ? 0x00 : 0x80));
    return n;
}

/* `prima_di`: the last report of THIS keyboard, 8 bytes the caller keeps. With
 * one for all of them, two keyboards released each other's keys. */
void usb_tastiera_di(const unsigned char *r, unsigned char *prima_di, int kbd_pid)
{
    unsigned char out[32];
    unsigned int  n = 0;
    unsigned int  i, j;

    /* Modificatori: si guarda ogni bit che e' cambiato. */
    for (i = 0; i < 8; i++) {
        unsigned int ora = (r[0] >> i) & 1;
        unsigned int pri = (prima_di[0] >> i) & 1;
        if (ora != pri) n = accoda(out, n, mod2set1[i], (int)ora);
    }

    /* Rilasci: c'era prima, non c'e' adesso. */
    for (i = 2; i < 8; i++) {
        unsigned char u = prima_di[i];
        int ancora = 0;
        if (u == 0) continue;
        for (j = 2; j < 8; j++) if (r[j] == u) { ancora = 1; break; }
        if (!ancora && u < sizeof(hid2set1)) n = accoda(out, n, hid2set1[u], 0);
    }

    /* Pressioni: c'e' adesso, non c'era prima. */
    for (i = 2; i < 8; i++) {
        unsigned char u = r[i];
        int prima = 0;
        if (u == 0) continue;
        /* 0x01 in tutte e sei le posizioni vuol dire «troppi tasti insieme»:
         * il rapporto non dice quali, quindi non c'e' niente da tradurre. */
        if (u == 0x01) continue;
        for (j = 2; j < 8; j++) if (prima_di[j] == u) { prima = 1; break; }
        if (!prima && u < sizeof(hid2set1)) n = accoda(out, n, hid2set1[u], 1);
    }

    memcpy(prima_di, r, 8);

    if (n > 0 && kbd_pid >= 0)
        ipc_send((unsigned int)kbd_pid, KBD_MSG_SCANCODE, out, n);
}

void usb_tastiera_rapporto(const unsigned char *r, int kbd_pid)
{
    usb_tastiera_di(r, g_rap_prec, kbd_pid);
}

/* =============================================================================
 * LO SPORTELLO (23 ottobre 2026) — vedi usb_sportello.h
 *
 * ! LA TABELLA TIENE LE PORTE CHE HANNO QUALCOSA DA DIRE, non tutte: un
 * driver OHCI con quattro controller da quindici porte ne avrebbe sessanta,
 * quasi tutte vuote. Una porta che torna vuota libera la sua voce; quelle
 * che non ci sono nella risposta, /bin/usb le dice vuote.
 * ============================================================================= */
static UsbStato     g_sp;
static int          g_sp_corrente = -1;
static int          g_sp_riprova  = 0;
static int          g_sp_aperto   = 0;

void usb_sportello_apri(const char *chi, unsigned int controller, unsigned int porte)
{
    char nome[IPC_NAME_LEN];
    int  k;

    memset(&g_sp, 0, sizeof(g_sp));
    strncpy(g_sp.chi, chi, sizeof(g_sp.chi) - 1);
    g_sp.controller = controller;
    g_sp.porte      = porte;

    /* ! DUE DRIVER DELLO STESSO TIPO NON SI RUBANO IL NOME: il secondo
     * prende «usb.ehci2». ipc_register rifiuta un nome gia' preso. */
    for (k = 1; k <= 4; k++) {
        if (k == 1) snprintf(nome, sizeof(nome), "%s%s", USB_SPORTELLO_PREFISSO, chi);
        else        snprintf(nome, sizeof(nome), "%s%s%d", USB_SPORTELLO_PREFISSO, chi, k);
        if (ipc_register(nome) == 0) { g_sp_aperto = 1; return; }
    }
}

static int sp_voce(unsigned int ctl, unsigned int porta, int crea)
{
    unsigned int i;

    for (i = 0; i < g_sp.n; i++)
        if (g_sp.p[i].ctl == ctl && g_sp.p[i].porta == porta + 1) return (int)i;
    if (!crea || g_sp.n >= USB_SPORTELLO_PORTE) return -1;
    memset(&g_sp.p[g_sp.n], 0, sizeof(g_sp.p[0]));
    g_sp.p[g_sp.n].ctl   = (unsigned char)ctl;
    g_sp.p[g_sp.n].porta = (unsigned char)(porta + 1);
    return (int)g_sp.n++;
}

void usb_porta(unsigned int ctl, unsigned int porta, unsigned int stato)
{
    int i;

    if (stato == USB_P_VUOTA) {
        /* La voce se ne va: l'ultima prende il suo posto. */
        i = sp_voce(ctl, porta, 0);
        if (i >= 0) {
            g_sp.p[i] = g_sp.p[g_sp.n - 1];
            g_sp.n--;
        }
        g_sp_corrente = -1;
        return;
    }
    i = sp_voce(ctl, porta, 1);
    g_sp_corrente = i;
    if (i >= 0) g_sp.p[i].stato = (unsigned char)stato;
}

unsigned int usb_porta_vale(unsigned int ctl, unsigned int porta)
{
    int i = sp_voce(ctl, porta, 0);

    return i < 0 ? USB_P_VUOTA : g_sp.p[i].stato;
}

void usb_porta_stato(unsigned int stato)
{
    if (g_sp_corrente >= 0) g_sp.p[g_sp_corrente].stato = (unsigned char)stato;
}

void usb_porta_dispositivo(const UsbDispositivo *d)
{
    UsbPortaStato *p;

    if (g_sp_corrente < 0 || d == NULL) return;
    p = &g_sp.p[g_sp_corrente];
    p->classe    = (unsigned char)d->classe;
    p->venditore = (unsigned short)d->venditore;
    p->prodotto  = (unsigned short)d->prodotto;
}

void usb_porta_nomi(const char *nome, const char *blk)
{
    UsbPortaStato *p;

    if (g_sp_corrente < 0) return;
    p = &g_sp.p[g_sp_corrente];
    if (nome) { strncpy(p->nome, nome, sizeof(p->nome) - 1); p->nome[sizeof(p->nome) - 1] = 0; }
    if (blk)  { strncpy(p->blk,  blk,  sizeof(p->blk)  - 1); p->blk[sizeof(p->blk) - 1]  = 0; }
}

int usb_sportello_rispondi(const IpcMessage *meta)
{
    if (meta->tipo == USB_MSG_STATO) {
        ipc_send(meta->sender_pid, USB_MSG_STATO_R, &g_sp, sizeof(g_sp));
        return 1;
    }
    if (meta->tipo == USB_MSG_RIPROVA) {
        unsigned int i, quante = 0;

        for (i = 0; i < g_sp.n; i++)
            if (g_sp.p[i].stato != USB_P_MASSA && g_sp.p[i].stato != USB_P_MOUSE &&
                g_sp.p[i].stato != USB_P_TASTIERA) quante++;
        ipc_send(meta->sender_pid, USB_MSG_RIPROVA_R, &quante, sizeof(quante));
        g_sp_riprova = 1;
        return 1;
    }
    return 0;
}

int usb_sportello_riprova(void)
{
    int r = g_sp_riprova;

    g_sp_riprova = 0;
    return r;
}

static int sp_filtro(const IpcMessage *meta, void *dato)
{
    (void)dato;
    return (meta->tipo == USB_MSG_STATO || meta->tipo == USB_MSG_RIPROVA)
           ? IPC_MIO : IPC_ALTRUI;
}

int usb_sportello_guarda(unsigned int ms)
{
    IpcMessage meta;

    if (!g_sp_aperto) {
        if (ms != IPC_SUBITO) usleep(ms * 1000);
        return 0;
    }
    /* Uno alla volta, finche' ce ne sono: la prima attesa e' quella chiesta,
     * le altre non aspettano. */
    while (ipc_scegli(sp_filtro, NULL, &meta, NULL, 0, ms) >= 0) {
        usb_sportello_rispondi(&meta);
        ms = IPC_SUBITO;
    }
    return usb_sportello_riprova();
}

int usb_chiacchiera(unsigned int verboso)
{
    static int vb = -1;

    if (verboso) return 1;
    if (vb < 0) vb = verboseboot();
    return vb;
}

/* -----------------------------------------------------------------------------
 * The wait between two looks at a transfer: see usb_comune.h
 * --------------------------------------------------------------------------- */
static long long adesso_us(void)
{
    struct timespec t;

    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) return (long long)uptime_ms() * 1000;
    return (long long)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

void usb_attesa(UsbAttesa *a, unsigned int ms)
{
    a->da = adesso_us();
    a->ms = ms;
}

int usb_aspetta(UsbAttesa *a)
{
    long long p = adesso_us() - a->da;

    if (p >= (long long)a->ms * 1000) return 0;
    /* ! NOT sched_yield(): with nobody else ready it goes to the idle task and
     * comes back at the next tick, the very 10 ms we are running from. The
     * clock's system call lets interrupts and the other processors in. */
    if (p >= USB_ATTESA_GIRA * 1000) usleep(1000);
    return 1;
}
