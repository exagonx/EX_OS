/* =============================================================================
 * kernel/block/mbr.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * =============================================================================
 *
 * Vedi kernel/include/mbr.h per l'elenco dei controlli e il razionale.
 * ============================================================================= */

#include "kernel.h"
#include "mbr.h"
#include "gpt.h"
#include "ata.h"
#include "syscall.h"    /* ERR() e i codici errno, per mbr_scrivi */
#include "kmalloc.h"    /* the table grows (voce 35) */

/* Voce della tabella, 16 byte, come sta sul disco.
 *
 * I campi CHS non vengono usati per calcolare nulla, e non e' pigrizia:
 * su qualunque disco oltre 8,4 GB sono aritmeticamente incapaci di
 * esprimere la posizione e vengono riempiti con il valore di saturazione
 * 0xFE 0xFF 0xFF. Gli unici campi affidabili sono lba_inizio e n_settori.
 * Usare i CHS "quando ci sono" e' una fonte classica di tabelle
 * incoerenti. */
typedef struct PACKED {
    uint8_t  attiva;        /* 0x80 avviabile, 0x00 no, altro = corrotta */
    uint8_t  chs_inizio[3];
    uint8_t  tipo;
    uint8_t  chs_fine[3];
    uint32_t lba_inizio;    /* relativo: assoluto per le primarie */
    uint32_t n_settori;
} VoceMbr;

#define MBR_OFF_TABELLA     446
#define MBR_OFF_FIRMA       510

/* Tipi che indicano una partizione ESTESA (contenitore di logiche) */
static int tipo_esteso(uint8_t t)
{
    return (t == 0x05)   /* estesa CHS */
        || (t == 0x0F)   /* estesa LBA */
        || (t == 0x85);  /* estesa Linux */
}

/* Legge un uint32 little-endian senza assumere l'allineamento: il buffer
 * arriva da disco e le voci non sono allineate a 4 byte dentro il
 * settore. Su x86 un accesso disallineato funziona, ma dipenderci e' una
 * cattiva abitudine che si paga altrove. */
static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

/* Scrive un uint32 little-endian senza assumere l'allineamento, per la
 * stessa ragione di le32(). */
static void metti32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* =============================================================================
 * I tre byte CHS di una voce.
 *
 * Nessuno li usa per calcolare qualcosa — il nostro MBR legge con INT 13h
 * AH=42h, cioe' in LBA (bootloader/mbr/mbr.asm) — ma vanno riempiti lo
 * stesso: fdisk, Windows e parecchi BIOS li LEGGONO, e una voce con CHS a
 * zero viene segnalata come tabella danneggiata da strumenti che invece
 * dovrebbero solo confermare quello che abbiamo scritto.
 *
 * Geometria fittizia 255 teste x 63 settori, che e' la convenzione
 * universale dal 1996 in poi. Oltre il cilindro 1023 il campo non ce la
 * fa aritmeticamente: si mette il valore di saturazione 0xFE 0xFF 0xFF
 * (testa 254, settore 63, cilindro 1023), lo stesso che scrive fdisk.
 * ============================================================================= */
#define CHS_MAX_LBA     (1023u * 255u * 63u)     /* 16450560, sta in 32 bit */

static void chs_metti(uint8_t *out, uint64_t lba)
{
    uint32_t l, c, h, s;

    if (lba >= (uint64_t)CHS_MAX_LBA) {
        out[0] = 0xFE; out[1] = 0xFF; out[2] = 0xFF;
        return;
    }

    /* Sotto la soglia il valore sta in 32 bit: la divisione resta a 32
     * bit, e il kernel non ha bisogno di __udivdi3. */
    l = (uint32_t)lba;
    s = (l % 63u) + 1u;
    h = (l / 63u) % 255u;
    c = l / (63u * 255u);

    out[0] = (uint8_t)h;
    out[1] = (uint8_t)(((c >> 2) & 0xC0) | (s & 0x3F));
    out[2] = (uint8_t)(c & 0xFF);
}

void mbr_libera(TabellaPartizioni *t)
{
    if (t->p) kfree(t->p);
    t->p = NULL; t->n = 0; t->posti = 0;
}

