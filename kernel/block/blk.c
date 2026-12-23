/* =============================================================================
 * kernel/block/blk.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * Vedi kernel/include/blk.h per il razionale e per la proprieta' della
 * finestra, che e' la ragione principale per cui questo file esiste.
 * ============================================================================= */

#include "kernel.h"
#include "blk.h"
#include "blkr3.h"
#include "ata.h"
#include "atapi.h"
#include "mbr.h"
#include "fat12.h"
#include "pmm.h"
#include "syscall.h"    /* ERR() e i codici errno, per blk_rescan */
#include "tsc.h"        /* i tempi dei contatori */
#include "cfg.h"        /* cachedisco */
#include "paging.h"     /* la finestra sulle pagine della cache */
#include "posti.h"      /* the device table grows */

/* g_n e' il MASSIMO INDICE MAI USATO, non il numero di dispositivi vivi.
 * Da quando esiste blk_rescan() l'array puo' avere buchi: uno slot
 * liberato resta li' con usato = 0 invece di far scalare quelli dopo,
 * perche' gli indici sono in mano ai montaggi (vedi blk.h). Chiunque
 * scorra l'array DEVE saltare le voci con usato == 0. */
/* No ceiling (voce 35): a table of pointers that doubles, posti.h. A slot
 * keeps its address forever, so the BlkDev * of blk_get stays good. */
static BlkDev **volatile g_dev;
static volatile int      g_cap;
POSTI_CRESCI(blk_cresci, BlkDev, g_dev, g_cap, 16)

/* Dove sta il volume in RAM. Uno solo: ce n'e' uno per avvio, e mettere qui
 * un array vorrebbe dire far finta che un giorno ce ne saranno due. */
/* Where each RAM volume lives, by device index: there can be two - the
 * whole boot medium (rd0) and the base system (rdb0, @RDBOOT). */
static int    g_n = 0;

/* Dichiarata qui perche' la usano blk_rescan() e blk_ripartiziona(), che
 * stanno prima della cache. L'implementazione, e il perche' esista, sono
 * piu' avanti, sopra blk_read(). */
static void cache_svuota(int disco);
static void pc_init(void);

/* Copia un nome corto senza dipendere da una libreria di stringhe. */
static void nome_copia(char *dst, const char *src)
{
    int i = 0;
    while (src[i] && i < BLK_NOME_MAX - 1) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}

/* Compone "hd0p12" senza printf: il kernel non ha uno sprintf. */
static void nome_componi(char *dst, const char *pre, int a, char sep, int b)
{
    int i = 0, j;
    char num[4];

    while (pre[i] && i < BLK_NOME_MAX - 1) { dst[i] = pre[i]; i++; }

    if (a >= 0 && i < BLK_NOME_MAX - 1) dst[i++] = (char)('0' + (a % 10));

    if (sep && i < BLK_NOME_MAX - 1) {
        dst[i++] = sep;
        j = 0;
        if (b == 0) num[j++] = '0';
        while (b > 0 && j < 3) { num[j++] = (char)('0' + (b % 10)); b /= 10; }
        while (j > 0 && i < BLK_NOME_MAX - 1) dst[i++] = num[--j];
    }

    dst[i] = '\0';
}

/* Prende uno slot: prima uno liberato da un rescan, poi in coda. Il riuso
 * non e' un'ottimizzazione ma una necessita': senza, ripartizionare lo
 * stesso disco una decina di volte farebbe crescere la tabella senza fine. */
static BlkDev *nuovo(void)
{
    BlkDev *b;
    int     i, k;

    for (i = 0; i < g_n; i++) {
        if (!g_dev[i]->usato) { b = g_dev[i]; goto azzera; }
    }

    if (g_n >= g_cap && blk_cresci() != 0) return NULL;
    b = g_dev[g_n];
    b->indice = g_n++;

azzera:
    /* Uno slot riusato non deve portarsi dietro nulla del precedente: un
     * in_uso o un sola_lettura rimasti dal dispositivo di prima
     * varrebbero per quello nuovo, che non c'entra niente. */
    for (k = 0; k < BLK_NOME_MAX; k++) b->nome[k] = 0;
    b->usato = 0; b->tipo = BLK_TIPO_NESSUNO; b->disco = 0;
    b->sola_lettura = 0; b->in_uso = 0; b->primo = 0; b->settori = 0;
    b->ram_base = 0;
    return b;
}

/* Registra le partizioni del disco ATA `d` leggendone la tabella.
 * Ritorna quante ne ha registrate. Condivisa da blk_init() e blk_rescan()
 * perche' le due devono produrre esattamente gli stessi dispositivi: se
 * divergessero, un disco ripartizionato a caldo si presenterebbe diverso
 * da come si presenta dopo un riavvio. */
static int registra_partizioni(int d, const AtaDevice *a)
{
    TabellaPartizioni tab;
    BlkDev           *b;
    int               p, n = 0;

    /* ! NOT IN SILENCE (14 October 2026): a table that cannot be read left
     * the disk without partitions and nothing in the log said so - the
     * installed system then "had no root". One retry, then a line. */
    if (mbr_leggi(d, &tab) != 0 && mbr_leggi(d, &tab) != 0) {
        klog(LOG_ERROR, "BLK: hd%d: la tabella delle partizioni non si legge: "
                        "il disco resta senza partizioni", d);
        return 0;
    }

    /* GPT too since 0.401 (voce 179 F): tab.p has its entries, never the
     * protective one, that would be a window on the whole disk. */
    if (tab.schema != PT_SCHEMA_MBR && tab.schema != PT_SCHEMA_GPT) { mbr_libera(&tab); return 0; }

    for (p = 0; p < tab.n; p++) {
        /* Le ESTESE sono contenitori, non spazio utilizzabile:
         * registrarle darebbe un dispositivo che si sovrappone alle
         * proprie logiche, cioe' esattamente la situazione che la
         * finestra serve a impedire. */
        if (tab.p[p].tipo == 0x05 || tab.p[p].tipo == 0x0F ||
            tab.p[p].tipo == 0x85) continue;

        /* Una partizione che esce dal disco non diventa un
         * dispositivo: sarebbe una finestra che promette settori
         * inesistenti. Meglio non offrirla affatto. */
        if (tab.p[p].inizio >= a->settori ||
            tab.p[p].settori > a->settori - tab.p[p].inizio) {
            klog(LOG_WARN, "BLK: partizione %u di hd%d fuori dal disco, ignorata",
                 tab.p[p].numero, d);
            continue;
        }

        b = nuovo();
        if (b == NULL) break;

        nome_componi(b->nome, "hd", d, 'p', tab.p[p].numero);
        b->usato        = 1;
        b->tipo         = BLK_TIPO_PART;
        b->disco        = (uint8_t)d;
        b->padre        = BLK_PADRE_ATA;
        b->sola_lettura = 0;
        b->primo        = tab.p[p].inizio;
        b->settori      = tab.p[p].settori;
        n++;
    }

    mbr_libera(&tab);
    return n;
}

int blk_init(void)
{
    int d;

    g_n = 0;

    /* --- Il floppy. Resta un dispositivo come gli altri anche se il suo
     * filesystem continua a usare la strada diretta: serve per poterlo
     * nominare (fd0) e, in prospettiva, per montarlo dal VFS. --- */
    {
        BlkDev *b = nuovo();
        if (b) {
            nome_copia(b->nome, "fd0");
            b->usato        = 1;
            b->tipo         = BLK_TIPO_FLOPPY;
            b->disco        = 0;
            b->sola_lettura = 0;
            b->primo        = 0;
            b->settori      = 2880;    /* 1.44 MB */
        }
    }

    /* --- Lettori ottici ATAPI ---
     *
     * Vengono PRIMA dei dischi e senza sondare il vassoio: la finestra
     * resta a zero settori finche' qualcuno non chiede blk_supporto().
     * Registrare un lettore vuoto e' giusto — il dispositivo esiste, lo si
     * puo' nominare in [mount] e ci si puo' infilare un disco dopo — e
     * sondarlo qui costerebbe qualche secondo di avvio per ogni lettore,
     * ogni volta, anche a chi non lo usera'. */
    {
        int n_cd = 0, giro;

        /* ! THE IDE DRIVES FIRST, THEN THOSE ON AHCI PORTS (0.362): before,
         * the AHCI ones were not seen at all, and a drive that appears must
         * not rename the cd0 that kernel.cfg's [mount] already names. A
         * drive that passed to AHCI keeps its place: it had one on IDE. */
        for (giro = 0; giro < 2; giro++)
        for (d = 0; d < ATA_MAX_DEVICES; d++) {
            const AtaDevice *a = ata_get_device(d);
            BlkDev *b;

            if (!atapi_e_lettore(d)) continue;
            if ((a != NULL && a->solo_ahci) != (giro == 1)) continue;

            b = nuovo();
            if (b == NULL) break;

            nome_componi(b->nome, "cd", n_cd, 0, 0);
            b->usato        = 1;
            b->tipo         = BLK_TIPO_CDROM;
            b->disco        = (uint8_t)d;
            /* Sola lettura per costruzione, non per configurazione: vedi
             * kernel/include/atapi.h — masterizzare non e' scrivere. */
            b->sola_lettura = 1;
            b->primo        = 0;
            b->settori      = 0;
            n_cd++;
        }
    }

    /* --- Dischi ATA e loro partizioni --- */
    for (d = 0; d < ATA_MAX_DEVICES; d++) {
        const AtaDevice *a = ata_get_device(d);
        BlkDev          *b;

        if (a == NULL || !a->presente || a->tipo != ATA_TYPE_ATA) continue;

        b = nuovo();
        if (b == NULL) break;
        nome_componi(b->nome, "hd", d, 0, 0);
        b->usato        = 1;
        b->tipo         = BLK_TIPO_DISCO;
        b->disco        = (uint8_t)d;
        b->sola_lettura = 0;
        b->primo        = 0;
        b->settori      = a->settori;

        registra_partizioni(d, a);
    }

    klog(LOG_INFO, "BLK: %d dispositivi a blocchi registrati", g_n);
    return g_n;
}

