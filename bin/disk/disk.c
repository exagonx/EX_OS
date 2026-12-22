/* =============================================================================
 * bin/disk/disk.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * Mostra i dischi rigidi e le loro partizioni.
 *
 * SOLA LETTURA. Non modifica nulla, e in questa fase e' voluto: prima si
 * dimostra di leggere e criticare correttamente una tabella esistente,
 * poi si acquisisce il diritto di riscriverne una. Un errore in lettura
 * fa vedere numeri sbagliati; lo stesso errore in scrittura rende
 * irraggiungibili i dati di un disco.
 *
 * I dati NON passano dal BIOS: vengono da IDENTIFY DEVICE e READ NATIVE
 * MAX ADDRESS mandati direttamente al disco (kernel/block/ata.c).
 * ============================================================================= */
#include "libc.h"

/* +0.001 a ogni modifica: `disk -version` la stampa. Vedi EX_VERSIONE in libc.h. */
EX_VERSIONE("disk", "0.003");

/* Un settore e' 512 byte: 2048 settori = 1 MB, 2097152 = 1 GB.
 * La divisione si fa sui settori e non sui byte perche' i byte di un
 * disco da 64 GB non entrano in 32 bit. */
#define SETT_PER_MB     2048u

static const char *nome_tipo(unsigned int t)
{
    switch (t) {
        case 0x01: return "FAT12";
        case 0x04: return "FAT16 <32M";
        case 0x05: return "estesa CHS";
        case 0x06: return "FAT16";
        case 0x07: return "NTFS/exFAT";
        case 0x0B: return "FAT32 CHS";
        case 0x0C: return "FAT32 LBA";
        case 0x0E: return "FAT16 LBA";
        case 0x0F: return "estesa LBA";
        case 0x82: return "swap Linux";
        case 0x83: return "Linux";
        case 0x85: return "estesa Linux";
        case 0xDA: return "altro";
        case 0xEE: return "GPT protett.";
        case 0xEF: return "EFI (FAT)";
        default:   return "sconosciuto";
    }
}

/* Somma i due mezzi di un valore a 64 bit e lo esprime in MB.
 * Il calcolo resta a 32 bit: settori/2048 di un disco da 2 TB sono
 * 1048576 MB, che ci stanno; farlo in byte no. */
static unsigned int in_mb(unsigned int lo, unsigned int hi)
{
    /* hi conta blocchi da 2^32 settori = 2^32/2048 MB = 2097152 MB ognuno.
     * Oltre i 2 TB il valore satura, e per un disco di quell'epoca non e'
     * un caso da gestire diversamente. */
    return (lo / SETT_PER_MB) + (hi * 2097152u);
}

static const char *nome_fs(unsigned int t)
{
    switch (t) {
        case 2:   return "ext2";
        case 3:   return "ext3";
        case 4:   return "ext4";
        case 9:   return "ISO 9660";
        case 12:  return "FAT12";
        case 16:  return "FAT16";
        case 32:  return "FAT32";
        case 255: return "illeggib.";
        default:  return "-";
    }
}

static void stampa_problemi(unsigned int pb)
{
    pb &= ~(unsigned int)PT_PROB_GPT;       /* a GPT is no fault */
    if (pb == 0) {
        printf("  Anomalie      : nessuna\n");
        return;
    }

    printf("  Anomalie      :\n");
    if (pb & PT_PROB_FIRMA)
        printf("    - firma 0x55AA assente: il settore 0 NON e' un MBR\n");
    if (pb & PT_PROB_GPT_COPIA)
        printf("    - la tabella GPT principale e' rovinata: vale la copia in fondo\n");
    if (pb & PT_PROB_GPT_ROTTA)
        printf("    - rovinate la tabella GPT e la sua copia: nessuna partizione letta\n");
    if (pb & PT_PROB_OLTRE_FINE)
        printf("    - una partizione finisce OLTRE l'ultimo settore del disco\n");
    if (pb & PT_PROB_SOVRAPP)
        printf("    - due partizioni SI SOVRAPPONGONO: scrivere in una corrompe l'altra\n");
    if (pb & PT_PROB_CATENA)
        printf("    - catena delle partizioni logiche rotta o CIRCOLARE\n");
    if (pb & PT_PROB_BOOTFLAG)
        printf("    - flag di avvio diverso da 0x00/0x80: tabella danneggiata\n");
    if (pb & PT_PROB_VUOTA)
        printf("    - voce con tipo valido ma dimensione zero\n");
    if (pb & PT_PROB_TROPPE_EXT)
        printf("    - piu' di una partizione estesa fra le primarie (fuori specifica)\n");
    if (pb & PT_PROB_TRONCATA)
        printf("    - piu' partizioni di quante ne possa mostrare\n");
    if (pb & PT_PROB_SETTORE0)
        printf("    - una partizione comincia dall'LBA 0: contiene l'MBR stesso,\n"
               "      e il primo filesystem che ci scrive cancella la tabella\n");
}

