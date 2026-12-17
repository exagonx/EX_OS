/* =============================================================================
 * drivers/ramdisk/ramdisk.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * UN DISCO DI MEMORIA, SERVITO DA RING 3 — la prova che la cucitura regge
 *
 *     /dev/ramdisk.drv &          offre ram0 da 1 MB e resta li' a servirlo
 *     /dev/ramdisk.drv 4096 &     4 MB
 *     /dev/ramdisk.drv -v &       dice ogni richiesta che serve
 *
 * ! PERCHE' ESISTE, VISTO CHE UN DISCO IN RAM NON SERVE A NESSUNO
 *
 * Serve a provare blk_offri/blk_attendi/blk_risposta — la strada che permette
 * a un dispositivo a blocchi di essere servito da un processo invece che dal
 * kernel (il progetto sta in kernel/include/blkr3.h). Quella strada nasce per
 * le chiavette USB, ma un driver USB e' tre cose insieme: un controller, una
 * classe e questa cucitura. Provarle tutte e tre in una volta vuol dire, al
 * primo guasto, non sapere quale delle tre.
 *
 * Qui non c'e' nessun hardware: se `mkfs ram0`, `mount` e `cp` funzionano su
 * questo, la cucitura e' a posto e tutto il resto e' driver. E' la stessa
 * ragione per cui esiste vgaprova.drv.
 *
 * ! ED E' UTILE ANCHE DOPO. Un disco in RAM e' un posto scrivibile su una
 * macchina avviata da CD, dove la radice e' di sola lettura: `mkfs ram0`,
 * `mount ram0 /tmp`, e i file temporanei hanno dove stare fino allo
 * spegnimento.
 *
 * -----------------------------------------------------------------------------
 * ! IL GIRO E' TUTTO QUI, e vale identico per una chiavetta vera
 *
 *     blk_offri()      «esisto, mi chiamo ram0, sono grande cosi'»
 *     blk_attendi()    dorme finche' qualcuno non legge o scrive
 *     blk_risposta()   «fatto», e il kernel sveglia chi aspettava
 *
 * Il driver USB fara' le stesse tre chiamate: al posto della memcpy ci sara'
 * un comando SCSI dentro un trasferimento bulk.
 * ============================================================================= */

#include "libc.h"

/* +0.001 a ogni modifica: `ramdisk.drv -version` la stampa. Vedi
 * EX_VERSIONE in libc.h. */
EX_VERSIONE("ramdisk.drv", "0.004");

#define KB_PRED       1024          /* 1 MB: ci sta una FAT16 con dentro qualcosa */
/* (0.003) no ceiling: the size is the machine's RAM, and the mmap says no
 * when there is not enough (the 16 MB of before made a /tmp useless) */
#define SETTORE       512

/* Il buffer di una richiesta. ! NON PUO' ESSERE PIU' PICCOLO di
 * BLKR3_SETTORI_RICHIESTA settori: il kernel spezza le richieste piu' lunghe
 * di cosi', ma non quelle, e blk_attendi() risponderebbe -EINVAL su ogni
 * scrittura — cioe' un disco che si monta e non si scrive. */
static unsigned char g_buf[BLKR3_SETTORI_RICHIESTA * SETTORE];

/* (0.004, kernel 0.393) the kernel's area for each request instead of g_buf:
 * requests of up to AREA_BYTE, one copy (BLKR3_AREA in libc.h); -vecchio
 * keeps g_buf, the way of every driver before - and of an older kernel */
#define AREA_BYTE     (256u * 1024u)
static int            g_vecchio = 0;

static unsigned char *g_disco = 0;
static unsigned int   g_settori = 0;
static int            g_verboso = 0;

/* -vita <s>: dopo tanti secondi il driver esce. ! NON E' UNA STRAVAGANZA, e'
 * l'unico modo di provare A COMANDO il caso che conta davvero — il servente
 * che sparisce mentre qualcuno lo tiene montato, cioe' la chiavetta sfilata
 * senza smontarla. Senza, quel pezzo di kernel (blk_ritira e il risveglio con
 * -EIO in blkr3.c) resterebbe codice mai eseguito. */
static unsigned int   g_vita = 0;