int blk_rescan(int disco)
{
    /* ! PRIMA DI TUTTO: il disco puo' essere stato ripartizionato o
     * sostituito, e i settori che abbiamo in cache sarebbero di un
     * contenuto che non esiste piu'. */
    cache_svuota(disco);

    const AtaDevice *a;
    int              i, n;

    a = ata_get_device(disco);
    if (a == NULL || !a->presente || a->tipo != ATA_TYPE_ATA) return ERR(ENODEV);

    /* PRIMA si controlla che nessuna sia in uso, POI si libera. Fondere i
     * due cicli significherebbe aver gia' smontato mezzo disco quando si
     * scopre che la meta' successiva non si puo' toccare. */
    for (i = 0; i < g_n; i++) {
        if (!g_dev[i]->usato) continue;
        if (g_dev[i]->tipo != BLK_TIPO_PART) continue;
        if (g_dev[i]->disco != (uint8_t)disco) continue;

        if (g_dev[i]->in_uso) {
            klog(LOG_ERROR, "BLK: %s e' in uso: rilettura di hd%d rifiutata",
                 g_dev[i]->nome, disco);
            return ERR(EBUSY);
        }
    }

    for (i = 0; i < g_n; i++) {
        if (!g_dev[i]->usato) continue;
        if (g_dev[i]->tipo != BLK_TIPO_PART) continue;
        if (g_dev[i]->disco != (uint8_t)disco) continue;
        g_dev[i]->usato = 0;
    }

    /* Il dispositivo del disco INTERO non si tocca: la sua finestra e'
     * il disco e non dipende dalla tabella. */
    n = registra_partizioni(disco, a);

    klog(LOG_INFO, "BLK: hd%d riletto, %d partizioni", disco, n);
    return n;
}

int blk_ripartiziona(int disco, const Partizione *voci, int n,
                     uint32_t *problemi)
{
    /* Stessa ragione di blk_rescan(): la mappa cambia sotto i piedi. */
    cache_svuota(disco);

    int i, r;

    if (problemi) *problemi = 0;

    /* Il controllo va fatto PRIMA di scrivere. Scoprirlo dopo — cioe'
     * lasciandolo al solo blk_rescan() — significherebbe avere la tabella
     * gia' cambiata sul disco mentre i dispositivi in memoria descrivono
     * ancora quella vecchia: una scrittura attraverso una di quelle
     * finestre finirebbe dentro un'altra partizione, con il livello a
     * blocchi convinto di stare facendo il suo lavoro. */
    for (i = 0; i < g_n; i++) {
        if (!g_dev[i]->usato) continue;
        if (g_dev[i]->tipo != BLK_TIPO_PART) continue;
        if (g_dev[i]->disco != (uint8_t)disco) continue;

        if (g_dev[i]->in_uso) {
            klog(LOG_ERROR, "BLK: %s e' montato: hd%d non si ripartiziona",
                 g_dev[i]->nome, disco);
            return ERR(EBUSY);
        }
    }

    r = mbr_scrivi(disco, voci, n, problemi);
    if (r != 0) return r;

    r = blk_rescan(disco);
    if (r < 0) {
        /* La tabella e' cambiata ma i dispositivi no. Non e' una
         * situazione da nascondere: chi chiama deve sapere che il disco
         * va riletto — nel dubbio riavviando — prima di usarlo. */
        klog(LOG_ERROR, "BLK: hd%d ripartizionato ma la rilettura e' fallita: "
                        "i dispositivi in memoria sono OBSOLETI", disco);
        return r;
    }

    return 0;
}

int blk_acquisisci(int i)
{
    if (i < 0 || i >= g_n || !g_dev[i]->usato) return ERR(ENODEV);
    if (g_dev[i]->in_uso == 0xFF)              return ERR(EBUSY);
    g_dev[i]->in_uso++;
    return 0;
}

int blk_rilascia(int i)
{
    if (i < 0 || i >= g_n || !g_dev[i]->usato) return ERR(ENODEV);
    /* Un rilascio in piu' azzererebbe il conteggio e renderebbe
     * ripartizionabile un disco ancora montato: meglio un conteggio che
     * resta alto — al massimo si nega un rescan legittimo — che uno che
     * scende sotto zero. */
    if (g_dev[i]->in_uso == 0) {
        klog(LOG_WARN, "BLK: %s rilasciato ma non era in uso", g_dev[i]->nome);
        return ERR(EINVAL);
    }
    g_dev[i]->in_uso--;
    return 0;
}

int blk_occupato(int i)
{
    if (i < 0 || i >= g_n || !g_dev[i]->usato) return 0;
    return g_dev[i]->in_uso != 0;
}

int blk_conta(void) { return g_n; }

const BlkDev *blk_get(int i)
{
    if (i < 0 || i >= g_n) return NULL;
    /* Uno slot liberato da un rescan e' un dispositivo che NON esiste
     * piu': restituirlo lascerebbe leggere il nome e la finestra di una
     * partizione cancellata. */
    if (!g_dev[i]->usato)   return NULL;
    return g_dev[i];
}

int blk_trova(const char *nome)
{
    int i, j;

    if (nome == NULL) return -1;

    for (i = 0; i < g_n; i++) {
        if (!g_dev[i]->usato) continue;      /* slot liberato da un rescan */
        for (j = 0; ; j++) {
            if (g_dev[i]->nome[j] != nome[j]) break;
            if (nome[j] == '\0') return i;
        }
    }
    return -1;
}

int blk_per_partizione(int disco, int numero)
{
    char cerca[BLK_NOME_MAX];

    nome_componi(cerca, "hd", disco, 'p', numero);
    return blk_trova(cerca);
}

/* =============================================================================
 * Supporti rimovibili
 *
 * Vedi blk.h per il perche' questa funzione esiste. Qui c'e' l'unica cosa
 * che vale la pena aggiungere: la finestra di un lettore viene AZZERATA
 * quando il disco non c'e' piu'. Lasciarla al valore del disco precedente
 * significherebbe accettare letture su un supporto che non e' piu' li' —
 * e il livello a blocchi le tradurrebbe senza obiezioni, perche' per lui
 * sarebbero dentro la finestra.
 * ============================================================================= */
int blk_rimovibile(int i)
{
    const BlkDev *b = blk_get(i);
    return (b != NULL && b->tipo == BLK_TIPO_CDROM) ? 1 : 0;
}

int blk_supporto(int i)
{
    uint32_t blocchi = 0, dim = 0;
    int      r;

    if (i < 0 || i >= g_n || !g_dev[i]->usato) return ERR(ENODEV);

    /* Un dispositivo fisso ha sempre il suo supporto: e' il disco stesso. */
    if (g_dev[i]->tipo != BLK_TIPO_CDROM) return 1;

    r = atapi_supporto(g_dev[i]->disco);
    if (r != 1) {
        g_dev[i]->settori = 0;
        return (r < 0) ? -1 : 0;
    }

    if (atapi_capacita(g_dev[i]->disco, &blocchi, &dim) != 0 || blocchi == 0) {
        g_dev[i]->settori = 0;
        return 0;
    }

    /* La finestra e' in settori da 512, come per ogni altro dispositivo:
     * la conversione dai blocchi da 2048 sta qui e in blk_read, e da
     * nessun'altra parte. */
    g_dev[i]->settori = (uint64_t)blocchi * (ATAPI_DIM_BLOCCO / 512u);
    return 1;
}

/* =============================================================================
 * Traduzione e CONTROLLO DELLA FINESTRA
 *
 * Unico punto in cui un LBA relativo diventa assoluto. Il controllo di
 * limite e' qui e non nei chiamanti proprio perche' i chiamanti saranno
 * molti — un driver FAT, un formattatore, un installatore — e ognuno di
 * loro puo' avere un bug nei calcoli o ricevere metadati corrotti da un
 * disco malformato. Nessuno di quei bug deve poter uscire dalla propria
 * partizione.
 * ============================================================================= */