/* `idx` e' lo SLOT ATA (0-3) ed e' anche il numero di un DISCO: il livello
 * a blocchi chiama hd2 il disco nello slot 2. I lettori no — sono
 * numerati a parte (cd0, cd1) nell'ordine in cui compaiono — e chiamare
 * "hd2" un CD manderebbe a cercare un disco rigido che non esiste, con un
 * nome che per giunta non si puo' montare. */
static void mostra(unsigned int idx, unsigned int n_cd, const DiskInfo *d)
{
    unsigned int i;

    printf("\n");
    if (d->tipo == 2) printf("cd%u  (slot ATA %u)", n_cd, idx);
    else              printf("hd%u", idx);
    printf("  canale %s, %s\n",
           d->canale ? "secondario" : "primario",
           d->unita  ? "slave" : "master");

    if (d->tipo == 2) {
        printf("  Lettore ottico ATAPI (CD/DVD)\n");
        if (d->modello[0]) printf("  Modello       : %s\n", d->modello);
        if (d->firmware[0]) printf("  Firmware      : %s\n", d->firmware);
        /* La capacita' NON si stampa qui, e non e' una dimenticanza: un
         * lettore non ne ha una: ce l'ha il disco che c'e' dentro adesso.
         * La si vede nella riga di cd0 fra i dispositivi a blocchi, dopo
         * che qualcuno ha sondato il supporto (per esempio montandolo). */
        printf("  Si monta come dispositivo a blocchi 'cd%u' (ISO 9660,\n", n_cd);
        printf("  sola lettura): mount cd%u /cdrom\n", n_cd);
        return;
    }
    if (d->tipo != 1) {
        printf("  Dispositivo non riconosciuto.\n");
        return;
    }

    printf("  Modello       : %s\n", d->modello);
    printf("  Seriale       : %s\n", d->seriale);
    printf("  Firmware      : %s\n", d->firmware);
    printf("  Indirizzamento: %s%s\n",
           d->lba48 ? "LBA48" : "LBA28",
           d->hpa   ? ", supporta HPA" : "");
    printf("  Capacita'     : %u settori (%u MB)\n",
           d->settori_lo, in_mb(d->settori_lo, d->settori_hi));

    /* IL PUNTO CHIAVE della richiesta: se il disco e' limitato, dirlo
     * chiaramente e quantificare lo spazio nascosto. */
    if (d->clippato) {
        unsigned int nasc = in_mb(d->nativi_lo, d->nativi_hi)
                          - in_mb(d->settori_lo, d->settori_hi);
        printf("  Di fabbrica   : %u settori (%u MB)\n",
               d->nativi_lo, in_mb(d->nativi_lo, d->nativi_hi));
        printf("  >>> SPAZIO NASCOSTO: %u MB non accessibili <<<\n", nasc);
        printf("      Causa tipica: Host Protected Area attiva, oppure un\n");
        printf("      jumper di limitazione sul disco (i modelli dell'epoca\n");
        printf("      ne avevano uno per farsi accettare dai BIOS con la\n");
        printf("      barriera dei 32 GB). Rimuoverlo e' una modifica\n");
        printf("      PERSISTENTE al disco e non viene fatta in automatico.\n");
    } else if (d->nativi_lo != 0 || d->nativi_hi != 0) {
        printf("  Di fabbrica   : coincide, nessuno spazio nascosto\n");
    }

    switch (d->schema) {
        case PT_SCHEMA_MBR: printf("  Schema        : MBR\n");            break;
        case PT_SCHEMA_GPT: printf("  Schema        : GPT\n"); break;
        default:            printf("  Schema        : nessuno riconosciuto\n"); break;
    }

    stampa_problemi(d->problemi);

    if (d->n_part == 0) {
        printf("  Nessuna partizione.\n");
        return;
    }

    printf("\n");
    printf("  %-4s%-14s%-4s%11s%9s  %-10s%-12s\n",
           "n.", d->schema == PT_SCHEMA_GPT ? "tipo" : "tipo MBR", "avv", "inizio", "MB", "filesys.", "etichetta");
    printf("  --------------------------------------------------------------------\n");

    for (i = 0; i < d->n_part; i++) {
        const PartInfo *p = &d->part[i];

        printf("  %-2u%s%-14s%-4s%11u%9u  %-10s%-12s\n",
               p->numero, p->logica ? "L " : "  ",
               nome_tipo(p->tipo),
               (p->attiva == 0x80) ? "si" : "",
               p->inizio_lo,
               in_mb(p->settori_lo, p->settori_hi),
               nome_fs(p->fs_tipo),
               p->fs_etichetta);

        /* Il dettaglio si stampa solo dove c'e' davvero un filesystem:
         * su un contenitore esteso o su una partizione non formattata
         * sarebbero zeri senza significato. */
        if (p->fs_tipo == 12 || p->fs_tipo == 16 || p->fs_tipo == 32) {
            printf("        %u cluster da %u settori%s\n",
                   p->fs_n_cluster, p->fs_sett_per_clu,
                   p->fs_incoerente ? "  << CAMPI INCOERENTI col tipo dedotto >>" : "");
        } else if (p->fs_tipo >= 2 && p->fs_tipo <= 4) {
            /* Su ext2 il conto e' di BLOCCHI, non di cluster: sono la
             * stessa idea con un altro nome, ma stampare "cluster" su un
             * ext2 farebbe cercare all'utente un campo che li' non esiste. */
            printf("        %u blocchi da %u settori%s\n",
                   p->fs_n_cluster, p->fs_sett_per_clu,
                   p->fs_incoerente ? "  << dimensione di blocco non gestita >>" : "");
        }
    }
    if (d->schema == PT_SCHEMA_GPT) {
        printf("  Il dispositivo a blocchi si chiama hd<disco>p<numero>.\n");
        return;
    }
    printf("  'L' = partizione logica. Il numero e' quello di fdisk: 1-4 sono\n");
    printf("  gli SLOT delle primarie, le logiche partono da 5. Il dispositivo\n");
    printf("  a blocchi si chiama hd<disco>p<numero>.\n");
    printf("  Il filesystem e' dedotto dal NUMERO DI CLUSTER (regola FAT), non\n");
    printf("  dal byte di tipo MBR, che e' solo un suggerimento e puo' mentire.\n");
}