/* Aggiunge una partizione al risultato; the array doubles. TRONCATA now
 * only when the heap is out. */
void mbr_aggiungi(TabellaPartizioni *t, uint8_t attiva, uint8_t tipo,
                  uint64_t inizio, uint64_t settori, int logica, int numero)
{
    Partizione *p;

    if (t->n >= t->posti) {
        int k, posti = t->posti ? t->posti * 2 : 8;
        Partizione *nuovo = (Partizione *)kmalloc((size_t)posti * sizeof(Partizione));

        if (nuovo == NULL) {
            t->problemi |= PT_PROB_TRONCATA;
            return;
        }
        for (k = 0; k < t->n; k++) nuovo[k] = t->p[k];
        if (t->p) kfree(t->p);
        t->p = nuovo; t->posti = posti;
    }

    p = &t->p[t->n++];
    p->attiva  = attiva;
    p->tipo    = tipo;
    p->logica  = (uint8_t)logica;
    p->numero  = (uint16_t)numero;
    p->inizio  = inizio;
    p->settori = settori;
}

/* =============================================================================
 * Percorre la catena degli EBR delle partizioni logiche.
 *
 * COME E' FATTA, perche' e' la parte in cui e' piu' facile sbagliare.
 * Ogni EBR e' un settore con due voci utili:
 *   voce 0 = la partizione logica, con lba_inizio RELATIVO all'EBR stesso;
 *   voce 1 = il prossimo EBR, con lba_inizio RELATIVO all'INIZIO DELLA
 *            PARTIZIONE ESTESA, non all'EBR corrente.
 * I due riferimenti sono diversi, e confonderli produce una catena che
 * sembra funzionare sul primo elemento e sbaglia da li' in poi.
 *
 * PROTEZIONE DAL CICLO: un puntatore che rimanda a un EBR gia' visitato
 * rende la lista circolare. Senza difesa il kernel ci gira dentro per
 * sempre, cioe' si blocca a ogni avvio con quel disco collegato. Qui si
 * tengono gli LBA gia' visti e si esce segnalando l'anomalia.
 * ============================================================================= */
static void percorri_estesa(MbrLettore leggi, void *ctx, TabellaPartizioni *t,
                            uint64_t ext_inizio, uint64_t ext_settori,
                            uint64_t disco_settori, uint32_t sh)
{
    /* the EBRs already seen; grows too. The loop ends: every EBR is a
     * different sector inside the extended partition. */
    uint64_t *visti = NULL;
    int      n_visti = 0, visti_posti = 0;
    uint64_t ebr = ext_inizio;
    uint8_t  sett[512];
    int      giri;

    for (giri = 0; ; giri++) {
        const uint8_t *v0, *v1;
        uint64_t r0_lba, r0_n, r1_lba, r1_n;
        uint8_t  t0, t1, a0;
        int      i;

        /* Il puntatore deve stare dentro il disco E dentro l'estesa. */
        if (ebr >= disco_settori ||
            ebr <  ext_inizio    ||
            ebr >= ext_inizio + ext_settori) {
            t->problemi |= PT_PROB_CATENA;
            goto fine;
        }

        for (i = 0; i < n_visti; i++) {
            if (visti[i] == ebr) {           /* gia' passato di qui */
                t->problemi |= PT_PROB_CATENA;
                goto fine;
            }
        }
        if (n_visti == visti_posti) {
            int k, posti = visti_posti ? visti_posti * 2 : 16;
            uint64_t *nv = (uint64_t *)kmalloc((size_t)posti * sizeof(uint64_t));

            if (nv == NULL) { t->problemi |= PT_PROB_TRONCATA; goto fine; }
            for (k = 0; k < n_visti; k++) nv[k] = visti[k];
            if (visti) kfree(visti);
            visti = nv; visti_posti = posti;
        }
        visti[n_visti++] = ebr;

        if (leggi(ctx, ebr, 1, sett) != 0) {
            t->problemi |= PT_PROB_CATENA;
            goto fine;
        }

        if (sett[MBR_OFF_FIRMA] != 0x55 || sett[MBR_OFF_FIRMA + 1] != 0xAA) {
            t->problemi |= PT_PROB_CATENA;
            goto fine;
        }

        v0 = sett + MBR_OFF_TABELLA;
        v1 = sett + MBR_OFF_TABELLA + 16;

        a0     = v0[0];
        t0     = v0[4];
        r0_lba = (uint64_t)le32(v0 + 8) << sh;
        r0_n   = (uint64_t)le32(v0 + 12) << sh;

        t1     = v1[4];
        r1_lba = (uint64_t)le32(v1 + 8) << sh;
        r1_n   = (uint64_t)le32(v1 + 12) << sh;
        (void)r1_n;

        if (t0 != 0x00 && r0_n > 0) {
            /* RELATIVO ALL'EBR CORRENTE */
            mbr_aggiungi(t, a0, t0, ebr + (uint64_t)r0_lba, (uint64_t)r0_n, 1,
                     5 + giri);   /* le logiche partono da 5 */
        } else if (t0 != 0x00) {
            t->problemi |= PT_PROB_VUOTA;
        }

        if (t1 == 0x00 || r1_lba == 0) goto fine;   /* fine della catena */

        if (!tipo_esteso(t1)) {
            /* La seconda voce, se presente, deve essere un puntatore a
             * un altro EBR: qualunque altro tipo indica una tabella
             * malformata, non una partizione in piu'. */
            t->problemi |= PT_PROB_CATENA;
            goto fine;
        }

        /* RELATIVO ALL'INIZIO DELL'ESTESA, non all'EBR corrente. */
        ebr = ext_inizio + (uint64_t)r1_lba;
    }

fine:
    if (visti) kfree(visti);
}