static int traduci(int i, uint64_t lba, uint32_t n, uint64_t *assoluto)
{
    const BlkDev *b = blk_get(i);

    if (b == NULL || !b->usato) return -1;
    if (n == 0) return -1;

    /* Il servente e' morto sotto un montaggio ancora aperto: ogni accesso
     * fallisce, invece di andare a finire su un disco che non c'e' piu'. */
    if (b->guasto) return -1;

    /* L'overflow va controllato PRIMA della somma: lba+n puo' traboccare
     * e far sembrare interna una richiesta assurda. */
    if (lba + n < lba)      return -1;
    if (lba + n > b->settori) {
        klog(LOG_ERROR, "BLK: %s: accesso fuori finestra (lba=%u n=%u, settori=%u)",
             b->nome, (uint32_t)lba, n, (uint32_t)b->settori);
        return -1;
    }

    *assoluto = b->primo + lba;
    return 0;
}

/* =============================================================================
 * IL LETTORE OTTICO LEGGE A 2048 BYTE, IL RESTO DEL KERNEL A 512
 *
 * Questa e' l'unica funzione che conosce la differenza, ed e' voluto: il
 * filesystem ISO 9660, `mount`, `disk` e chiunque altro chiedono settori
 * da 512 come per qualunque disco, e non hanno un caso particolare da
 * ricordarsi.
 *
 * Un blocco vale QUATTRO settori. Chiedere il settore 3 significa
 * chiedere il blocco 0 e prenderne l'ultimo quarto: senza la traduzione
 * si leggerebbe il blocco 3, cioe' 6 KB piu' in la', senza alcun errore.
 *
 * Le richieste allineate — che sono la quasi totalita', perche' ISO 9660
 * lavora per blocchi da 2048 — vanno dritte al dispositivo senza copie
 * intermedie. Solo le code disallineate passano dal buffer di appoggio.
 * ============================================================================= */
#define CD_SETT_PER_BLOCCO  (ATAPI_DIM_BLOCCO / 512u)

static uint8_t g_cd_buf[ATAPI_DIM_BLOCCO];

/* A word at a time (0.264): every sector served from the cache, the
 * read-ahead window or a CD block crosses this. Callers copy whole sectors;
 * the tail loop is for safety. */
static void copia(uint8_t *dst, const uint8_t *src, uint32_t n)
{
    uintptr_t parole = n / 4u;

    __asm__ __volatile__("rep movsl"
                         : "+D"(dst), "+S"(src), "+c"(parole) : : "memory");
    n &= 3u;
    while (n--) *dst++ = *src++;
}

static int cd_read(const BlkDev *b, uint64_t lba, uint32_t n, uint8_t *p)
{
    while (n > 0) {
        uint32_t off = (uint32_t)(lba % CD_SETT_PER_BLOCCO);
        uint32_t blk = (uint32_t)(lba / CD_SETT_PER_BLOCCO);

        if (off == 0 && n >= CD_SETT_PER_BLOCCO) {
            uint32_t blocchi = n / CD_SETT_PER_BLOCCO;

            if (atapi_read(b->disco, blk, blocchi, p) != 0) return -1;

            p   += blocchi * ATAPI_DIM_BLOCCO;
            lba += (uint64_t)blocchi * CD_SETT_PER_BLOCCO;
            n   -= blocchi * CD_SETT_PER_BLOCCO;
        } else {
            uint32_t quanti = CD_SETT_PER_BLOCCO - off;

            if (quanti > n) quanti = n;

            if (atapi_read(b->disco, blk, 1, g_cd_buf) != 0) return -1;

            copia(p, g_cd_buf + off * 512u, quanti * 512u);

            p   += quanti * 512u;
            lba += quanti;
            n   -= quanti;
        }
    }

    return 0;
}


/* =============================================================================
 * LA CACHE DEI SETTORI — e perche' i metadati la vogliono e i file no
 *
 * ! IL COSTO NON E' IL TRASFERIMENTO, SONO I COMANDI. ext2 legge un
 * blocco per volta (1024 byte = 2 settori), e per ognuno c'e' un comando
 * ATA con la sua attesa di BSY e DRQ. Aprire un file vuol dire rileggere
 * il superblocco, i descrittori di gruppo e la tabella degli inode — gli
 * STESSI settori, decine di volte. E' li' che se ne va il tempo, non nel
 * `rep insw`.
 *
 * ! SI CACHEGGIANO SOLO LE RICHIESTE PICCOLE, e la ragione e' che una
 * cache si puo' rovinare da sola: `cc1` pesa 34 MB, e farlo passare di
 * qui sfratterebbe ogni settore utile per riempirla di dati che nessuno
 * rileggera' mai. Sopra CACHE_MAX_N settori si va dritti al disco senza
 * toccare niente — i file grandi si leggono in sequenza una volta sola,
 * i metadati si rileggono sempre.
 *
 * ! E' WRITE-THROUGH, non write-back. Una scrittura va sul disco SUBITO e
 * poi aggiorna la copia in cache. Cosi' `blk_flush` e `vfs_sync`
 * continuano a voler dire quello che hanno sempre voluto dire, e uno
 * spegnimento brutale non perde niente che non fosse gia' perso. Il
 * write-back sarebbe piu' veloce e sarebbe un'altra promessa.
 *
 * ! LA CHIAVE E' (disco fisico, LBA ASSOLUTO), presa DOPO traduci(): due
 * partizioni dello stesso disco hanno LBA relativi che si sovrappongono, e
 * usare quelli darebbe a una i settori dell'altra.
 * ============================================================================= */
#define CACHE_VOCI   2048       /* 2048 x 512 B = 1 MB, fuori dal BSS */
#define CACHE_SECCHI 1024       /* le liste della tabella hash */
#define CACHE_MAX_N  8          /* fino a 4 KB per richiesta */

/* =============================================================================
 * ! DA 64 KB A 1 MB, E FUORI DAL BSS (0.235, @EXILLA-DISCO).
 *
 * 128 settori erano sedici blocchi da 4 KB: un disco formattato con blocchi
 * da 4 KB — quello di Firefox — riempiva la cache con i dati dei file a ogni
 * lettura, e la tabella degli inode e le directory, che si rileggono a ogni
 * read() per risolvere il percorso, ne uscivano subito. Adesso i dati dei file
 * passano da blk_read_diretto() e qui restano i metadati, in 2048 settori.
 *
 * ! LA MEMORIA SI PRENDE DALLA FASCIA KERNEL ALL'AVVIO, come il pool dei
 * processi: un megabyte nel BSS sposterebbe la fine del kernel oltre la
 * finestra di paging a 0x3FF000 (l'ASSERT in kernel.ld). Se non c'e', la
 * cache resta spenta e si legge dal disco come prima.
 *
 * ! LA RICERCA E' UNA TABELLA HASH, NON PIU' UNA SCANSIONE: 2048 confronti
 * per ogni settore cercato costerebbero piu' del comando risparmiato. Lo
 * sfratto resta lineare (la meno usata di recente): capita solo quando si va
 * comunque al disco.
 * ============================================================================= */
typedef struct {
    int      disco;             /* -1 = voce libera */
    int      dopo;              /* la voce successiva nella stessa lista, -1 */
    uint64_t lba;
    uint32_t uso;               /* per l'LRU: piu' alto = usato piu' di recente */
    uint8_t  dati[512];
} VoceCache;

static VoceCache *g_cache;
static int        g_secchio[CACHE_SECCHI];
static uint32_t   g_cache_orologio = 0;
static int        g_cache_pronta   = 0;     /* 1 = provata (anche se spenta) */
static int        g_pc_cfg_letto;     /* kernel.cfg read: pc_init may run */

/* =============================================================================
 * THE READ-AHEAD WINDOW (0.264, @DISCO-VELOCE)
 *
 * A program reading a file 4 KB at a time cost one ATA command per read():
 * 20 MB/s in QEMU where 1 MB reads gave 72. When a direct read (a file's
 * data, blk_read_diretto) starts exactly where the previous one ended on
 * the same disk, AVANTI_SETT sectors are read in one command into the
 * window, and the next reads are served from it.
 *
 *   - only for a sequence: a random reader pays nothing more;
 *   - never past the end of the partition the request came through;
 *   - coherent: blk_write drops the window when it touches it (a failed
 *     write too), cache_svuota drops it with the cache. Data are never
 *     served from it after the disk under them changed through blk.c;
 *   - one window, under the disk lock (ata_prendi): two readers taking
 *     turns simply refill it, as without it.
 * ============================================================================= */
#define AVANTI_SETT 256u        /* 128 KB */

static uint8_t  *g_av            = NULL;
static int       g_av_disco      = -1;      /* -1 = the window holds nothing */
static uint64_t  g_av_lba        = 0;
static uint32_t  g_av_n          = 0;
static int       g_av_ult_disco  = -1;      /* where the last direct read ended */
static uint64_t  g_av_ult_fine   = 0;

