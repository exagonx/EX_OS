/* =============================================================================
 * kernel/include/cfg.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * ============================================================================= */

#ifndef CFG_H
#define CFG_H

#include "kernel.h"

/* CFG_MAX_MODULES (16) and CFG_MAX_ENV (32) gone in 0.347 (voce 35): the
 * arrays grow like [mount]. */
/* CFG_MAX_MOUNT (5) gone in 0.343: [mount] grows with what it lists (voce 50). */
#define CFG_NAME_LEN     64
#define CFG_PATH_LEN     128

typedef struct {
    char name[CFG_NAME_LEN];
    char path[CFG_PATH_LEN];
} CfgModule;

typedef struct {
    char key[CFG_NAME_LEN];
    char value[CFG_PATH_LEN];
} CfgEnvVar;

/* Una riga della sezione [mount]: `punto = dispositivo`, per esempio
 *     /disk = hd0p1
 * Il punto sta a sinistra perche' e' la chiave: due dispositivi sullo
 * stesso punto sarebbero un conflitto, lo stesso dispositivo su due punti
 * e' solo un errore da rifiutare al montaggio. */
typedef struct {
    char punto[CFG_NAME_LEN];
    char dev[CFG_NAME_LEN];
} CfgMount;

typedef struct {
    /* [kernel] */
    uint32_t    loglevel;
    uint32_t    timer_hz;

    /* verboseboot: 1 = mostra il log di avvio e i banner,
     * 0 = avvio silenzioso, solo l'output dei programmi (DEFAULT dalla
     * 0.142; fino alla 0.141 il default era 1).
     *
     * Il default viene impostato da cfg_load() PRIMA di leggere il file,
     * quindi vale anche se /boot/kernel.cfg manca o è illeggibile.
     *
     * Silenzioso NON vuol dire muto sui problemi: con 0 il livello di log
     * scende a WARN, gli ERROR restano incondizionati e gli avvisi già
     * emessi vengono riproposti dopo la pulizia dello schermo (PASSO 13c
     * di kernel_main.c). Un avvio che nasconde un fallimento sarebbe
     * peggio di uno rumoroso; qui non succede. */
    uint32_t    verbose_boot;

    /* logo (voce 150, kernel 0.378): 1 = the boot logo with its bar and
     * the graphical login after it (DEFAULT, also when the key is not in
     * the file: netupdate writes it into the systems it updates); 0 = the
     * messages and the text login, as before. */
    uint32_t    logo;

    /* acpi (voce 149, kernel 0.381): 1 = /dev/acpi.mod (ACPICA) at boot,
     * power off through _PTS and _S5 (DEFAULT, also when the key is not
     * there); 0 = no module, power off the old way (FADT and the _S5_
     * package found by pattern). */
    uint32_t    acpi;

    /* atadma: 1 = il DMA del disco si usa (predefinito), 0 = si legge e si
     * scrive in PIO.
     *
     * ! ESISTE PER LEGGERE UN DISCO MALANDATO, e non per fare andare le cose
     * piu' piano. Su un supporto che ha dei settori andati il DMA e' la strada
     * fragile: un trasferimento che il disco non porta a termine lascia il bus
     * master ad aspettare byte che non arrivano, e si esce solo a scadenza. Il
     * PIO chiede un settore per volta e l'errore torna SUL SETTORE, che e'
     * esattamente cio' che serve a chi sta recuperando dei dati.
     *
     * ! E NON PUO' AGIRE PRIMA DELL'AVVIO DEL DISCO: questo file lo legge il
     * kernel DAL disco (o dal volume in RAM), quindi l'opzione si applica dopo
     * — le letture dell'avvio restano in DMA. Chi vuole il PIO da subito mette
     * l'opzione sul dischetto di soccorso, che la radice ce l'ha in RAM. */
    uint32_t    ata_dma;

    /* smp: 2 = EVERY processor found (ACPI MADT or MP table) runs
     * processes (default since 0.319, voce 92: the user, 7/11/2026, "the
     * default must be 2"); 1 = the extra ones are woken and parked;
     * 0 = only counted. It is a mode, not a number of processors: 2 is not
     * "the second core", it is all of them. See kernel/include/smp.h.
     *
     * ! ESISTE PER LA SCHEDA CHE NON SI AVVIA: svegliare un processore vuol
     * dire scrivere nell'APIC locale e mandare un INIT, e su una macchina con
     * le tabelle sbagliate e' il punto dove un avvio puo' fermarsi. Con 0 il
     * kernel legge le tabelle e non scrive in nessun registro. */
    uint32_t    smp;

    /* `discoirq` (voce 194): 1 (default) = the disk's interrupt wakes who
     * waits for it, 0 = the registers are looked at, as before. */
    uint32_t    disco_irq;

    /* `timerfine` (voce 179 J): 1 (default) = the waits end to the
     * microsecond with the local APIC's timer, 0 = at the 10 ms tick. */
    uint32_t    timer_fine;

    /* ahci: 1 = i dischi che un controller offre sia dai registri IDE sia
     * dall'AHCI passano all'AHCI dopo l'avvio (vedi ata_passa_ad_ahci in
     * kernel/block/ata.c). 0, il predefinito, li lascia dove sono: e' una
     * scelta di chi ha quella macchina, finche' non e' provata su piu' di una.
     * I controller che si dichiarano AHCI non c'entrano: quelli si usano
     * sempre. 2 = the same with an HBA reset, compared with IDE first: the
     * MCP77 wants it (ata_prova_ahci); ahci -s writes it after ahci -t. */
    uint32_t    ahci;

    /* mount_attesa = seconds (2/12/2026): how long a CD of [mount] may take
     * at boot before it is skipped and the boot goes on (atapi_scadenza).
     * 15 by default, 0 = no limit. A drive that answers is never cut: an
     * empty one says so in a fraction of a second. */
    uint32_t    mount_attesa;

    /* fdmax: how many descriptors a program may have open together - files,
     * sockets, pipes, epoll sets - the hard RLIMIT_NOFILE every process
     * starts with (kernel 0.281). 0, the default, means "from the RAM": one
     * per 2 KB, 1048576 on a 2 GB machine, never fewer than 1024.
     *
     * ! THE USER'S CHOICE (27 October 2026): no ceiling written in the code,
     * only one in a configuration that can be changed. The table grows as
     * the program opens (sched.h, FdTabella), so a high value costs nothing
     * to a program that opens three files; it only says where a runaway
     * program is stopped. setrlimit can lower it for one program and raise
     * it back up to this. */
    uint32_t    fd_max;

    /* memlock = KB: what a program that is neither root nor a driver may keep
     * out of the swap with mlock/mlockall (0.393, voce 181). 0, the default,
     * is Linux's RLIMIT_MEMLOCK: 8 MB. Root and drivers have no limit. */
    uint32_t    mem_blocca_kb;

    /* procmax: how many processes and threads the system holds together
     * (kernel 0.282). 0, the default, means "as many as the hardware
     * allows" (g_proc_max in sched.h); a higher value counts as that. The
     * table grows when programs start, so the number costs nothing until
     * it is used. */
    uint32_t    proc_max;

    /* tcpmax: how many TCP connections ip.drv takes (ip.drv 0.017). The
     * kernel does not use it: it keeps the text for SYS_GETENV, which hands
     * it to ip.drv (cfg_get_option). Empty = ip.drv decides from the RAM. */
    char        tcp_max[16];

    /* ipccoda: how many messages one mailbox may hold before its senders
     * wait in line (kernel 0.356). 0, the default, means 1/1024 of the RAM
     * per mailbox (about 170 on 256 MB). The first 4 are in the process,
     * the rest is allocated only when a sender finds it full. */
    uint32_t    ipc_coda;

    /* netrx / nettx: the receive and send descriptors of every network
     * card's rings (kernel 0.287, voce 41). Text for SYS_GETENV, like
     * tcp_max; empty = each driver decides from the RAM, within what its
     * card allows. */
    char        net_rx[16];

    /* cachedisco = MB: the disk's page cache (blk.c). Empty = RAM / 8,
     * 0 = off. */
    char        cache_disco[16];
    char        net_tx[16];

    /* riservakernel = MB: the part of the 64 MB kernel band programs may
     * never take (pmm.c, FIREFOX001). Empty = 1/8 of the band, 0 = none
     * (programs take it to the last page, as before 0.368). */
    char        riserva_kernel[16];

    /* [boot] */
    /* Disposizione della tastiera: la legge /dev/kbd.drv all'avvio con
     * SYS_GETENV. Sta in [kernel] e non in [env] perche' e' una scelta di
     * sistema, non una variabile che i programmi ereditano. */
    char        keymap[CFG_NAME_LEN];

    /* La lingua del sistema: "it", "en", ... La sceglie l'installatore e la
     * riconsegna `cfg_get_option`, esattamente come `keymap`.
     *
     * ! IL KERNEL NON LA USA PER NIENTE, ed e' voluto. Tradurre e' lavoro dei
     * programmi, e ognuno sa quali messaggi ha; il kernel sa solo DOVE sta
     * scritta la scelta, cosi' che non ce ne siano due. La stessa ragione per
     * cui `keymap` sta qui e l'elenco delle disposizioni sta nel driver. */
    char        lingua[CFG_NAME_LEN];

    /* La risoluzione della console voluta: "testo", "640x480", "800x600",
     * "1024x768". Il kernel NON la usa per impostare niente — non puo': la
     * modalita' grafica si imposta con il BIOS, in modo reale, e quando
     * questo kernel gira quella porta e' chiusa. La imposta Stage 2, che
     * legge un proprio byte interno; questa voce serve a CONFRONTARE quel
     * byte con cio' che l'utente ha dichiarato, e a dirlo se divergono.
     * Vedi /dev/svga.drv, che scrive tutti e due.
     *
     * ! STA IN /dev E NON IN /bin, e vale la pena dirlo qui: non guida nessuna
     * periferica — quel lavoro lo fa Stage 2 una volta sola prima del modo
     * protetto — ma porta l'estensione .drv perche' cosi' entra nel CATALOGO
     * dei driver e `hwconfig -d` lo installa insieme agli altri. Per mesi i
     * commenti di mezzo albero hanno scritto «/bin/svga», che non e' mai
     * esistito: cercarlo li' e non trovarlo porta a concludere che il
     * meccanismo della risoluzione non sia implementato. Lo e'. */
    char        svga[CFG_NAME_LEN];

    /* ! LA PARTIZIONE DI SCAMBIO SI DICHIARA, NON SI CERCA. Un kernel che
     * andasse a caccia di aree di swap da solo prima o poi ne troverebbe una
     * su un disco altrui e ci scriverebbe sopra la memoria di un processo.
     * Qui c'e' il nome del dispositivo a blocchi ("hd0p2") e basta; la firma
     * dentro la partizione decide se sia davvero utilizzabile — vedi swap.h.
     * Vuota = niente memoria virtuale, e il sistema si comporta come prima. */
    char        swap[CFG_NAME_LEN];

    char        shell_path[CFG_PATH_LEN];

    /* Chi viene lanciato su ogni console AL POSTO della shell. Vuoto = si
     * lancia la shell, come si e' sempre fatto: un sistema gia' installato
     * si avvia identico finche' non si aggiunge la voce.
     *
     * Con /bin/login si passa dall'autenticazione, e in piu' si ottiene che
     * `exit` torni al prompt di accesso invece di lasciare la console morta
     * — login e' un ciclo che rilancia la shell ogni volta che finisce. */
    char        login_path[CFG_PATH_LEN];
    char        modules_list[CFG_PATH_LEN];

    /* [modules] */
    CfgModule  *modules;            /* [module_count], kmalloc, grows (0.347) */
    uint32_t    module_count;
    uint32_t    module_posti;

    /* [env] */
    CfgEnvVar  *env;                /* [env_count], kmalloc, grows (0.347) */
    uint32_t    env_count;
    uint32_t    env_posti;

    /* [mount] */
    CfgMount   *mounts;             /* [mount_count], kmalloc, grows (0.343) */
    uint32_t    mount_count;
    uint32_t    mount_posti;
} KernelConfig;

KernelConfig *cfg_load(void);
void          cfg_fuso_carica(void);   /* /boot/fuso.cfg -> rtc.c (0.340) */
KernelConfig *cfg_get(void);
const char   *cfg_getenv(const char *key);

/* Opzioni scalari fuori da [env] (verboseboot, shell): vedi cfg.c */
const char   *cfg_get_option(const char *key);

#endif /* CFG_H */