/* =============================================================================
 * disk -stat: the counters of /proc/disco
 *
 * ! OCCUPATO IS THE COMMAND TIME OVER THE ELAPSED TIME: it can pass 100 when
 * more than one thing waits, and it is the number that says whether the disk
 * is the bottleneck. With SECONDI each line is the difference from the last.
 * ============================================================================= */
#define CONTI_N   15u           /* the numbers of a line of /proc/disco */
#define DISCHI_N  8u

typedef struct {
    char               nome[8];
    unsigned long long v[CONTI_N];
} Conti;

static unsigned int conti_leggi(Conti *c, unsigned int max)
{
    static char  buf[2048];
    int          fd = open("/proc/disco", O_RDONLY), n;
    char        *p = buf;
    unsigned int k = 0, i;

    if (fd < 0) return 0;
    n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = '\0';
    while (*p && k < max) {
        for (i = 0; *p && *p != ' ' && i + 1 < sizeof(c[k].nome); i++) c[k].nome[i] = *p++;
        c[k].nome[i] = '\0';
        for (i = 0; i < CONTI_N; i++) {
            c[k].v[i] = 0;
            while (*p == ' ') p++;
            while (*p >= '0' && *p <= '9') c[k].v[i] = c[k].v[i] * 10 + (unsigned)(*p++ - '0');
        }
        while (*p && *p != '\n') p++;
        if (*p) p++;
        k++;
    }
    return k;
}

static void conti_stampa(const Conti *c, const Conti *prima, unsigned int ms)
{
    unsigned long long d[CONTI_N];
    unsigned long long occ;
    unsigned int       i;

    for (i = 0; i < CONTI_N; i++) d[i] = c->v[i] - (prima ? prima->v[i] : 0);
    occ = d[2] + d[6] + d[9];
    printf("%s  letture %llu (%llu KB, %llu ms, max %llu)  scritture %llu (%llu KB, "
           "%llu ms, max %llu)\n",
           c->nome, d[0], d[1] / 2, d[2], c->v[3], d[4], d[5] / 2, d[6], c->v[7]);
    printf("     flush %llu (%llu ms, max %llu)  da memoria %llu KB  attesa %llu ms, "
           "max %llu", d[8], d[9], c->v[10], (d[11] + d[12]) / 2, d[13], c->v[14]);
    if (ms) printf("  occupato %u%%", (unsigned int)occ / (ms / 100u ? ms / 100u : 1u));
    printf("\n");
}