static void avanti_scarta(int disco, uint64_t lba, uint32_t n)
{
    if (g_av_disco < 0) return;
    if (disco >= 0 && g_av_disco != disco) return;
    if (n != 0 && (lba >= g_av_lba + g_av_n || lba + n <= g_av_lba)) return;
    g_av_disco = -1;
}

/* =============================================================================
 * THE COUNTERS (see blk.h). One thing to know: FLUSH is counted outside the
 * disk lock, as it runs, so two at once can lose a count on another processor.
 * ============================================================================= */
static BlkConti g_conti[ATA_MAX_DEVICES];

int blk_conti(int disco, BlkConti *c)
{
    if (disco < 0 || disco >= ATA_MAX_DEVICES) return -1;
    *c = g_conti[disco];
    return 0;
}

static volatile uint32_t g_lav_us, g_lav_cmd, g_lav_sett;
static volatile uint32_t g_lav_tcmd[3], g_lav_tus[3];   /* read, write, flush */

static void conta_lavoro(uint64_t da, uint32_t sett, int tipo);

void blk_conta_lavoro(uint64_t da, uint32_t sett) { conta_lavoro(da, sett, 0); }

void blk_lavoro(BlkLavoro *l)
{
    int k;

    l->us = g_lav_us; l->comandi = g_lav_cmd; l->settori = g_lav_sett;
    for (k = 0; k < 3; k++) { l->cmd[k] = g_lav_tcmd[k]; l->tus[k] = g_lav_tus[k]; }
}

/* atomic: two processors can be at two disks at once */
static void conta_lavoro(uint64_t da, uint32_t sett, int tipo)
{
    uint64_t c;
    uint32_t ms, us;

    if (!tsc_c_e() || da == 0) return;
    c  = tsc_leggi() - da;
    ms = tsc_ms(c);
    /* tsc_us dies at 2^32 cycles, ~1.4 s: the CD of the .253 takes 1.9 s
     * for one command and the 0.364 said "4294967 ms". Long = in ms. */
    us = ms >= 1000u ? ms * 1000u : tsc_us(c);
    __sync_fetch_and_add(&g_lav_us, us);
    __sync_fetch_and_add(&g_lav_cmd, 1u);
    __sync_fetch_and_add(&g_lav_tcmd[tipo], 1u);
    __sync_fetch_and_add(&g_lav_tus[tipo], us);
    __sync_fetch_and_add(&g_lav_sett, sett);
}

static void conta_tempo(uint64_t *totale, uint32_t *massimo, uint64_t da)
{
    uint32_t ms = tsc_ms(tsc_leggi() - da);

    *totale += ms;
    if (ms > *massimo) *massimo = ms;
}

static int disco_leggi(int disco, uint64_t abs, uint32_t n, void *buf)
{
    uint64_t da = tsc_leggi();
    int      r  = ata_read(disco, abs, n, buf);

    conta_lavoro(da, n, 0);
    if (disco >= 0 && disco < ATA_MAX_DEVICES) {
        BlkConti *c = &g_conti[disco];

        c->letture++;
        c->sett_letti += n;
        conta_tempo(&c->ms_letture, &c->max_lettura, da);
    }
    return r;
}

static int disco_scrivi(int disco, uint64_t abs, uint32_t n, const void *buf)
{
    uint64_t da = tsc_leggi();

    int      r  = ata_write(disco, abs, n, buf);

    conta_lavoro(da, n, 1);
    if (disco >= 0 && disco < ATA_MAX_DEVICES) {
        BlkConti *c = &g_conti[disco];

        c->scritture++;
        c->sett_scritti += n;
        conta_tempo(&c->ms_scritture, &c->max_scrittura, da);
    }
    return r;
}

/* ata_prendi, with the wait measured */
static void disco_prendi(int disco)
{
    uint64_t da = tsc_leggi();

    ata_prendi();
    if (disco >= 0 && disco < ATA_MAX_DEVICES)
        conta_tempo(&g_conti[disco].ms_attesa, &g_conti[disco].max_attesa, da);
}

static uint32_t secchio(int disco, uint64_t lba)
{
    return ((uint32_t)lba ^ ((uint32_t)(lba >> 32) * 31u) ^ ((uint32_t)disco << 9)) &
           (CACHE_SECCHI - 1u);
}

static void cache_init(void)
{
    uint32_t byte = (uint32_t)sizeof(VoceCache) * CACHE_VOCI;
    uint32_t fis  = pmm_alloc_pages_kernel((byte + 4095u) / 4096u);
    int      k;

    g_cache_pronta = 1;
    for (k = 0; k < CACHE_SECCHI; k++) g_secchio[k] = -1;
    if (fis == 0) {
        klog(LOG_WARN, "BLK: niente memoria per la cache dei settori, si legge dal disco");
        return;
    }
    g_cache = (VoceCache *)(uintptr_t)fis;
    for (k = 0; k < CACHE_VOCI; k++) { g_cache[k].disco = -1; g_cache[k].dopo = -1; }
    klog(LOG_INFO, "BLK: cache di %u settori a 0x%08x", (unsigned)CACHE_VOCI, fis);
    /* ! pc_init ONLY AFTER kernel.cfg (0.344): the first disk read, which
     * lands here, is at PASSO 13a and kernel.cfg is read at 13b, so up to
     * 0.343 cachedisco was never seen (17/11, PC di prova: 383 MB, 1/8 of
     * its 3071 MB under 4 GB, whatever kernel.cfg said). Whoever comes
     * second makes it: this, or
     * blk_cache_pagine_avvia. */
    if (g_pc_cfg_letto) pc_init();

    fis = pmm_alloc_pages_kernel((AVANTI_SETT * 512u) / 4096u);
    if (fis != 0) g_av = (uint8_t *)(uintptr_t)fis;
}

static VoceCache *cache_trova(int disco, uint64_t lba)
{
    int k;

    if (!g_cache) return NULL;
    for (k = g_secchio[secchio(disco, lba)]; k >= 0; k = g_cache[k].dopo)
        if (g_cache[k].disco == disco && g_cache[k].lba == lba) return &g_cache[k];
    return NULL;
}

static void cache_stacca(int k)
{
    int *p = &g_secchio[secchio(g_cache[k].disco, g_cache[k].lba)];

    while (*p >= 0 && *p != k) p = &g_cache[*p].dopo;
    if (*p == k) *p = g_cache[k].dopo;
    g_cache[k].dopo  = -1;
    g_cache[k].disco = -1;
}

/* La voce da sacrificare: una libera se c'e', altrimenti la meno usata di
 * recente, staccata dalla sua lista. */
static VoceCache *cache_slot(void)
{
    int k, migliore = 0;

    for (k = 0; k < CACHE_VOCI; k++) {
        if (g_cache[k].disco < 0) return &g_cache[k];
        if (g_cache[k].uso < g_cache[migliore].uso) migliore = k;
    }
    cache_stacca(migliore);
    return &g_cache[migliore];
}

static void cache_metti(int disco, uint64_t lba, const uint8_t *dati)
{
    VoceCache *v;

    if (!g_cache) return;
    v = cache_trova(disco, lba);
    if (v == NULL) {
        uint32_t s;

        v = cache_slot();
        v->disco = disco;
        v->lba   = lba;
        s = secchio(disco, lba);
        v->dopo = g_secchio[s];
        g_secchio[s] = (int)(v - g_cache);
    }
    copia(v->dati, dati, 512u);
    v->uso = ++g_cache_orologio;
}

/* =============================================================================
 * THE PAGE CACHE (kernel 0.304, 1 November 2026)
 *
 * The cache above keeps 1 MB of metadata; everything else went to the disk
 * every time. This one keeps whole pages of 4 KB, keyed by (disk, absolute
 * sector, a multiple of 8), for file data and for what falls out of the 1 MB.
 *
 *   - WRITE-THROUGH like the other: a sector read from here is the one on the
 *     disk, so nothing is lost at any stop, and blk_flush means what it meant.
 *     A write updates the pages that hold it; it does not add any: the journal
 *     would fill the cache with blocks nobody reads.
 *   - THE PAGES ARE ORDINARY FREE RAM, taken as they are needed, up to
 *     cachedisco MB (kernel.cfg; RAM / 8 if not said, 0 = off). The table is
 *     in the kernel's band. When free RAM falls under 1/8 the cache stops
 *     growing, and whoever finds no page gets some back (blk_cache_cedi) before
 *     the swap is touched.
 *   - EVICTION IS A CLOCK: a hit sets `rif`, the hand clears it and takes the
 *     first page without it. A file read once in sequence goes through without
 *     pushing out what is read all the time.
 *   - UNDER THE DISK LOCK, like the rest of this file, and never holding an
 *     entry across anything that can sleep.
 *
 * ! THE PAGES ARE REACHED THROUGH THE WINDOW OF paging.c, WHICH MAY NOT FAULT:
 * interrupts are off while it is open, and it panics if opened twice. The
 * caller's buffer can be a program's, and touching it can fault, reach the swap
 * and come back here. So the window only ever talks to a bounce page, and the
 * bounce page to the buffer with g_pc_liv raised: the nested call takes the
 * next bounce page. PC_LIVELLI of them, past those a read goes to the disk
 * and a write drops the page.
 * ============================================================================= */