/* =============================================================================
 * mbr_valida — la critica di un INSIEME di partizioni.
 *
 * Sta in una funzione a se' perche' ha DUE chiamanti che devono
 * comportarsi allo stesso modo: mbr_leggi() su cio' che trova sul disco e
 * mbr_scrivi() su cio' che gli viene proposto. Se fossero due elenchi di
 * controlli distinti, prima o poi divergerebbero, e il giorno in cui
 * divergono la scrittura accetta una tabella che la lettura segnala come
 * rotta — cioe' il partizionatore produce dischi che il sistema stesso
 * critica.
 *
 * Ritorna la maschera PT_PROB_*, 0 se non ha nulla da ridire.
 * ============================================================================= */
uint32_t mbr_valida(const Partizione *p, int n, uint64_t disco_settori)
{
    uint32_t pb = 0;
    int      i, j, n_estese = 0;

    if (p == NULL || n <= 0) return 0;

    for (i = 0; i < n; i++) {
        const Partizione *a = &p[i];

        if (a->tipo == 0x00) continue;         /* voce libera */

        if (a->attiva != 0x00 && a->attiva != 0x80) pb |= PT_PROB_BOOTFLAG;

        if (a->settori == 0) { pb |= PT_PROB_VUOTA; continue; }

        /* Una partizione che comincia dall'LBA 0 contiene il settore che
         * la descrive. Non e' un caso limite teorico: e' cio' che
         * succede formattando "tutto il disco" senza allineamento, e il
         * primo filesystem che ci scrive dentro cancella la tabella. */
        if (a->inizio == 0) pb |= PT_PROB_SETTORE0;

        /* L'overflow va controllato PRIMA della somma: inizio + settori
         * puo' traboccare e far sembrare valida una voce assurda. */
        if (a->inizio >= disco_settori ||
            a->inizio + a->settori > disco_settori ||
            a->inizio + a->settori < a->inizio) {
            pb |= PT_PROB_OLTRE_FINE;
        }

        if (!a->logica && tipo_esteso(a->tipo)) {
            n_estese++;
            /* Piu' di una estesa fra le primarie e' fuori specifica:
             * quale delle due contiene le logiche e' indeterminato. */
            if (n_estese > 1) pb |= PT_PROB_TROPPE_EXT;
        }

        for (j = i + 1; j < n; j++) {
            const Partizione *b = &p[j];
            uint64_t a_fine, b_fine;

            if (b->tipo == 0x00 || b->settori == 0) continue;

            /* Un'estesa CONTIENE le proprie logiche: quella non e' una
             * sovrapposizione ma la struttura normale del formato, e
             * segnalarla sarebbe un falso allarme a ogni disco con
             * partizioni logiche. */
            if (tipo_esteso(a->tipo) && b->logica) continue;
            if (tipo_esteso(b->tipo) && a->logica) continue;

            a_fine = a->inizio + a->settori;
            b_fine = b->inizio + b->settori;

            if (a->inizio < b_fine && b->inizio < a_fine) pb |= PT_PROB_SOVRAPP;
        }
    }

    return pb;
}