static int stat_dischi(unsigned int secondi)
{
    static Conti a[DISCHI_N], b[DISCHI_N];
    unsigned int n = conti_leggi(a, DISCHI_N), i, k;

    if (n == 0) { printf("disk: nessun contatore in /proc/disco\n"); return 1; }
    if (secondi == 0) {
        for (i = 0; i < n; i++) conti_stampa(&a[i], NULL, 0);
        printf("(i massimi sono dall'avvio; tempi in ms)\n");
        return 0;
    }
    for (;;) {
        sleep(secondi);
        k = conti_leggi(b, DISCHI_N);
        for (i = 0; i < k && i < n; i++) conti_stampa(&b[i], &a[i], secondi * 1000u);
        printf("\n");
        memcpy(a, b, sizeof(a));
    }
}

int main(int argc, char **argv)
{
    DiskInfo     d;
    unsigned int i;
    unsigned int n_cd = 0;
    int          trovati = 0;

    if (argc > 1 && strcmp(argv[1], "-stat") == 0)
        return stat_dischi(argc > 2 ? (unsigned int)atoi(argv[2]) : 0);
    if (argc > 1) {
        printf("uso: disk                 i dischi e le partizioni\n"
               "     disk -stat           cosa ha fatto ogni disco dall'avvio\n"
               "     disk -stat SECONDI   lo stesso, ogni SECONDI, per differenza\n");
        return 1;
    }

    for (i = 0; i < 4; i++) {
        if (diskinfo(i, &d) < 0) {
            printf("disk: lettura dello slot %u fallita\n", i);
            printf("disk: se l'errore e' -22, DiskInfo non coincide fra kernel\n");
            printf("      e libc: ricompilare tutto.\n");
            return 1;
        }
        if (!d.presente) continue;

        /* I lettori si contano a parte, nello stesso ordine in cui li
         * numera il livello a blocchi: primo canale prima, master prima
         * dello slave. */
        if (d.tipo != 2) trovati++;
        mostra(i, n_cd, &d);
        if (d.tipo == 2) n_cd++;
    }

    /* --- Dispositivi a blocchi ---------------------------------------
     * E' la vista che conta per montare: nomi stabili e, soprattutto, la
     * FINESTRA di ciascuno. Un filesystem montato su una partizione non
     * puo' uscire da quei due numeri, e vederli scritti serve proprio a
     * poterlo verificare. */
    {
        BlkInfo      b[8];
        unsigned int start = 0;
        int          n, k;

        printf("\n");
        printf("Dispositivi a blocchi\n");
        printf("  %-8s%-12s%12s%12s%10s\n",
               "nome", "tipo", "primo LBA", "settori", "MB");
        printf("  ----------------------------------------------------------\n");

        for (;;) {
            n = blkinfo(b, 8, start);
            if (n <= 0) break;

            for (k = 0; k < n; k++) {
                const char *t = (b[k].tipo == 1) ? "floppy"
                              : (b[k].tipo == 2) ? "disco"
                              : (b[k].tipo == 3) ? "partizione"
                              : (b[k].tipo == 4) ? "CD/DVD"
                              : (b[k].tipo == 5) ? "da driver"
                              : (b[k].tipo == 6) ? "in RAM" : "?";
                /* «guasto» batte «sola lettura»: e' l'unica delle due che
                 * chiede di fare qualcosa subito. */
                printf("  %-8s%-12s%12u%12u%10u%s\n",
                       b[k].nome, t, b[k].primo_lo, b[k].settori_lo,
                       in_mb(b[k].settori_lo, b[k].settori_hi),
                       b[k].guasto ? "  (GUASTO: smontalo)"
                                   : b[k].sola_lettura ? "  (sola lettura)" : "");
            }
            start += (unsigned int)n;
            if (n < 8) break;
        }
        printf("  Un cd0 con zero settori non e' un lettore rotto: e' un lettore\n");
        printf("  che nessuno ha ancora sondato, o con il vassoio vuoto. La sua\n");
        printf("  lunghezza appartiene al disco inserito, non al dispositivo.\n");
        printf("  Ogni accesso e' relativo al dispositivo e viene RIFIUTATO se\n");
        printf("  esce dalla sua finestra: e' cio' che impedisce a un filesystem\n");
        printf("  di toccare un'altra partizione o la tabella delle partizioni.\n");
    }

    if (trovati == 0) {
        printf("\ndisk: nessun disco rigido rilevato sui canali IDE.\n");
        printf("Il sistema si e' avviato da floppy: e' normale se non ci sono\n");
        printf("dischi collegati.\n");
    }

    printf("\n");
    printf("Sola lettura: questo programma non modifica nulla.\n");
    printf("I dati vengono dal disco (IDENTIFY DEVICE), non dal BIOS.\n");
    printf("\n");
    return 0;
}