#define PC_SETT     8u
#define PC_LIVELLI  4u
#define PC_TABELLA_MAX  (4u * 1024u * 1024u)    /* table, by default */

typedef struct {
    int      disco;             /* -1 = free */
    int      dopo;              /* next in the bucket, or in the free list */
    uint64_t lba;
    paddr_t  fis;
    uint32_t rif;
} VocePag;

static VocePag  *g_pc        = NULL;
static int      *g_pc_secchi = NULL;
static uint8_t  *g_pc_rimbalzo = NULL;
static uint32_t  g_pc_n = 0, g_pc_maschera = 0, g_pc_lancetta = 0, g_pc_usate = 0;
static int       g_pc_libera = -1;
static uint32_t  g_pc_liv = 0;

static void pc_init(void)
{
    const char *s = cfg_get_option("cachedisco");
    uint32_t    voluto = pmm_get_total_pages() / 8u;
    uint32_t    pagine = pmm_get_total_pages() / 8u, secchi = 1, byte, k;
    paddr_t     f;

    if (s != NULL) {
        pagine = 0;
        while (*s >= '0' && *s <= '9') pagine = pagine * 10u + (uint32_t)(*s++ - '0');
        pagine *= 256u;
    } else if (pagine > PC_TABELLA_MAX / sizeof(VocePag)) {
        /* the table lives in the 64 MB kernel band: said, not hidden */
        pagine = PC_TABELLA_MAX / sizeof(VocePag);
        klog(LOG_INFO, "BLK: cache delle pagine di serie: %u MB invece di %u (1/8 della RAM): "
             "la tabella sta nella fascia del kernel; di piu' con cachedisco in kernel.cfg",
             pagine / 256u, voluto / 256u);
    }
    if (pagine == 0) { klog(LOG_INFO, "BLK: cache delle pagine spenta"); return; }

    f = pmm_alloc_pages_kernel(PC_LIVELLI);
    if (f == 0) return;
    g_pc_rimbalzo = (uint8_t *)DA_FISICO(f);

    while (secchi < pagine) secchi <<= 1;
    secchi >>= 1;
    if (secchi == 0) secchi = 1;
    for (;; pagine /= 2u, secchi = secchi > 1u ? secchi / 2u : 1u) {
        if (pagine < 16u) { g_pc_rimbalzo = NULL; return; }
        byte = pagine * (uint32_t)sizeof(VocePag) + secchi * (uint32_t)sizeof(int);
        f = pmm_alloc_pages_kernel((byte + 4095u) / 4096u);
        if (f != 0) break;
    }
    g_pc          = (VocePag *)DA_FISICO(f);
    g_pc_secchi   = (int *)(g_pc + pagine);
    g_pc_n        = pagine;
    g_pc_maschera = secchi - 1u;
    for (k = 0; k < secchi; k++) g_pc_secchi[k] = -1;
    for (k = 0; k < pagine; k++) {
        g_pc[k].disco = -1;
        g_pc[k].dopo  = (k + 1u < pagine) ? (int)(k + 1u) : -1;
    }
    g_pc_libera = 0;
    klog(LOG_INFO, "BLK: cache delle pagine fino a %u MB", pagine / 256u);
}

static uint32_t pc_secchio(int disco, uint64_t pag)
{
    uint64_t x = (pag >> 3) ^ (pag >> 17) ^ ((uint64_t)(uint32_t)disco << 24);

    return ((uint32_t)x * 2654435761u >> 7) & g_pc_maschera;
}

static int pc_cerca(int disco, uint64_t pag)
{
    int k;

    if (g_pc == NULL) return -1;
    for (k = g_pc_secchi[pc_secchio(disco, pag)]; k >= 0; k = g_pc[k].dopo)
        if (g_pc[k].disco == disco && g_pc[k].lba == pag) return k;
    return -1;
}

/* Out of its bucket; the page stays with the entry. */
static void pc_sgancia(int k)
{
    int *p = &g_pc_secchi[pc_secchio(g_pc[k].disco, g_pc[k].lba)];

    while (*p >= 0 && *p != k) p = &g_pc[*p].dopo;
    if (*p == k) *p = g_pc[k].dopo;
    g_pc[k].disco = -1;
}

static void pc_libera(int k)
{
    pc_sgancia(k);
    pmm_free_page(g_pc[k].fis);
    g_pc[k].dopo = g_pc_libera;
    g_pc_libera  = k;
    g_pc_usate--;
}

/* An entry with a page and out of every bucket, or -1. */
static int pc_nuova(void)
{
    uint32_t passi;

    if (g_pc_libera >= 0 && pmm_get_free_pages() > pmm_get_total_pages() / 8u) {
        paddr_t f = pmm_alloc_page_utente();

        if (f != 0) {
            int k = g_pc_libera;

            g_pc_libera  = g_pc[k].dopo;
            g_pc[k].fis  = f;
            g_pc_usate++;
            return k;
        }
    }
    if (g_pc_usate == 0) return -1;
    for (passi = 0; passi < 8192u; passi++) {
        uint32_t k = g_pc_lancetta;

        g_pc_lancetta = (k + 1u < g_pc_n) ? k + 1u : 0;
        if (g_pc[k].disco < 0) continue;
        if (g_pc[k].rif) { g_pc[k].rif = 0; continue; }
        pc_sgancia((int)k);
        return (int)k;
    }
    return -1;
}

/* One page from a bounce page, which cannot fault. */
static void pc_metti_rimbalzo(int disco, uint64_t pag, const uint8_t *t)
{
    int   k = pc_cerca(disco, pag);
    void *v;

    if (k < 0) {
        uint32_t s;

        k = pc_nuova();
        if (k < 0) return;
        g_pc[k].disco = disco;
        g_pc[k].lba   = pag;
        s = pc_secchio(disco, pag);
        g_pc[k].dopo  = g_pc_secchi[s];
        g_pc_secchi[s] = k;
    }
    g_pc[k].rif = 0;
    v = paging_finestra_apri(g_pc[k].fis);
    copia((uint8_t *)v, t, 4096u);
    paging_finestra_chiudi();
}

/* A page from a buffer that may be a program's. */
static void pc_metti(int disco, uint64_t pag, const uint8_t *src)
{
    uint8_t *t;

    if (g_pc == NULL || g_pc_liv >= PC_LIVELLI) return;
    t = g_pc_rimbalzo + g_pc_liv * 4096u;
    g_pc_liv++;
    copia(t, src, 4096u);
    g_pc_liv--;
    pc_metti_rimbalzo(disco, pag, t);
}

/* `q` sectors from sector `off` of a page, if it is there. */
static int pc_copia(int disco, uint64_t pag, uint32_t off, uint32_t q, uint8_t *dst)
{
    int      k = pc_cerca(disco, pag);
    uint8_t *t;
    void    *v;

    if (k < 0 || g_pc_liv >= PC_LIVELLI) return 0;
    g_pc[k].rif = 1;
    t = g_pc_rimbalzo + g_pc_liv * 4096u;
    v = paging_finestra_apri(g_pc[k].fis);
    copia(t, (const uint8_t *)v + off * 512u, q * 512u);
    paging_finestra_chiudi();
    g_pc_liv++;
    copia(dst, t, q * 512u);
    g_pc_liv--;
    if (disco < ATA_MAX_DEVICES) g_conti[disco].sett_cache += q;
    return 1;
}

/* What a write must do: the pages holding those sectors follow the disk. */
static void pc_aggiorna(int disco, uint64_t abs, uint32_t n, const uint8_t *src)
{
    while (n > 0 && g_pc != NULL) {
        uint64_t pag = abs & ~(uint64_t)(PC_SETT - 1u);
        uint32_t off = (uint32_t)(abs - pag);
        uint32_t q   = PC_SETT - off;
        int      k;

        if (q > n) q = n;
        k = pc_cerca(disco, pag);
        if (k >= 0) {
            if (g_pc_liv >= PC_LIVELLI) {
                pc_libera(k);
            } else {
                uint8_t *t = g_pc_rimbalzo + g_pc_liv * 4096u;
                void    *v;

                g_pc_liv++;
                copia(t, src, q * 512u);
                g_pc_liv--;
                k = pc_cerca(disco, pag);       /* the copy may have slept */
                if (k >= 0) {
                    v = paging_finestra_apri(g_pc[k].fis);
                    copia((uint8_t *)v + off * 512u, t, q * 512u);
                    paging_finestra_chiudi();
                }
            }
        }
        abs += q; n -= q; src += q * 512u;
    }
}

static void pc_scarta(int disco, uint64_t abs, uint32_t n)
{
    uint64_t pag = abs & ~(uint64_t)(PC_SETT - 1u);

    for (; pag < abs + n; pag += PC_SETT) {
        int k = pc_cerca(disco, pag);

        if (k >= 0) pc_libera(k);
    }
}

/* kernel.cfg has been read. The cache of the sectors (cache_init) comes at
 * the first disk read, often before this: then the page cache is made here,
 * under the disk lock; otherwise cache_init makes it. */