/* Il lettore per un disco ATA: `ctx` e' l'indice del disco. */
static int leggi_ata(void *ctx, uint64_t lba, uint32_t n, uint8_t *sett)
{
    return ata_read(*(const int *)ctx, lba, n, sett);
}

/* =============================================================================
 * ! LA TABELLA SI LEGGE DA UN LETTORE, NON DA UN DISCO ATA — dal 9 settembre
 * 2026.
 *
 * Finche' i dischi erano tutti ATA, `ata_read(indice, ...)` qui dentro era la
 * cosa piu' semplice. Poi e' arrivato un dispositivo a blocchi servito da un
 * processo in ring 3 (kernel/include/blkr3.h): una chiavetta, un disco USB. La
 * loro tabella delle partizioni e' fatta identica — stesse quattro voci, stessa
 * catena di EBR, stesse trappole — e riscriverla altrove avrebbe voluto dire
 * due copie della parte in cui e' piu' facile sbagliare, con la seconda che
 * non vede mai un disco storto perche' i dischi storti arrivano sempre
 * dall'altra parte.
 *
 * Percio' qui si legge attraverso una funzione, e chi chiama dice come si
 * arriva al settore. Da un disco ATA con ata_read; da una chiavetta passando
 * dallo strato a blocchi.
 * ============================================================================= */