/* -tabella: all'accensione il disco nasce con una tabella delle partizioni e
 * due voci. ! SERVE A PROVARE LA STRADA DELLE PARTIZIONI SU UN DISPOSITIVO
 * SERVITO DA UN PROCESSO, che e' quella che un disco USB percorrera'. Scrivere
 * una tabella da dentro EX-OS oggi si puo' solo su un disco ATA (mbr_scrivi
 * vuole un indice ATA), quindi senza questa opzione quel pezzo di kernel non
 * si potrebbe eseguire affatto. */
static int            g_tabella = 0;

/* =============================================================================
 * -tmp: /tmp IN RAM ON THE LIVE CD (0.003, voce 43; the user: "una seconda
 * directory tmp per i file che non devono mai essere conservati e la scrittura
 * sul disco ne farebbe rimanere traccia"; choice of 3/12/2026: on the live CD,
 * the size in kernel.cfg)
 *
 *     [boot]
 *     tmp = 64          megabytes of RAM for /tmp; 0 or missing = no /tmp
 *
 * The CD's /boot/avvio.sh runs `ramdisk.drv -tmp &`: the disk is offered as
 * tmp0, a child formats it ext2 and mounts it on /tmp with 1777 (everyone
 * writes, each one deletes only his own), and this process stays to serve it.
 * Everything is gone at power off, which is the point. The pages are taken
 * by the kernel as they are written (anonymous mmap, no memset): 64 MB asked
 * is not 64 MB used.
 * ============================================================================= */
static unsigned int tmp_dal_cfg(void)
{
    FILE *f = fopen("/boot/kernel.cfg", "r");
    char  riga[256];
    int   in_boot = 0;
    unsigned int mb = 0;

    if (!f) return 0;
    while (fgets(riga, sizeof(riga), f)) {
        char *t = riga;

        while (*t == ' ' || *t == '\t') t++;
        if (*t == '[') { in_boot = strncmp(t, "[boot]", 6) == 0; continue; }
        if (!in_boot || strncmp(t, "tmp", 3) != 0) continue;
        t += 3;
        while (*t == ' ' || *t == '\t') t++;
        if (*t != '=') continue;
        t++;
        while (*t == ' ' || *t == '\t') t++;
        mb = (unsigned int)atoi(t);
    }
    fclose(f);
    return mb;
}

/* the child that formats and mounts, while the parent serves */
static void tmp_monta(void)
{
    static char *const arg[] = {
        "sh", "-c",
        "mkfs -t ext2 -L tmp -f tmp0 > /dev/null && mount tmp0 /tmp && chmod 1777 /tmp"
        " && echo /tmp in RAM pronta",
        NULL
    };
    /* ! spawn, NOT posix_spawn: that one forks, and a driver serving a
     * block device does not fork (seen on the CD 3/12/2026: "non riesco a
     * lanciare", tmp0 left without a filesystem). fetta and dpms do the same. */
    if (spawn("/bin/sh", (char **)arg) < 0)
        printf("ramdisk: non riesco a lanciare mkfs e mount per /tmp\n");
}

/* Una voce della tabella, nei suoi sedici byte.
 *
 * ! LA CHS NON SI CALCOLA E NON SERVE. Da vent'anni si avvia in LBA, e la
 * convenzione per dire «guarda i campi LBA, non questi» e' proprio 0xFE 0xFF
 * 0xFF. Metterci un valore inventato ma plausibile sarebbe peggio: qualcuno
 * potrebbe fidarsene. */
static void voce(unsigned char *v, unsigned char tipo,
                 unsigned int inizio, unsigned int settori)
{
    v[0] = 0x00;                      /* non avviabile */
    v[1] = 0xFE; v[2] = 0xFF; v[3] = 0xFF;
    v[4] = tipo;
    v[5] = 0xFE; v[6] = 0xFF; v[7] = 0xFF;

    v[8]  = (unsigned char)(inizio      );
    v[9]  = (unsigned char)(inizio >>  8);
    v[10] = (unsigned char)(inizio >> 16);
    v[11] = (unsigned char)(inizio >> 24);

    v[12] = (unsigned char)(settori      );
    v[13] = (unsigned char)(settori >>  8);
    v[14] = (unsigned char)(settori >> 16);
    v[15] = (unsigned char)(settori >> 24);
}

/* Due partizioni Linux, con un buco davanti alla prima come fa qualunque
 * partizionatore: il settore 0 e' la tabella, e una partizione che
 * cominciasse da li' conterrebbe se stessa. */