void blk_cache_pagine_avvia(void)
{
    ata_prendi();
    if (!g_pc_cfg_letto) {
        g_pc_cfg_letto = 1;
        if (g_cache_pronta) pc_init();
    }
    ata_lascia();
}

uint32_t blk_cache_cedi(uint32_t pagine)
{
    uint32_t dati = 0, k;

    if (g_pc == NULL || g_pc_usate == 0) return 0;
    ata_prendi();
    for (k = 0; k < g_pc_n && dati < pagine && g_pc_usate > 0; k++) {
        uint32_t i = g_pc_lancetta;

        g_pc_lancetta = (i + 1u < g_pc_n) ? i + 1u : 0;
        if (g_pc[i].disco < 0) continue;
        pc_libera((int)i);
        dati++;
    }
    ata_lascia();
    return dati;
}

/* ! VA CHIAMATA QUANDO IL CONTENUTO DEL DISCO CAMBIA SOTTO I PIEDI: una
 * ripartizionatura, una formattazione, un disco estratto e rimesso. Senza,
 * si continuerebbe a servire i settori di prima — e il difetto si vedrebbe
 * come un filesystem "corrotto" appena creato. */
static void cache_svuota(int disco)
{
    int k;

    ata_prendi();
    avanti_scarta(disco, 0, 0);
    if (g_cache)
        for (k = 0; k < CACHE_VOCI; k++)
            if (g_cache[k].disco >= 0 && (disco < 0 || g_cache[k].disco == disco))
                cache_stacca(k);
    if (g_pc != NULL) {
        uint32_t i;

        for (i = 0; i < g_pc_n; i++)
            if (g_pc[i].disco >= 0 && (disco < 0 || g_pc[i].disco == disco))
                pc_libera((int)i);
    }
    ata_lascia();
}

/* A direct read through the read-ahead window (see above). `fine` is the
 * first absolute sector past the partition. Under the disk lock. */
static int leggi_avanti(int disco, uint64_t abs, uint32_t n, uint8_t *buf,
                        uint64_t fine)
{
    int      seguito = (g_av_ult_disco == disco && abs == g_av_ult_fine);
    uint32_t quanti;

    g_av_ult_disco = disco;
    g_av_ult_fine  = abs + n;

    if (g_av_disco == disco && abs >= g_av_lba && abs + n <= g_av_lba + g_av_n) {
        copia(buf, g_av + (uint32_t)(abs - g_av_lba) * 512u, n * 512u);
        if (disco < ATA_MAX_DEVICES) g_conti[disco].sett_finestra += n;
        return 0;
    }
    if (g_av == NULL || !seguito || n > AVANTI_SETT / 2u)
        return disco_leggi(disco, abs, n, buf);

    quanti = AVANTI_SETT;
    if (abs + quanti > fine) quanti = (uint32_t)(fine - abs);
    g_av_disco = -1;
    if (quanti < n || disco_leggi(disco, abs, quanti, g_av) != 0)
        return disco_leggi(disco, abs, n, buf);      /* the plain read says what failed */
    g_av_disco = disco;
    g_av_lba   = abs;
    g_av_n     = quanti;
    copia(buf, g_av, n * 512u);
    return 0;
}

/* The disk, through the window for file data, plain for the rest. */
static int pc_fonte(const BlkDev *b, uint64_t abs, uint32_t n, uint8_t *p, int avanti)
{
    if (avanti) return leggi_avanti(b->disco, abs, n, p, b->primo + b->settori);
    return disco_leggi(b->disco, abs, n, p);
}

/* A read through the page cache. Consecutive whole pages that are missing go
 * in one command into the caller's buffer; a piece of a page, as a filesystem
 * with 1 KB blocks asks, reads its whole page into a bounce page, unless that
 * page leaves the partition. Under the disk lock. */
static int pc_leggi(const BlkDev *b, uint64_t abs, uint32_t n, uint8_t *p, int avanti)
{
    uint64_t fine = b->primo + b->settori;

    if (g_pc == NULL) return pc_fonte(b, abs, n, p, avanti);

    while (n > 0) {
        uint64_t pag = abs & ~(uint64_t)(PC_SETT - 1u);
        uint32_t off = (uint32_t)(abs - pag);
        uint32_t q   = PC_SETT - off;

        if (q > n) q = n;
        if (pc_copia(b->disco, pag, off, q, p)) {
            /* the window of the read-ahead must not think the sequence broke */
            if (avanti) { g_av_ult_disco = b->disco; g_av_ult_fine = abs + q; }
        } else if (q == PC_SETT) {
            uint32_t pagine = 1, k;

            while ((pagine + 1u) * PC_SETT <= n &&
                   pc_cerca(b->disco, pag + pagine * PC_SETT) < 0) pagine++;
            q = pagine * PC_SETT;
            if (pc_fonte(b, abs, q, p, avanti) != 0) return -1;
            for (k = 0; k < pagine; k++)
                pc_metti(b->disco, pag + k * PC_SETT, p + k * 4096u);
        } else if (pag < b->primo || pag + PC_SETT > fine || g_pc_liv >= PC_LIVELLI) {
            if (pc_fonte(b, abs, q, p, avanti) != 0) return -1;
        } else {
            uint8_t *t = g_pc_rimbalzo + g_pc_liv * 4096u;

            if (pc_fonte(b, pag, PC_SETT, t, avanti) != 0) return -1;
            pc_metti_rimbalzo(b->disco, pag, t);
            g_pc_liv++;
            copia(p, t + off * 512u, q * 512u);
            g_pc_liv--;
        }
        abs += q; n -= q; p += q * 512u;
    }
    return 0;
}

/* The ATA part of leggi(), under the disk lock: the cache, the window and
 * the controller change together or not at all. */
static int leggi_ata(const BlkDev *b, uint64_t abs, uint32_t n, void *buf,
                     int usa_cache)
{
    uint32_t k;

    if (!g_cache_pronta) cache_init();

    if (usa_cache && g_cache && n <= CACHE_MAX_N) {
        uint8_t *p = (uint8_t *)buf;
        uint32_t tutti = 1;

        for (k = 0; k < n; k++) {
            VoceCache *v = cache_trova(b->disco, abs + k);
            if (v == NULL) { tutti = 0; break; }
            copia(p + k * 512u, v->dati, 512u);
            v->uso = ++g_cache_orologio;
        }
        if (tutti) {
            if (b->disco < ATA_MAX_DEVICES) g_conti[b->disco].sett_cache += n;
            return 0;
        }

        /* Anche un solo settore mancante costa comunque un comando: tanto
         * vale rileggere tutta la corsa in una volta e riempire la cache
         * con tutto quello che passa. */
        if (pc_leggi(b, abs, n, p, 0) != 0) return -1;
        for (k = 0; k < n; k++) cache_metti(b->disco, abs + k, p + k * 512u);
        return 0;
    }

    return pc_leggi(b, abs, n, (uint8_t *)buf, !usa_cache);
}

/* =============================================================================
 * THE SECTOR CACHE FOR DISKS SERVED BY A PROGRAM (D65, 17 December 2026)
 *
 * ext2's metadata (inodes, directories, indirect blocks) went to the driver
 * one block per request at every read(): 4795 requests of 2 sectors to read
 * 1 MB from the RAM disk. They now live in the same sector cache as the ATA
 * disks', under a key of their own (R3_CHIAVE: ATA disks are 0..7).
 *
 * ! THE LOCK ONLY AROUND THE CACHE, never while the driver works: the driver
 * is a process that may itself read a disk (ahci.drv will be the disk).
 * ! A READ THAT CROSSED A WRITE IS NOT KEPT: r3_gen moves before and after
 * every write; a reader caches what it got only if it did not move.
 * Write-through, as the ATA one: only the sectors already cached are
 * updated, a failed write drops them. blk_ritira and a new registration
 * empty the key: the slot's index is reused by the next device.
 * ============================================================================= */
#define R3_CHIAVE(i)    (1000 + (i))

static int r3_leggi(int r, uint64_t abs, uint32_t n, uint8_t *buf, int usa_cache)
{
    uint32_t k, gen;
    int      tutti = 1;

    if (!usa_cache || !g_cache || n > CACHE_MAX_N) return blkr3_read(r, abs, n, buf);
    ata_prendi();
    for (k = 0; k < n && tutti; k++)
        if (cache_trova(R3_CHIAVE(r), abs + k) == NULL) tutti = 0;
    if (tutti) {
        for (k = 0; k < n; k++) {
            VoceCache *v = cache_trova(R3_CHIAVE(r), abs + k);

            copia(buf + k * 512u, v->dati, 512u);
            v->uso = ++g_cache_orologio;
        }
        ata_lascia();
        return 0;
    }
    gen = g_dev[r]->r3_gen;
    ata_lascia();
    if (blkr3_read(r, abs, n, buf) != 0) return -1;
    ata_prendi();
    if (g_dev[r]->usato && g_dev[r]->r3_gen == gen)
        for (k = 0; k < n; k++) cache_metti(R3_CHIAVE(r), abs + k, buf + k * 512u);
    ata_lascia();
    return 0;
}