int mbr_leggi_da(MbrLettore leggi, void *ctx, uint64_t disco, uint32_t sh,
                 TabellaPartizioni *out)
{
    uint8_t   sett[512];
    uint64_t  ext_inizio = 0, ext_settori = 0;
    int       n_estese = 0;
    int       i;

    out->schema   = PT_SCHEMA_NESSUNO;
    out->problemi = 0;
    out->n        = 0;
    out->posti    = 0;
    out->p        = NULL;

    if (leggi == NULL || disco == 0) return -1;
    if (leggi(ctx, 0, 1, sett) != 0) return -1;

    if (sett[MBR_OFF_FIRMA] != 0x55 || sett[MBR_OFF_FIRMA + 1] != 0xAA) {
        out->problemi |= PT_PROB_FIRMA;
        return 0;    /* letto, ma non e' un MBR */
    }

    /* =====================================================================
     * ! UN SETTORE DI AVVIO DI UN FILESYSTEM NON E' UNA TABELLA, e ha la
     * STESSA firma 0x55AA. E' il modo piu' comune di sbagliarsi, e capita su
     * ogni chiavetta USB: quelle di fabbrica non sono partizionate — il
     * filesystem comincia al settore 0 — e li' dove una tabella avrebbe le
     * sue quattro voci c'e' il codice di avvio del FAT.
     *
     * Letto come tabella, quel codice produce voci con numeri assurdi. Il
     * sintomo visto su una chiavetta vera:
     *
     *     BLK: partizione 1 di usb0 ... fuori dal supporto, ignorata
     *     BLK: partizione 2 di usb0 ... fuori dal supporto, ignorata
     *     usb0 riletto, 0 partizioni
     *
     * Il risultato finale era giusto — zero partizioni, e il volume si monta
     * intero — ma due righe di allarme per una cosa normale mandano a cercare
     * un guasto che non c'e'.
     *
     * ! LE QUATTRO CONDIZIONE VANNO INSIEME. Un MBR vero puo' cominciare con
     * un salto (GRUB lo fa), quindi il salto da solo non basta: si chiede
     * anche che i byte del BPB siano quelli di un BPB — misura del settore,
     * settori per cluster potenza di due, da uno a quattro FAT. Tutte e
     * quattro insieme, nel codice di avvio di un MBR, non capitano.
     * ===================================================================== */
    if ((sett[0] == 0xEB && sett[2] == 0x90) || sett[0] == 0xE9) {
        uint32_t bps = (uint32_t)sett[11] | ((uint32_t)sett[12] << 8);
        uint32_t spc = sett[13];
        uint32_t nfat = sett[16];

        if ((bps == 512 || bps == 1024 || bps == 2048 || bps == 4096) &&
            spc != 0 && (spc & (spc - 1)) == 0 && spc <= 128 &&
            nfat >= 1 && nfat <= 4) {
            out->schema = PT_SCHEMA_NESSUNO;
            return 0;   /* e' un volume, non una tabella */
        }
    }

    /* MBR PROTETTIVO = disco GPT. Va riconosciuto PRIMA di leggere le
     * voci come partizioni vere: un disco GPT ha una sola voce di tipo
     * 0xEE che copre l'intero disco, e trattarla come una partizione
     * normale — peggio, riscriverla — distrugge la mappa GPT. */
    for (i = 0; i < 4; i++) {
        if (sett[MBR_OFF_TABELLA + i * 16 + 4] == 0xEE) {
            out->schema    = PT_SCHEMA_GPT;
            out->problemi |= PT_PROB_GPT;
            gpt_leggi_da(leggi, ctx, disco, sh, out);
            return 0;
        }
    }

    out->schema = PT_SCHEMA_MBR;

    for (i = 0; i < 4; i++) {
        const uint8_t *v = sett + MBR_OFF_TABELLA + i * 16;
        uint8_t   attiva = v[0];
        uint8_t   tipo   = v[4];
        uint64_t  lba    = (uint64_t)le32(v + 8) << sh;
        uint64_t  n      = (uint64_t)le32(v + 12) << sh;

        if (tipo == 0x00) continue;           /* voce libera */

        if (attiva != 0x00 && attiva != 0x80) {
            out->problemi |= PT_PROB_BOOTFLAG;
        }

        if (n == 0) {
            out->problemi |= PT_PROB_VUOTA;
            continue;
        }

        if (tipo_esteso(tipo)) {
            n_estese++;
            if (n_estese > 1) {
                /* Piu' di una estesa fra le primarie e' fuori specifica:
                 * quale delle due contiene le logiche e' indeterminato. */
                out->problemi |= PT_PROB_TROPPE_EXT;
            } else {
                ext_inizio  = (uint64_t)lba;
                ext_settori = (uint64_t)n;
            }
            /* L'estesa viene comunque elencata: e' un contenitore, e
             * nasconderla renderebbe incomprensibile la mappa del disco. */
        }

        mbr_aggiungi(out, attiva, tipo, (uint64_t)lba, (uint64_t)n, 0, i + 1);
    }

    if (n_estese == 1 && ext_settori > 0) {
        percorri_estesa(leggi, ctx, out, ext_inizio, ext_settori, disco, sh);
    }

    /* -------------------------------------------------------------------
     * Controlli sull'insieme, non piu' sulla singola voce.
     *
     * I controlli qui sopra, dentro il ciclo di lettura, NON sono un
     * doppione di questi: colgono le voci che nell'array non ci
     * arrivano nemmeno — quelle con settori == 0, che vengono saltate.
     * Una voce di tipo 0x05 e dimensione zero e' una estesa a tutti gli
     * effetti per chi legge la tabella, ma per mbr_valida() non esiste.
     * ------------------------------------------------------------------- */
    out->problemi |= mbr_valida(out->p, out->n, disco);

    return 0;
}

int mbr_leggi(int indice, TabellaPartizioni *out)
{
    const AtaDevice *d;

    out->schema   = PT_SCHEMA_NESSUNO;
    out->problemi = 0;
    out->n        = 0;
    out->posti    = 0;
    out->p        = NULL;

    d = ata_get_device(indice);
    if (d == NULL || !d->presente || d->tipo != ATA_TYPE_ATA) return -1;

    return mbr_leggi_da(leggi_ata, &indice, d->settori, d->sh, out);
}

/* =============================================================================
 * Scrittura. Il contratto e le tre garanzie stanno in kernel/include/mbr.h.
 * ============================================================================= */