static void scrivi_tabella(void)
{
    unsigned int meta = (g_settori - 64) / 2;

    if (g_settori < 256) {
        printf("ramdisk: troppo piccolo per partizionarlo, lascio perdere\n");
        return;
    }

    voce(g_disco + 0x1BE, 0x83, 64,          meta);
    voce(g_disco + 0x1CE, 0x83, 64 + meta,   meta);

    g_disco[510] = 0x55;
    g_disco[511] = 0xAA;

    printf("ramdisk: nato partizionato - due voci da %u settori.\n", meta);
    printf("         Adesso:  blkscan ram0   e compaiono ram0p1 e ram0p2\n");
}

static void aiuto(void)
{
    printf("ramdisk.drv - un disco a blocchi tenuto in memoria, servito da\n");
    printf("              questo processo. Provalo cosi':\n\n");
    printf("  /dev/ramdisk.drv &      offre ram0 da %d KB\n", KB_PRED);
    printf("  mkfs -t fat16 ram0\n");
    printf("  mount ram0 /mnt\n");
    printf("  ...\n");
    printf("  umount /mnt\n\n");
    printf("  ramdisk.drv [KB] [-v]   KB quanti ne vuoi, -v dice ogni richiesta\n");
    printf("  ramdisk.drv -tmp        /tmp in RAM: tmp = MB in [boot] di kernel.cfg\n");
    printf("  ramdisk.drv -vita <s>   esce dopo <s> secondi: serve a provare\n");
    printf("                          cosa succede a chi lo teneva montato\n");
    printf("  ramdisk.drv -vecchio    un buffer suo da 4 KB invece dell'area del\n");
    printf("                          kernel (la strada di prima, per provarla)\n");
    printf("  ramdisk.drv -tabella    nasce partizionato in due: poi\n");
    printf("                          `blkscan ram0` e ci sono ram0p1 e ram0p2\n");
    printf("\n! SI LANCIA IN SECONDO PIANO con '&': finche' gira, il disco\n");
    printf("  esiste; quando muore, sparisce - e chi lo teneva montato se lo\n");
    printf("  ritrova guasto, che e' il caso che questa prova deve mostrare.\n");
    printf("  -install    dice chi lo accende all'avvio\n");
}