static int r3_scrivi(int r, uint64_t abs, uint32_t n, const uint8_t *buf)
{
    uint32_t k;
    int      ret;

    if (!g_cache) return blkr3_write(r, abs, n, buf);
    ata_prendi();
    g_dev[r]->r3_gen++;
    ata_lascia();
    ret = blkr3_write(r, abs, n, buf);
    ata_prendi();
    g_dev[r]->r3_gen++;
    for (k = 0; k < n; k++) {
        VoceCache *v = cache_trova(R3_CHIAVE(r), abs + k);

        if (v == NULL) continue;
        if (ret != 0) { cache_stacca((int)(v - g_cache)); continue; }
        copia(v->dati, buf + k * 512u, 512u);
        v->uso = ++g_cache_orologio;
    }
    ata_lascia();
    return ret;
}

static int leggi(int i, uint64_t lba, uint32_t n, void *buf, int usa_cache)
{
    const BlkDev *b = blk_get(i);
    uint64_t      abs;
    uint32_t      k;

    /* Un lettore che non e' mai stato sondato ha una finestra di zero
     * settori, e traduci() rifiuterebbe qualunque richiesta. Sondarlo QUI
     * significa che un disco inserito dopo l'avvio si legge senza dover
     * ricordarsi di annunciarlo — e se il vassoio e' vuoto la richiesta
     * viene rifiutata comunque, un attimo dopo. */
    if (b != NULL && b->tipo == BLK_TIPO_CDROM && b->settori == 0) {
        blk_supporto(i);
        b = blk_get(i);
    }

    if (traduci(i, lba, n, &abs) != 0) return -1;

    if (b->tipo == BLK_TIPO_CDROM) {
        int r;

        ata_prendi();                   /* g_cd_buf is one */
        r = cd_read(b, abs, n, (uint8_t *)buf);
        ata_lascia();
        return r;
    }

    /* ! NIENTE CACHE PER UN DISCO SERVITO DA UN PROCESSO, e non e' una
     * dimenticanza: la cache di questo file e' indicizzata sul numero di
     * DISCO ATA, che qui non significa niente. Farcela entrare vorrebbe dire
     * un secondo indice e un secondo modo di invalidarlo — per un dispositivo
     * che oggi e' una chiavetta, cioe' la cosa piu' lenta della macchina ma
     * anche quella che si stacca senza avvisare. */
    if (b->tipo == BLK_TIPO_RING3) return r3_leggi(i, abs, n, (uint8_t *)buf, usa_cache);

    /* ! IL VOLUME IN RAM SI LEGGE CON UNA COPIA E BASTA, e si puo' perche' il
     * kernel mappa per identita' i primi 64 MB (vedi PSE in paging.c): quelli
     * stanno a 6 e a 12 MB (@RDBOOT), quindi l'indirizzo fisico E' l'indirizzo
     * che si scrive. Il
     * giorno che lo si spostasse piu' in alto, qui servirebbe una finestra. */
    if (b->tipo == BLK_TIPO_RAM) {
        copia((uint8_t *)buf, (const uint8_t *)DA_FISICO(g_dev[i]->ram_base + (uint32_t)abs * 512u),
              n * 512u);
        return 0;
    }

    /* Una partizione sopra un dispositivo servito da un processo: `abs` e'
     * gia' l'indirizzo dentro il supporto, tradotto dalla finestra. */
    if (b->tipo == BLK_TIPO_PART && b->padre != BLK_PADRE_ATA)
        return r3_leggi((int)b->padre, abs, n, (uint8_t *)buf, usa_cache);

    if (b->tipo == BLK_TIPO_FLOPPY) {
        uint8_t *p = (uint8_t *)buf;
        for (k = 0; k < n; k++) {
            if (fat12_dev_read((uint32_t)(abs + k), p + k * 512) != 0) return -1;
        }
        return 0;
    }

    /* --- la cache, solo per le richieste piccole: vedi il commento sopra;
     * i dati dei file dalla finestra di lettura anticipata --- */
    {
        int r;

        disco_prendi(b->disco);
        r = leggi_ata(b, abs, n, buf, usa_cache);
        ata_lascia();
        return r;
    }
}

int blk_read(int i, uint64_t lba, uint32_t n, void *buf)
{
    return leggi(i, lba, n, buf, 1);
}

/* ! I DATI DEI FILE NON PASSANO DALLA CACHE (0.235): un file si legge una
 * volta e in sequenza, e farlo passare di qui sfratterebbe i metadati che si
 * rileggono sempre. La coerenza e' garantita lo stesso: la cache e'
 * write-through, il disco ha sempre l'ultima versione. */
int blk_read_diretto(int i, uint64_t lba, uint32_t n, void *buf)
{
    return leggi(i, lba, n, buf, 0);
}

/* =============================================================================
 * I dispositivi serviti da un processo — vedi blkr3.c
 * ============================================================================= */

int blk_registra_ram(uint32_t fisico, uint32_t byte, const char *nome)
{
    BlkDev *b;

    if (fisico == 0 || byte < 512) return -1;

    b = nuovo();
    if (b == NULL) return -1;

    nome_copia(b->nome, nome);
    b->usato        = 1;
    b->tipo         = BLK_TIPO_RAM;
    b->disco        = 0;
    b->padre        = BLK_PADRE_ATA;
    b->guasto       = 0;
    b->sola_lettura = 0;
    b->primo        = 0;
    b->settori      = byte / 512;

    b->ram_base = fisico;

    klog(LOG_INFO, "BLK: volume in RAM a 0x%08x, %u settori",
         fisico, (uint32_t)b->settori);
    return b->indice;
}

int blk_registra_ring3(const char *nome, uint64_t settori, int sola_lettura)
{
    BlkDev *b;

    if (nome == NULL || nome[0] == '\0') return -1;

    /* ! IL NOME DEVE ESSERE LIBERO. Due dispositivi omonimi non sono un
     * disordine: blk_trova() rende il primo, e `mount usb0 /USB/DRIVE0`
     * monterebbe una chiavetta a caso fra le due. */
    if (blk_trova(nome) >= 0) {
        klog(LOG_ERROR, "BLK: '%s' esiste gia'", nome);
        return -1;
    }

    b = nuovo();
    if (b == NULL) return -1;

    nome_copia(b->nome, nome);
    b->usato        = 1;
    b->tipo         = BLK_TIPO_RING3;
    b->disco        = 0;
    b->sola_lettura = (uint8_t)(sola_lettura ? 1 : 0);
    b->guasto       = 0;
    b->padre        = BLK_PADRE_ATA;   /* non e' una partizione: non lo usa */
    b->primo        = 0;
    b->settori      = settori;
    b->r3_gen       = 0;
    cache_svuota(R3_CHIAVE(b->indice));     /* a slot left broken by blk_ritira */

    return b->indice;
}

/* Il lettore che mbr_leggi_da() usa per un dispositivo servito da un
 * processo: `ctx` e' l'indice del dispositivo. */
static int leggi_blk(void *ctx, uint64_t lba, uint32_t n, uint8_t *sett)
{
    return blk_read(*(const int *)ctx, lba, n, sett);
}