int mbr_scrivi(int indice, const Partizione *voci, int n, uint32_t *problemi)
{
    const AtaDevice  *d;
    TabellaPartizioni attuale;
    uint8_t           sett[512];
    uint32_t          pb;
    int               i, firma_ok;

    if (problemi) *problemi = 0;
    if (voci == NULL || n < 0 || n > 4) return ERR(EINVAL);

    d = ata_get_device(indice);
    if (d == NULL || !d->presente || d->tipo != ATA_TYPE_ATA) return ERR(ENODEV);

    /* (2) La proposta passa dagli STESSI controlli della lettura. Prima
     * di qualunque I/O: una tabella rifiutata non deve aver toccato il
     * disco nemmeno per sbaglio. */
    pb = mbr_valida(voci, n, d->settori);
    /* The MBR has 32 bits for start and length: past 2 TiB the number would
     * be cut, and the partition would begin elsewhere. The LAST SECTOR counts,
     * not the sum. A GPT has 64 bits: that is why this is not in mbr_valida. */
    for (i = 0; i < n; i++) {
        if (voci[i].tipo == 0x00 || voci[i].settori == 0) continue;
        if ((voci[i].inizio | voci[i].settori) & ((1u << d->sh) - 1u)) {
            klog(LOG_ERROR, "MBR: hd%d ha blocchi di %u byte: la partizione %d non "
                            "comincia o non finisce su uno intero", indice, 512u << d->sh, i + 1);
            return ERR(EINVAL);
        }
        if ((voci[i].inizio + voci[i].settori) >> d->sh > 0x100000000ull) {
            klog(LOG_ERROR, "MBR: partizione oltre i 2 TiB: non esprimibile "
                            "in una tabella MBR");
            pb |= PT_PROB_OLTRE_FINE;
        }
    }
    if (pb != 0) {
        if (problemi) *problemi = pb;
        klog(LOG_ERROR, "MBR: hd%d: tabella proposta rifiutata (problemi 0x%x)",
             indice, pb);
        return ERR(EINVAL);
    }

    if (mbr_leggi(indice, &attuale) != 0) return ERR(EIO);

    /* (3) Un disco GPT ha una tabella MBR protettiva: riscriverla e' il
     * modo classico di rendere irraggiungibile un disco intero. */
    if (attuale.schema == PT_SCHEMA_GPT) {
        mbr_libera(&attuale);
        if (problemi) *problemi = PT_PROB_GPT;
        klog(LOG_ERROR, "MBR: hd%d e' GPT: la tabella MBR non si tocca", indice);
        return ERR(EPERM);
    }

    /* --- Le logiche esistenti ---------------------------------------
     * Questa funzione non scrive EBR. Se sul disco ci sono partizioni
     * logiche, la voce estesa che le contiene deve ricomparire IDENTICA
     * nella proposta: spostarla, rimpicciolirla o cancellarla lascerebbe
     * una catena di EBR viva sul disco ma irraggiungibile, e nessun
     * messaggio direbbe all'utente che quei dati ci sono ancora. */
    {
        const Partizione *est = NULL;
        int ha_logiche = 0, j;

        Partizione est_c;

        for (i = 0; i < attuale.n; i++) {
            if (attuale.p[i].logica) ha_logiche = 1;
            else if (tipo_esteso(attuale.p[i].tipo)) est = &attuale.p[i];
        }
        if (est) { est_c = *est; est = &est_c; }
        mbr_libera(&attuale);

        if (ha_logiche) {
            for (j = 0; j < n; j++) {
                if (est != NULL &&
                    voci[j].tipo    == est->tipo &&
                    voci[j].inizio  == est->inizio &&
                    voci[j].settori == est->settori) break;
            }
            if (est == NULL || j >= n) {
                /* ! LA TABELLA VUOTA E' L'ECCEZIONE, ED E' LA CORREZIONE DEL
                 * 14 SETTEMBRE 2026. La regola qui sopra e' giusta e resta,
                 * ma aveva un buco: chiudeva OGNI strada.
                 *
                 * Un'estesa con logiche dentro non si puo' cancellare con
                 * `d`, non si puo' cambiare con `t`, le logiche questo
                 * kernel non le sa togliere (non scrive EBR) e nemmeno le
                 * espone come contenitore da formattare — hd0p5 c'e', hd0p3
                 * no. Chi arrivava li' con un disco da svuotare NON AVEVA
                 * UNA VIA D'USCITA: ogni rifiuto era sensato da solo, e
                 * insieme formavano un vicolo cieco.
                 *
                 * ! IL MOTIVO DEL RIFIUTO E' SCRITTO QUI SOPRA ED E'
                 * «NESSUN MESSAGGIO DIREBBE ALL'UTENTE CHE QUEI DATI CI
                 * SONO ANCORA». Quel motivo cade se il messaggio c'e': e'
                 * esattamente cio' che fa `fdisk` col comando `z`, che
                 * mostra la tabella, dice che la catena di EBR resta orfana
                 * sul disco e fa scrivere «azzera» per esteso.
                 *
                 * ! E SI CONCEDE SOLO ALLA TABELLA VUOTA, non a una
                 * qualunque. Una proposta che cancella l'estesa e tiene le
                 * altre e' un ripartizionamento, e li' il rifiuto vale
                 * ancora: qualcuno potrebbe non essersi accorto di cosa sta
                 * perdendo. Una proposta SENZA NESSUNA VOCE e' una sola
                 * cosa, e non la si scrive per sbaglio. */
                int vuota = 1;

                for (j = 0; j < n; j++)
                    if (voci[j].tipo != 0x00 && voci[j].settori != 0) vuota = 0;

                if (!vuota) {
                    klog(LOG_ERROR, "MBR: hd%d ha partizioni logiche: l'estesa "
                                    "che le contiene non puo' essere spostata o "
                                    "rimossa", indice);
                    return ERR(EBUSY);
                }

                klog(LOG_WARN, "MBR: hd%d azzerato con partizioni logiche "
                               "esistenti: la loro catena di EBR resta sul "
                               "disco, orfana", indice);
            }
        }
    }

    if (ata_read(indice, 0, 1, sett) != 0) return ERR(EIO);

    firma_ok = (sett[MBR_OFF_FIRMA] == 0x55 && sett[MBR_OFF_FIRMA + 1] == 0xAA);

    /* (1) I 446 byte del codice di avvio restano quelli che erano —
     * tranne quando la firma non c'era. Aggiungerla significa dire al
     * BIOS "esegui questi byte", e fino a un attimo prima nessuno li
     * eseguiva: lasciarli com'erano vorrebbe dire far saltare la
     * macchina dentro il contenuto casuale di un disco mai inizializzato. */
    if (!firma_ok) {
        for (i = 0; i < MBR_OFF_TABELLA; i++) sett[i] = 0;
        klog(LOG_INFO, "MBR: hd%d non aveva firma 0x55AA: area di avvio azzerata",
             indice);
    }

    /* Le quattro voci si compongono TUTTE, anche quelle libere: una voce
     * lasciata com'era mentre le altre cambiano e' il modo piu' semplice
     * di produrre una sovrapposizione che la validazione non ha visto,
     * perche' non le era stata mostrata. */
    for (i = 0; i < 4; i++) {
        uint8_t *v = sett + MBR_OFF_TABELLA + i * 16;
        int      k;

        for (k = 0; k < 16; k++) v[k] = 0;

        if (i >= n || voci[i].tipo == 0x00 || voci[i].settori == 0) continue;

        v[0] = voci[i].attiva;
        v[4] = voci[i].tipo;
        chs_metti(v + 1, voci[i].inizio >> d->sh);
        chs_metti(v + 5, ((voci[i].inizio + voci[i].settori) >> d->sh) - 1);
        metti32(v +  8, (uint32_t)(voci[i].inizio >> d->sh));
        metti32(v + 12, (uint32_t)(voci[i].settori >> d->sh));
    }

    sett[MBR_OFF_FIRMA]     = 0x55;
    sett[MBR_OFF_FIRMA + 1] = 0xAA;

    if (ata_write(indice, 0, 1, sett) != 0) return ERR(EIO);
    ata_flush(indice);

    klog(LOG_INFO, "MBR: hd%d: tabella delle partizioni riscritta", indice);
    return 0;
}