int main(int argc, char **argv)
{
    BlkOfferta   o;
    BlkRichiesta r;
    unsigned int kb = KB_PRED;
    int          i, rc, tmp = 0;
    const char  *nome = "ram0";

    /* voce 24: nothing to install, says who starts it */
    if (argc == 2 && (strcmp(argv[1], "-install") == 0 || strcmp(argv[1], "-remove") == 0))
        return driver_chi_accende("ramdisk.drv", "e' un attrezzo di prova, si lancia a mano quando serve");

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-i") == 0) {
            /* ! `hwconfig -d` sonda ogni *.drv con -i, e chi risponde 0 si
             * ritrova installato ovunque. Questo non guida nessuna periferica:
             * e' una prova, e su un sistema installato non ci deve stare.
             * Stessa risposta di vgaprova.drv, per la stessa ragione. */
            printf("ramdisk: non guido nessuna periferica, sono una prova:\n");
            printf("         non installarmi.\n");
            return 1;
        }
        if (strcmp(argv[i], "-h") == 0) { aiuto(); return 0; }
        if (strcmp(argv[i], "-v") == 0) { g_verboso = 1; continue; }
        if (strcmp(argv[i], "-tabella") == 0) { g_tabella = 1; continue; }
        if (strcmp(argv[i], "-vecchio") == 0) { g_vecchio = 1; continue; }
        if (strcmp(argv[i], "-tmp") == 0) { tmp = 1; continue; }
        if (strcmp(argv[i], "-vita") == 0 && i + 1 < argc) {
            g_vita = (unsigned int)atoi(argv[++i]);
            continue;
        }
        kb = (unsigned int)atoi(argv[i]);
    }

    if (tmp) {
        struct stat st;
        unsigned int mb = tmp_dal_cfg();

        /* silent when not asked, or when there is a /tmp already (a disk) */
        if (mb == 0 || stat("/tmp", &st) == 0) return 0;
        kb   = mb * 1024u;
        nome = "tmp0";
    }
    if (kb == 0 || kb > 0x7FFFFFFFu / 2u) {
        printf("ramdisk: %u KB non vanno bene\n", kb);
        return 1;
    }

    g_settori = kb * 2;                 /* 1 KB = due settori da 512 */
    /* (0.003) anonymous pages, zero, taken when written: no memset over the
     * whole disk, and a size_t product (kb * 1024 overflowed past 4 GB) */
    g_disco   = (unsigned char *)mmap(NULL, (size_t)kb * 1024u, PROT_READ | PROT_WRITE,
                                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (g_disco == MAP_FAILED || g_disco == NULL) {
        printf("ramdisk: non riesco a prendere %u KB di memoria\n", kb);
        return 1;
    }

    if (g_tabella) scrivi_tabella();

    memset(&o, 0, sizeof(o));
    strcpy(o.nome, nome);
    o.settori_lo   = g_settori;
    o.settori_hi   = 0;
    o.byte_settore = SETTORE;
    o.sola_lettura = 0;

    rc = blk_offri(&o);
    if (rc < 0) {
        printf("ramdisk: blk_offri ha risposto %d\n", rc);
        printf("         mi chiamo *.drv e giro da root? il varco e' quello.\n");
        return 1;
    }

    if (tmp) {
        tmp_monta();
    } else {
        printf("ramdisk: ram0 offerto, %u KB (%u settori). Adesso:\n", kb, g_settori);
        printf("         mkfs -t fat16 ram0   e poi   mount ram0 /mnt\n");
    }

    r.dati     = g_vecchio ? (void *)g_buf : NULL;
    r.dati_max = g_vecchio ? sizeof(g_buf) : (BLKR3_AREA | AREA_BYTE);

    if (g_vita > 0)
        printf("ramdisk: fra %u secondi me ne vado, montato o no.\n", g_vita);

    {
        unsigned int fine = (unsigned int)time(NULL) + g_vita;

    for (;;) {
        unsigned int   off, len, max;
        unsigned char *buf;

        /* Senza scadenza si dorme finche' non arriva qualcosa; con -vita si
         * guarda l'orologio ogni mezzo secondo. */
        rc = blk_attendi(&r, g_vita ? 500 : 0);

        if (rc == -ETIMEDOUT) {
            if (g_vita > 0 && (unsigned int)time(NULL) >= fine) {
                printf("ramdisk: tempo scaduto, esco. Chi mi teneva montato\n");
                printf("         adesso trova ram0 guasto: deve smontarlo.\n");
                break;
            }
            continue;
        }
        if (rc == -EINTR) continue;
        if (rc == -EFAULT && !g_vecchio) {
            /* a kernel before 0.393: no area, our own buffer */
            g_vecchio  = 1;
            r.dati     = g_buf;
            r.dati_max = sizeof(g_buf);
            continue;
        }
        if (rc < 0) {
            printf("ramdisk: blk_attendi ha risposto %d, esco\n", rc);
            break;
        }
        buf = (unsigned char *)r.dati;
        max = g_vecchio ? (unsigned int)sizeof(g_buf) : (r.dati_max & ~BLKR3_AREA);

        /* ! IL CONTROLLO SI RIFA' QUI, anche se il kernel l'ha gia' fatto.
         * La finestra di blk.c protegge il DISCO da chi legge; questo
         * protegge la memoria di QUESTO processo da un kernel che un giorno
         * potrebbe chiedere un settore in piu' — e costa due confronti su
         * un'operazione che ne fa migliaia. */
        off = r.lba_lo * SETTORE;
        len = r.settori * SETTORE;

        if (r.op != BLKR3_SVUOTA &&
            (r.lba_hi != 0 || r.lba_lo >= g_settori ||
             r.lba_lo + r.settori > g_settori || len > max)) {
            printf("ramdisk: richiesta fuori dal disco (lba %u, %u settori)\n",
                   r.lba_lo, r.settori);
            blk_risposta(&r, -EIO);
            continue;
        }

        switch (r.op) {
        case BLKR3_LEGGI:
            memcpy(buf, g_disco + off, len);
            if (g_verboso) printf("ramdisk: letti %u settori da %u\n",
                                  r.settori, r.lba_lo);
            blk_risposta(&r, 0);
            break;

        case BLKR3_SCRIVI:
            memcpy(g_disco + off, buf, len);
            if (g_verboso) printf("ramdisk: scritti %u settori da %u\n",
                                  r.settori, r.lba_lo);
            blk_risposta(&r, 0);
            break;

        case BLKR3_SVUOTA:
            /* Non c'e' niente in sospeso: la memoria E' il disco. */
            blk_risposta(&r, 0);
            break;

        default:
            blk_risposta(&r, -EINVAL);
            break;
        }
    }
    }

    free(g_disco);
    return 0;
}