int blk_scansiona(int i)
{
    TabellaPartizioni tab;
    const BlkDev     *padre;
    char              nome_padre[BLK_NOME_MAX];
    int               k, p, n = 0;

    padre = blk_get(i);
    if (padre == NULL || !padre->usato)      return ERR(ENODEV);
    if (padre->tipo != BLK_TIPO_RING3)       return ERR(EINVAL);
    if (padre->guasto)                       return ERR(EIO);

    for (k = 0; k < BLK_NOME_MAX; k++) nome_padre[k] = padre->nome[k];

    /* PRIMA si controlla che nessuna sia in uso, POI si libera: e' la stessa
     * ragione di blk_rescan() qui sotto — fondere i due cicli vuol dire aver
     * gia' smontato mezzo disco quando si scopre che il resto non si tocca. */
    for (k = 0; k < g_n; k++) {
        if (!g_dev[k]->usato) continue;
        if (g_dev[k]->tipo != BLK_TIPO_PART) continue;
        if (g_dev[k]->padre != (uint16_t)i) continue;
        if (g_dev[k]->in_uso) {
            klog(LOG_ERROR, "BLK: %s e' in uso: rilettura di %s rifiutata",
                 g_dev[k]->nome, nome_padre);
            return ERR(EBUSY);
        }
    }
    for (k = 0; k < g_n; k++) {
        if (!g_dev[k]->usato) continue;
        if (g_dev[k]->tipo != BLK_TIPO_PART) continue;
        if (g_dev[k]->padre != (uint16_t)i) continue;
        g_dev[k]->usato = 0;
    }

    if (mbr_leggi_da(leggi_blk, &i, padre->settori, 0, &tab) != 0) return ERR(EIO);

    /* ! NESSUNA TABELLA NON E' UN ERRORE, ED E' IL CASO NORMALE. Quasi tutte
     * le chiavette sono un filesystem che comincia al settore 0, e i floppy
     * USB lo sono sempre: li' non c'e' niente da registrare e il dispositivo
     * si monta com'e'. Rendere un errore qui vorrebbe dire che il
     * sorvegliante scarta proprio i supporti piu' comuni. */
    if (tab.schema != PT_SCHEMA_MBR && tab.schema != PT_SCHEMA_GPT) {
        mbr_libera(&tab);
        return 0;
    }

    for (p = 0; p < tab.n; p++) {
        BlkDev *b;

        /* Le estese sono contenitori: registrarle darebbe una finestra
         * sovrapposta alle proprie logiche. Come per i dischi ATA. */
        if (tab.p[p].tipo == 0x05 || tab.p[p].tipo == 0x0F ||
            tab.p[p].tipo == 0x85) continue;

        /* ! I NUMERI VANNO DETTI, e la prima volta mancavano. «Fuori dal
         * supporto» ha due cause opposte — una tabella sbagliata, o una
         * capacita' letta male — e senza le tre cifre non si distinguono. Su
         * una chiavetta vera il messaggio nudo ha mandato a cercare il guasto
         * nella tabella, mentre era la capacita' a essere venuta 1. */
        if (tab.p[p].inizio >= padre->settori ||
            tab.p[p].settori > padre->settori - tab.p[p].inizio) {
            klog(LOG_WARN, "BLK: partizione %u di %s: comincia a %u e dura %u, "
                 "ma %s dice di avere %u settori - ignorata",
                 tab.p[p].numero, nome_padre, (uint32_t)tab.p[p].inizio,
                 (uint32_t)tab.p[p].settori, nome_padre,
                 (uint32_t)padre->settori);
            continue;
        }

        b = nuovo();
        if (b == NULL) break;

        /* "usb0" + 'p' + numero: la stessa forma di hd0p1, che chi usa EX-OS
         * ha gia' negli occhi da `disk` e da `fdisk`. */
        nome_componi(b->nome, nome_padre, -1, 'p', tab.p[p].numero);
        b->usato        = 1;
        b->tipo         = BLK_TIPO_PART;
        b->disco        = 0;
        b->padre        = (uint16_t)i;
        b->guasto       = 0;
        b->sola_lettura = padre->sola_lettura;
        b->primo        = tab.p[p].inizio;
        b->settori      = tab.p[p].settori;
        n++;
    }

    /* ! ZERO PARTIZIONI DA UNA TABELLA CHE NE AVEVA E' UN'ALTRA COSA da zero
     * partizioni perche' non c'e' nessuna tabella, e chi legge il registro
     * deve poterle distinguere: la prima vuol dire che qualcosa non torna, la
     * seconda e' il caso normale di una chiavetta. */
    if (n == 0 && tab.n > 0)
        klog(LOG_WARN, "BLK: %s ha una tabella con %d voci e nessuna e' "
             "utilizzabile: o la tabella non e' una tabella, o la capacita' "
             "e' sbagliata", nome_padre, tab.n);

    klog(LOG_INFO, "BLK: %s riletto, %d partizioni", nome_padre, n);
    mbr_libera(&tab);
    return n;
}

void blk_ritira(int i)
{
    int k;

    if (i < 0 || i >= g_n || !g_dev[i]->usato) return;

    /* ! PRIMA LE SUE PARTIZIONI, e con la stessa regola del disco: quella
     * montata resta li' guasta, le altre spariscono. Lasciarle vive vorrebbe
     * dire finestre che descrivono un disco che non c'e' piu', e la prima
     * lettura andrebbe a cercare un servente morto. */
    for (k = 0; k < g_n; k++) {
        if (!g_dev[k]->usato) continue;
        if (g_dev[k]->tipo != BLK_TIPO_PART) continue;
        if (g_dev[k]->padre != (uint16_t)i) continue;

        if (g_dev[k]->in_uso) {
            g_dev[k]->guasto = 1;
            klog(LOG_ERROR, "BLK: '%s' e' sparito mentre era montato: smontalo",
                 g_dev[k]->nome);
        } else {
            g_dev[k]->usato = 0;
        }
    }

    if (g_dev[i]->in_uso) {
        /* Lo slot NON si libera: vedi il commento accanto a `guasto` in
         * blk.h. Chi lo teneva montato continua a vederlo, e ogni accesso
         * rende errore finche' non smonta. */
        g_dev[i]->guasto = 1;
        klog(LOG_ERROR, "BLK: '%s' e' sparito mentre era montato: smontalo",
             g_dev[i]->nome);
        return;
    }

    if (g_dev[i]->tipo == BLK_TIPO_RING3) cache_svuota(R3_CHIAVE(i));
    klog(LOG_INFO, "BLK: '%s' ritirato", g_dev[i]->nome);
    g_dev[i]->usato = 0;
    g_dev[i]->guasto = 0;
}

int blk_write(int i, uint64_t lba, uint32_t n, const void *buf)
{
    const BlkDev *b = blk_get(i);
    uint64_t      abs;
    uint32_t      k;

    if (traduci(i, lba, n, &abs) != 0) return -1;

    if (b->sola_lettura) {
        klog(LOG_ERROR, "BLK: %s e' in sola lettura", b->nome);
        return -1;
    }

    if (b->tipo == BLK_TIPO_FLOPPY) {
        const uint8_t *p = (const uint8_t *)buf;
        for (k = 0; k < n; k++) {
            if (fat12_dev_write((uint32_t)(abs + k), p + k * 512) != 0) return -1;
        }
        return 0;
    }

    if (b->tipo == BLK_TIPO_RING3) return r3_scrivi(i, abs, n, (const uint8_t *)buf);

    if (b->tipo == BLK_TIPO_RAM) {
        copia((uint8_t *)DA_FISICO(g_dev[i]->ram_base + (uint32_t)abs * 512u), (const uint8_t *)buf,
              n * 512u);
        return 0;
    }

    if (b->tipo == BLK_TIPO_PART && b->padre != BLK_PADRE_ATA)
        return r3_scrivi((int)b->padre, abs, n, (const uint8_t *)buf);

    /* ! UNDER THE DISK LOCK FROM THE COMMAND TO THE CACHE (0.264): a reader
     * between the two would put the old sectors back in the cache. A failed
     * write drops what the cache and the window hold of those sectors: the
     * disk may have taken part of it, and no copy is known to be right. */
    disco_prendi(b->disco);
    avanti_scarta(b->disco, abs, n);
    if (disco_scrivi(b->disco, abs, n, buf) != 0) {
        if (g_cache)
            for (k = 0; k < n; k++) {
                VoceCache *v = cache_trova(b->disco, abs + k);
                if (v != NULL) cache_stacca((int)(v - g_cache));
            }
        pc_scarta(b->disco, abs, n);
        ata_lascia();
        return -1;
    }

    /* Write-through: la copia in cache si aggiorna DOPO che il disco ha
     * accettato. Si aggiorna solo cio' che era gia' in cache — una
     * scrittura di dati non deve sfrattare i metadati per far posto a se'
     * stessa. */
    /* ! DI QUALUNQUE LUNGHEZZA (0.235): ext2 adesso scrive i blocchi contigui
     * in un comando solo, e un settore gia' in cache dentro una scrittura
     * lunga restava quello di prima. */
    if (g_cache) {
        const uint8_t *p = (const uint8_t *)buf;
        for (k = 0; k < n; k++) {
            VoceCache *v = cache_trova(b->disco, abs + k);
            if (v != NULL) {
                copia(v->dati, p + k * 512u, 512u);
                v->uso = ++g_cache_orologio;
            }
        }
    }
    pc_aggiorna(b->disco, abs, n, (const uint8_t *)buf);
    ata_lascia();
    return 0;
}

int blk_flush(int i)
{
    const BlkDev *b = blk_get(i);

    if (b == NULL || !b->usato) return -1;
    if (b->tipo == BLK_TIPO_FLOPPY) return fat12_sync();
    if (b->tipo == BLK_TIPO_RING3)  return blkr3_flush(i);
    if (b->tipo == BLK_TIPO_RAM)    return 0;   /* la memoria E' il disco */
    if (b->tipo == BLK_TIPO_PART && b->padre != BLK_PADRE_ATA)
        return blkr3_flush((int)b->padre);

    /* Un lettore ottico non ha niente da riversare: non ci si scrive.
     * Mandargli un FLUSH CACHE ATA sarebbe un comando che non conosce. */
    if (b->tipo == BLK_TIPO_CDROM) return 0;

    {
        uint64_t da = tsc_leggi();
        int      r  = ata_flush(b->disco);

        conta_lavoro(da, 0, 2);  /* FLUSH CACHE: sync waited on it (0.365) */

        if (b->disco >= 0 && b->disco < ATA_MAX_DEVICES) {
            BlkConti *c = &g_conti[b->disco];

            c->flush++;
            conta_tempo(&c->ms_flush, &c->max_flush, da);
        }
        return r;
    }
}
