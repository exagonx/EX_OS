/* =============================================================================
 * kernel/fs/vfs.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * Instradamento dei percorsi verso il filesystem che li ospita.
 *
 * Le scelte qui sotto sono motivate una per una, perche' quasi tutte
 * hanno un'alternativa che sembra equivalente e non lo e'.
 *
 * -----------------------------------------------------------------------
 * 1. IL MONTAGGIO 0 E' LA ROOT SUL FLOPPY, E NON SI PUO' SMONTARE.
 *
 * Non e' una semplificazione: e' il modo di garantire che l'avvio da
 * floppy resti quello collaudato. Un percorso che non combacia con nessun
 * altro punto di montaggio finisce li', e ci arriva attraverso le stesse
 * fat12_* di prima. Se domani il VFS avesse un difetto nell'instradamento,
 * il caso peggiore sarebbe un disco non raggiungibile — non un sistema che
 * non si avvia.
 *
 * -----------------------------------------------------------------------
 * 2. IL CONFINE DEL PREFISSO: "/disk2" NON STA DENTRO "/disk".
 *
 * E' l'errore classico di ogni instradamento a prefisso. Confrontare i
 * primi N caratteri e fermarsi li' fa finire /disk2 sul montaggio /disk,
 * con il percorso interno "2" — cioe' su un disco SBAGLIATO, in silenzio.
 *
 * Il carattere che segue il prefisso deve essere '\0' oppure '/'. Nessuna
 * eccezione, e vale la pena provarlo con un nome che sia prefisso di un
 * altro, perche' e' un caso che non capita da solo.
 *
 * -----------------------------------------------------------------------
 * 3. PREFISSO PIU' LUNGO, NON PRIMO CHE COMBACIA.
 *
 * Con /disk e /disk/dati montati entrambi, il percorso /disk/dati/x
 * combacia con tutti e due. Vince il piu' lungo, altrimenti il montaggio
 * annidato sarebbe irraggiungibile e l'ordine della tabella deciderebbe
 * il significato di un percorso.
 *
 * -----------------------------------------------------------------------
 * 4. I PUNTI DI MONTAGGIO SONO VIRTUALI, E QUINDI NON DEVONO ESISTERE.
 *
 * Su Unix si monta SOPRA una directory esistente, che sparisce dalla
 * vista finche' il montaggio dura. Qui la directory non serve: /disk
 * compare nell'elenco della root perche' vfs_readdir lo aggiunge.
 *
 * Ne discende una regola che e' meglio dell'originale: montare su un nome
 * che ESISTE gia' viene RIFIUTATO. Su Unix quel caso nasconde dei file
 * senza dirlo; qui non puo' succedere, e in cambio l'elenco di una
 * directory non puo' mai contenere due volte lo stesso nome.
 *
 * -----------------------------------------------------------------------
 * 5. SOLA LETTURA DICHIARATA, NON SUBITA.
 *
 * Dalla 0.133 kernel/fs/fat.c sa anche scrivere, quindi i montaggi sono in
 * lettura/scrittura salvo richiesta esplicita (`mount -r`). Quando un
 * montaggio E' in sola lettura, ogni modifica viene respinta con EROFS
 * PRIMA di toccare il filesystem. L'alternativa — lasciar fallire la
 * scrittura piu' in basso — darebbe errori diversi a seconda del punto in
 * cui il driver si arrende, e un giorno una scrittura parziale.
 *
 * -----------------------------------------------------------------------
 * 6. LA PAGINAZIONE DELL'ELENCO: I MONTAGGI VENGONO PRIMA.
 *
 * readdir e' paginata (start, max). Aggiungere i punti di montaggio IN
 * CODA sembra naturale e non funziona: per sapere dove comincia la coda
 * bisognerebbe conoscere quante voci ha il filesystem, e chiedere una
 * pagina oltre la fine li ristamperebbe a ogni chiamata successiva.
 *
 * Messi in TESTA (indici virtuali 0..K-1) il conto e' esatto e locale:
 * sotto K si emettono i montaggi, sopra si chiede al filesystem a partire
 * da start-K.
 * ============================================================================= */

#include "kernel.h"
#include "vfs.h"
#include "filemap.h"
#include "fat12.h"
#include "fat.h"
#include "ext2.h"
#include "iso9660.h"
#include "procfs.h"
#include "vol.h"
#include "blk.h"
#include "syscall.h"
#include "posti.h"
#include "sched.h"    /* proc_get_current, sched_yield: il lucchetto del VFS */
#include "gruppi.h"
#include "kmalloc.h"
#include "rtc.h"      /* rtc_utc_da_locale: FAT dates are local (0.340) */
#include "tsc.h"      /* how long the lock is held, to the ms (0.364) */
#include "inotify.h"  /* who watches what changes (0.373) */
#include "ext2_xattr.h" /* the attribute names (0.388) */
static void avvisa_attributi(const char *abs);
static char *percorso_h_sempre_nl(int h);  /* fchmod, fchown (0.388) */

/* Il kernel non ha una libreria di stringhe condivisa: ogni file definisce
 * i propri helper statici (vedi cfg_strcmp in fs/cfg.c, str_equal in
 * kernel_main.c). */
static uint32_t v_len(const char *s)
{
    uint32_t n = 0;
    while (s[n]) n++;
    return n;
}

static int v_uguale(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static int v_uguale_ci(const char *a, const char *b)
{
    for (;; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z') x = (char)(x - 32);
        if (y >= 'a' && y <= 'z') y = (char)(y - 32);
        if (x != y) return 0;
        if (x == '\0') return 1;
    }
}

static void v_copia(char *dst, const char *src, uint32_t max)
{
    uint32_t i = 0;
    while (i < max - 1 && src[i]) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}

/* THE MOUNT TABLE GROWS (kernel 0.343, voce 50): it was VfsMount[6], and the
 * fourth ext volume of prova_extfs met "nessuno slot di montaggio libero".
 * One VfsPosto per mount point, with what vfs.c keeps beside the VfsMount
 * that `mount` lists (the subtree, read-only as asked, the dirty mark); the
 * slots never move: see kernel/include/posti.h. */
typedef struct {
    VfsMount m;
    char     sotto[VFS_PUNTO_MAX];   /* see g_base below */
    uint8_t  ro_chiesto;             /* see vfs_ext2_rivaluta */
    uint8_t  segnato;                /* this slot was marked dirty by us */
    uint8_t  copre;                  /* mounted over an empty real folder (0.362):
                                      * the parent lists that folder once */
} VfsPosto;

static VfsPosto **volatile g_posto;
static volatile int        g_posti_n;
POSTI_CRESCI(vfs_posti_cresci, VfsPosto, g_posto, g_posti_n, 8)

/* A free slot for a mount, growing the table if every one is taken: its
 * index, or -1 when the heap is out. Under the VFS lock. */
static int posto_libero(int da)
{
    int i, n;

    for (i = da; i < g_posti_n; i++) if (!g_posto[i]->m.usato) return i;
    n = g_posti_n;
    if (vfs_posti_cresci() != 0) {
        klog(LOG_ERROR, "VFS: niente memoria per un altro punto di montaggio (%d)", n);
        return -1;
    }
    return n;
}

int vfs_posti(void) { return g_posti_n; }

/* =============================================================================
 * IL SISTEMA DI BASE: /rdboot, e la radice che c'e' sotto il disco
 * (@RDBOOT passo 2, 22 ottobre 2026)
 *
 * Il volume "rdb0" (Stage 2 l'ha caricato da /boot/rdboot.lz4) contiene / e
 * /rdboot, e dentro /rdboot il sistema di base. Due cose ne seguono:
 *
 *   - CON IL DISCO COME RADICE, /rdboot e' un montaggio di un SOTTOALBERO: il
 *     punto "/rdboot" porta alla directory /rdboot del volume, non alla sua
 *     radice (g_sotto). Cosi' /rdboot/bin e' lo stesso percorso con o senza
 *     disco;
 *
 *   - IL DISCO SI PUO' TOGLIERE DA SOTTO /: `umount /` rimette come radice il
 *     volume intero (g_base), se nessuno ha file aperti sul disco; `mount
 *     <disco> /` lo rimette sopra. E' cio' che serve a fdisk e a un controllo
 *     del disco di sistema, con la macchina accesa.
 *
 * ! g_sotto STA FUORI DA VfsMount, come g_ro_chiesto: la struttura e' quella
 * che `mount` elenca, e non cambia per un campo che serve solo qui.
 * ============================================================================= */
static int  g_base = -1;     /* lo slot di /rdboot, -1 = nessun sistema di base */

/* Vero se lo slot 0 (la radice) e' il sistema di base e non un disco. */
static int radice_e_base(void)
{
    return g_base >= 0 && g_posto[0]->m.usato && g_posto[0]->m.blkdev == g_posto[g_base]->m.blkdev;
}

/* Read-only because whoever mounted it ASKED (mount -r), as opposed to
 * read-only because the driver cannot write it yet. Only the second kind is
 * lifted when the ext2 write module registers (vfs_ext2_rivaluta). Kept
 * here and not in VfsMount, whose layout is the one the mount listing
 * hands out. */

/* =============================================================================
 * IL SEGNO «SPORCO» DI UN VOLUME ext2 (@RDBOOT passo 3, 22 ottobre 2026)
 *
 * ! E' IL CAMPO s_state DEL SUPERBLOCCO, come in Linux: il bit 1 vuol dire
 * «smontato pulito». Si spegne quando un volume ext2 di un DISCO diventa
 * scrivibile e si riaccende allo smontaggio e allo spegnimento. Chi lo trova
 * spento all'avvio sa che l'ultima volta la macchina e' caduta con il volume
 * aperto in scrittura, e la partizione di sistema passa da chkdsk prima di
 * essere montata (il compito «sistema» in kernel/kernel_main.c).
 *
 * ! SI SCRIVE A FILESYSTEM FERMO: prima del montaggio (o prima che il modulo
 * di scrittura lo riprenda in mano) e dopo lo smontaggio o l'ultima
 * sincronizzazione. Il modulo ext4 i contatori del superblocco li aggiorna
 * rileggendolo dal disco, quindi il campo resta com'e'.
 *
 * ! A VOLUME WITH metadata_csum GETS ITS SUM REWRITTEN: changing one byte
 * without it would make the volume unreadable to Linux. It used to be left
 * unmarked instead, and so an ext4 system disk was never checked after a
 * crash (kernel 0.292).
 *
 * ! I VOLUMI IN RAM NO: sparire con la corrente e' il loro patto.
 * ============================================================================= */
static uint8_t g_e2_sett[1024];

/* The superblock's crc32c, as kernel/moduli/ext4/somme.c: this is the only
 * sum the core ever writes, once per mount, so no table. */
static uint32_t e2_somma(const uint8_t *p, uint32_t n)
{
    uint32_t crc = ~0u, i, k;

    for (i = 0; i < n; i++) {
        crc ^= p[i];
        for (k = 0; k < 8u; k++)
            crc = (crc & 1u) ? (crc >> 1) ^ 0x82F63B78u : crc >> 1;
    }
    return crc;
}

/* 1 = pulito, 0 = sporco, -1 = non e' ext2 o non si legge. Lascia in
 * g_e2_sett il superblocco intero (i byte 1024..2047 della partizione). */
static int e2_stato(int blkdev)
{
    if (blkdev < 0 || blk_read(blkdev, 2, 2, g_e2_sett) != 0) return -1;
    if (g_e2_sett[56] != 0x53 || g_e2_sett[57] != 0xEF) return -1;
    return (g_e2_sett[58] & 1) ? 1 : 0;
}

/* Rende 1 se il segno e' stato scritto (o c'era gia'), 0 se il volume non si
 * segna. */
static int e2_segna(int blkdev, int pulito)
{
    const BlkDev *b = blk_get(blkdev);
    int           st;

    if (b == NULL || b->tipo == BLK_TIPO_RAM || b->sola_lettura) return 0;
    st = e2_stato(blkdev);
    if (st < 0) return 0;
    if (st == pulito) return 1;
    if (pulito) g_e2_sett[58] |= 1;
    else        g_e2_sett[58] &= (uint8_t)~1u;
    if (g_e2_sett[100 + 1] & 0x04) {              /* ro_compat 0x400 */
        uint32_t c = e2_somma(g_e2_sett, 0x3FCu);

        g_e2_sett[0x3FC] = (uint8_t)c;
        g_e2_sett[0x3FD] = (uint8_t)(c >> 8);
        g_e2_sett[0x3FE] = (uint8_t)(c >> 16);
        g_e2_sett[0x3FF] = (uint8_t)(c >> 24);
    }
    if (blk_write(blkdev, 2, 2, g_e2_sett) != 0) {
        klog(LOG_WARN, "VFS: %s: il segno %s non si scrive", b->nome,
             pulito ? "\"pulito\"" : "\"in uso\"");
        return 0;
    }
    return 1;
}

/* Il disco di sistema rimandato a dopo l'avvio (vfs_sistema_rimanda). */
static char g_sist_dev[BLK_NOME_MAX];
static int  g_sist_sporco = 0;     /* trovato sporco quando lo si e' scelto */

typedef struct {
    uint8_t  usato;
    /* Quanti descrittori di processo puntano a questo slot.
     *
     * Vale 1 per ogni apertura normale e cresce solo con vfs_dup(). Serve
     * perche' dup() consegna DUE fd sullo stesso file: senza il conteggio,
     * la prima close() chiuderebbe il file sotto i piedi all'altro — ed e'
     * esattamente il motivo per cui, fino alla 0.150, la redirezione dei
     * descrittori di sys_spawn si faceva per PERCORSO e non per fd.
     *
     * 16 bit: un fd per slot per processo, quindi il massimo teorico e'
     * MAX_FD * numero di processi, molto sotto i 65535. */
    uint16_t rif;
    int      im;                     /* indice nella tabella di montaggio */
    int      h12;                    /* handle fat12.c, -1 sugli altri */
    char     interno[VFS_PATH_MAX];  /* percorso dentro il filesystem */
    /* 1 = cancellato mentre era aperto: ha un nome nascosto (vedi
     * nascondi_aperto) e se ne va del tutto all'ultima chiusura. */
    uint8_t  orfano;
    /* 1 = a directory, opened read-only (kernel 0.279, MariaDB): POSIX lets
     * open(dir, O_RDONLY) give a descriptor, and programs use it for fstat,
     * fsync of the directory after creating a file in it, fchdir. read and
     * ftruncate give EISDIR, write EBADF; the rest is the same as a file. */
    uint8_t  cartella;
    /* (0.373, inotify) 1 = this open created the file, 2 = O_TRUNC emptied
     * it; scrivibile = opened to write (IN_CLOSE_WRITE at the last close) */
    uint8_t  nuovo;
    uint8_t  scrivibile;
    /* ! THE POSITION LIVES HERE, NOT IN THE PROCESS (0.326, voce 94): this
     * slot IS the POSIX open file description - every dup, dup2, spawn and
     * fork already shares it with vfs_dup. With the position in each
     * process's descriptor, `sh x.sh > log &` and its background child wrote
     * over each other from two private offsets: lines gone, no error. */
    VfsPosizione posiz;
} VfsFile;

/* THE TABLE OF OPEN FILES GROWS (kernel 0.282). It was VfsFile[256] for the
 * whole system, and a server with a few hundred threads serving files would
 * have stopped there with EMFILE (the user's rule, 28 October 2026: no fixed
 * ceilings). Blocks of VFS_BLOCCO from kmalloc, added by vfs_open when every
 * slot is taken; the directory of the blocks doubles when it fills, and the
 * old one is left in place (a few pointers), so a reader that already holds
 * it never reads freed memory. Blocks are never freed: a handle is valid for
 * as long as the system runs. The ceiling is the kernel heap. */
#define VFS_BLOCCO 64
static VfsFile **volatile g_vfs_dir;
static uint32_t           g_vfs_dir_posti;   /* entries of g_vfs_dir */
static volatile uint32_t  g_vfs_posti;       /* handles allocated so far */
#define g_file_(i) (g_vfs_dir[(uint32_t)(i) / VFS_BLOCCO][(uint32_t)(i) % VFS_BLOCCO])
#define VFS_H_VALIDO(h) ((h) >= 0 && (uint32_t)(h) < g_vfs_posti)

/* One more block of handles; 0 or -ENOMEM. Under the VFS lock (vfs_open). */
static int vfs_blocco_in_piu(void)
{
    uint32_t n = g_vfs_posti / VFS_BLOCCO;
    VfsFile *b;
    uint32_t i;

    if (n == g_vfs_dir_posti) {
        uint32_t  posti = g_vfs_dir_posti ? g_vfs_dir_posti * 2u : 16u;
        VfsFile **d = (VfsFile **)kmalloc(posti * sizeof(VfsFile *));

        if (d == NULL) return -ENOMEM;
        for (i = 0; i < posti; i++) d[i] = (i < n) ? g_vfs_dir[i] : NULL;
        __sync_synchronize();
        g_vfs_dir       = d;             /* the old one stays: see above */
        g_vfs_dir_posti = posti;
    }
    b = (VfsFile *)kmalloc(VFS_BLOCCO * sizeof(VfsFile));
    if (b == NULL) return -ENOMEM;
    for (i = 0; i < VFS_BLOCCO; i++) { b[i].usato = 0; b[i].rif = 0; }
    g_vfs_dir[n] = b;
    __sync_synchronize();
    g_vfs_posti = (n + 1) * VFS_BLOCCO;
    return 0;
}

/* =============================================================================
 * UN'OPERAZIONE PER VOLTA — il lucchetto del VFS
 *
 * PERCHE' ESISTE, e perche' e' arrivato solo con il caricamento su
 * richiesta. I driver di filesystem NON sono rientranti: ext2 lavora su
 * cinque buffer globali (uno per genere di blocco: dati, indiretti, inode,
 * bitmap, descrittori) e quella separazione, che basta a impedire a una
 * funzione di pestare i piedi a un'altra, presuppone **un'operazione alla
 * volta**. Due ext2_read intrecciate si scambiano i buffer sotto il naso.
 *
 * Prima le occasioni di intreccio erano rare e nessuno le aveva viste. Con
 * il fault-in sono diventate la norma: al PASSO 15 il kernel carica la
 * shell della console 1 mentre quella della console 0 sta gia' girando e
 * fa fault sulla propria prima pagina. Il sintomo era
 *
 *     EXT2: blocco 0 fuori dal volume (523264)
 *     PF: PID 4, lettura della pagina 0x08000000 fallita (-1)
 *     ATA: timeout DRQ sul canale 0
 *
 * cioe' un numero di blocco calcolato con l'inode di qualcun altro, e un
 * controller lasciato a meta' comando. Nessuna delle tre righe dice
 * "concorrenza".
 *
 * COM'E' FATTO. Un solo detentore per volta, identificato dal PID; chi
 * trova occupato cede la CPU e riprova. Non e' una coda: chi aspetta non
 * ha diritto di precedenza sull'ordine di arrivo, e va benissimo, perche'
 * le operazioni durano quanto un accesso al disco e nessuno resta fuori a
 * lungo. Fuori da un contesto di processo (l'avvio, prima che lo
 * scheduler parta) il lucchetto e' sempre libero: non c'e' nessun altro.
 *
 * ! CHI LO PRENDE NON DEVE POTER FAULTARE. Se un driver scrivesse dentro
 * un buffer utente non ancora presente, il page fault chiamerebbe il VFS
 * per leggere la pagina dal file e resterebbe fermo su questo lucchetto,
 * che e' gia' suo: un blocco permanente, e nel punto meno sospettabile.
 * Per questo le syscall che consegnano un buffer utente ai driver lo
 * fanno "precaricare" PRIMA di entrare qui — vedi vm_precarica_utente()
 * in paging.c e i suoi chiamanti in syscall_impl.c.
 * ============================================================================= */
/* Le implementazioni senza lucchetto, dichiarate qui perche' qualcuna
 * viene usata da un'altra prima di essere definita. */
static int vfs_stat_nl(const char *abs, VfsStat *st);

static uint32_t g_fs_detentore = 0;   /* 0 = libero; altrimenti PID o sentinella */

/* `chi` non serve al funzionamento: e' il nome dell'operazione, e sta qui
 * perche' quando un lucchetto si inceppa la prima domanda e' "chi lo
 * tiene e cosa sta facendo". Costa un puntatore. */
static const char *g_fs_chi = "?";

#define FS_SENZA_PROCESSO   0xFFFFFFFFu

/* Chi aspetta viene BLOCCATO, non lasciato a girare.
 *
 * ! E' LA DIFFERENZA FRA FUNZIONARE E NO, non un'ottimizzazione. La
 * prima versione cedeva la CPU in un ciclo (sched_yield) e il sistema si
 * fermava all'avvio da ext2, in modo intermittente: kernel_main gira nel
 * contesto del task IDLE, quindi al PASSO 15 e' il processo a priorita'
 * piu' bassa a tenere il lucchetto mentre carica le shell. Appena una
 * shell diventa eseguibile e comincia a cedere-e-riprovare a priorita'
 * NORMAL, l'idle non viene piu' scelto: non finisce la lettura, non
 * rilascia, e le shell riprovano per sempre. Inversione di priorita' da
 * manuale — con il sintomo peggiore, cioe' nessun messaggio e uno schermo
 * fermo al banner.
 *
 * Bloccando, chi aspetta ESCE dalla coda dei pronti: l'idle torna a essere
 * l'unico eseguibile, finisce, e sveglia tutti. */
/* g_proc_max entries, allocated on first use (kernel 0.282: the process
 * table grows, MAX_PROCESSES is gone) */
static uint32_t *g_fs_attesa;
static uint32_t g_fs_n_attesa = 0;

/* ! THE LOCK IS HANDED TO THE FIRST IN LINE (analisi_kernel voce 28, 0.338),
 * not raced for. With "wake all, the first to arrive takes it" the one who
 * let it go was always first: back from read() it called read() again
 * before any of the woken ones ran. Eight threads reading one file, with one
 * processor: one did all the work, the seven others and the main thread ran
 * microseconds each, found it taken, slept again, and the main thread never
 * managed to exit (tools/prova_filimorti.sh). g_fs_passato is the pid the
 * lock was handed to; g_fs_detentore says it is his already. */
static uint32_t g_fs_passato = 0;

/* ! WHO KEEPS THE LOCK TOO LONG IS SAID (kernel 0.360, voce 117): a stat
 * waited 5 s while Firefox started, and the mouse with it. The tick the lock
 * was taken, and at release a line when it was held over FS_TROPPO_TICK. */
static uint32_t g_fs_dal = 0;
#define FS_TROPPO_TICK 50u      /* 500 ms */

uint32_t vfs_stato_lucchetto(void) { return g_fs_detentore; }

/* ! HOW MUCH OF A LONG HOLD IS THE DEVICE (0.364, voce 117): on the .253 a
 * stat("/") waited 345 ms behind a read on the AHCI disk and 1.8 s behind
 * the CD. Before choosing a cure: is it the platter (seeks, the CD spinning
 * up) or us (copies, the ext4 tree)? Holds of FS_SEC_MS or more add up, and
 * when they reach FS_SEC_DIRE_MS a line every second or so says them, with
 * the longest one's operation and its device time, commands and KB. */
#define FS_SEC_MS       50u
#define FS_SEC_DIRE_MS 100u
static uint64_t    g_fs_tsc;              /* TSC when taken; 0 = no TSC */
static BlkLavoro   g_fs_lav;              /* device work when taken */
static uint32_t    g_fs_dati_cmd, g_fs_dati_sett;   /* ext2 data when taken (voce 123) */
static uint32_t    g_fss_n, g_fss_tot, g_fss_max, g_fss_pid, g_fss_tick;
static uint32_t    g_fss_dev, g_fss_cmd, g_fss_kb;
static const char *g_fss_chi = "?";

static void fs_preso(void)
{
    g_fs_tsc = tsc_c_e() ? tsc_leggi() : 0;
    blk_lavoro(&g_fs_lav);
    g_fs_dati_cmd  = g_ext2_dati_cmd;
    g_fs_dati_sett = g_ext2_dati_sett;
}

/* called by the holder, before letting go */
static void fs_misura(uint32_t chi_era, const char *cosa)
{
    uint32_t ms;

    if (g_fs_tsc == 0 || chi_era == FS_SENZA_PROCESSO) return;
    ms = tsc_ms(tsc_leggi() - g_fs_tsc);
    if (ms >= FS_SEC_MS) {
        g_fss_n++;
        g_fss_tot += ms;
        if (ms > g_fss_max) {
            BlkLavoro l;

            blk_lavoro(&l);
            g_fss_max = ms;
            g_fss_pid = chi_era;
            g_fss_chi = cosa;
            g_fss_dev = (l.us - g_fs_lav.us) / 1000u;
            g_fss_cmd = l.comandi - g_fs_lav.comandi;
            g_fss_kb  = (l.settori - g_fs_lav.settori) / 2u;
        }
    }
    if (g_ticks - g_fss_tick < 100u || proc_get_current() == NULL) return;
    /* LOG_DEBUG (0.366): a measure, not a fault - it filled the console of
     * the .253 with lines. loglevel = 4 in /boot/kernel.cfg brings it back. */
    if (g_fss_tot >= FS_SEC_DIRE_MS)
        klog(LOG_DEBUG, "VFS 1s: %u >%ums, %u ms; max %u PID %u (%s): disco %u ms, %u cmd, %u KB",
             g_fss_n, FS_SEC_MS, g_fss_tot, g_fss_max, g_fss_pid, g_fss_chi,
             g_fss_dev, g_fss_cmd, g_fss_kb);
    g_fss_n = g_fss_tot = g_fss_max = 0;
    g_fss_tick = g_ticks;
}

static void fs_prendi_n(const char *chi)
{
    uint32_t fl_if = read_eflags();   /* IF given back as found (voce 54) */
    Process *p  = proc_get_current();
    uint32_t io = (p != NULL) ? p->pid : FS_SENZA_PROCESSO;

    if (g_fs_attesa == NULL && p != NULL) {
        uint32_t *a = (uint32_t *)kmalloc(g_proc_max * sizeof(uint32_t));

        if (a != NULL && !__sync_bool_compare_and_swap(&g_fs_attesa, (uint32_t *)0, a))
            kfree(a);
    }
    for (;;) {
        interrupts_disable();

        if (g_fs_detentore == 0 ||
            (g_fs_passato == io && g_fs_detentore == io && p != NULL)) {
            uint32_t k, j = 0;

            /* out of the line, if it was in (woken by something else) */
            for (k = 0; g_fs_attesa != NULL && k < g_fs_n_attesa; k++)
                if (g_fs_attesa[k] != io) g_fs_attesa[j++] = g_fs_attesa[k];
            if (g_fs_attesa != NULL) g_fs_n_attesa = j;
            g_fs_detentore = io;
            g_fs_passato   = 0;
            g_fs_chi       = chi;
            g_fs_dal       = g_ticks;
            fs_preso();
            if (fl_if & 0x200u) interrupts_enable();
            return;
        }

        /* Fuori da un contesto di processo non c'e' nessuno da bloccare —
         * ed e' anche il caso in cui non puo' esserci contesa: l'avvio,
         * prima che lo scheduler parta. */
        if (p == NULL) { if (fl_if & 0x200u) interrupts_enable(); return; }

        /* ! A DEAD HOLDER NEVER GIVES IT BACK (analisi_kernel voce 6, step
         * 1): a thread made zombie where it slept, inside a read, kept the
         * lock and no file opened any more. Taken over and said: a write
         * may be left halfway, which beats the whole box stuck. */
        if (g_fs_detentore != FS_SENZA_PROCESSO) {
            Process *d = proc_get_by_pid(g_fs_detentore);

            if (d == NULL || d->state == PROC_ZOMBIE) {
                uint32_t morto = g_fs_detentore;
                const char *cosa = g_fs_chi;

                g_fs_detentore = 0;
                g_fs_passato   = 0;
                if (fl_if & 0x200u) interrupts_enable();
                klog(LOG_ERROR, "VFS: file lock held by dead pid %u (%s): taken over",
                     morto, cosa);
                continue;
            }
        }

        /* Il task idle non si blocca MAI: lo scheduler lo vuole sempre
         * eseguibile. Non e' un caso teorico — kernel_main gira proprio
         * li' dentro — ma quando l'idle vuole il lucchetto nessun altro
         * processo esiste ancora, quindi qui non ci arriva. Se un domani
         * ci arrivasse, cedere e riprovare e' l'unica cosa che puo' fare. */
        if (p->priority == PRIO_IDLE) {
            if (fl_if & 0x200u) interrupts_enable();
            sched_yield();
            continue;
        }

        /* In coda e a dormire. La registrazione e il blocco avvengono con
         * le interrupt gia' spente e sched_block() le riabilita al
         * risveglio: e' la stessa precauzione contro il "lost wakeup"
         * documentata in drivers/tty/tty.c — registrarsi e bloccarsi
         * devono essere indivisibili rispetto a chi rilascia. */
        /* once: a spurious wake (Ctrl+C, voce 6) must not put it in line
         * twice, or the lock would later be handed to one not asking */
        if (g_fs_attesa != NULL && g_fs_n_attesa < g_proc_max) {
            uint32_t k;

            for (k = 0; k < g_fs_n_attesa && g_fs_attesa[k] != io; k++) { }
            if (k == g_fs_n_attesa) g_fs_attesa[g_fs_n_attesa++] = io;
        }
        sched_block(PROC_BLOCKED);
    }
}

/* the bytes of the write holding the lock, for the warning below (0.371) */
static uint32_t g_fs_byte;

static void fs_rilascia(void)
{
    uint32_t fl_if = read_eflags();   /* IF given back as found (voce 54) */
    uint32_t i, n, tenuto = g_ticks - g_fs_dal;
    uint32_t chi_era = g_fs_detentore;
    const char *cosa = g_fs_chi;

    if (tenuto > FS_TROPPO_TICK && chi_era != FS_SENZA_PROCESSO && proc_get_current() != NULL)
    {
        /* how much of it was the device: the rest is CPU or waiting for it */
        BlkLavoro l;

        blk_lavoro(&l);
        klog(LOG_WARN, "VFS: lucchetto tenuto %u ms dal PID %u (%s %u byte), %u in fila; "
             "disco %u ms, %u comandi, %u KB",
             tenuto * 10u, chi_era, cosa, g_fs_byte, g_fs_n_attesa,
             (l.us - g_fs_lav.us) / 1000u, l.comandi - g_fs_lav.comandi,
             (l.settori - g_fs_lav.settori) / 2u);
        /* (voce 123) the same split: reads, writes (of which file data),
         * flushes - four flushes are one journal commit */
        klog(LOG_WARN, "VFS:   letture %u cmd %u ms; scritture %u cmd %u ms, dati %u cmd %u KB; "
             "flush %u, %u ms",
             l.cmd[0] - g_fs_lav.cmd[0], (l.tus[0] - g_fs_lav.tus[0]) / 1000u,
             l.cmd[1] - g_fs_lav.cmd[1], (l.tus[1] - g_fs_lav.tus[1]) / 1000u,
             g_ext2_dati_cmd - g_fs_dati_cmd, (g_ext2_dati_sett - g_fs_dati_sett) / 2u,
             l.cmd[2] - g_fs_lav.cmd[2], (l.tus[2] - g_fs_lav.tus[2]) / 1000u);
    }
    g_fs_byte = 0;
    fs_misura(chi_era, cosa);

    interrupts_disable();

    g_fs_detentore = 0;
    g_fs_passato   = 0;
    g_fs_chi       = "?";

    /* To the first in line who is still alive, and only him (see
     * g_fs_passato). One that died waiting is skipped. */
    n = g_fs_n_attesa;
    for (i = 0; i < n; i++) {
        Process *w = proc_get_by_pid(g_fs_attesa[i]);

        if (w != NULL && w->state != PROC_ZOMBIE) break;
    }
    if (i < n) {
        uint32_t chi_e = g_fs_attesa[i], k;

        for (k = i + 1; k < n; k++) g_fs_attesa[k - i - 1] = g_fs_attesa[k];
        g_fs_n_attesa  = n - i - 1;
        g_fs_detentore = chi_e;
        g_fs_passato   = chi_e;
        g_fs_chi       = "(passato)";
        g_fs_dal       = g_ticks;
        fs_preso();
        sched_unblock_locked(chi_e);
    } else {
        g_fs_n_attesa = 0;
    }

    if (fl_if & 0x200u) interrupts_enable();
}

/* =============================================================================
 * Instradamento
 * ============================================================================= */

/* Lunghezza del prefisso di un punto di montaggio ai fini del confronto.
 * La root vale 0: e' il prefisso vuoto, quello che combacia con tutto e
 * perde contro qualunque altro (punto 3). */
static uint32_t lunghezza_prefisso(const VfsMount *m)
{
    if (m->punto[0] == '/' && m->punto[1] == '\0') return 0;
    return v_len(m->punto);
}

/* Ritorna l'indice del montaggio che ospita `abs` e scrive in `interno` il
 * percorso dentro quel filesystem. Ritorna -1 solo se la tabella e' vuota,
 * cioe' se vfs_init() non e' stata chiamata. */
static int instrada(const char *abs, char *interno, uint32_t max)
{
    int      i, migliore = -1;
    uint32_t len_migliore = 0;

    for (i = 0; i < g_posti_n; i++) {
        uint32_t l, k;

        if (!g_posto[i]->m.usato) continue;
        l = lunghezza_prefisso(&g_posto[i]->m);

        if (l == 0) {                       /* la root combacia sempre */
            if (migliore < 0) migliore = i;
            continue;
        }

        for (k = 0; k < l; k++) {
            if (abs[k] != g_posto[i]->m.punto[k]) break;
        }
        if (k < l) continue;

        /* IL CONFINE (punto 2): senza questo "/disk2" finirebbe su
         * "/disk" con percorso interno "2". */
        if (abs[l] != '\0' && abs[l] != '/') continue;

        if (migliore < 0 || l > len_migliore) {
            migliore     = i;
            len_migliore = l;
        }
    }

    if (migliore < 0) return -1;

    {
        uint32_t l = lunghezza_prefisso(&g_posto[migliore]->m);
        const char *resto = abs + l;

        if (g_posto[migliore]->sotto[0]) {
            /* Un sottoalbero: "/rdboot/bin" -> "/rdboot" + "/bin". */
            uint32_t ls = v_len(g_posto[migliore]->sotto);

            v_copia(interno, g_posto[migliore]->sotto, max);
            if (resto[0] != '\0' && ls < max) v_copia(interno + ls, resto, max - ls);
        } else if (resto[0] == '\0') {
            v_copia(interno, "/", max);
        } else {
            v_copia(interno, resto, max);
        }
    }

    return migliore;
}

/* =============================================================================
 * FOLLOWING SYMBOLIC LINKS (kernel 0.382, voce 144 - the user's choice).
 *
 * ! HERE AND NOT IN ext2: a link may lead to another volume (/disk/x ->
 * /cdrom/y), and only the VFS knows the mounts. ext2_link_primo says where
 * the first link of a path is and what it holds; the target replaces the
 * path up to it, the rest is glued after, and the new path is routed again
 * from the start - another mount, another link, up to 40 (ELOOP, as Linux).
 *
 * ! THE PUBLIC ENTRIES FOLLOW, THE _nl FUNCTIONS NEVER: vfs_open, vfs_stat,
 * vfs_chmod... call segui() first and work on what it gives; unlink, rmdir,
 * rename, mkdir and lstat do not follow the last component (the link itself
 * is what they mean), the middle ones always. FAT, ISO and /proc have no
 * links: their paths come back as they went.
 * ============================================================================= */
#define VFS_LINK_SALTI 40u

void path_normalizza(char *p);          /* kernel/syscall/syscall_impl.c */

static int segui_nl(const char *abs, char *out, int ultimo)
{
    char     interno[VFS_PATH_MAX], dest[VFS_PATH_MAX];
    uint32_t salti, fine, l, ls, pos, base, n, k;
    int      im, r;

    if (abs == NULL || abs[0] != '/') return ERR(EINVAL);
    if (v_len(abs) >= VFS_PATH_MAX) return ERR(ENAMETOOLONG);
    v_copia(out, abs, VFS_PATH_MAX);

    for (salti = 0; ; salti++) {
        im = instrada(out, interno, sizeof(interno));
        if (im < 0 || g_posto[im]->m.tipo != VFS_FS_EXT2) return 0;
        r = ext2_link_primo(g_posto[im]->m.mnt, interno, ultimo, &fine, dest, sizeof(dest));
        if (r <= 0) return r;
        if (salti >= VFS_LINK_SALTI) return ERR(ELOOP);

        /* interno = sotto + (out + l): where the link ends in out */
        l  = lunghezza_prefisso(&g_posto[im]->m);
        ls = g_posto[im]->sotto[0] ? v_len(g_posto[im]->sotto) : 0;
        if (fine <= ls) return 0;               /* inside a subtree's own root */
        pos = l + (fine - ls);
        base = pos;                             /* the link's folder, its '/' included */
        while (base > 0 && out[base - 1] != '/') base--;

        n = 0;
        if (dest[0] != '/') for (k = 0; k < base; k++) interno[n++] = out[k];
        else {                                  /* chroot (0.397): "/" is the root */
            const char *rad = radice_corrente();

            if (rad[0] == '/' && rad[1] != '\0')
                for (k = 0; rad[k]; k++) {
                    if (n >= VFS_PATH_MAX - 1) return ERR(ENAMETOOLONG);
                    interno[n++] = rad[k];
                }
        }
        for (k = 0; dest[k]; k++) {
            if (n >= VFS_PATH_MAX - 1) return ERR(ENAMETOOLONG);
            interno[n++] = dest[k];
        }
        for (k = pos; out[k]; k++) {
            if (n >= VFS_PATH_MAX - 1) return ERR(ENAMETOOLONG);
            interno[n++] = out[k];
        }
        interno[n] = '\0';
        path_normalizza_in(interno, radice_corrente());     /* ".." stops at a chroot */
        v_copia(out, interno, VFS_PATH_MAX);
    }
}

/* The same with the lock: for the public entries, before their own. */
static int segui(const char *abs, char *out, int ultimo)
{
    int r;

    fs_prendi_n("segui");
    r = segui_nl(abs, out, ultimo);
    fs_rilascia();
    return r;
}

/* Un punto di montaggio e' figlio DIRETTO della directory `dir` se sta
 * dentro `dir` e non contiene altri '/' dopo di essa. Serve a vfs_readdir
 * per far comparire /disk nell'elenco della root. */
static int e_figlio(const char *punto, const char *dir, const char **nome_out)
{
    uint32_t ld;
    const char *r;

    if (punto[0] == '/' && punto[1] == '\0') return 0;   /* la root, mai */

    if (dir[0] == '/' && dir[1] == '\0') {
        r = punto + 1;
    } else {
        uint32_t k;
        ld = v_len(dir);
        for (k = 0; k < ld; k++) if (punto[k] != dir[k]) return 0;
        if (punto[ld] != '/') return 0;
        r = punto + ld + 1;
    }

    if (*r == '\0') return 0;
    { const char *p = r; while (*p) { if (*p == '/') return 0; p++; } }

    *nome_out = r;
    return 1;
}

/* =============================================================================
 * Tabella di montaggio
 * ============================================================================= */
/* Partizione ATTIVA del disco `disco`, come dispositivo a blocchi.
 * Ritorna -1 se non ce n'e' una.
 *
 * Si legge il settore 0 e si guarda il flag, invece di fidarsi
 * dell'ordine: la voce N della tabella non e' la partizione N in ordine di
 * disco, ed e' esattamente lo stesso confronto che fa l'MBR di
 * bootloader/mbr/mbr.asm. Due pezzi di codice che devono scegliere la
 * STESSA partizione devono usare lo stesso criterio, o il kernel monta
 * come root un volume diverso da quello da cui e' stato caricato. */
static int partizione_attiva(int disco_idx)
{
    uint8_t mbr[512];
    int     i, n;

    if (blk_read(disco_idx, 0, 1, mbr) != 0) return -1;
    if (mbr[510] != 0x55 || mbr[511] != 0xAA) return -1;

    for (i = 0; i < 4; i++) {
        const uint8_t *v = mbr + 446 + i * 16;
        uint32_t primo;

        if (v[0] != 0x80) continue;

        primo = (uint32_t)v[8] | ((uint32_t)v[9] << 8)
              | ((uint32_t)v[10] << 16) | ((uint32_t)v[11] << 24);

        n = blk_conta();
        {
            int k;
            for (k = 0; k < n; k++) {
                const BlkDev *d = blk_get(k);
                if (d == NULL || !d->usato) continue;
                if (d->tipo != BLK_TIPO_PART) continue;
                if (d->primo == (uint64_t)primo) return k;
            }
        }
    }

    return -1;
}

void vfs_init(uint8_t boot_drive)
{
    if (g_posti_n == 0 && vfs_posti_cresci() != 0)
        kpanic("VFS: niente memoria per la tabella dei montaggi");
    if (g_vfs_posti == 0 && vfs_blocco_in_piu() != 0)
        kpanic("VFS: niente memoria per la tabella dei file aperti");

    v_copia(g_posto[0]->m.punto, "/", VFS_PUNTO_MAX);
    g_posto[0]->m.usato        = 1;
    g_posto[0]->m.sola_lettura = 0;

    /* =====================================================================
     * IL VOLUME IN RAM VIENE PRIMA DI TUTTO, e non e' una preferenza: se c'e',
     * qualcuno l'ha chiesto apposta, e l'ha chiesto perche' il supporto vero
     * questo kernel non lo sa leggere — il lettore sta sull'USB, e dopo il
     * modo protetto il BIOS non c'e' piu'. Provare prima il floppy o il CD
     * vorrebbe dire fallire rumorosamente su una macchina dove il rimedio e'
     * gia' in memoria.
     * ===================================================================== */
    {
        int ird = blk_trova("rd0");

        if (ird >= 0) {
            /* (0.398, voce 192) ext2 too: the UEFI stick's root. FAT has no
             * owners and we cannot make a long name on it - "Documents" is
             * nine letters, and the desktop failed on the ninth. */
            VolumeInfo vi;
            int ext = vol_identifica(ird, &vi) == 0 && vi.tipo == VOL_FS_EXT2;
            int mnt = ext ? ext2_mount(ird) : fat_mount(ird);

            if (mnt >= 0) {
                blk_acquisisci(ird);
                g_posto[0]->m.tipo   = ext ? VFS_FS_EXT2 : VFS_FS_FAT;
                g_posto[0]->m.mnt    = mnt;
                g_posto[0]->m.blkdev = ird;
                v_copia(g_posto[0]->m.dev, "rd0", BLK_NOME_MAX);
                if (ext) {      /* read-only until ext4.mod: see below */
                    g_posto[0]->ro_chiesto = 0;
                    if (ext2_sola_lettura(mnt)) g_posto[0]->m.sola_lettura = 1;
                    klog(LOG_INFO, "VFS: root '/' sul volume in RAM (ext2)");
                } else
                    klog(LOG_INFO, "VFS: root '/' sul volume in RAM (FAT%d)",
                         fat_tipo(mnt));
                return;
            }

            /* Non si prosegue in silenzio: il volume in RAM c'e' perche'
             * qualcuno ha deciso che serviva, e se non si monta il sistema
             * finira' comunque senza radice — meglio dirlo qui. */
            klog(LOG_ERROR, "VFS: il volume in RAM non contiene un filesystem "
                            "montabile: provo le altre strade");
            /* ! E SI DICE CHE COSA SI E' LETTO (7 ottobre 2026). Questo
             * rifiuto e' comparso una volta in QEMU con 64 MB — due avvii
             * dello stesso dischetto — e non si e' piu' ripetuto dopo una
             * ricostruzione: il volume in memoria era integro, guardato da
             * fuori. Senza questi numeri la prossima volta si saprebbe di
             * nuovo soltanto «non montabile». Sono il settore 0 come lo vede
             * blk_read: il salto, i byte per settore, i settori per cluster,
             * la firma (deve essere 55 aa). */
            {
                static uint8_t s0[512];
                int r = blk_read(ird, 0, 1, s0);

                klog(LOG_ERROR, "VFS:   settore 0 del volume: lettura %d, inizio "
                     "%02x %02x %02x, byte/settore %02x%02x, settori/cluster %02x, "
                     "firma %02x %02x", r, s0[0], s0[1], s0[2], s0[12], s0[11],
                     s0[13], s0[510], s0[511]);
            }
        }
    }

    /* --- avviati da disco? --- */
    if (boot_drive >= 0x80) {
        /* =================================================================
         * ! LA RADICE SI CERCA SU TUTTI I DISCHI, NON SOLO SU hd0 (8 ottobre
         * 2026, dal PC vero col disco sul SATA).
         *
         * Qui c'era scritto blk_trova("hd0") e basta, con accanto la sua
         * confessione: «il primo disco ATA: e' un'assunzione». hd0 e' un
         * POSTO — il master del canale primario di sempre — e un disco SATA
         * su un canale nativo prende il primo posto libero, che puo' essere
         * un altro. Sulla macchina del referto l'installazione riusciva, il
         * BIOS caricava il kernel, e il kernel non trovava la sua radice: la
         * cercava su un posto vuoto.
         *
         * Due giri. Il primo guarda la partizione ATTIVA di ogni disco, che e'
         * la regola di sempre e su una macchina con un disco solo da' lo
         * stesso risultato di prima. Il secondo, se nessuna attiva si monta,
         * prende la prima partizione ext2 che c'e': chi ha partizionato a
         * mano e ha dimenticato il segno di avvio ha comunque un sistema li'
         * sopra, e partire e' meglio che ripiegare su un floppy che non c'e'.
         *
         * Il filesystem della root si RICONOSCE, non si assume: avviando da
         * ext2 una fat_mount() fallisce, e il sintomo era «shell non
         * trovata» senza alcun accenno alla causa vera.
         * ================================================================= */
        int giro, d, ipart = -1, mnt = -1, tipo = 0;

        for (giro = 0; giro < 2 && mnt < 0; giro++) {
            for (d = 0; d < 4 && mnt < 0; d++) {
                char nome[BLK_NOME_MAX];
                int  idisco;

                nome[0] = 'h'; nome[1] = 'd'; nome[2] = (char)('0' + d); nome[3] = '\0';
                idisco = blk_trova(nome);
                if (idisco < 0) continue;

                if (giro == 0) {
                    ipart = partizione_attiva(idisco);
                } else {
                    int n = blk_conta(), q;

                    ipart = -1;
                    for (q = 0; q < n; q++) {
                        const BlkDev *b = blk_get(q);
                        VolumeInfo    vi;

                        if (b == NULL || !b->usato || b->tipo != BLK_TIPO_PART) continue;
                        if (b->nome[0] != 'h' || b->nome[1] != 'd' ||
                            b->nome[2] != nome[2]) continue;
                        if (vol_identifica(q, &vi) == 0 && vi.tipo == VOL_FS_EXT2) {
                            ipart = q;
                            break;
                        }
                    }
                }
                if (ipart < 0) continue;

                {
                    VolumeInfo vi;

                    if (vol_identifica(ipart, &vi) == 0 && vi.tipo == VOL_FS_EXT2) {
                        mnt  = ext2_mount(ipart);
                        tipo = VFS_FS_EXT2;
                    } else {
                        mnt  = fat_mount(ipart);
                        tipo = VFS_FS_FAT;
                    }
                }
            }
        }

        if (mnt >= 0) {
            const BlkDev *d2 = blk_get(ipart);

            blk_acquisisci(ipart);

            g_posto[0]->m.tipo   = (uint8_t)tipo;
            g_posto[0]->m.mnt    = mnt;
            g_posto[0]->m.blkdev = ipart;
            v_copia(g_posto[0]->m.dev, d2 ? d2->nome : "hd0", BLK_NOME_MAX);
            /* ! AN ext2 ROOT STARTS READ-ONLY (kernel 0.263): the writing is
             * /dev/ext4.mod, loaded right after this (modulo_avvio), and
             * vfs_ext2_rivaluta() lifts it when the module registers. */
            g_posto[0]->ro_chiesto = 0;
            if (tipo == VFS_FS_EXT2 && ext2_sola_lettura(mnt)) g_posto[0]->m.sola_lettura = 1;

            /* ! COM'ERA STATO LASCIATO, letto ADESSO: fra un istante il
             * modulo di scrittura lo segnera' «in uso» (vfs_ext2_rivaluta),
             * e dopo non si saprebbe piu' (@RDBOOT passo 3). */
            g_sist_sporco = (tipo == VFS_FS_EXT2 && e2_stato(ipart) == 0);
            if (g_sist_sporco)
                klog(LOG_WARN, "VFS: %s non e' stato smontato pulito (spegnimento "
                               "brusco?)", g_posto[0]->m.dev);

            if (tipo == VFS_FS_EXT2)
                klog(LOG_INFO, "VFS: root '/' su %s (ext2, avvio da disco 0x%02x)",
                     g_posto[0]->m.dev, boot_drive);
            else
                klog(LOG_INFO, "VFS: root '/' su %s (FAT%d, avvio da disco 0x%02x)",
                     g_posto[0]->m.dev, fat_tipo(mnt), boot_drive);
            return;
        }

        klog(LOG_ERROR, "VFS: avvio da disco 0x%02x ma su nessun disco (hd0..hd3) "
                        "c'e' una partizione montabile: ripiego sul floppy", boot_drive);
        {
            /* E si dice che cosa c'era: «non montabile» da solo non distingue
             * un disco non visto da una partizione non riconosciuta. */
            int n = blk_conta(), q;

            for (q = 0; q < n; q++) {
                const BlkDev *b = blk_get(q);

                if (b != NULL && b->usato)
                    klog(LOG_ERROR, "VFS:   visto %s, %u settori", b->nome,
                         (uint32_t)b->settori);
            }
        }
    }

    /* =====================================================================
     * AVVIATI DA CD? — l'emulazione floppy di El Torito
     *
     * ! IL DRIVE DI AVVIO NON LO DICE. Con El Torito in emulazione floppy
     * il BIOS presenta il CD come l'unita' 0x00: dal numero, un avvio da
     * CD e uno da floppy vero sono indistinguibili.
     *
     * Il segnale vero e' un altro: **fat12_init ha fallito**. Quel driver
     * programma il controller floppy alle porte hardware, e dietro
     * l'emulazione non c'e' nessun controller — il "floppy" esiste solo
     * attraverso l'INT 13h del BIOS, che in modo protetto non si puo'
     * chiamare. Quindi stage1 e stage2 (modo reale) leggono benissimo, e
     * il kernel non legge niente.
     *
     * ! NON E' UN'EURISTICA: "il controller non risponde" e' esattamente
     * la condizione dell'avvio da CD, e nel caso di un floppy vero rotto
     * la risposta giusta e' comunque cercare altrove invece di fermarsi.
     *
     * Il floppy emulato serve solo a portare in memoria stage2 e il
     * kernel; da qui in avanti si legge dal CD, che e' un ATAPI vero e che
     * i driver di questo sistema sanno gia' leggere.
     * ===================================================================== */
    if (!fat12_pronto()) {
        int n = blk_conta(), i2, giro;

        /* ! THE CD WITH THE SYSTEM, NOT THE FIRST ONE THAT READS (0.362). With
         * a second drive - an AHCI port next to the IDE one, as in QEMU with a
         * test disc - cd0 can be a data CD: the root went there, no
         * kernel.cfg, no base system, a shell that answered nothing. First
         * round: the CD holding /boot/kernel.cfg; second: any, as before. */
        for (giro = 0; giro < 2; giro++)
        for (i2 = 0; i2 < n; i2++) {
            const BlkDev *d = blk_get(i2);
            int mnt;

            if (d == NULL || d->tipo != BLK_TIPO_CDROM) continue;

            mnt = iso_mount(i2);
            if (mnt < 0) continue;
            if (giro == 0) {
                IsoDirEntry e;

                if (iso_stat(mnt, "/boot/kernel.cfg", &e) != 0) {
                    iso_umount(mnt);
                    continue;
                }
            }

            /* La root non si smonta mai: si rivendica il dispositivo. */
            blk_acquisisci(i2);

            g_posto[0]->m.tipo         = VFS_FS_ISO;
            g_posto[0]->m.mnt          = mnt;
            g_posto[0]->m.blkdev       = i2;
            /* ! SOLA LETTURA, e non e' una scelta: un ISO 9660 non si
             * scrive. Dichiararlo qui fa rifiutare ogni modifica con EROFS
             * PRIMA di toccare il filesystem, invece di lasciarla fallire
             * piu' in basso in un punto qualunque. */
            g_posto[0]->m.sola_lettura = 1;
            v_copia(g_posto[0]->m.dev, d->nome, BLK_NOME_MAX);

            klog(LOG_INFO, "VFS: root '/' su %s (ISO 9660, avvio da CD per "
                           "emulazione floppy)", g_posto[0]->m.dev);
            return;
        }

        klog(LOG_ERROR, "VFS: nessun floppy e nessun CD leggibile: la root "
                        "restera' vuota");
    }

    /* Montaggio 0: la root sul floppy, via fat12.c (punto 1). */
    g_posto[0]->m.tipo   = VFS_FS_FAT12FD;
    g_posto[0]->m.mnt    = -1;
    g_posto[0]->m.blkdev = -1;
    v_copia(g_posto[0]->m.dev, "fd0", BLK_NOME_MAX);

    klog(LOG_INFO, "VFS: root '/' sul floppy (fat12.c)");
}

int vfs_conta(void)
{
    int i, n = 0;
    for (i = 0; i < g_posti_n; i++) if (g_posto[i]->m.usato) n++;
    return n;
}

const VfsMount *vfs_get(int i)
{
    int k, n = 0;
    for (k = 0; k < g_posti_n; k++) {
        if (!g_posto[k]->m.usato) continue;
        if (n == i) return &g_posto[k]->m;
        n++;
    }
    return NULL;
}

static int vfs_readdir_nl(const char *abs, VfsDirEntry *out, uint32_t max,
                uint32_t *count, uint32_t start);

/* 1 if abs is a folder with nothing in it ("." and ".." don't count, nor
 * does anything else: a mount below it is content too). */
static int cartella_vuota(const char *abs)
{
    static VfsDirEntry v;            /* 270 bytes: not on the kernel stack.
                                      * Callers hold the VFS lock. */
    uint32_t n = 0, da = 0;

    for (;;) {
        if (vfs_readdir_nl(abs, &v, 1, &n, da) != 0) return 0;
        if (n == 0) return 1;
        if (!(v.nome[0] == '.' && (v.nome[1] == '\0' ||
              (v.nome[1] == '.' && v.nome[2] == '\0')))) return 0;
        da++;
    }
}

static int vfs_mount_nl(const char *dev, const char *punto, int sola_lettura)
{
    int        blkdev, slot = -1, i, mnt, chiesto = sola_lettura ? 1 : 0, copre = 0;
    VolumeInfo vi;
    VfsStat    st;

    if (dev == NULL || punto == NULL)  return ERR(EINVAL);
    if (punto[0] != '/')               return ERR(EINVAL);
    if (v_len(punto) >= VFS_PUNTO_MAX) return ERR(EINVAL);

    /* La root e' il floppy e resta tale (punto 1). */
    /* "/" si monta solo quando la radice e' il sistema di base: il disco
     * torna sopra (vfs_rimonta_radice, piu' sotto). */
    if (punto[1] == '\0' && !radice_e_base()) return ERR(EBUSY);

    /* Uno slash finale ("/disk/") darebbe un punto che non combacia mai
     * con se stesso: meglio rifiutarlo che accettarlo e non funzionare. */
    if (punto[1] != '\0' && punto[v_len(punto) - 1] == '/') return ERR(EINVAL);

    for (i = 0; i < g_posti_n; i++) {
        if (!g_posto[i]->m.usato) { if (slot < 0) slot = i; continue; }
        if (v_uguale(g_posto[i]->m.punto, punto) && !(i == 0 && punto[1] == '\0'))
            return ERR(EBUSY);
        if (v_uguale(g_posto[i]->m.dev,   dev))   return ERR(EBUSY);
    }
    if (slot < 0) slot = posto_libero(0);
    if (slot < 0) return ERR(ENOMEM);

    blkdev = blk_trova(dev);
    if (blkdev < 0) return ERR(ENOENT);

    /* Un supporto rimovibile va sondato PRIMA di guardarci dentro: finche'
     * nessuno lo chiede, la finestra di un lettore ottico e' di zero
     * settori e ogni lettura verrebbe respinta come "fuori finestra" —
     * cioe' un disco perfettamente valido risulterebbe non montabile.
     *
     * ENOMEDIUM e non EIO: "non c'e' il disco" e' una cosa che l'utente
     * puo' rimediare, "errore di I/O" no, e confonderle significa mandare
     * qualcuno a cercare un guasto che non c'e'. */
    {
        int s = blk_supporto(blkdev);
        if (s == 0)  return ERR(ENOMEDIUM);
        if (s <  0)  return ERR(EIO);
    }

    /* Il nome non deve esistere gia' (punto 4): montarci sopra
     * nasconderebbe dei file senza dirlo. Una cartella VUOTA invece non
     * nasconde niente (0.362): sul .253 qualcuno aveva fatto /cdrom, e il
     * CD dell'avvio veniva respinto con una riga rossa. Come su Linux ci si
     * monta sopra, e allo smontaggio la cartella torna com'era. */
    if (punto[1] != '\0' && vfs_stat_nl(punto, &st) == 0) {
        if (!st.is_dir || !cartella_vuota(punto)) {
            klog(LOG_ERROR, "VFS: '%s' esiste gia' e non e' una cartella vuota: "
                 "montaggio rifiutato", punto);
            return ERR(EEXIST);
        }
        copre = 1;
    }

    /* Anche la directory che lo conterra' deve esistere, altrimenti si
     * otterrebbe un /a/b raggiungibile senza che /a esista. */
    {
        char padre[VFS_PUNTO_MAX];
        uint32_t l = v_len(punto);
        while (l > 1 && punto[l - 1] != '/') l--;
        if (l > 1) l--;                     /* togli lo slash */
        for (i = 0; (uint32_t)i < l; i++) padre[i] = punto[i];
        padre[l] = '\0';
        if (l == 0) { padre[0] = '/'; padre[1] = '\0'; }

        if (!(padre[0] == '/' && padre[1] == '\0')) {
            if (vfs_stat_nl(padre, &st) != 0 || !st.is_dir) {
                klog(LOG_ERROR, "VFS: '%s' non esiste: montaggio rifiutato", padre);
                return ERR(ENOENT);
            }
        }
    }

    if (vol_identifica(blkdev, &vi) != 0) return ERR(EIO);
    if (vi.tipo != VOL_FS_FAT12 && vi.tipo != VOL_FS_FAT16 &&
        vi.tipo != VOL_FS_FAT32 && vi.tipo != VOL_FS_EXT2 &&
        vi.tipo != VOL_FS_ISO9660) {
        klog(LOG_ERROR, "VFS: '%s' non contiene un filesystem riconoscibile", dev);
        return ERR(EINVAL);
    }
    if (vi.incoerente) {
        klog(LOG_ERROR, "VFS: '%s': metadati incoerenti, montaggio rifiutato", dev);
        return ERR(EINVAL);
    }

    if (vi.tipo == VOL_FS_ISO9660) {
        mnt = iso_mount(blkdev);
        if (mnt < 0) return ERR(EIO);

        g_posto[slot]->m.tipo = VFS_FS_ISO;

        /* La sola lettura NON e' una scelta del montaggio: e' una
         * proprieta' del formato (vedi kernel/include/iso9660.h). Si
         * impone qui, cosi' `mount cd0 /cdrom` senza -r non consegna un
         * montaggio che accetta scritture per poi perderle. */
        sola_lettura = 1;
    } else if (vi.tipo == VOL_FS_EXT2) {
        int segnato = 0;

        /* ! IL SEGNO PRIMA DEL MONTAGGIO: il modulo legge il superblocco
         * montando, e da li' in poi e' suo. Se poi resta in sola lettura
         * (manca il modulo), allo smontaggio torna pulito. */
        if (!chiesto) segnato = e2_segna(blkdev, 0);
        mnt = ext2_mount_come(blkdev, chiesto);
        if (mnt < 0) {
            if (segnato) e2_segna(blkdev, 1);
            return ERR(EIO);
        }
        g_posto[slot]->segnato = (uint8_t)segnato;

        g_posto[slot]->m.tipo = VFS_FS_EXT2;
        /* Read-only until /dev/ext4.mod registers, and for features it
         * cannot write (kernel 0.263, kernel/fs/ext2.c valuta()). */
        if (ext2_sola_lettura(mnt)) sola_lettura = 1;
    } else {
        mnt = fat_mount(blkdev);
        if (mnt < 0) return ERR(EIO);

        g_posto[slot]->m.tipo = VFS_FS_FAT;
    }
    if (g_posto[slot]->m.tipo != VFS_FS_EXT2) g_posto[slot]->segnato = 0;

    /* Dichiara al livello a blocchi che questo dispositivo e' in uso: da
     * qui in poi blk_rescan() rifiutera' di rileggere la tabella del suo
     * disco. Vedi il commento in blk.h — e' il motivo per cui esiste il
     * contatore invece di una domanda al VFS. */
    blk_acquisisci(blkdev);

    g_posto[slot]->m.usato        = 1;
    v_copia(g_posto[slot]->m.punto, punto, VFS_PUNTO_MAX);
    g_posto[slot]->m.sola_lettura = sola_lettura ? 1 : 0;
    g_posto[slot]->ro_chiesto       = (uint8_t)chiesto;
    g_posto[slot]->m.mnt          = mnt;
    g_posto[slot]->m.blkdev       = blkdev;
    v_copia(g_posto[slot]->m.dev, dev, BLK_NOME_MAX);
    g_posto[slot]->sotto[0] = '\0';
    g_posto[slot]->copre    = (uint8_t)copre;

    /* ! IL DISCO TORNA SOPRA LA BASE (@RDBOOT passo 2). Montato in uno slot
     * qualunque, ora prende lo slot 0, quello della radice. I file aperti
     * attraverso la radice-base passano allo slot di /rdboot: e' lo stesso
     * volume e il loro `interno` e' gia' un percorso di quel volume, quindi
     * continuano a leggere quel che leggevano. */
    if (punto[1] == '\0') {
        int k;

        for (k = 0; k < (int)g_vfs_posti; k++)
            if (g_file_(k).usato && g_file_(k).im == 0) g_file_(k).im = g_base;
        blk_rilascia(g_posto[0]->m.blkdev);          /* la radice-base non c'e' piu' */
        g_posto[0]->m        = g_posto[slot]->m;
        g_posto[0]->ro_chiesto = g_posto[slot]->ro_chiesto;
        g_posto[0]->segnato    = g_posto[slot]->segnato;
        g_posto[slot]->segnato = 0;
        g_posto[0]->sotto[0]   = '\0';
        g_posto[0]->copre      = 0;
        g_posto[slot]->m.usato = 0;
        slot = 0;
        klog(LOG_WARN, "VFS: %s e' di nuovo la radice, sopra il sistema di base", dev);
    }

    if (g_posto[slot]->m.tipo == VFS_FS_ISO)
        klog(LOG_INFO, "VFS: montato %s su %s (ISO 9660%s, sola lettura): '%s'",
             dev, punto, iso_joliet(mnt) ? "/Joliet" : "", iso_etichetta(mnt));
    else if (g_posto[slot]->m.tipo == VFS_FS_EXT2)
        klog(LOG_INFO, "VFS: montato %s su %s (ext2, %s)", dev, punto,
             g_posto[slot]->m.sola_lettura ? "sola lettura" : "lettura/scrittura");
    else
        klog(LOG_INFO, "VFS: montato %s su %s (FAT%d, %s)",
             dev, punto, fat_tipo(mnt),
             g_posto[slot]->m.sola_lettura ? "sola lettura" : "lettura/scrittura");
    return 0;
}

static int vfs_umount_nl(const char *punto)
{
    if (v_uguale(punto, "/proc")) return ERR(EBUSY);

    int i, k;

    if (punto == NULL) return ERR(EINVAL);

    for (i = 0; i < g_posti_n; i++) {
        if (!g_posto[i]->m.usato) continue;
        if (!v_uguale(g_posto[i]->m.punto, punto)) continue;

        /* /rdboot e' il sistema di base: e' cio' che resta quando il disco
         * se ne va, e non se ne va lui. */
        if (i == g_base) return ERR(EBUSY);

        /* La radice si smonta solo se sotto c'e' il sistema di base, e non
         * se la radice E' gia' il sistema di base. */
        if (i == 0 && (g_base < 0 || radice_e_base())) return ERR(EBUSY);

        /* Un file ancora aperto su questo montaggio significa che qualcuno
         * ha in mano un handle che diventerebbe un riferimento a un
         * montaggio libero — cioe' letture da un volume diverso. */
        for (k = 0; k < (int)g_vfs_posti; k++) {
            if (g_file_(k).usato && g_file_(k).im == i) {
                /* say which one: without a name "in use" is a riddle */
                klog(LOG_WARN, "VFS: %s occupato, aperto %s (%u riferimenti)",
                     punto, g_file_(k).interno, (unsigned)g_file_(k).rif);
                return ERR(EBUSY);
            }
        }

        if      (g_posto[i]->m.tipo == VFS_FS_ISO)  iso_umount (g_posto[i]->m.mnt);
        else if (g_posto[i]->m.tipo == VFS_FS_EXT2) ext2_umount(g_posto[i]->m.mnt);
        else                                   fat_umount (g_posto[i]->m.mnt);

        /* Smontato: il volume e' di nuovo coerente sul disco. */
        if (g_posto[i]->segnato) {
            if (e2_segna(g_posto[i]->m.blkdev, 1)) blk_flush(g_posto[i]->m.blkdev);
            g_posto[i]->segnato = 0;
        }

        if (g_posto[i]->m.blkdev >= 0) blk_rilascia(g_posto[i]->m.blkdev);
        g_posto[i]->m.usato = 0;
        klog(LOG_INFO, "VFS: smontato %s", punto);

        /* ! E LA RADICE TORNA IL SISTEMA DI BASE: il volume intero, con
         * /rdboot dentro, nello slot 0. Lo stesso montaggio di /rdboot (un
         * handle ext2 solo), visto da un'altra altezza. */
        if (i == 0) {
            g_posto[0]->m          = g_posto[g_base]->m;
            v_copia(g_posto[0]->m.punto, "/", VFS_PUNTO_MAX);
            g_posto[0]->ro_chiesto   = g_posto[g_base]->ro_chiesto;
            g_posto[0]->segnato      = 0;
            g_posto[0]->sotto[0]     = '\0';
            blk_acquisisci(g_posto[0]->m.blkdev);
            klog(LOG_WARN, "VFS: la radice e' il sistema di base (%s): il disco "
                           "di sistema si puo' modificare", g_posto[0]->m.dev);
        }
        return 0;
    }

    return ERR(ENOENT);
}

/* =============================================================================
 * Operazioni
 * ============================================================================= */

/* Vero se il percorso interno e' la radice del suo filesystem. */
static int e_radice(const char *interno)
{
    return interno[0] == '/' && interno[1] == '\0';
}

/* Come e_radice, ma vale anche per la cima di un sottoalbero montato:
 * /rdboot non si cancella ne' si rinomina, come la radice di un montaggio. */
static int e_radice_di(int im, const char *interno)
{
    return e_radice(interno) || (g_posto[im]->sotto[0] && v_uguale(interno, g_posto[im]->sotto));
}

/* Rilascia lo slot prenotato da vfs_open e riporta l'errore al chiamante.
 * Esiste perche' la prenotazione avviene PRIMA di parlare con il driver
 * (vedi il commento in vfs_open) e ogni uscita anticipata da li' in poi
 * deve disfarla: uno slot prenotato e mai liberato e' un descrittore
 * perso per sempre, e dopo 256 aperture fallite (VFS_MAX_OPEN, fino alla 0.282) non si apre
 * piu' niente. */
static int apri_fallito(int slot, int err)
{
    g_file_(slot).usato = 0;
    g_file_(slot).rif   = 0;
    return err;
}

/* =============================================================================
 * I FILE APERTI SEGUONO IL FILE, NON IL NOME (22 ottobre 2026)
 *
 * ! UN HANDLE QUI E' UN PERCORSO (`interno`), e ogni lettura cerca il file per
 * nome. Finche' nessuno toccava i nomi dei file aperti non si vedeva; ma il
 * caricatore ELF pagina SU RICHIESTA dal file del programma, che resta aperto
 * per tutta la sua vita (exe_handle), e netupdate aggiorna i programmi con
 * «rinomina il vecchio in .old, metti il nuovo al suo posto». Dopo lo scambio
 * le pagine che /bin/netupdate non aveva ancora letto arrivavano dal file
 * NUOVO, a offset di un altro binario: sul portatile ha stampato frasi che
 * nel sorgente non ci sono ed e' morto con un page fault a 0x35, in mezzo
 * alla riscrittura del settore di avvio.
 *
 * Le due regole sono quelle di Unix, ottenute senza inode:
 *
 *   - RINOMINARE un file aperto porta con se' i suoi handle (segui_rinomina),
 *     anche quelli dentro una directory rinominata;
 *
 *   - CANCELLARE un file aperto, o sovrascriverlo con una rinomina, non lo
 *     toglie subito: gli da' un nome nascosto nella stessa directory
 *     (nascondi_aperto) e lo cancella quando si chiude l'ultimo handle
 *     (vfs_close_nl). E' la «silly rename» di NFS.
 *
 * ! IL FLOPPY DI AVVIO (fat12.c) NE RESTA FUORI: i suoi handle sono del
 * driver, non percorsi, e non hanno il problema.
 * ============================================================================= */
static int stesso_file(int i, int im, const char *interno)
{
    return g_file_(i).usato && g_file_(i).im == im && v_uguale(g_file_(i).interno, interno);
}

/* =============================================================================
 * File locks (kernel 0.291, voce 38)
 *
 * ! UNTIL 0.290 THEY DID NOT EXIST: libc answered "free" to who asked and
 * "taken" to who took. Firefox's .parentlock and the locks of SQLite excluded
 * nobody, so a second Firefox started while the first was still closing, with
 * no window left to see, worked on the same databases.
 *
 * They are advisory and per owner, as POSIX has them: read and write do not
 * look here, a program that does not ask is not stopped, and an owner never
 * conflicts with itself.
 *
 * ! A LOCK KEEPS A HANDLE, NOT A PATH: `interno` of a handle follows renames
 * and the silly rename, so two handles are the same file at any moment by
 * comparing them (stesso_file). The handle stays valid because a program that
 * closes any descriptor of the file loses its locks on it (vfs_close_di), and
 * a slot that goes free takes along whatever still names it.
 *
 * The table doubles and is scanned: a file has few locks and few files have
 * any. Everything here is under the VFS lock.
 * ============================================================================= */
typedef struct {
    int         h;
    const void *chi;
    uint32_t    pid;
    uint64_t    da, a;
    int         tipo;
    int         fl;         /* 1 = of flock: they and fcntl's never meet (0.409) */
} VfsLuc;

static VfsLuc  *g_luc;
static uint32_t g_luc_n, g_luc_posti;

static int luc_stesso(int h, const VfsLuc *l)
{
    return stesso_file(l->h, g_file_(h).im, g_file_(h).interno);
}

static int luc_spazio(uint32_t quanti)
{
    uint32_t posti = g_luc_posti ? g_luc_posti : 16u;
    VfsLuc  *nuova;
    uint32_t i;

    while (g_luc_n + quanti > posti) posti *= 2u;
    if (posti == g_luc_posti) return 0;
    nuova = (VfsLuc *)kmalloc(posti * sizeof(VfsLuc));
    if (nuova == NULL) return ERR(ENOLCK);
    for (i = 0; i < g_luc_n; i++) nuova[i] = g_luc[i];
    if (g_luc != NULL) kfree(g_luc);
    g_luc       = nuova;
    g_luc_posti = posti;
    return 0;
}

static void luc_metti(int h, const void *chi, uint32_t pid, int tipo, uint64_t da, uint64_t a)
{
    VfsLuc *l = &g_luc[g_luc_n++];

    l->h = h; l->chi = chi; l->pid = pid; l->tipo = tipo; l->da = da; l->a = a;
    l->fl = 0;
}

/* the owner's locks on the file of h, in the bytes da..a: what stays outside
 * them is kept, so that leaving the middle of a lock makes two */
static void luc_togli(int h, const void *chi, uint64_t da, uint64_t a)
{
    uint32_t i = 0;

    while (i < g_luc_n) {
        VfsLuc v = g_luc[i];

        if (v.chi != chi || v.a < da || v.da > a || !luc_stesso(h, &v)) { i++; continue; }
        g_luc[i] = g_luc[--g_luc_n];
        if (v.da < da) luc_metti(v.h, chi, v.pid, v.tipo, v.da, da - 1);
        if (v.a > a)   luc_metti(v.h, chi, v.pid, v.tipo, a + 1, v.a);
    }
}

static const VfsLuc *luc_contro(int h, const void *chi, int tipo, uint64_t da, uint64_t a, int fl)
{
    uint32_t i;

    for (i = 0; i < g_luc_n; i++) {
        const VfsLuc *l = &g_luc[i];

        if (l->fl != fl || l->chi == chi || l->a < da || l->da > a) continue;
        if (tipo != F_WRLCK && l->tipo != F_WRLCK) continue;
        if (luc_stesso(h, l)) return l;
    }
    return NULL;
}

static int aperti_su(int im, const char *interno)
{
    int i, n = 0;

    for (i = 0; i < (int)g_vfs_posti; i++)
        if (stesso_file(i, im, interno)) n++;
    return n;
}

static void segui_rinomina(int im, const char *da, const char *a)
{
    uint32_t nd = v_len(da), na = v_len(a), resto;
    int      i;

    for (i = 0; i < (int)g_vfs_posti; i++) {
        char *p = g_file_(i).interno;

        if (!g_file_(i).usato || g_file_(i).im != im) continue;
        if (v_uguale(p, da)) {
            v_copia(p, a, VFS_PATH_MAX);
            continue;
        }
        /* Un file dentro la directory rinominata: cambia il prefisso. */
        {
            uint32_t k;

            for (k = 0; k < nd && p[k] == da[k]; k++) ;
            if (k != nd || p[nd] != '/') continue;
        }
        resto = v_len(p + nd);
        if (na + resto >= VFS_PATH_MAX) continue;   /* non ci sta: resta dov'era */
        {
            char nuovo[VFS_PATH_MAX];

            v_copia(nuovo, a, VFS_PATH_MAX);
            v_copia(nuovo + na, p + nd, VFS_PATH_MAX - na);
            v_copia(p, nuovo, VFS_PATH_MAX);
        }
    }
}

static int esiste_interno(int im, const char *interno)
{
    if (g_posto[im]->m.tipo == VFS_FS_PROC) {
        VfsStat st;
        return procfs_stat(interno, &st) == 0;
    }
    if (g_posto[im]->m.tipo == VFS_FS_EXT2) {
        Ext2DirEntry e;
        return ext2_stat(g_posto[im]->m.mnt, interno, &e) == 0;
    } else {
        FatDirEntry e;
        return fat_stat(g_posto[im]->m.mnt, interno, &e) == 0;
    }
}

/* ! IL NOME NASCOSTO E' 8.3 («~EXV0001.DEL»), perche' deve valere anche su
 * FAT. Resta nella STESSA directory: e' una rinomina, i blocchi non si
 * muovono. Se la macchina si spegne prima della chiusura, il file resta li'
 * con quel nome: occupa spazio ma non fa danni, e si riconosce. */
static int nascondi_aperto(int im, const char *interno)
{
    static uint32_t prossimo = 1;
    char     nascosto[VFS_PATH_MAX];
    uint32_t dir = 0, k, tentativi;
    int      i, r;

    for (k = 0; interno[k]; k++) if (interno[k] == '/') dir = k + 1;
    if (dir + 13 >= VFS_PATH_MAX) return ERR(EINVAL);

    for (tentativi = 0; tentativi < 10000; tentativi++) {
        uint32_t n = prossimo++ % 10000;

        for (k = 0; k < dir; k++) nascosto[k] = interno[k];
        nascosto[k++] = '~'; nascosto[k++] = 'E'; nascosto[k++] = 'X'; nascosto[k++] = 'V';
        nascosto[k++] = (char)('0' + n / 1000);
        nascosto[k++] = (char)('0' + n / 100 % 10);
        nascosto[k++] = (char)('0' + n / 10 % 10);
        nascosto[k++] = (char)('0' + n % 10);
        nascosto[k++] = '.'; nascosto[k++] = 'D'; nascosto[k++] = 'E'; nascosto[k++] = 'L';
        nascosto[k] = '\0';
        if (!esiste_interno(im, nascosto)) break;
    }
    if (tentativi == 10000) return ERR(EEXIST);

    if (g_posto[im]->m.tipo == VFS_FS_EXT2)
        r = ext2_rename(g_posto[im]->m.mnt, interno, nascosto);
    else
        r = fat_rename(g_posto[im]->m.mnt, interno, nascosto);
    if (r != 0) return ERR(EIO);

    for (i = 0; i < (int)g_vfs_posti; i++)
        if (stesso_file(i, im, interno)) {
            v_copia(g_file_(i).interno, nascosto, VFS_PATH_MAX);
            g_file_(i).orfano = 1;
        }
    klog(LOG_INFO, "VFS: %s e' aperto: resta come %s fino all'ultima chiusura",
         interno, nascosto);
    return 0;
}


/* =============================================================================
 * vfs_permesso — l'unico posto in cui si decide se qualcuno puo'
 *
 * `voluto` e' la somma dei bit classici: 4 leggere, 2 scrivere, 1 eseguire
 * (su una directory, ATTRAVERSARE).
 *
 * ! «root PASSA» STA SCRITTO QUI E IN NESSUN ALTRO POSTO. Sparso nei singoli
 * controlli sarebbe la cosa piu' facile da dimenticare in uno di essi — e un
 * controllo che dimentica root e' un sistema in cui l'amministratore non puo'
 * riparare niente.
 *
 * ! UN FILESYSTEM SENZA PROPRIETARI LASCIA PASSARE TUTTO, e non e' una falla:
 * su FAT e su ISO 9660 il proprietario non esiste, `modo` vale 0, e non c'e'
 * niente su cui decidere. Rifiutare li' vorrebbe dire rendere illeggibile un
 * floppy; fingere un proprietario vorrebbe dire decidere in base a un dato
 * inventato. Si dice la verita': su quei volumi chiunque puo' fare tutto.
 *
 * ! E I TRE GRUPPI SI GUARDANO IN ORDINE, SENZA RIPIEGARE. Se il file e' mio e
 * i miei bit dicono di no, la risposta e' no — non si prova con «gli altri»
 * sperando che siano piu' larghi. E' la regola di Unix, e la ragione e' che
 * altrimenti togliersi un permesso non servirebbe a niente.
 * ============================================================================= */
#define P_LEGGI     4u
#define P_SCRIVI    2u
#define P_ESEGUI    1u

/* the group's bits are for the supplementary groups too (0.404) */
static int gruppo_mio(uint32_t gid)
{
    Process *p = proc_get_current();
    return p ? gruppi_dentro(p, gid) : gid == 0;
}

static int vfs_permesso(const VfsStat *st, uint32_t voluto)
{
    uint32_t uid = vfs_uid_corrente();
    uint32_t bit;

    if (uid == 0) return 1;
    if (st->modo == 0) return 1;

    if (st->uid == uid)                     bit = ((uint32_t)st->modo >> 6) & 7u;
    else if (gruppo_mio(st->gid))           bit = ((uint32_t)st->modo >> 3) & 7u;
    else                                    bit = (uint32_t)st->modo & 7u;

    return (bit & voluto) == voluto;
}

/* Il permesso su un PERCORSO. Rende 1 se si puo', 0 se no; un percorso che non
 * esiste rende 1 — a dire che non c'e' non e' compito di questa funzione, e
 * rispondere «no» qui trasformerebbe un ENOENT in un EACCES, cioe' un «non
 * c'e'» in un «non ti dico se c'e'». */
/* =============================================================================
 * cammino_ok — x on EVERY directory of the path, not only on the last one
 *
 * ! UNTIL 0.354 ONLY THE FINAL FILE WAS LOOKED AT (voce 111, measured on the
 * .253): in /root/privata 0700 any user listed, stat-ed, read a 0644 file and
 * cd-ed. On Unix a 0700 folder is a wall for everything below it; a 0644 file
 * inside is "readable" only by whoever can get there.
 *
 * "/a/b/c" checks "/", "/a", "/a/b". A missing or non-directory piece answers
 * 1: ENOENT and ENOTDIR are said later by whoever does the job, as for
 * permesso_su. Root and the volumes without owners (modo 0) pass in
 * vfs_permesso; root does not even pay the stats.
 * ============================================================================= */
static int cammino_ok(const char *abs)
{
    char     p[VFS_PATH_MAX];
    VfsStat  st;
    uint32_t i, n;

    if (vfs_uid_corrente() == 0) return 1;
    if (abs == NULL || abs[0] != '/') return 1;
    n = v_len(abs);
    if (n >= VFS_PATH_MAX) n = VFS_PATH_MAX - 1;

    for (i = 0; i < n; i++) {
        if (abs[i] != '/') continue;
        if (i > 0 && i == n - 1) break;           /* "/a/b/": nothing after it */
        if (i == 0) { p[0] = '/'; p[1] = '\0'; }
        else {
            uint32_t k;
            for (k = 0; k < i; k++) p[k] = abs[k];
            p[i] = '\0';
        }
        if (vfs_stat_nl(p, &st) != 0) return 1;
        if (!st.is_dir) return 1;
        if (!vfs_permesso(&st, P_ESEGUI)) return 0;
    }
    return 1;
}

/* ENOENT or ENOTDIR (0.404)? For a name that is not there: "file/x" goes
 * through something that is not a folder, and POSIX wants it said. From the
 * nearest folder up, so the usual case is one look. */
static int manca_nl(const char *abs)
{
    char    p[VFS_PATH_MAX];
    VfsStat st;
    int     i;

    if (abs == NULL || abs[0] != '/' || !cammino_ok(abs)) return ERR(ENOENT);
    v_copia(p, abs, VFS_PATH_MAX);
    for (i = (int)v_len(p); i > 1; ) {
        while (i > 1 && p[i - 1] != '/') i--;
        if (i > 1) i--;                         /* the slash itself */
        if (i <= 1) break;                      /* "/": a folder for sure */
        p[i] = '\0';
        if (vfs_stat_nl(p, &st) == 0) return st.is_dir ? ERR(ENOENT) : ERR(ENOTDIR);
    }
    return ERR(ENOENT);
}

static void padre_di(const char *abs, char *p);

/* A file that could not be made: EIO only when its folder is there. "file/x"
 * and a missing folder were "I/O error" too, and people checked the disk. */
static int crea_errore(const char *abs)
{
    char    p[VFS_PATH_MAX];
    VfsStat st;

    padre_di(abs, p);
    if (vfs_stat_nl(p, &st) == 0) return st.is_dir ? ERR(EIO) : ERR(ENOTDIR);
    return manca_nl(abs);
}

static int permesso_su(const char *abs, uint32_t voluto)
{
    VfsStat st;

    if (!cammino_ok(abs)) return 0;
    if (vfs_stat_nl(abs, &st) != 0) return 1;
    return vfs_permesso(&st, voluto);
}

/* the folder that holds abs: "/a/b" -> "/a", "/a" -> "/" */
static void padre_di(const char *abs, char *p)
{
    int i;

    for (i = 0; abs[i] && i < VFS_PATH_MAX - 1; i++) p[i] = abs[i];
    p[i] = '\0';
    while (i > 1 && p[i - 1] != '/') i--;
    if (i > 1) i--;
    if (i == 0) i = 1;
    p[i] = '\0';
}

/* =============================================================================
 * appiccicoso_vieta — the sticky bit (01000) on a folder like /tmp
 *
 * Writing in a 1777 folder lets everybody create; WITHOUT this anybody also
 * deletes or renames away the files of the others (a socket, a lock, the
 * .pid of a server). With it only the owner of the file, the owner of the
 * folder and root take a name away. Linux answers EPERM.
 * ============================================================================= */
static int appiccicoso_vieta(const char *abs)
{
    char     p[VFS_PATH_MAX];
    VfsStat  sp, sf;
    uint32_t uid = vfs_uid_corrente();

    if (uid == 0) return 0;
    padre_di(abs, p);
    if (vfs_stat_nl(p, &sp) != 0 || !(sp.modo & 01000u)) return 0;
    if (vfs_stat_nl(abs, &sf) != 0) return 0;
    return sf.uid != uid && sp.uid != uid;
}

/* Il permesso sulla DIRECTORY che contiene `abs`. Creare, cancellare e
 * rinominare cambiano l'elenco della directory, non il file: il permesso che
 * conta e' quello di scrittura sul contenitore. E' anche la regola che
 * impedisce a un utente di cancellare i file di un altro. */
static int permesso_sul_padre(const char *abs, uint32_t voluto)
{
    char p[VFS_PATH_MAX];

    padre_di(abs, p);
    return permesso_su(p, voluto);
}

/* =============================================================================
 * apri_nl — il vero vfs_open, con in piu' UNA domanda: chi sta chiedendo?
 *
 * `autorita` a 1 vuol dire «non lo chiede nessuno, lo legge il kernel per se'»
 * e salta il controllo dei permessi. Serve a un caso solo: verificare una
 * password. `/boot/ombra` e' 0600 di root — e DEVE restare tale, o chiunque
 * potrebbe portarsi via le impronte e provarle con comodo — ma allora la
 * verifica non puo' avvenire nel processo di chi chiede, che non ha il diritto
 * di leggerlo. E' lo stesso motivo per cui su Unix `su` e' setuid: il confronto
 * lo fa qualcuno che il file lo puo' aprire.
 *
 * ! NON E' UN FLAG, E' UN'ALTRA FUNZIONE, e la differenza e' tutto. Un bit
 * dentro `flags` arriverebbe da `sys_open`, cioe' da un numero scelto
 * dall'utente: basterebbe indovinarlo per leggere le password. Cosi' invece
 * l'unico modo di ottenere l'autorita' e' chiamare un simbolo C che nessuna
 * syscall espone.
 *
 * ! E NON E' UNO STATO GLOBALE. Una variabile «adesso il kernel ha i poteri»
 * accesa e spenta attorno alla lettura varrebbe per TUTTI i processi finche'
 * e' accesa, e il VFS qui dentro puo' riscadenzare: un altro processo che
 * entrasse in quella finestra si troverebbe root senza averlo chiesto. Il
 * permesso viaggia come argomento, e finisce quando finisce la chiamata.
 * ============================================================================= */
/* A directory found by open: a descriptor if nothing asks to write or create
 * (see VfsFile.cartella), EISDIR otherwise. */
#define VFS_FLAG_SCRITTURA (O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND)
static int apri_cartella(int slot, uint32_t flags)
{
    if (flags & VFS_FLAG_SCRITTURA) return apri_fallito(slot, ERR(EISDIR));
    g_file_(slot).cartella = 1;
    return slot;
}

/* The permissions a new file gets (0.388): set by apri_segui and
 * modifica_segui under the lock, read by apri_nl and modifica under it. */
static uint32_t g_modo_crea = 0644u;

static int apri_nl(const char *abs, uint32_t flags, int autorita)
{
    char interno[VFS_PATH_MAX];
    int  im, slot = -1, i;

    if (abs == NULL) return ERR(EINVAL);

    im = instrada(abs, interno, sizeof(interno));
    if (im < 0) return ERR(ENOENT);

    /* EROFS PRIMA di toccare il filesystem (punto 5). */
    if (g_posto[im]->m.sola_lettura &&
        (flags & (O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND))) {
        return ERR(EROFS);
    }

    /* =====================================================================
     * ! E SUBITO DOPO, IL PERMESSO. L'ordine con EROFS non e' indifferente:
     * un volume in sola lettura e' una proprieta' del VOLUME e vale per
     * tutti, root compreso, mentre il permesso e' una proprieta' del FILE e
     * dipende da chi chiede. Dire prima quello che vale per tutti da' il
     * messaggio piu' utile.
     *
     * ! CREARE VUOL DIRE SCRIVERE NELLA DIRECTORY, non nel file — che ancora
     * non esiste. E' anche la regola che impedisce a un utente di lasciare
     * file dentro la directory di un altro.
     * ===================================================================== */
    {
        /* ! O_RDONLY | O_TRUNC ASKED ONLY TO READ, and emptied the file
         * (0.330, analisi voce 46); O_RDWR asked only to write. Reading
         * unless write-only, writing whenever the file can change. */
        uint32_t voluto = 0;

        if ((flags & 3u) != O_WRONLY) voluto |= P_LEGGI;
        if (flags & (O_WRONLY | O_RDWR | O_TRUNC | O_APPEND)) voluto |= P_SCRIVI;

        if (!autorita) {
            if ((flags & O_CREAT) && !permesso_sul_padre(abs, P_SCRIVI | P_ESEGUI))
                return ERR(EACCES);

            if (!permesso_su(abs, voluto))
                return ERR(EACCES);
        }
    }

    for (i = 0; i < (int)g_vfs_posti; i++) {
        if (!g_file_(i).usato) { slot = i; break; }
    }
    if (slot < 0) {                       /* all taken: one more block */
        slot = (int)g_vfs_posti;
        if (vfs_blocco_in_piu() != 0) return ERR(EMFILE);
    }

    /* ! LO SLOT SI PRENOTA QUI, non a fine funzione.
     *
     * Ogni ramo qui sotto parla con un driver, e i driver di EX-OS
     * stanno in ring3: una lettura di directory e' un messaggio IPC e
     * quindi un punto di riscadenzamento. Marcando `usato` solo alla
     * fine, fra la scelta dello slot e il suo riempimento c'e' una
     * finestra in cui un ALTRO processo entra qui, trova lo stesso slot
     * ancora libero e lo prende: due handle diversi, lo stesso slot, e
     * chi arriva secondo sovrascrive il file del primo.
     *
     * Non e' teoria: e' il guasto per cui un programma che leggeva un
     * proprio file temporaneo si e' ritrovato a leggere il binario ELF
     * che un'altra console stava caricando nello stesso istante —
     * fseek(SEEK_END) rispondeva la dimensione dell'ELF e fgetc()
     * ritornava 0x7F. L'altra meta' del danno la vedeva il caricatore,
     * che al primo close() del vicino si trovava l'handle chiuso sotto i
     * piedi ("impossibile leggere program headers").
     *
     * Il campo `im` e `interno` vanno riempiti insieme a `usato`, perche'
     * chi scorre la tabella (vfs_umount, che cerca file aperti su un
     * montaggio) guarda esattamente quei due campi e ha il diritto di
     * trovarli coerenti. */
    g_file_(slot).usato = 1;
    g_file_(slot).rif   = 1;
    g_file_(slot).im    = im;
    g_file_(slot).h12   = -1;
    g_file_(slot).orfano = 0;
    g_file_(slot).cartella = 0;
    g_file_(slot).nuovo    = 0;
    g_file_(slot).scrivibile = (flags & 3u) != O_RDONLY;
    g_file_(slot).posiz.pos = 0;
    g_file_(slot).posiz.di  = 0;
    v_copia(g_file_(slot).interno, interno, VFS_PATH_MAX);

    if (g_posto[im]->m.tipo == VFS_FS_FAT12FD) {
        int h = fat12_open(interno, flags);
        if (h < 0) return apri_fallito(slot, ERR(ENOENT));
        g_file_(slot).h12 = h;
    } else if (g_posto[im]->m.tipo == VFS_FS_PROC) {
        VfsStat st;
        int     r = procfs_stat(interno, &st);

        if (r < 0) return apri_fallito(slot, r);
        if (st.is_dir) return apri_cartella(slot, flags);
    } else if (g_posto[im]->m.tipo == VFS_FS_ISO) {
        IsoDirEntry e;

        /* Nessun ramo O_CREAT: su ISO non si crea niente, e il montaggio
         * e' gia' stato dichiarato in sola lettura piu' sopra — quindi qui
         * ci si arriva solo in lettura. */
        if (iso_stat(g_posto[im]->m.mnt, interno, &e) != 0)
            return apri_fallito(slot, ERR(ENOENT));
        if (e.is_dir) return apri_cartella(slot, flags);
    } else if (g_posto[im]->m.tipo == VFS_FS_EXT2) {
        Ext2DirEntry e;

        if (ext2_stat(g_posto[im]->m.mnt, interno, &e) != 0) {
            if (!(flags & O_CREAT)) return apri_fallito(slot, ERR(ENOENT));
            {
                int r = ext2_create(g_posto[im]->m.mnt, interno,
                                    vfs_uid_corrente(), vfs_gid_corrente(), g_modo_crea);
                if (r == -2) return apri_fallito(slot, ERR(EEXIST));
                if (r != 0)  return apri_fallito(slot, crea_errore(abs));
                g_file_(slot).nuovo = 1;
            }
            if (ext2_stat(g_posto[im]->m.mnt, interno, &e) != 0)
                return apri_fallito(slot, ERR(EIO));
        } else if ((flags & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL)) {
            /* ! O_EXCL DID NOT EXIST (analisi voce 47): two programs both
             * "created" mysqld.pid. The file lock is held: test and create
             * are one step. */
            return apri_fallito(slot, ERR(EEXIST));
        } else if (e.is_dir) {
            /* before O_TRUNC: until 0.279 a directory opened with O_TRUNC
             * was truncated first and refused after */
            return apri_cartella(slot, flags);
        } else if (flags & O_TRUNC) {
            if (ext2_truncate(g_posto[im]->m.mnt, interno, 0) != 0)
                return apri_fallito(slot, ERR(EIO));
            g_file_(slot).nuovo = 2;
        }

        if (e.is_dir) return apri_cartella(slot, flags);
    } else {
        FatDirEntry e;

        if (fat_stat(g_posto[im]->m.mnt, interno, &e) != 0) {
            if (!(flags & O_CREAT)) return apri_fallito(slot, ERR(ENOENT));
            {
                int r = fat_create(g_posto[im]->m.mnt, interno);
                if (r == -2) return apri_fallito(slot, ERR(EEXIST));
                if (r != 0)  return apri_fallito(slot, crea_errore(abs));
                g_file_(slot).nuovo = 1;
            }
            if (fat_stat(g_posto[im]->m.mnt, interno, &e) != 0)
                return apri_fallito(slot, ERR(EIO));
        } else if ((flags & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL)) {
            /* ! O_EXCL DID NOT EXIST (analisi voce 47): two programs both
             * "created" mysqld.pid. The file lock is held: test and create
             * are one step. */
            return apri_fallito(slot, ERR(EEXIST));
        } else if (e.is_dir) {
            return apri_cartella(slot, flags);      /* before O_TRUNC, as ext2 */
        } else if (flags & O_TRUNC) {
            if (fat_truncate(g_posto[im]->m.mnt, interno, 0) != 0)
                return apri_fallito(slot, ERR(EIO));
            g_file_(slot).nuovo = 2;
        }

        if (e.is_dir) return apri_cartella(slot, flags);
    }

    return slot;
}

/* ! ONLY ext2/3/4 GO PAST 4 GB (0.408, listabug K10): the other drivers count
 * in 32 bits and their files end there. A position they cannot hold stops
 * here: past the end when reading, EFBIG when writing, never cut. */
#define VFS_FINO_4G 0xFFFFFFFFull

static int vfs_read_nl(int h, void *buf, uint32_t size, uint64_t offset)
{
    if (!VFS_H_VALIDO(h) || !g_file_(h).usato) return ERR(EBADF);
    if (g_file_(h).cartella) return ERR(EISDIR);   /* readdir reads directories */
    if (offset > VFS_FINO_4G && g_posto[g_file_(h).im]->m.tipo != VFS_FS_EXT2) return 0;

    if (g_posto[g_file_(h).im]->m.tipo == VFS_FS_FAT12FD)
        return fat12_read(g_file_(h).h12, buf, size, offset);

    if (g_posto[g_file_(h).im]->m.tipo == VFS_FS_PROC)
        return procfs_read(g_file_(h).interno, buf, size, offset);

    if (g_posto[g_file_(h).im]->m.tipo == VFS_FS_ISO)
        return iso_read(g_posto[g_file_(h).im]->m.mnt, g_file_(h).interno,
                        buf, size, offset);

    if (g_posto[g_file_(h).im]->m.tipo == VFS_FS_EXT2)
        return ext2_read(g_posto[g_file_(h).im]->m.mnt, g_file_(h).interno,
                         buf, size, offset);

    return fat_read(g_posto[g_file_(h).im]->m.mnt, g_file_(h).interno,
                    buf, size, offset);
}

/* `offset` viene dal descrittore del processo. fat12.c non lo usa: tiene
 * la propria posizione interna nell'handle, e cambiarlo qui vorrebbe dire
 * toccare il driver del floppy — proprio quello che non si vuole toccare.
 * fat.c invece e' senza stato per file e l'offset gli serve. */
static int vfs_write_nl(int h, const void *buf, uint32_t size, uint64_t offset)
{
    int im;

    if (!VFS_H_VALIDO(h) || !g_file_(h).usato) return ERR(EBADF);
    if (g_file_(h).cartella) return ERR(EBADF);    /* opened read-only, always */
    im = g_file_(h).im;
    if (g_posto[im]->m.sola_lettura) return ERR(EROFS);

    /* Ridondante finche' il montaggio ISO resta in sola lettura per
     * forza — ed e' li' apposta: senza, un montaggio ISO che per un
     * difetto arrivasse qui con sola_lettura a 0 finirebbe nel ramo FAT
     * per esclusione, cioe' scriverebbe su un volume ottico attraverso il
     * driver sbagliato. */
    if (g_posto[im]->m.tipo == VFS_FS_ISO || g_posto[im]->m.tipo == VFS_FS_PROC) return ERR(EROFS);

    if (g_posto[im]->m.tipo != VFS_FS_EXT2) {
        if (size != 0 && offset >= VFS_FINO_4G) return ERR(EFBIG);
        if (size > VFS_FINO_4G - offset) size = (uint32_t)(VFS_FINO_4G - offset);
    }

    if (g_posto[im]->m.tipo == VFS_FS_FAT12FD)
        return fat12_write(g_file_(h).h12, buf, size, offset);

    if (g_posto[im]->m.tipo == VFS_FS_EXT2) {
        int n = ext2_write(g_posto[im]->m.mnt, g_file_(h).interno, buf, size, offset);
        return (n == ERR(EFBIG)) ? n : (n < 0) ? ERR(EIO) : n;
    }

    {
        int n = fat_write(g_posto[im]->m.mnt, g_file_(h).interno, buf, size, offset);
        return (n < 0) ? ERR(EIO) : n;
    }
}

static int vfs_close_nl(int h)
{
    if (!VFS_H_VALIDO(h) || !g_file_(h).usato) return ERR(EBADF);

    /* Il file si chiude davvero quando se ne va l'ULTIMO descrittore.
     * Finche' ne resta uno, questa close() e' solo la rinuncia di chi la
     * chiama: il driver non ne sa niente e lo slot non torna libero. */
    if (g_file_(h).rif > 1) {
        g_file_(h).rif--;
        return 0;
    }

    if (g_posto[g_file_(h).im]->m.tipo == VFS_FS_FAT12FD)
        fat12_close(g_file_(h).h12);

    /* ext2 keeps blocks set aside for a file being appended to, and the
     * superblock's counters, until the file is closed (0.264). */
    if (g_posto[g_file_(h).im]->m.tipo == VFS_FS_EXT2)
        ext2_chiudi(g_posto[g_file_(h).im]->m.mnt);

    /* the last reference: no lock may go on naming this slot */
    {
        uint32_t i = 0;

        while (i < g_luc_n) {
            if (g_luc[i].h == h) g_luc[i] = g_luc[--g_luc_n];
            else i++;
        }
    }

    g_file_(h).usato = 0;
    g_file_(h).rif   = 0;

    /* Cancellato mentre era aperto (nascondi_aperto): se questo era l'ultimo
     * handle sul file, adesso se ne va davvero. */
    if (g_file_(h).orfano) {
        int im = g_file_(h).im;

        g_file_(h).orfano = 0;
        if (aperti_su(im, g_file_(h).interno) == 0) {
            if (g_posto[im]->m.tipo == VFS_FS_EXT2)
                ext2_unlink(g_posto[im]->m.mnt, g_file_(h).interno);
            else
                fat_unlink(g_posto[im]->m.mnt, g_file_(h).interno);
        }
    }
    return 0;
}

/* Un descrittore in piu' sullo stesso file. Ritorna `h`, o EBADF. */
static int vfs_dup_nl(int h)
{
    if (!VFS_H_VALIDO(h) || !g_file_(h).usato) return ERR(EBADF);
    if (g_file_(h).rif == 0xFFFF) return ERR(EMFILE);

    g_file_(h).rif++;
    return h;
}

/* Il corpo di vfs_stat, a partire da un montaggio e da un percorso GIA'
 * instradato. Esiste separato perche' lo usano in due — vfs_stat, che
 * parte da un percorso, e vfs_fstat, che parte da un handle — e due copie
 * della stessa scelta di driver sarebbero due copie da tenere allineate
 * ogni volta che si aggiunge un filesystem. */
/* =============================================================================
 * L'IDENTITA' DI UN FILE — perche' non poteva restare zero
 *
 * `ident` risponde a una domanda sola: due percorsi diversi indicano lo
 * stesso oggetto? Fino ad agosto 2026 la risposta era «zero», per tutti,
 * con una motivazione scritta e in apparenza prudente: un numero di
 * cluster ha senso solo dentro una FAT, e inventarne uno sarebbe peggio
 * che non darlo.
 *
 * ! NON ERA PRUDENTE, ERA UNA RISPOSTA SBAGLIATA DETTA CON SICUREZZA.
 * Chi legge stat() non trova un campo «assente»: trova un numero, e il
 * numero diceva che OGNI file del sistema e' lo stesso file. Il conto
 * l'ha pagato GCC. Il suo remove_duplicates() confronta st_dev/st_ino per
 * togliere dalla lista degli include le directory ripetute — un percorso
 * puo' arrivarci due volte per strade diverse — e con st_ino tutti uguali
 * ha concluso che le sue SEI directory di ricerca erano una sola:
 *
 *     ignoring duplicate directory ".../i386-exos/include"
 *     #include <...> search starts here:
 *      /cdrom/exos/lib/gcc/i386-exos/17.0.0/include
 *     End of search list.
 *
 * Ne ha tenuta una — quella con gli header del compilatore — e buttata
 * proprio quella con la libc. `#include <stdio.h>` rispondeva «file o
 * directory inesistente» con stdio.h presente e leggibile due directory
 * piu' in la'.
 *
 * La composizione: il montaggio nei quattro bit alti, l'identificatore
 * del filesystem negli altri ventotto. Cosi' il numero e' unico in tutto
 * il sistema e non solo dentro un volume — due file sullo stesso inode di
 * due dischi diversi non si confondono, e non serve un st_dev separato
 * che vorrebbe dire allargare Stat e ricostruire ogni binario.
 *
 * Ogni driver ce l'ha gia', un numero buono: ext2 l'inode, ISO 9660
 * l'extent (i file sono contigui, quindi il primo blocco identifica), FAT
 * il primo cluster.
 *
 * ! IL +1 SERVE ALLE RADICI. Un punto di montaggio non ha una voce di
 * directory da interrogare, quindi prende lo zero del proprio volume; con
 * gli altri traslati di uno, nessun file puo' finirci sopra — e su FAT un
 * file VUOTO ha davvero primo cluster 0.
 *
 * ! IL LIMITE, detto: su FAT due file vuoti hanno lo stesso primo
 * cluster e quindi la stessa identita'. Per le DIRECTORY — l'unico caso
 * che a qualcuno interessi davvero — non succede: una directory FAT ha
 * sempre almeno il cluster di "." e "..". Su ext2 e ISO l'identita' e'
 * esatta anche per i file.
 * ============================================================================= */
#define VFS_IDENT(im, n)   ((((uint32_t)(im) & 0xFu) << 28) | \
                            ((uint32_t)(n) & 0x0FFFFFFFu))

/* (0.339) A FAT date and time (VfsStat.data/ora) as seconds from 1970 on
 * the same clock, no zone; 0 stays 0, "not known". */
static int64_t secondi_da_fat(uint16_t data, uint16_t ora)
{
    int32_t a = 1980 + ((data >> 9) & 0x7F), m = (data >> 5) & 0x0F, g = data & 0x1F;
    int32_t era, yoe, doy, doe;

    if (data == 0) return 0;
    if (m < 1 || m > 12) m = 1;
    if (g < 1 || g > 31) g = 1;
    a  -= m <= 2;
    era = a / 400;                              /* a >= 1979: never negative */
    yoe = a - era * 400;
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + g - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)(era * 146097 + doe - 719468) * 86400
         + ((ora >> 11) & 0x1F) * 3600 + ((ora >> 5) & 0x3F) * 60 + (ora & 0x1F) * 2;
}

static int stat_interno_fs(int im, const char *interno, VfsStat *st);

/* What every branch below leaves to the default: one link, and the Unix
 * times from the FAT date where the volume keeps only that. */
static int stat_interno(int im, const char *interno, VfsStat *st)
{
    int r = stat_interno_fs(im, interno, st);

    if (r == 0) {
        if (st->nlink == 0) st->nlink = 1;
        /* (0.340) FAT and the floppy keep local time, as DOS and Windows:
         * UTC through the zone of the kernel (rtc.c). */
        if (st->mtime == 0 && st->data != 0)
            st->mtime = rtc_utc_da_locale(secondi_da_fat(st->data, st->ora));
        if (st->atime == 0) st->atime = st->mtime;
        if (st->ctime == 0) st->ctime = st->mtime;
    }
    return r;
}

static int stat_interno_fs(int im, const char *interno, VfsStat *st)
{
    /* =========================================================================
     * ! SI AZZERA TUTTO PRIMA, E NON E' PRUDENZA GENERICA.
     *
     * Ogni ramo qui sotto riempie i campi che il SUO filesystem conosce, e
     * lascia stare gli altri. Fino al 19 agosto `modo`, `uid` e `gid` li
     * scriveva solo il ramo ext2 (e il FAT generico, a zero): sul floppy
     * FAT12, su ISO 9660 e sulla RADICE restavano quelli che c'erano nello
     * stack del chiamante — cioe' spazzatura.
     *
     * ! E NON ERA UN DIFETTO DI SOLA ESTETICA. `vfs_permesso()` decide con
     * `st->modo`: zero vuol dire «questo volume non ha proprietari, passa»,
     * qualunque altra cosa vuol dire «guarda i bit». Con `modo` casuale, il
     * permesso di leggere un file su un CD o su un floppy si decideva in base
     * a memoria non inizializzata — a volte si', a volte no, senza che niente
     * lo facesse notare.
     *
     * Si e' visto scrivendo `ls -l`: su un CD mostrava permessi diversi per
     * ogni file e proprietari con numeri a cinque cifre.
     *
     * ! E LA RIPARAZIONE VA QUI, NON NEI DUE RAMI CHE MANCAVANO: azzerare
     * all'ingresso vuol dire che il PROSSIMO filesystem nasce giusto senza
     * che nessuno se lo ricordi.
     * ========================================================================= */
    if (st) {
        uint8_t *p = (uint8_t *)st;
        uint32_t i;

        for (i = 0; i < sizeof(VfsStat); i++) p[i] = 0;
    }

    /* La radice di un filesystem non ha una voce di directory da
     * interrogare: fat12_stat("/") e fat_stat("/") falliscono entrambe.
     * Vale per "/" e per ogni punto di montaggio. */
    if (e_radice(interno)) {
        st->dimensione   = 0;
        st->ident        = VFS_IDENT(im, 0);
        st->is_dir       = 1;
        st->sola_lettura = g_posto[im]->m.sola_lettura;
        /* La radice non ha una voce di directory, quindi non ha nemmeno
         * una data: zero, che vuol dire «non la so». */
        st->data = 0;
        st->ora  = 0;
        return 0;
    }

    if (g_posto[im]->m.tipo == VFS_FS_PROC) {
        return procfs_stat(interno, st);
    } else if (g_posto[im]->m.tipo == VFS_FS_FAT12FD) {
        Fat12Stat f;
        if (fat12_stat(interno, &f) != 0) return ERR(ENOENT);
        st->dimensione   = f.size;
        st->ident        = VFS_IDENT(im, (uint32_t)f.first_cluster + 1u);
        st->is_dir       = (f.attr & FAT12_ATTR_DIRECTORY) ? 1 : 0;
        st->sola_lettura = (f.attr & FAT12_ATTR_READONLY)  ? 1 : 0;
        st->data         = f.date;
        st->ora          = f.time;
    } else if (g_posto[im]->m.tipo == VFS_FS_ISO) {
        IsoDirEntry e;
        if (iso_stat(g_posto[im]->m.mnt, interno, &e) != 0) return ERR(ENOENT);
        st->dimensione   = e.dimensione;
        st->ident        = VFS_IDENT(im, e.extent + 1u);
        st->is_dir       = e.is_dir;
        st->sola_lettura = 1;
        st->data         = e.data;
        st->ora          = e.ora;
        /* the CD says its own zone, in quarter hours */
        if (e.data != 0) st->mtime = secondi_da_fat(e.data, e.ora) - (int64_t)e.fuso * 900;
    } else if (g_posto[im]->m.tipo == VFS_FS_EXT2) {
        Ext2DirEntry e;
        if (ext2_stat(g_posto[im]->m.mnt, interno, &e) != 0) return ERR(ENOENT);
        st->dimensione   = e.dimensione;
        st->ident        = VFS_IDENT(im, e.inode + 1u);
        st->is_dir       = e.is_dir;
        /* ! NOT ALWAYS 1 (0.259, 17 October 2026): every ext2 file was
         * reported read-only - from when ext2 was not written - so every
         * program saw files without write bits, and rustc refused to
         * link its own object files ("not writeable"). Read-only means
         * the volume is, or no one may write the inode. */
        st->sola_lettura = (g_posto[im]->m.sola_lettura || (e.modo & 0222u) == 0) ? 1 : 0;
        st->data         = e.data;
        st->ora          = e.ora;
        st->modo         = e.modo;
        st->uid          = e.uid;
        st->gid          = e.gid;
        st->nlink        = e.nlink;
        st->mtime        = e.mtime;
        st->atime        = e.atime;
        st->ctime        = e.ctime;
    } else {
        FatDirEntry e;
        if (fat_stat(g_posto[im]->m.mnt, interno, &e) != 0) return ERR(ENOENT);
        st->dimensione   = e.dimensione;
        st->ident        = VFS_IDENT(im, e.primo_cluster + 1u);
        st->is_dir       = e.is_dir;
        /* 0.259: the volume or the entry's FAT read-only attribute, as on
         * the floppy above - no longer always 1 (see the ext2 branch). */
        st->sola_lettura = (g_posto[im]->m.sola_lettura || (e.attributi & 0x01u)) ? 1 : 0;
        st->data         = e.data;
        st->ora          = e.ora;
        /* (0.373) the access date FAT keeps (a day, local): its midnight.
         * Until then atime was always the mtime. */
        if (e.data_accesso != 0)
            st->atime = rtc_utc_da_locale(secondi_da_fat(e.data_accesso, 0));

        /* ! SU FAT IL PROPRIETARIO NON ESISTE, e si dice la verita': tutto e'
         * di root con permessi pieni. Su quei volumi chiunque puo' fare tutto,
         * e inventare un proprietario finto vorrebbe dire che un controllo di
         * permesso deciderebbe in base a un dato che non c'e'. */
        st->modo = 0;
        st->uid  = 0;
        st->gid  = 0;
    }

    return 0;
}

/* =============================================================================
 * SOCKET NAMES UNDER /dev KEPT BY THE KERNEL (D55, 14 December 2026)
 *
 * gpm binds /dev/gpmctl. From the CD /dev is the ISO's, read-only, and bind
 * answered EROFS: no gpm, no GETMOUSE at the console. Linux never meets it,
 * its /dev is devtmpfs and always writable. Here the name lives in the
 * kernel instead (vfs_mknod on a read-only /dev): stat, lstat, access and
 * the folder's listing see a socket, unlink takes it away, as a file of
 * devtmpfs would. Only sockets, only directly under /dev, only when the
 * filesystem there refuses to write - on an installed disk nothing changes.
 * Called with the VFS lock held. No ceiling: the table grows.
 * ============================================================================= */
typedef struct {
    char     *percorso;            /* NULL = a free slot */
    uint16_t  modo, uid, gid;
    int64_t   tempo;
} Ombra;

static Ombra   *g_ombre;
static uint32_t g_ombre_n, g_ombre_posti;

/* "/dev/NAME", one level, no "." or ".." */
static int ombra_ammessa(const char *abs)
{
    const char *n;

    if (abs[0] != '/' || abs[1] != 'd' || abs[2] != 'e' || abs[3] != 'v' || abs[4] != '/') return 0;
    n = abs + 5;
    if (n[0] == '\0' || (n[0] == '.' && (n[1] == '\0' || (n[1] == '.' && n[2] == '\0')))) return 0;
    for (; *n; n++) if (*n == '/') return 0;
    return 1;
}

static int ombra_trova(const char *abs)
{
    uint32_t i;

    if (!ombra_ammessa(abs)) return -1;
    for (i = 0; i < g_ombre_n; i++)
        if (g_ombre[i].percorso && v_uguale(g_ombre[i].percorso, abs)) return (int)i;
    return -1;
}

static void ombra_stat(int k, int im, VfsStat *st)
{
    const Ombra *o = &g_ombre[k];
    uint8_t     *b = (uint8_t *)st;
    uint32_t     i;

    for (i = 0; i < sizeof(*st); i++) b[i] = 0;
    st->ident = VFS_IDENT(im < 0 ? 0 : im, 0x0FF00000u + (uint32_t)k);
    st->modo  = o->modo;
    st->uid   = o->uid;
    st->gid   = o->gid;
    st->nlink = 1;
    st->mtime = st->atime = st->ctime = o->tempo;
}

static int ombra_crea(const char *abs, uint32_t modo)
{
    uint32_t i, l = v_len(abs);
    char    *p;

    if (ombra_trova(abs) >= 0) return ERR(EEXIST);
    p = (char *)kmalloc(l + 1u);
    if (p == NULL) return ERR(ENOMEM);
    v_copia(p, abs, l + 1u);
    for (i = 0; i < g_ombre_n; i++) if (g_ombre[i].percorso == NULL) break;
    if (i == g_ombre_n) {
        if (g_ombre_n >= g_ombre_posti) {
            uint32_t posti = g_ombre_posti ? g_ombre_posti * 2u : 8u, j;
            Ombra   *t = (Ombra *)kmalloc(posti * sizeof(Ombra));

            if (t == NULL) { kfree(p); return ERR(ENOMEM); }
            for (j = 0; j < g_ombre_n; j++) t[j] = g_ombre[j];
            if (g_ombre) kfree(g_ombre);
            g_ombre = t; g_ombre_posti = posti;
        }
        g_ombre_n++;
    }
    g_ombre[i].percorso = p;
    g_ombre[i].modo     = (uint16_t)modo;
    g_ombre[i].uid      = (uint16_t)vfs_uid_corrente();
    g_ombre[i].gid      = (uint16_t)vfs_gid_corrente();
    g_ombre[i].tempo    = rtc_adesso_utc();
    return 0;
}

static int vfs_stat_nl(const char *abs, VfsStat *st)
{
    char interno[VFS_PATH_MAX];
    int  im, k;

    if (abs == NULL || st == NULL) return ERR(EINVAL);
    if (g_ombre_n && (k = ombra_trova(abs)) >= 0) {
        ombra_stat(k, instrada(abs, interno, sizeof(interno)), st);
        return 0;
    }

    im = instrada(abs, interno, sizeof(interno));
    if (im < 0) return ERR(ENOENT);

    return stat_interno(im, interno, st);
}

static int vfs_fstat_nl(int h, VfsStat *st)
{
    if (!VFS_H_VALIDO(h) || !g_file_(h).usato) return ERR(EBADF);
    if (st == NULL) return ERR(EINVAL);

    /* Il percorso interno e' quello con cui il file e' stato aperto, e il
     * montaggio quello su cui l'handle vive: nessuno dei due va
     * ricalcolato, o si rischierebbe di guardare un altro volume. */
    return stat_interno(g_file_(h).im, g_file_(h).interno, st);
}

static int vfs_readdir_nl(const char *abs, VfsDirEntry *out, uint32_t max,
                uint32_t *count, uint32_t start)
{
    char     interno[VFS_PATH_MAX];
    int      im, i;
    uint32_t scritti = 0, k_punti = 0, saltati = 0;

    if (abs == NULL || out == NULL || count == NULL || max == 0)
        return ERR(EINVAL);

    *count = 0;
    im = instrada(abs, interno, sizeof(interno));
    if (im < 0) return ERR(ENOENT);

    /* --- I punti di montaggio figli, in TESTA (punto 6) --- */
    for (i = 0; i < g_posti_n && scritti < max; i++) {
        const char *nome;

        if (!g_posto[i]->m.usato || i == im) continue;
        if (!e_figlio(g_posto[i]->m.punto, abs, &nome)) continue;
        /* Con la base come radice /rdboot e' gia' una directory vera della
         * radice: elencarla anche come montaggio la mostrerebbe due volte. */
        if (i == g_base && radice_e_base()) continue;
        /* Over a real empty folder: the filesystem lists that name itself,
         * patched below. Listing it here too = the same name twice. */
        if (g_posto[i]->copre) continue;

        k_punti++;
        if (saltati < start) { saltati++; continue; }

        v_copia(out[scritti].nome, nome, sizeof(out[scritti].nome));
        out[scritti].dimensione = 0;
        /* La RADICE del volume montato li' sopra, e la sua identita' e'
         * quella che stat_interno() da' a un punto di montaggio: lo zero
         * del proprio volume. Vedi il ! sul +1 accanto a VFS_IDENT. */
        out[scritti].ident      = VFS_IDENT(i, 0);
        out[scritti].is_dir     = 1;
        scritti++;
    }

    /* (D55) the socket names the kernel keeps in /dev, with the mounts */
    if (g_ombre_n && v_uguale(abs, "/dev")) {
        uint32_t k;

        for (k = 0; k < g_ombre_n && scritti < max; k++) {
            if (g_ombre[k].percorso == NULL) continue;
            k_punti++;
            if (saltati < start) { saltati++; continue; }
            v_copia(out[scritti].nome, g_ombre[k].percorso + 5, sizeof(out[scritti].nome));
            out[scritti].dimensione   = 0;
            out[scritti].ident        = VFS_IDENT(im, 0x0FF00000u + k);
            out[scritti].is_dir       = 0;
            out[scritti].collegamento = 0;
            scritti++;
        }
    }

    /* I montaggi gia' emessi (o saltati) non vanno richiesti al
     * filesystem: da qui in poi si conta a partire da start - k_punti. */
    {
        uint32_t s_fs = (start > k_punti) ? (start - k_punti) : 0;

        if (g_posto[im]->m.tipo == VFS_FS_PROC) {
            int n = procfs_readdir(interno, &out[scritti], max - scritti, s_fs);
            uint32_t j;

            if (n < 0) return n;
            for (j = 0; j < (uint32_t)n; j++)
                out[scritti + j].ident = VFS_IDENT(im, out[scritti + j].ident);
            scritti += (uint32_t)n;
        } else if (g_posto[im]->m.tipo == VFS_FS_FAT12FD) {
            while (scritti < max) {
                Fat12DirEntry tmp[8];
                uint32_t cap = max - scritti, n = 0, j;

                if (cap > 8) cap = 8;
                if (fat12_readdir_path(e_radice(interno) ? NULL : interno,
                                       tmp, cap, &n, s_fs) != 0) {
                    /* Se qualche punto di montaggio e' gia' stato scritto,
                     * la directory esiste comunque: non e' un errore. */
                    if (scritti == 0) return ERR(ENOENT);
                    break;
                }
                for (j = 0; j < n; j++) {
                    fat12_format_name(&tmp[j], out[scritti].nome);
                    out[scritti].dimensione = tmp[j].file_size;
                    out[scritti].ident      =
                        VFS_IDENT(im, (uint32_t)tmp[j].first_cluster + 1u);
                    out[scritti].is_dir =
                        (tmp[j].attr & FAT12_ATTR_DIRECTORY) ? 1 : 0;
                    scritti++;
                }
                s_fs += n;
                if (n < cap) break;
            }
        } else if (g_posto[im]->m.tipo == VFS_FS_ISO) {
            while (scritti < max) {
                IsoDirEntry tmp[4];        /* 4 e non 8: i nomi Joliet sono lunghi */
                uint32_t cap = max - scritti, j;
                int      n;

                if (cap > 4) cap = 4;
                n = iso_readdir(g_posto[im]->m.mnt, interno, tmp, cap, s_fs);
                if (n < 0) {
                    if (scritti == 0) return ERR(ENOENT);
                    break;
                }
                for (j = 0; j < (uint32_t)n; j++) {
                    v_copia(out[scritti].nome, tmp[j].nome,
                            sizeof(out[scritti].nome));
                    out[scritti].dimensione = tmp[j].dimensione;
                    out[scritti].ident      = VFS_IDENT(im, tmp[j].extent + 1u);
                    out[scritti].is_dir     = tmp[j].is_dir;
                    scritti++;
                }
                s_fs += (uint32_t)n;
                if ((uint32_t)n < cap) break;
            }
        } else if (g_posto[im]->m.tipo == VFS_FS_EXT2) {
            while (scritti < max) {
                Ext2DirEntry tmp[4];       /* 4 e non 8: le voci sono piu' grosse */
                uint32_t cap = max - scritti, j;
                int      n;

                if (cap > 4) cap = 4;
                n = ext2_readdir(g_posto[im]->m.mnt, interno, tmp, cap, s_fs);
                if (n < 0) {
                    if (scritti == 0) return ERR(ENOENT);
                    break;
                }
                for (j = 0; j < (uint32_t)n; j++) {
                    /* I nomi ext2 arrivano a 255 byte, VfsDirEntry ne
                     * tiene 16: v_copia tronca. E' una perdita vera, ed e'
                     * limitata dal formato della struttura che attraversa
                     * la syscall, non dal driver. */
                    v_copia(out[scritti].nome, tmp[j].nome,
                            sizeof(out[scritti].nome));
                    out[scritti].dimensione = tmp[j].dimensione;
                    out[scritti].ident      = VFS_IDENT(im, tmp[j].inode + 1u);
                    out[scritti].is_dir     = tmp[j].is_dir;
                    out[scritti].collegamento = (tmp[j].modo & 0xF000u) == 0xA000u;
                    scritti++;
                }
                s_fs += (uint32_t)n;
                if ((uint32_t)n < cap) break;
            }
        } else {
            while (scritti < max) {
                FatDirEntry tmp[8];
                uint32_t cap = max - scritti, j;
                int      n;

                if (cap > 8) cap = 8;
                n = fat_readdir(g_posto[im]->m.mnt, interno, tmp, cap, s_fs);
                if (n < 0) {
                    if (scritti == 0) return ERR(ENOENT);
                    break;
                }
                for (j = 0; j < (uint32_t)n; j++) {
                    v_copia(out[scritti].nome, tmp[j].nome,
                            sizeof(out[scritti].nome));
                    out[scritti].dimensione = tmp[j].dimensione;
                    out[scritti].ident      =
                        VFS_IDENT(im, tmp[j].primo_cluster + 1u);
                    out[scritti].is_dir     = tmp[j].is_dir;
                    scritti++;
                }
                s_fs += (uint32_t)n;
                if ((uint32_t)n < cap) break;
            }
        }
    }

    /* The real folder under a mount shows what is mounted on it: the same
     * identity stat() gives, the root of that volume. */
    {
        uint32_t j;
        char     corto[sizeof(out[0].nome)];
        int      fat = g_posto[im]->m.tipo == VFS_FS_FAT ||
                       g_posto[im]->m.tipo == VFS_FS_FAT12FD;

        for (i = 0; i < g_posti_n; i++) {
            const char *nome;

            if (!g_posto[i]->m.usato || !g_posto[i]->copre || i == im) continue;
            if (!e_figlio(g_posto[i]->m.punto, abs, &nome)) continue;
            v_copia(corto, nome, sizeof(corto));
            for (j = 0; j < scritti; j++) {
                /* FAT shows "X" for the x it finds: case doesn't count there */
                if (fat ? !v_uguale_ci(out[j].nome, corto)
                        : !v_uguale(out[j].nome, corto)) continue;
                out[j].ident      = VFS_IDENT(i, 0);
                out[j].is_dir     = 1;
                out[j].dimensione = 0;
            }
        }
    }

    *count = scritti;
    return 0;
}

/* Le tre operazioni di modifica hanno la stessa forma: instrada, respingi
 * se sola lettura, delega. */
static int modifica(const char *abs, int quale)
{
    char interno[VFS_PATH_MAX];
    int  im;

    if (abs == NULL) return ERR(EINVAL);

    /* ! mkdir OF WHAT IS ALREADY THERE IS EEXIST, BEFORE ANYTHING ELSE (voce
     * 131, 26/11/2026). It was EBUSY on the root of a mount, EROFS on a
     * read-only volume, EACCES with a parent one cannot write - the order of
     * the checks below. Linux answers EEXIST first (filename_create), and
     * every "create a folder with its parents" relies on it: it walks from
     * the top and goes on past EEXIST. Firefox's QuotaManager made
     * <profile>/storage that way, met EBUSY on /disk, gave up, and
     * localStorage and indexedDB said QuotaExceededError - "local storage
     * or cookies are still disabled" on the Firefox account's login. */
    if (quale == 0) {
        VfsStat st;

        if (vfs_stat_nl(abs, &st) == 0) return ERR(EEXIST);
    }

    im = instrada(abs, interno, sizeof(interno));
    if (im < 0) return ERR(ENOENT);
    if (g_posto[im]->m.sola_lettura) return ERR(EROFS);
    if (g_posto[im]->m.tipo == VFS_FS_ISO || g_posto[im]->m.tipo == VFS_FS_PROC) return ERR(EROFS);   /* vedi vfs_write */

    /* La radice di un montaggio non si crea ne' si cancella. */
    if (e_radice_di(im, interno)) return ERR(EBUSY);

    /* ! CREARE, CANCELLARE E FARE UNA DIRECTORY CAMBIANO L'ELENCO DEL PADRE,
     * non il file: il permesso che conta e' scrivere nel CONTENITORE. E' anche
     * la regola che impedisce a un utente di cancellare i file di un altro —
     * cancellare non richiede alcun permesso SUL FILE, e chi guardasse li'
     * lascerebbe cancellare a chiunque un file leggibile da tutti. */
    if (!permesso_sul_padre(abs, P_SCRIVI | P_ESEGUI)) return ERR(EACCES);
    if (quale != 0 && appiccicoso_vieta(abs)) return ERR(EPERM);

    /* =========================================================================
     * ! GLI ERRORI CHE UN PROGRAMMA DEVE POTER DISTINGUERE SI DECIDONO QUI
     * (29 settembre 2026), prima di chiedere al filesystem: ext2 rende -1 per
     * «il genitore non c'e'» come per un disco che non risponde, e il ramo
     * sotto ne faceva EIO. Un mkdir con il genitore mancante diceva «errore di
     * I/O», e create_dir_all della std di Rust — che su ENOENT crea il
     * genitore e riprova — si fermava li'. Lo stesso per cancellare un file
     * che non c'e'. Sono le risposte di POSIX, e valgono per FAT come per ext2.
     * ========================================================================= */
    {
        char    padre[VFS_PATH_MAX];
        VfsStat st;
        int     i;

        for (i = 0; abs[i] && i < VFS_PATH_MAX - 1; i++) padre[i] = abs[i];
        padre[i] = '\0';
        while (i > 1 && padre[i - 1] != '/') i--;
        if (i > 1) i--;
        if (i == 0) i = 1;
        padre[i] = '\0';

        if (vfs_stat_nl(padre, &st) != 0) return ERR(ENOENT);
        if (!st.is_dir)                   return ERR(ENOTDIR);
        if (quale != 0) {
            if (vfs_stat_nl(abs, &st) != 0) return ERR(ENOENT);
            if (quale == 1 && !st.is_dir)  return ERR(ENOTDIR);
            if (quale == 2 && st.is_dir)   return ERR(EISDIR);
        }
    }

    /* Un file aperto non si toglie da sotto chi lo usa: vedi nascondi_aperto. */
    if (quale == 2 && g_posto[im]->m.tipo != VFS_FS_FAT12FD && aperti_su(im, interno) > 0)
        return nascondi_aperto(im, interno);

    if (g_posto[im]->m.tipo == VFS_FS_FAT12FD) {
        if (quale == 0) return fat12_mkdir(interno);
        if (quale == 1) return fat12_rmdir(interno);
        return fat12_delete(interno);
    }

    /* ext2 usa la stessa convenzione di ritorni di fat.c — -2 per il caso
     * che il chiamante deve distinguere — proprio perche' questo blocco
     * possa essere identico invece che quasi identico. */
    if (g_posto[im]->m.tipo == VFS_FS_EXT2) {
        int r;
        if (quale == 0) {
            r = ext2_mkdir(g_posto[im]->m.mnt, interno,
                           vfs_uid_corrente(), vfs_gid_corrente(), g_modo_crea);
            if (r == -2) return ERR(EEXIST);
        } else if (quale == 1) {
            r = ext2_rmdir(g_posto[im]->m.mnt, interno);
            if (r == -2) return ERR(ENOTEMPTY);
        } else {
            r = ext2_unlink(g_posto[im]->m.mnt, interno);
        }
        return (r != 0) ? ERR(EIO) : 0;
    }

    /* fat.c distingue due casi con -2, e il chiamante deve poterli
     * distinguere anche lui: "esiste gia'" e "directory non vuota" sono
     * cose che l'utente puo' correggere, "errore" no. */
    {
        int r;
        if (quale == 0) {
            r = fat_mkdir(g_posto[im]->m.mnt, interno);
            if (r == -2) return ERR(EEXIST);
        } else if (quale == 1) {
            r = fat_rmdir(g_posto[im]->m.mnt, interno);
            if (r == -2) return ERR(ENOTEMPTY);
        } else {
            r = fat_unlink(g_posto[im]->m.mnt, interno);
        }
        return (r != 0) ? ERR(EIO) : 0;
    }
}

/* Le tre passano tutte da `modifica`, quindi il lucchetto sta qui e non
 * dentro: un solo punto da guardare per sapere che sono serializzate. */
/* (0.382) the folders on the way are followed, the last name is the link
 * itself: unlink of a link removes the link, not what it points to. */
static int modifica_segui_m(const char *abs, int quale, const char *chi, uint32_t ev,
                            uint32_t modo)
{
    char vero[VFS_PATH_MAX];
    int  r;

    fs_prendi_n(chi);
    g_modo_crea = modo;
    r = segui_nl(abs, vero, 0);
    if (r == 0 && (r = modifica(vero, quale)) == ERR(ENOENT)) r = manca_nl(vero);
    fs_rilascia();
    if (r == 0) inotify_avvisa(vero, ev);
    return r;
}
static int modifica_segui(const char *abs, int quale, const char *chi, uint32_t ev)
{
    return modifica_segui_m(abs, quale, chi, ev, 0755u);
}
int vfs_mkdir (const char *abs) { return modifica_segui(abs, 0, "mkdir", IN_CREATE | IN_ISDIR); }
int vfs_mkdir_modo(const char *abs, uint32_t modo)
{
    return modifica_segui_m(abs, 0, "mkdir", IN_CREATE | IN_ISDIR, modo & 07777u);
}
int vfs_rmdir (const char *abs) { return modifica_segui(abs, 1, "rmdir", IN_DELETE | IN_ISDIR); }
int vfs_unlink(const char *abs)
{
    int k;

    /* (D55) a socket name the kernel keeps under a read-only /dev: its
     * owner or root takes it away (/dev is root's 0755, as on Linux) */
    if (g_ombre_n) {
        fs_prendi_n("unlink");
        if ((k = ombra_trova(abs)) >= 0) {
            uint32_t uid = vfs_uid_corrente();
            int      r   = 0;

            if (uid != 0 && uid != g_ombre[k].uid) r = ERR(EACCES);
            else { kfree(g_ombre[k].percorso); g_ombre[k].percorso = NULL; }
            fs_rilascia();
            if (r == 0) inotify_avvisa(abs, IN_DELETE);
            return r;
        }
        fs_rilascia();
    }
    return modifica_segui(abs, 2, "unlink", IN_DELETE);
}

/* =============================================================================
 * vfs_rename — cambia il NOME di un file senza spostarne i dati
 *
 * ! SOLO NELLA STESSA DIRECTORY E NELLO STESSO MONTAGGIO. Tutto il resto
 * e' ENOSYS, dichiarato: attraversare un montaggio non e' una rinomina, e'
 * una copia seguita da una cancellazione — cioe' un'altra operazione, con
 * un altro costo e un altro modo di fallire. Farla passare per rinomina
 * darebbe a chi chiama la garanzia sbagliata.
 *
 * ! E LA GARANZIA E' PROPRIO IL PUNTO: I DATI NON SI SPOSTANO. Si
 * riscrive la voce di directory, i blocchi restano dove sono. E' cio' che
 * permette a `install` di scrivere il kernel con un nome temporaneo,
 * chiedere al kernel se e' mappabile in un solo tratto, e solo allora
 * dargli il nome definitivo — sapendo che la mappa appena verificata vale
 * ancora. La rename() che copia e cancella non lo permette: ricopiando
 * rifarebbe l'allocazione, e la verifica non varrebbe piu' niente.
 *
 * ! LA DESTINAZIONE SI SOSTITUISCE, COME SU POSIX — e fino alla 0.184 no.
 * Qui c'era scritto che sostituire vuol dire cancellare un file «che l'utente
 * non ha nominato come vittima», e che chi vuole sostituire cancella prima.
 * Sono cadute tutt'e due:
 *
 *   - l'utente LO HA nominato: e' la destinazione. E' cio' che rename
 *     significa, e ogni programma scritto altrove lo da' per scontato;
 *
 *   - «cancella prima» NON e' equivalente, ed e' il punto che conta. Lo
 *     schema con cui si salva un file senza rischiare di perderlo e' uno
 *     solo: scrivi accanto, poi SCAMBIA. Se lo scambio non sostituisce,
 *     bisogna cancellare prima — e fra la cancellazione e lo scambio il file
 *     NON ESISTE. Chi arriva li' in mezzo non trova niente.
 *
 * ! E QUI DENTRO LA FINESTRA NON C'E', che e' la ragione per cui la
 * sostituzione va fatta nel kernel e non lasciata a chi chiama. vfs_rename
 * tiene il lucchetto del filesystem per tutta l'operazione: nessun altro
 * processo puo' vedere lo stato intermedio. In spazio utente quella garanzia
 * non si puo' avere, per quanto attenti si sia.
 *
 * Il difetto che l'ha fatto emergere: il program manager salvava l'elenco
 * delle applicazioni con scrivi-accanto-e-scambia, e su un sistema installato
 * falliva SEMPRE — l'elenco c'e' per definizione, quindi lo scambio trovava
 * sempre la destinazione occupata.
 *
 * ! LE REGOLE SUI TIPI SONO QUELLE DI POSIX, e non sono pignoleria: una
 * directory sostituita da un file lascerebbe i suoi figli senza padre, cioe'
 * blocchi occupati e irraggiungibili. Una directory si sostituisce solo con
 * una directory, e solo se e' VUOTA.
 *
 * ! E RINOMINARE UN FILE SU SE STESSO NON FA NIENTE, come dice POSIX. Senza
 * questo controllo la sostituzione lo CANCELLEREBBE prima di rinominarlo:
 * `rename("x", "x")` distruggerebbe x. E' il caso che sembra assurdo finche'
 * non lo scrive un programma che costruisce i due nomi separatamente.
 *
 * ! fat12.c (il floppy di avvio) NON ce l'ha, ed e' voluto: e' la strada
 * collaudata che non si tocca senza una ragione forte, e li' la rinomina
 * non serve a nessuno. Vedi la stessa scelta per vfs_truncate.
 * ============================================================================= */
static int vfs_rename_nl(const char *da, const char *a)
{
    char int_da[VFS_PATH_MAX], int_a[VFS_PATH_MAX];
    int  im_da, im_a, r;

    /* ! DUE PADRI, DUE PERMESSI. Rinominare toglie una voce da una directory e
     * ne mette una in un'altra: chiederne uno solo lascerebbe spostare un file
     * DENTRO la directory di un altro utente, o FUORI dalla sua. Sono due
     * scritture, e vanno permesse tutt'e due.
     *
     * ! E SI CONTROLLA PRIMA DI TUTTO IL RESTO, prima ancora di sapere se i
     * percorsi esistono: un controllo fatto a meta' operazione lascerebbe il
     * primo padre gia' modificato. */
    if (da == NULL || a == NULL) return ERR(EINVAL);
    if (!permesso_sul_padre(da, P_SCRIVI | P_ESEGUI) ||
        !permesso_sul_padre(a,  P_SCRIVI | P_ESEGUI)) return ERR(EACCES);
    if (appiccicoso_vieta(da) || appiccicoso_vieta(a)) return ERR(EPERM);

    if (da == NULL || a == NULL) return ERR(EINVAL);

    im_da = instrada(da, int_da, sizeof(int_da));
    im_a  = instrada(a,  int_a,  sizeof(int_a));
    if (im_da < 0 || im_a < 0) return ERR(ENOENT);

    /* Due montaggi diversi: non e' una rinomina. */
    if (im_da != im_a) return ERR(ENOSYS);

    if (g_posto[im_da]->m.sola_lettura)          return ERR(EROFS);
    if (g_posto[im_da]->m.tipo == VFS_FS_ISO || g_posto[im_da]->m.tipo == VFS_FS_PROC)    return ERR(EROFS);
    if (e_radice_di(im_da, int_da) || e_radice_di(im_a, int_a)) return ERR(EBUSY);

    /* =====================================================================
     * La destinazione: si toglie di mezzo, con le regole di POSIX.
     * Vedi il commento in cima per il perche' si fa QUI e non in chi chiama.
     * ===================================================================== */
    {
        VfsStat st_a, st_da;

        /* Stesso nome: non si fa niente e si dice che e' andata bene. Il
         * confronto e' sul percorso INTERNO, cioe' dopo l'instradamento:
         * due percorsi scritti diversi possono essere lo stesso file. */
        if (v_uguale(int_da, int_a)) return 0;

        if (vfs_stat_nl(a, &st_a) == 0) {
            if (vfs_stat_nl(da, &st_da) != 0) return ERR(ENOENT);

            if (st_a.is_dir && !st_da.is_dir)  return ERR(EISDIR);
            if (!st_a.is_dir && st_da.is_dir)  return ERR(ENOTDIR);

            /* modifica(a, 1) e' rmdir, modifica(a, 2) e' unlink: sono le
             * versioni senza lucchetto, e il lucchetto ce l'abbiamo gia'.
             * rmdir rende ENOTEMPTY da se' se la directory ha dentro
             * qualcosa, che e' esattamente la regola di POSIX. */
            {
                int r_via = modifica(a, st_a.is_dir ? 1 : 2);

                if (r_via != 0) return r_via;
            }
        }
    }

    /* ! Anche il floppy di avvio, e qui la deroga alla regola «fat12.c
     * non si tocca» e' motivata: prima della 0.161 rename() era
     * copia+cancella e funzionava ovunque. Sostituirla con la syscall
     * senza dare a fat12 la sua rinomina avrebbe tolto una funzione che
     * c'era — una regressione introdotta da una correzione. */
    /* ! fat12.c RISPONDE GIA' IN errno, e non va tradotto. Gli altri due
     * driver usano la convenzione -1/-2/-3; mescolarle fa dire «esiste
     * gia'» a una rinomina di un file inesistente, perche' -2 vuol dire
     * ENOENT di qua e EEXIST di la'. Stessa scelta di modifica(), che i
     * ritorni di fat12 li rigira tali e quali. */
    if (g_posto[im_da]->m.tipo == VFS_FS_FAT12FD)
        return fat12_rename(int_da, int_a);

    if (g_posto[im_da]->m.tipo == VFS_FS_EXT2)
        r = ext2_rename(g_posto[im_da]->m.mnt, int_da, int_a);
    else
        r = fat_rename(g_posto[im_da]->m.mnt, int_da, int_a);

    if (r == -2) return ERR(EEXIST);
    if (r == -3) return ERR(ENOSYS);   /* directory diverse (FAT only, since 0.260) */
    if (r == -4) return ERR(EINVAL);   /* a directory into itself */
    if (r != 0)  return ERR(EIO);

    segui_rinomina(im_da, int_da, int_a);
    return 0;
}

int vfs_rename(const char *da0, const char *a0)
{
    char da[VFS_PATH_MAX], a[VFS_PATH_MAX];
    int r;
    fs_prendi_n("rename");
    r = segui_nl(da0, da, 0);
    if (r == 0) r = segui_nl(a0, a, 0);
    if (r == 0) r = vfs_rename_nl(da, a);
    fs_rilascia();
    if (r == 0 && inotify_attivo()) {
        VfsStat st;

        inotify_rinomina(da, a, vfs_stat(a, &st) == 0 && st.is_dir);
    }
    return r;
}

static int tronca_ext2(int mnt, const char *interno, uint64_t nuova_dim)
{
    int r = ext2_truncate(mnt, interno, nuova_dim);

    return r == 0 ? 0 : r == ERR(EFBIG) ? r : ERR(EIO);
}

static int tronca_fat(int mnt, const char *interno, uint64_t nuova_dim)
{
    if (nuova_dim > VFS_FINO_4G) return ERR(EFBIG);
    return fat_truncate(mnt, interno, (uint32_t)nuova_dim) != 0 ? ERR(EIO) : 0;
}

static int vfs_truncate_nl(const char *abs, uint64_t nuova_dim)
{
    char    interno[VFS_PATH_MAX];
    int     im;
    VfsStat st;

    if (abs == NULL) return ERR(EINVAL);

    im = instrada(abs, interno, sizeof(interno));
    if (im < 0) return ERR(ENOENT);
    if (g_posto[im]->m.sola_lettura) return ERR(EROFS);
    if (g_posto[im]->m.tipo == VFS_FS_ISO || g_posto[im]->m.tipo == VFS_FS_PROC) return ERR(EROFS);   /* vedi vfs_write */
    if (e_radice(interno))      return ERR(EISDIR);

    /* Una directory non si tronca: le sue dimensioni le decide il driver
     * aggiungendo o togliendo voci, e tagliarla a meta' renderebbe
     * irraggiungibili i file che ci stanno dentro senza cancellarli. */
    if (vfs_stat_nl(abs, &st) != 0) return ERR(ENOENT);
    if (st.is_dir)               return ERR(EISDIR);
    /* (0.330, analisi voce 46) truncate("/boot/ombra", 0) by anybody */
    if (!cammino_ok(abs) || !vfs_permesso(&st, P_SCRIVI)) return ERR(EACCES);

    if (g_posto[im]->m.tipo == VFS_FS_FAT12FD) {
        /* fat12.c non ha un troncamento, e non gliene si aggiunge uno per
         * questa occasione: e' il driver del floppy di avvio, la strada
         * collaudata che non si tocca senza una ragione forte. */
        return ERR(ENOSYS);
    }

    if (g_posto[im]->m.tipo == VFS_FS_EXT2)
        return tronca_ext2(g_posto[im]->m.mnt, interno, nuova_dim);

    return tronca_fat(g_posto[im]->m.mnt, interno, nuova_dim);
}

/* ftruncate: il file aperto `h`, col montaggio e il percorso interno che il
 * VFS si e' segnato all'apertura. Stesse regole di vfs_truncate_nl. */
static int vfs_ftruncate_nl(int h, uint64_t nuova_dim)
{
    int im;

    if (!VFS_H_VALIDO(h) || !g_file_(h).usato) return ERR(EBADF);
    if (g_file_(h).cartella) return ERR(EISDIR);
    im = g_file_(h).im;
    if (g_posto[im]->m.sola_lettura) return ERR(EROFS);
    if (g_posto[im]->m.tipo == VFS_FS_FAT12FD) return ERR(ENOSYS);
    if (g_posto[im]->m.tipo == VFS_FS_EXT2)
        return tronca_ext2(g_posto[im]->m.mnt, g_file_(h).interno, nuova_dim);
    return tronca_fat(g_posto[im]->m.mnt, g_file_(h).interno, nuova_dim);
}

static void vfs_sync_nl(void)
{
    int i;

    fat12_sync();

    /* Ogni montaggio fat.c ha la propria cache sporca. Riversarne solo
     * alcuni lascerebbe un volume coerente e un altro no, senza che
     * l'utente possa sapere quale. */
    for (i = 0; i < g_posti_n; i++) {
        if (!g_posto[i]->m.usato) continue;
        if (g_posto[i]->m.tipo == VFS_FS_FAT)  fat_sync(g_posto[i]->m.mnt);
        if (g_posto[i]->m.tipo == VFS_FS_EXT2) ext2_sync(g_posto[i]->m.mnt);
    }
}

/* =============================================================================
 * I gusci pubblici — prendono il lucchetto, chiamano l'implementazione,
 * lo rilasciano. Sono qui in fondo e non sparsi nel file perche' l'unica
 * cosa che aggiungono e' quella, e vederli in fila rende evidente che non
 * ne manchi uno. Vedi il commento su fs_prendi() per il perche'.
 * ============================================================================= */
int vfs_mount(const char *dev, const char *punto, int sola_lettura)
{
    int r; fs_prendi_n("mount"); r = vfs_mount_nl(dev, punto, sola_lettura); fs_rilascia(); return r;
}

/* =============================================================================
 * vfs_monta_base — il sistema di base su /rdboot (@RDBOOT passo 2)
 *
 * Dopo vfs_init: se Stage 2 ha caricato rdboot (il dispositivo "rdb0"), lo
 * si monta come sottoalbero su /rdboot. Rende 0, o un errno negativo se non
 * c'e' o non si monta: in quel caso il sistema va avanti come prima.
 * ============================================================================= */
static int vfs_monta_base_nl(void)
{
    int        ird = blk_trova("rdb0"), slot = -1, mnt;
    VolumeInfo vi;

    if (ird < 0) return ERR(ENOENT);
    if (vol_identifica(ird, &vi) != 0 || vi.tipo != VOL_FS_EXT2) {
        klog(LOG_ERROR, "VFS: rdb0 non e' un volume ext2: niente /rdboot");
        return ERR(EINVAL);
    }
    slot = posto_libero(1);
    if (slot < 0) return ERR(ENOMEM);

    mnt = ext2_mount_come(ird, 0);
    if (mnt < 0) return ERR(EIO);
    blk_acquisisci(ird);

    g_posto[slot]->m.usato        = 1;
    v_copia(g_posto[slot]->m.punto, "/rdboot", VFS_PUNTO_MAX);
    g_posto[slot]->m.tipo         = VFS_FS_EXT2;
    g_posto[slot]->m.sola_lettura = ext2_sola_lettura(mnt) ? 1 : 0;
    g_posto[slot]->ro_chiesto       = 0;
    g_posto[slot]->m.mnt          = mnt;
    g_posto[slot]->m.blkdev       = ird;
    v_copia(g_posto[slot]->m.dev, "rdb0", BLK_NOME_MAX);
    v_copia(g_posto[slot]->sotto, "/rdboot", VFS_PUNTO_MAX);
    g_base = slot;

    klog(LOG_WARN, "VFS: sistema di base su /rdboot (rdb0, ext2)");
    return 0;
}

/* =============================================================================
 * vfs_sistema_rimanda — il disco di sistema si toglie da sotto / (@RDBOOT 3)
 *
 * All'avvio da disco con il sistema di base in RAM, vfs_init ha montato la
 * partizione di sistema (serve a leggere kernel.cfg e /dev/ext4.mod). Qui la
 * si smonta subito e la radice diventa la base: il compito «sistema» la
 * controlla (chkdsk, se era sporca) e la rimonta su / dopo che lo scheduler
 * e' partito. Rende 0 se rimandato, un errno negativo se no (nessuna base,
 * o la radice non e' una partizione di un disco): allora si parte come prima.
 * ============================================================================= */
int vfs_sistema_rimanda(void)
{
    const BlkDev *b;
    int           r;

    fs_prendi_n("sistema");
    if (g_base < 0 || !g_posto[0]->m.usato || radice_e_base()) { fs_rilascia(); return ERR(ENOENT); }
    b = blk_get(g_posto[0]->m.blkdev);
    if (b == NULL || b->tipo != BLK_TIPO_PART) { fs_rilascia(); return ERR(ENOENT); }
    v_copia(g_sist_dev, g_posto[0]->m.dev, BLK_NOME_MAX);
    r = vfs_umount_nl("/");
    if (r != 0) g_sist_dev[0] = '\0';
    fs_rilascia();
    return r;
}

const char *vfs_sistema_dev(void)    { return g_sist_dev[0] ? g_sist_dev : NULL; }
int         vfs_sistema_sporco(void) { return g_sist_sporco; }

/* =============================================================================
 * vfs_spegnimento - every volume unmounted before the machine stops
 *
 * From power_sync (kernel/arch/x86/power.c), before the scheduler stops, for
 * poweroff, reboot and halt. Syncing and marking the volume clean was not
 * enough (until 0.301): the journal stayed open, needs_recovery stayed on, and
 * at the next start the volume "was not unmounted cleanly" (voce 64).
 *
 * ! THE ROOT LAST, AND IT BECOMES THE BASE SYSTEM, as with `system -unload`.
 * /rdboot and /proc stay: the first is in RAM, the second has no device.
 *
 * ! WHAT CANNOT BE UNMOUNTED IS STILL CLOSED: a file left open by something
 * that cannot be stopped (a driver), or a root with no base under it. For the
 * disk it is the same as an unmount and nothing writes to it afterwards; the
 * screen says which one, so that it is not a silent difference.
 * ============================================================================= */
static void vfs_chiudi_volume(int i)
{
    if (g_posto[i]->m.tipo == VFS_FS_EXT2) ext2_chiudi_scrittura(g_posto[i]->m.mnt);
    if (g_posto[i]->m.tipo == VFS_FS_FAT)  fat_sync(g_posto[i]->m.mnt);
    g_posto[i]->m.sola_lettura = 1;
    if (g_posto[i]->segnato) {
        if (e2_segna(g_posto[i]->m.blkdev, 1)) blk_flush(g_posto[i]->m.blkdev);
        g_posto[i]->segnato = 0;
    }
}

void vfs_spegnimento(void)
{
    int  i, r;
    char punto[VFS_PUNTO_MAX];

    fs_prendi_n("spegnimento");
    vfs_sync_nl();
    for (i = g_posti_n - 1; i >= 0; i--) {
        if (!g_posto[i]->m.usato || g_posto[i]->m.tipo == VFS_FS_PROC) continue;
        if (i == g_base || (i == 0 && radice_e_base()))      continue;
        v_copia(punto, g_posto[i]->m.punto, VFS_PUNTO_MAX);
        kprintf("  Smonto %s (%s)...", punto, g_posto[i]->m.dev);
        r = vfs_umount_nl(punto);
        if (r == 0) { kprintf(" ok\n"); continue; }
        vfs_chiudi_volume(i);
        kprintf(" ancora in uso (%d): chiuso in scrittura\n", r);
    }
    fs_rilascia();
}

/* The caller holds the lock (kernel/fs/procfs.c, /proc/mounts) */
const VfsMount *vfs_mount_nl_di(int i)
{
    return (i >= 0 && i < g_posti_n) ? &g_posto[i]->m : NULL;
}

/* ! NO DEVICE AND NOTHING TO SYNC, and vfs_umount refuses it: without /proc
 * the programs that read it fail in ways that do not say why. */
int vfs_monta_proc(void)
{
    int i;

    fs_prendi_n("monta_proc");
    i = posto_libero(0);
    if (i >= 0) {
        g_posto[i]->m.usato        = 1;
        g_posto[i]->m.tipo         = VFS_FS_PROC;
        g_posto[i]->m.sola_lettura = 1;
        g_posto[i]->m.mnt          = -1;
        g_posto[i]->m.blkdev       = -1;
        g_posto[i]->sotto[0]       = '\0';
        v_copia(g_posto[i]->m.punto, "/proc", VFS_PUNTO_MAX);
        v_copia(g_posto[i]->m.dev, "proc", BLK_NOME_MAX);
        fs_rilascia();
        return 0;
    }
    fs_rilascia();
    return ERR(ENOMEM);
}

int vfs_monta_base(void)
{
    int r; fs_prendi_n("base"); r = vfs_monta_base_nl(); fs_rilascia(); return r;
}

int vfs_umount(const char *punto)
{
    int r; fs_prendi_n("umount"); r = vfs_umount_nl(punto); fs_rilascia(); return r;
}

/* =============================================================================
 * SU QUALE MONTAGGIO STA — per `ps` e per chi usa un montaggio (@RDBOOT
 * passo 4, 22 ottobre 2026)
 *
 * ! SI RISPONDE COL PUNTO, NON CON L'INDICE DELLO SLOT. Lo slot di un file
 * aperto puo' cambiare sotto i piedi (la radice che torna il sistema di base
 * sposta gli aperti nello slot di /rdboot) e fuori dal VFS non vuol dire
 * niente; il punto e' cio' che l'utente scrive a `umount`, ed e' cio' con cui
 * vfs_umount_nl decide se un file aperto lo blocca (stesso slot = stesso
 * punto).
 * ============================================================================= */
int vfs_punto_di_handle(int h, char *punto, uint32_t max)
{
    int r = -1;

    fs_prendi_n("punto");
    if (VFS_H_VALIDO(h) && g_file_(h).usato &&
        g_file_(h).im >= 0 && g_posto[g_file_(h).im]->m.usato) {
        v_copia(punto, g_posto[g_file_(h).im]->m.punto, max);
        r = 0;
    }
    fs_rilascia();
    return r;
}

int vfs_punto_di_percorso(const char *abs0, char *punto, uint32_t max)
{
    char interno[VFS_PATH_MAX], abs[VFS_PATH_MAX];
    int  im;

    fs_prendi_n("punto");
    im = segui_nl(abs0, abs, 1) == 0 ? instrada(abs, interno, sizeof(interno)) : -1;
    if (im >= 0) v_copia(punto, g_posto[im]->m.punto, max);
    fs_rilascia();
    return im >= 0 ? 0 : -1;
}

/* =============================================================================
 * vfs_radice_ext2 — la radice e' un filesystem con proprietari e permessi?
 *
 * ! E' LA DOMANDA CHE DECIDE SE IL LOGIN E' OBBLIGATORIO. Avviando da floppy o
 * da CD la radice e' FAT o ISO 9660: due formati che i proprietari non li
 * hanno, quindi non c'e' nessun utente da autenticare e nessun permesso da
 * far rispettare — e chiedere una password su un sistema in cui chiunque puo'
 * riscrivere qualunque file sarebbe una serratura su una porta senza muri.
 * Serve invece che si possa entrare e installare.
 *
 * Su un sistema installato la radice e' ext2, i proprietari ci sono, e da li'
 * in poi senza autenticazione non si entra.
 * ============================================================================= */
/* =============================================================================
 * CHI STA CHIEDENDO — l'identita' del processo corrente
 *
 * ! IL KERNEL PUO' LAVORARE SENZA UN PROCESSO CORRENTE: durante l'avvio, prima
 * che lo scheduler parta, non c'e' nessuno a cui attribuire un'apertura. In
 * quel caso si e' root, ed e' la risposta giusta — il kernel che monta la
 * radice non e' un utente che chiede un favore.
 * ============================================================================= */
uint32_t vfs_uid_corrente(void)
{
    Process *p = proc_get_current();
    return p ? p->uid : 0u;
}

uint32_t vfs_gid_corrente(void)
{
    Process *p = proc_get_current();
    return p ? p->gid : 0u;
}

/* =============================================================================
 * vfs_chown — consegnare un file a un altro utente
 *
 * ! SOLO root PUO' FARLO, e la ragione non e' prudenza generica: se un utente
 * potesse regalare i propri file, potrebbe anche regalarli a se' stesso —
 * cioe' prendersi quelli che trova. E se potesse REGALARLI VIA, potrebbe
 * riempire il disco e poi intestare tutto a un altro. Su Unix e' la stessa
 * regola, per le stesse due ragioni.
 *
 * ! SU UN FILESYSTEM SENZA PROPRIETARI RENDE ENOSYS, non 0. Rispondere «fatto»
 * su FAT vorrebbe dire che chi chiama crede di aver consegnato un file che
 * resta di chiunque: meglio un errore che dice la verita'.
 * ============================================================================= */
static int vfs_chown_corpo(const char *abs, uint32_t uid, uint32_t gid)
{
    char interno[VFS_PATH_MAX];
    int  im, r;

    if (abs == NULL) return ERR(EINVAL);
    if (uid == 0xFFFFFFFFu || gid == 0xFFFFFFFFu) {
        /* -1 = leave it (0.404): only fchown knew, here it went to the disk
         * as an owner */
        VfsStat st;

        if ((r = vfs_stat_utente(abs, &st)) != 0) return r;
        if (uid == 0xFFFFFFFFu) uid = st.uid;
        if (gid == 0xFFFFFFFFu) gid = st.gid;
    }
    if (vfs_uid_corrente() != 0) {
        /* POSIX (0.404): the owner may hand the file to a group they are in,
         * and to nobody else */
        VfsStat st;

        if ((r = vfs_stat_utente(abs, &st)) != 0) return r;
        if (st.uid != vfs_uid_corrente() || uid != st.uid || !gruppo_mio(gid)) return ERR(EPERM);
    }

    fs_prendi_n("chown");

    im = instrada(abs, interno, sizeof(interno));
    if (im < 0)                          { fs_rilascia(); return ERR(ENOENT); }
    if (g_posto[im]->m.sola_lettura)          { fs_rilascia(); return ERR(EROFS);  }
    if (g_posto[im]->m.tipo != VFS_FS_EXT2)   { fs_rilascia(); return ERR(ENOSYS); }

    r = ext2_chown(g_posto[im]->m.mnt, interno, uid, gid);
    fs_rilascia();
    return (r == 0) ? 0 : ERR(EIO);
}

/* fchmod and fchown of an open file (0.388): by its path now, as chmod and
 * chown. Until 0.387 the libc answered 0 and changed nothing - a program
 * that made a file and closed it to 0600 left it 0644. A file deleted
 * while open has no name: nothing to change, 0 (it goes with the last
 * close). (uint32_t)-1 keeps the owner or the group, as POSIX. */
static int per_handle(int h, char **p)
{
    int ok;

    fs_prendi_n("fchmod");
    ok = VFS_H_VALIDO(h) && g_file_(h).usato;
    *p = ok ? percorso_h_sempre_nl(h) : NULL;
    fs_rilascia();
    return ok ? 0 : ERR(EBADF);
}

/* (0.395, D57) the absolute path of an open file or directory, kmalloc'd;
 * NULL for a bad handle or a name gone (deleted while open). sys_statat
 * and sys_getdents64 find a directory descriptor's path here: the libc no
 * longer has to remember it. */
char *vfs_percorso_h(int h)
{
    char *p;

    fs_prendi_n("percorso");
    p = (VFS_H_VALIDO(h) && g_file_(h).usato) ? percorso_h_sempre_nl(h) : NULL;
    fs_rilascia();
    return p;
}

int vfs_fchmod(int h, uint32_t modo)
{
    char *p;
    int   r = per_handle(h, &p);

    if (r != 0 || p == NULL) return r;
    r = vfs_chmod(p, modo);
    kfree(p);
    return r;
}

int vfs_fchown(int h, uint32_t uid, uint32_t gid)
{
    VfsStat st;
    char   *p;
    int     r = per_handle(h, &p);

    if (r != 0 || p == NULL) return r;
    if ((uid == 0xFFFFFFFFu || gid == 0xFFFFFFFFu) && (r = vfs_fstat(h, &st)) != 0) { kfree(p); return r; }
    if (uid == 0xFFFFFFFFu) uid = st.uid;
    if (gid == 0xFFFFFFFFu) gid = st.gid;
    r = vfs_chown(p, uid, gid);
    kfree(p);
    return r;
}

static int ombra_attributi(const char *abs, int quale, uint32_t a, uint32_t b, int *r);

int vfs_chown(const char *abs0, uint32_t uid, uint32_t gid)
{
    char abs[VFS_PATH_MAX];
    int r = segui(abs0, abs, 1);

    if (r == 0 && ombra_attributi(abs, 1, uid, gid, &r)) {
        if (r == 0) avvisa_attributi(abs);
        return r;
    }
    if (r == 0) r = vfs_chown_corpo(abs, uid, gid);

    if (r == 0) avvisa_attributi(abs);
    return r;
}

/* =============================================================================
 * vfs_chmod — cambiare i permessi
 *
 * ! LO PUO' FARE IL PROPRIETARIO, NON SOLO root, e la differenza con chown e'
 * precisa: cambiare i propri permessi non toglie niente a nessuno, mentre
 * regalare un file — o prendersene uno — sposta della roba fra utenti. Su Unix
 * la regola e' la stessa.
 * ============================================================================= */
/* =============================================================================
 * vfs_eseguibile — si puo' ESEGUIRE questo file?
 *
 * La chiama il caricatore ELF prima di aprire. Rende 0 se si puo', -EACCES se
 * no, -ENOENT se il file non c'e'.
 *
 * ! SERVE PERCHE' LEGGERE NON E' ESEGUIRE. Senza questo controllo un utente
 * normale potrebbe lanciare qualunque cosa riesca a leggere — compreso un
 * programma che l'amministratore ha messo li' per se'. E' l'ultima delle sette
 * regole a diventare vera.
 *
 * ! ED E' QUESTO CHE RENDE IL VARCO `*.drv` UNA BARRIERA. Il varco dice che
 * mmio_map() e ioport_bind() le puo' chiedere solo un eseguibile caricato da un
 * file .drv — ed era una definizione, non una difesa: bastava copiarsi in
 * `x.drv`. Adesso /dev appartiene a root, un utente normale non ci puo'
 * scrivere dentro, e un .drv fatto altrove non e' eseguibile se non lo si
 * possiede. Il difetto dichiarato da giorni si chiude qui.
 *
 * ! ESEGUIRE RICHIEDE ANCHE DI LEGGERE, ed e' un limite dichiarato. Su Unix
 * basta il bit x, perche' e' il kernel a leggere il file per conto di exec;
 * qui il caricatore apre con vfs_open, che chiede il permesso di lettura.
 * Vuol dire che un file 0711 — eseguibile ma non leggibile — non parte. Non
 * esiste nessun file cosi' su EX-OS (install fa 0755), e sistemarlo vorrebbe
 * dire un percorso di apertura privilegiato: piu' superficie d'attacco di
 * quanta ne tolga.
 * ============================================================================= */
int vfs_eseguibile(const char *abs)
{
    VfsStat st;
    int     r;

    if (abs == NULL) return ERR(EINVAL);
    if ((r = vfs_stat_utente(abs, &st)) != 0) return r;
    if (st.is_dir) return ERR(EACCES);

    return vfs_permesso(&st, P_ESEGUI) ? 0 : ERR(EACCES);
}

static int vfs_chmod_corpo(const char *abs, uint32_t modo)
{
    char    interno[VFS_PATH_MAX];
    VfsStat st;
    int     im, r;

    if (abs == NULL) return ERR(EINVAL);

    if ((r = vfs_stat_utente(abs, &st)) != 0) return r;
    if (vfs_uid_corrente() != 0 && st.uid != vfs_uid_corrente())
        return ERR(EPERM);

    fs_prendi_n("chmod");

    im = instrada(abs, interno, sizeof(interno));
    if (im < 0)                          { fs_rilascia(); return ERR(ENOENT); }
    if (g_posto[im]->m.sola_lettura)          { fs_rilascia(); return ERR(EROFS);  }

    /* ! SU UN FILESYSTEM SENZA PERMESSI SI RENDE 0, NON ENOSYS — ed e' il
     * contrario di quello che fa chown, apposta.
     *
     * chown chiede di CONSEGNARE un file a un altro utente: su FAT quel
     * concetto non esiste affatto, e dire «fatto» sarebbe far credere a chi
     * chiama che il file ha cambiato padrone. chmod chiede invece di METTERE
     * dei permessi, e su FAT lo stato che si ottiene — nessuna restrizione —
     * e' gia' quello del volume: la richiesta e' soddisfatta quanto il
     * supporto consente. E' anche quello che fa Linux su vfat.
     *
     * ! E NON E' UN DETTAGLIO ACCADEMICO: bfd chiude ogni eseguibile che
     * produce con umask/chmod, e un chmod che fallisce sul floppy vorrebbe
     * dire binutils che non collega piu' niente dentro EX-OS. E' lo stesso
     * motivo per cui questa funzione esisteva inerte da un anno. */
    if (g_posto[im]->m.tipo != VFS_FS_EXT2)   { fs_rilascia(); return 0; }

    r = ext2_chmod(g_posto[im]->m.mnt, interno, modo);
    fs_rilascia();
    return (r == 0) ? 0 : ERR(EIO);
}

/* (D55) chmod and chown of a socket name the kernel keeps: gpm makes
 * /dev/gpmctl 0666 so that every user's program may connect. 1 if it was
 * one (*r the answer), 0 if not. */
static int ombra_attributi(const char *abs, int quale, uint32_t a, uint32_t b, int *r)
{
    int k;

    if (!g_ombre_n) return 0;
    fs_prendi_n("ombra");
    if ((k = ombra_trova(abs)) < 0) { fs_rilascia(); return 0; }
    if (quale == 0) {                       /* chmod: the owner or root */
        uint32_t uid = vfs_uid_corrente();

        if (uid != 0 && uid != g_ombre[k].uid) *r = ERR(EPERM);
        else { g_ombre[k].modo = (uint16_t)((g_ombre[k].modo & 0xF000u) | (a & 07777u)); *r = 0; }
    } else {                                /* chown: root; -1 keeps */
        if (vfs_uid_corrente() != 0) *r = ERR(EPERM);
        else {
            if (a != 0xFFFFFFFFu) g_ombre[k].uid = (uint16_t)a;
            if (b != 0xFFFFFFFFu) g_ombre[k].gid = (uint16_t)b;
            *r = 0;
        }
    }
    fs_rilascia();
    return 1;
}

int vfs_chmod(const char *abs0, uint32_t modo)
{
    char abs[VFS_PATH_MAX];
    int r = segui(abs0, abs, 1);

    if (r == 0 && ombra_attributi(abs, 0, modo, 0, &r)) {
        if (r == 0) avvisa_attributi(abs);
        return r;
    }
    if (r == 0) r = vfs_chmod_corpo(abs, modo);

    if (r == 0) avvisa_attributi(abs);
    return r;
}

int vfs_radice_ext2(void)
{
    /* Il sistema di base e' ext2 ma non ha utenti: e' un ripiego, come il
     * floppy, e li' si entra senza password (@RDBOOT passo 3). */
    if (radice_e_base()) return 0;
    return g_posto[0]->m.usato && g_posto[0]->m.tipo == VFS_FS_EXT2;
}

/* the root is the volume the loader left in RAM (rd0) */
int vfs_radice_ram(void)
{
    const BlkDev *d = blk_get(g_posto[0]->m.blkdev);

    return d != NULL && d->usato && d->nome[0] == 'r' && d->nome[1] == 'd' && d->nome[2] == '0';
}

/* =============================================================================
 * inotify (0.373): what changed, told after it worked (kernel/include/inotify.h)
 * Nothing is built while nobody watches: inotify_attivo() first.
 * ============================================================================= */

/* the absolute path of an open file - mount point + its path inside, the
 * subtree of the mount taken off - in a kmalloc'd buffer; NULL when nobody
 * watches, or it has no name now (deleted while open). Under the lock. */
static char *percorso_h_nl(int h)
{
    return inotify_attivo() ? percorso_h_sempre_nl(h) : NULL;
}

/* the same whoever watches (fchmod, fchown: 0.388) */
static char *percorso_h_sempre_nl(int h)
{
    const VfsPosto *m;
    const char     *resto;
    char           *p;
    uint32_t        lp, ls;

    if (!VFS_H_VALIDO(h) || !g_file_(h).usato || g_file_(h).orfano) return NULL;
    if (g_file_(h).im < 0 || !g_posto[g_file_(h).im]->m.usato) return NULL;
    m     = g_posto[g_file_(h).im];
    resto = g_file_(h).interno;
    ls    = v_len(m->sotto);
    if (ls && v_len(resto) >= ls) resto += ls;
    if (resto[0] == '/' && resto[1] == '\0') resto++;
    if ((p = (char *)kmalloc(2u * VFS_PATH_MAX + 2u)) == NULL) return NULL;
    lp = v_len(m->m.punto);
    if (lp == 1 && m->m.punto[0] == '/') lp = 0;
    v_copia(p, m->m.punto, VFS_PATH_MAX);
    p[lp] = 0;
    if (resto[0] && resto[0] != '/') p[lp++] = '/';
    v_copia(p + lp, resto, VFS_PATH_MAX);
    if (p[0] == 0) { p[0] = '/'; p[1] = 0; }
    return p;
}

/* the change of an open file (write, ftruncate, futimens) */
static void avvisa_h(char *p, uint32_t mask)
{
    if (p == NULL) return;
    inotify_avvisa(p, mask);
    kfree(p);
}

/* attributes: the parent says IN_ISDIR for a directory */
static void avvisa_attributi(const char *abs)
{
    VfsStat st;

    if (!inotify_attivo() || abs == NULL) return;
    inotify_avvisa(abs, IN_ATTRIB | ((vfs_stat(abs, &st) == 0 && st.is_dir) ? IN_ISDIR : 0u));
}

/* a slot just opened is ours alone (no descriptor names it yet): read
 * after the lock went */
static int avvisa_aperto(int h, const char *abs)
{
    if (h < 0 || !inotify_attivo()) return h;
    if      (g_file_(h).nuovo == 1) inotify_avvisa(abs, IN_CREATE);
    else if (g_file_(h).nuovo == 2) inotify_avvisa(abs, IN_MODIFY);
    inotify_avvisa(abs, IN_OPEN | (g_file_(h).cartella ? IN_ISDIR : 0u));
    return h;
}

/* the last close of a description: IN_CLOSE_WRITE or _NOWRITE */
static char *chiusura_nl(int h, uint32_t *ev)
{
    if (!inotify_attivo() || !VFS_H_VALIDO(h) || !g_file_(h).usato || g_file_(h).rif != 1) return NULL;
    *ev = (g_file_(h).scrivibile ? IN_CLOSE_WRITE : IN_CLOSE_NOWRITE) |
          (g_file_(h).cartella ? IN_ISDIR : 0u);
    return percorso_h_nl(h);
}

/* (0.382) open follows the link at the end, except with O_NOFOLLOW (ELOOP
 * on a link, as Linux) and with O_CREAT|O_EXCL (a link there is a name
 * taken: EEXIST, even a dangling one - POSIX). */
static int apri_segui(const char *abs, uint32_t flags, int autorita, uint32_t modo)
{
    char    vero[VFS_PATH_MAX];
    VfsStat st;
    int     ultimo = !(flags & O_NOFOLLOW) && !((flags & O_CREAT) && (flags & O_EXCL));
    int     r;

    fs_prendi_n("open");
    g_modo_crea = modo & 07777u;
    r = segui_nl(abs, vero, ultimo);
    if (r == 0 && !ultimo && vfs_stat_nl(vero, &st) == 0 && (st.modo & 0xF000u) == 0xA000u)
        r = (flags & O_NOFOLLOW) ? ERR(ELOOP) : ERR(EEXIST);
    if (r == 0 && (r = apri_nl(vero, flags & ~(uint32_t)O_NOFOLLOW, autorita)) == ERR(ENOENT))
        r = manca_nl(vero);
    fs_rilascia();
    return avvisa_aperto(r, vero);
}

int vfs_open(const char *abs, uint32_t flags)
{
    return apri_segui(abs, flags, 0, 0644u);
}

int vfs_open_modo(const char *abs, uint32_t flags, uint32_t modo)
{
    return apri_segui(abs, flags, 0, modo);
}

/* L'apertura senza controllo dei permessi. La usa `sys_su` e nient'altro; se
 * un giorno la usasse un secondo posto, quel posto va guardato con la stessa
 * attenzione — qui dentro non c'e' piu' niente che protegga il file. */
int vfs_open_autorita(const char *abs, uint32_t flags)
{
    return apri_segui(abs, flags, 1, 0644u);
}

/* ! A BIG READ IS SEVERAL TURNS OF THE LOCK (kernel 0.360, voce 117). Firefox
 * reads its omni.ja whole, tens of MB in one read(): at the 12 MB/s of a
 * disk in PIO that is seconds with the lock held, and every other program
 * that touched a file waited them out (a stat("/") 5.6 s, measured with
 * tools/prova_ritardo.sh). Between two pieces the line moves. A short piece
 * is the end of the file: no other is asked. */
#define VFS_PEZZO (256u * 1024u)

int vfs_read_grezza(int h, void *buf, uint32_t size, uint64_t offset)
{
    uint32_t fatto = 0;

    for (;;) {
        uint32_t n = size - fatto > VFS_PEZZO ? VFS_PEZZO : size - fatto;
        int      r;

        fs_prendi_n("read");
        r = vfs_read_nl(h, (uint8_t *)buf + fatto, n, offset + fatto);
        fs_rilascia();
        if (r < 0) return fatto ? (int)fatto : r;
        fatto += (uint32_t)r;
        if ((uint32_t)r < n || fatto >= size) return (int)fatto;
    }
}

int vfs_write_grezza(int h, const void *buf, uint32_t size, uint64_t offset)
{
    char *p = NULL;
    int   r;

    fs_prendi_n("write"); g_fs_byte = size; r = vfs_write_nl(h, buf, size, offset);
    if (r > 0) p = percorso_h_nl(h);
    fs_rilascia();
    avvisa_h(p, IN_MODIFY);
    return r;
}

/* ! read() AND write() SEE THE SHARED MAPPINGS (0.388, D20a): the pages a
 * MAP_SHARED writer holds are newer than the disk (mm/filemap.c). Nothing
 * more than one test while no file is mapped that way. */
int vfs_read(int h, void *buf, uint32_t size, uint64_t offset)
{
    int r = vfs_read_grezza(h, buf, size, offset);

    if (r > 0) fm_dopo_lettura(h, buf, (uint32_t)r, offset);
    return r;
}

int vfs_write(int h, const void *buf, uint32_t size, uint64_t offset)
{
    int r = vfs_write_grezza(h, buf, size, offset);

    if (r > 0) fm_dopo_scrittura(h, buf, (uint32_t)r, offset);
    return r;
}

/* ! THE END AND THE WRITE UNDER ONE LOCK. sys_write asked for the size and
 * then wrote, two trips: two processes appending to one log found the same
 * end and shat on each other's lines (up to 128 lost of 400). */
int vfs_accoda(int h, const void *buf, uint32_t size, uint64_t *dove, uint64_t limite)
{
    VfsStat st;
    char   *p = NULL;
    int     r;

    fs_prendi_n("write"); g_fs_byte = size;
    if (vfs_fstat_nl(h, &st) == 0) *dove = st.dimensione;
    if (size > 0 && *dove >= limite) { fs_rilascia(); return ERR(EFBIG); }
    if (size > limite - *dove) size = (uint32_t)(limite - *dove);
    r = vfs_write_nl(h, buf, size, *dove);
    if (r > 0) p = percorso_h_nl(h);
    fs_rilascia();
    avvisa_h(p, IN_MODIFY);
    if (r > 0) fm_dopo_scrittura(h, buf, (uint32_t)r, *dove);
    return r;
}

/* writev (0.409, listabug L4): every piece under ONE turn of the lock, or
 * another writer's line lands in the middle of ours. The pages of the pieces
 * are already in (vm_precarica_utente). A piece written short ends it. */
int vfs_scrivi_pezzi(int h, const VfsPezzo *v, uint32_t n, uint32_t tot, uint64_t *dove,
                     int in_fondo, uint64_t limite)
{
    VfsStat  st;
    char    *p = NULL;
    uint32_t i, fatto = 0, ora;
    int      r = 0;

    fs_prendi_n("writev"); g_fs_byte = tot;
    if (in_fondo && vfs_fstat_nl(h, &st) == 0) *dove = st.dimensione;
    if (tot > 0 && *dove >= limite) { fs_rilascia(); return ERR(EFBIG); }
    if (tot > limite - *dove) tot = (uint32_t)(limite - *dove);
    for (i = 0; i < n && fatto < tot; i++) {
        uint32_t q = v[i].n > tot - fatto ? tot - fatto : (uint32_t)v[i].n;

        r = vfs_write_nl(h, (const void *)v[i].p, q, *dove + fatto);
        if (r < 0) break;
        fatto += (uint32_t)r;
        if ((uint32_t)r < q) break;
    }
    if (fatto > 0) p = percorso_h_nl(h);
    fs_rilascia();
    avvisa_h(p, IN_MODIFY);
    for (i = 0, ora = 0; i < n && ora < fatto; i++) {       /* the shared mappings */
        uint32_t q = v[i].n > fatto - ora ? fatto - ora : (uint32_t)v[i].n;

        fm_dopo_scrittura(h, (const void *)v[i].p, q, *dove + ora);
        ora += q;
    }
    return fatto > 0 ? (int)fatto : r;
}

int vfs_close(int h)
{
    uint32_t ev = 0;
    char    *p;
    int      r;

    fs_prendi_n("close"); p = chiusura_nl(h, &ev); r = vfs_close_nl(h); fs_rilascia();
    if (r != 0 && p) { kfree(p); p = NULL; }
    avvisa_h(p, ev);
    return r;
}

int vfs_close_di(int h, const void *chi)
{
    uint32_t ev = 0;
    char    *p;
    int      r;

    fs_prendi_n("close");
    if (g_luc_n != 0 && VFS_H_VALIDO(h) && g_file_(h).usato) luc_togli(h, chi, 0, ~(uint64_t)0);
    p = chiusura_nl(h, &ev);
    r = vfs_close_nl(h);
    fs_rilascia();
    if (r != 0 && p) { kfree(p); p = NULL; }
    avvisa_h(p, ev);
    return r;
}

int vfs_lucchetto(int h, const void *chi, uint32_t pid, int tipo, uint64_t da, uint64_t a)
{
    int r = 0;

    fs_prendi_n("lock");
    if (!VFS_H_VALIDO(h) || !g_file_(h).usato) r = ERR(EBADF);
    else if (tipo != F_UNLCK && luc_contro(h, chi, tipo, da, a, 0) != NULL) r = ERR(EAGAIN);
    else {
        /* Room first: a change of lock must not fail halfway. Each lock cut
         * leaves at most two, and only one lock can be cut in two. */
        r = luc_spazio(2);
        if (r == 0) {
            luc_togli(h, chi, da, a);
            if (tipo != F_UNLCK) luc_metti(h, chi, pid, tipo, da, a);
        }
    }
    fs_rilascia();
    return r;
}

int vfs_flock(int h, uint32_t pid, int tipo)
{
    int r = 0;

    fs_prendi_n("lock");
    if (!VFS_H_VALIDO(h) || !g_file_(h).usato) r = ERR(EBADF);
    else {
        const void *chi = &g_file_(h).posiz;    /* slots never move: a name for this open */

        if (tipo != F_UNLCK && luc_contro(h, chi, tipo, 0, ~(uint64_t)0, 1) != NULL) r = ERR(EAGAIN);
        else if (tipo == F_UNLCK || (r = luc_spazio(1)) == 0) {
            luc_togli(h, chi, 0, ~(uint64_t)0);
            if (tipo != F_UNLCK) {
                luc_metti(h, chi, pid, tipo, 0, ~(uint64_t)0);
                g_luc[g_luc_n - 1].fl = 1;
            }
        }
    }
    fs_rilascia();
    return r;
}

int vfs_luc_chi(int h, const void *chi, int *tipo, uint64_t *da, uint64_t *a, uint32_t *pid)
{
    const VfsLuc *l;
    int           r = 0;

    fs_prendi_n("lock");
    if (!VFS_H_VALIDO(h) || !g_file_(h).usato) r = ERR(EBADF);
    else if ((l = luc_contro(h, chi, *tipo, *da, *a, 0)) == NULL) *tipo = F_UNLCK;
    else { *tipo = l->tipo; *da = l->da; *a = l->a; *pid = l->pid; }
    fs_rilascia();
    return r;
}

/* The shared position of an open handle (0.326). Slots never move (see
 * vfs_blocco_in_piu), so the pointer holds while the caller keeps its
 * reference. NULL for a handle that is not open. */
VfsPosizione *vfs_posizione(int h)
{
    if (!VFS_H_VALIDO(h) || !g_file_(h).usato) return NULL;
    return &g_file_(h).posiz;
}

int vfs_dup(int h)
{
    int r; fs_prendi_n("dup"); r = vfs_dup_nl(h); fs_rilascia(); return r;
}

/* a peek, no lock: only for the obituary of a fault */
int vfs_rif(int h)
{
    if (!VFS_H_VALIDO(h) || !g_file_(h).usato) return -1;
    return (int)g_file_(h).rif;
}

int vfs_stat(const char *abs0, VfsStat *st)
{
    char abs[VFS_PATH_MAX];
    int r; fs_prendi_n("stat"); r = segui_nl(abs0, abs, 1); if (r == 0) r = vfs_stat_nl(abs, st); fs_rilascia(); return r;
}

/* stat ASKED BY A PROGRAM: it wants x on every folder of the path (cammino_ok).
 * vfs_stat stays for the kernel's own looks (cfg, modules, umount).
 * (0.382) segui = 0 is lstat: the link itself. */
static int stat_utente(const char *abs0, VfsStat *st, int ultimo)
{
    char abs[VFS_PATH_MAX];
    int r;

    fs_prendi_n("stat");
    r = segui_nl(abs0, abs, ultimo);
    if (r == 0) r = cammino_ok(abs) ? vfs_stat_nl(abs, st) : ERR(EACCES);
    if (r == ERR(ENOENT)) r = manca_nl(abs);
    fs_rilascia();
    return r;
}

int vfs_stat_utente(const char *abs, VfsStat *st)  { return stat_utente(abs, st, 1); }
int vfs_lstat_utente(const char *abs, VfsStat *st) { return stat_utente(abs, st, 0); }

/* May the current process do `voluto` (4 r, 2 w, 1 x) on abs, path included?
 * 0 or -EACCES; a path that does not exist answers 0 (see permesso_su). */
int vfs_puo(const char *abs0, uint32_t voluto)
{
    char abs[VFS_PATH_MAX];
    int r;

    fs_prendi_n("puo");
    r = segui_nl(abs0, abs, 1);
    if (r == 0) r = permesso_su(abs, voluto) ? 0 : ERR(EACCES);
    fs_rilascia();
    return r;
}

/* =============================================================================
 * vfs_accesso — access(2) (kernel 0.397, vsftpd)
 *
 * ! THE LIBC'S access() SAID YES TO EVERY FILE THAT EXISTED, from the days
 * without permissions: vsftpd's pre-login process, user ftp chrooted into
 * its 0555 root-owned empty folder, asked access("/", W_OK), got 0 and died
 * with "refusing to run with writable root inside chroot()". Linux's rules:
 * F_OK is the path's search permission and existence; W_OK on a read-only
 * mount or a CD is EROFS; root passes R and W, X only where some x bit is
 * set (or a folder, or a volume without owners).
 * ============================================================================= */
int vfs_accesso(const char *abs0, uint32_t voluto)
{
    char    abs[VFS_PATH_MAX], interno[VFS_PATH_MAX];
    VfsStat st;
    int     r, im;

    fs_prendi_n("accesso");
    r = segui_nl(abs0, abs, 1);
    if (r == 0 && !cammino_ok(abs))              r = ERR(EACCES);
    if (r == 0 && vfs_stat_nl(abs, &st) != 0)    r = manca_nl(abs);
    if (r == 0 && (voluto & P_SCRIVI)) {
        im = instrada(abs, interno, sizeof(interno));
        if (im >= 0 && (g_posto[im]->m.sola_lettura || g_posto[im]->m.tipo == VFS_FS_ISO ||
                        g_posto[im]->m.tipo == VFS_FS_PROC))
            r = ERR(EROFS);
    }
    if (r == 0 && (voluto & P_ESEGUI) && vfs_uid_corrente() == 0 &&
        !st.is_dir && st.modo != 0 && !(st.modo & 0111u))
        r = ERR(EACCES);
    if (r == 0 && voluto != 0 && !vfs_permesso(&st, voluto)) r = ERR(EACCES);
    fs_rilascia();
    return r;
}

/* =============================================================================
 * readlink, symlink, link (kernel 0.382)
 * ============================================================================= */
int vfs_readlink(const char *abs0, char *buf, uint32_t max)
{
    char abs[VFS_PATH_MAX], interno[VFS_PATH_MAX];
    int  r, im;

    fs_prendi_n("readlink");
    r = segui_nl(abs0, abs, 0);
    if (r == 0 && !cammino_ok(abs)) r = ERR(EACCES);
    if (r == 0) {
        im = instrada(abs, interno, sizeof(interno));
        if (im < 0) r = ERR(ENOENT);
        else if (g_posto[im]->m.tipo != VFS_FS_EXT2) {
            VfsStat st;
            r = vfs_stat_nl(abs, &st) == 0 ? ERR(EINVAL) : ERR(ENOENT);
        } else r = ext2_readlink(g_posto[im]->m.mnt, interno, buf, max);
        if (r == ERR(ENOENT)) r = manca_nl(abs);
    }
    fs_rilascia();
    return r;
}

/* A new name: the checks of modifica(quale 0) - taken, read-only, the
 * parent writable and a folder. 0 with *im_out and interno, or -errno. */
static int nuovo_nome_nl(const char *abs, int *im_out, char *interno)
{
    char    padre[VFS_PATH_MAX];
    VfsStat st;
    int     i, im;

    if (vfs_stat_nl(abs, &st) == 0) return ERR(EEXIST);
    im = instrada(abs, interno, VFS_PATH_MAX);
    if (im < 0) return ERR(ENOENT);
    if (g_posto[im]->m.sola_lettura) return ERR(EROFS);
    if (e_radice_di(im, interno)) return ERR(EEXIST);
    for (i = 0; abs[i] && i < VFS_PATH_MAX - 1; i++) padre[i] = abs[i];
    padre[i] = '\0';
    while (i > 1 && padre[i - 1] != '/') i--;
    if (i > 1) i--;
    if (i == 0) i = 1;
    padre[i] = '\0';
    if (vfs_stat_nl(padre, &st) != 0) return manca_nl(abs);
    if (!st.is_dir) return ERR(ENOTDIR);
    if (!permesso_sul_padre(abs, P_SCRIVI | P_ESEGUI)) return ERR(EACCES);
    *im_out = im;
    return 0;
}

int vfs_symlink(const char *dest, const char *abs0)
{
    char abs[VFS_PATH_MAX], interno[VFS_PATH_MAX];
    int  r, im = -1;

    if (dest == NULL || dest[0] == '\0') return ERR(ENOENT);
    if (v_len(dest) >= VFS_PATH_MAX) return ERR(ENAMETOOLONG);
    fs_prendi_n("symlink");
    r = segui_nl(abs0, abs, 0);
    if (r == 0) r = nuovo_nome_nl(abs, &im, interno);
    if (r == 0 && g_posto[im]->m.tipo != VFS_FS_EXT2) r = ERR(EPERM);   /* FAT, ISO: no links */
    if (r == 0) {
        r = ext2_symlink(g_posto[im]->m.mnt, interno, dest, vfs_uid_corrente(), vfs_gid_corrente());
        r = r == 0 ? 0 : r == -2 ? ERR(EEXIST) : ERR(EIO);
    }
    fs_rilascia();
    if (r == 0) inotify_avvisa(abs, IN_CREATE);
    return r;
}

/* A socket's name or a fifo, with its type (kernel 0.384): ext2/ext4 only,
 * EPERM elsewhere - the caller decides what then (unixn_lega writes a plain
 * file, as before 0.384). modo: 0xC000 or 0x1000 | permissions. */
int vfs_mknod(const char *abs0, uint32_t modo)
{
    char abs[VFS_PATH_MAX], interno[VFS_PATH_MAX];
    int  r, im = -1;

    fs_prendi_n("mknod");
    r = segui_nl(abs0, abs, 0);
    if (r == 0) r = nuovo_nome_nl(abs, &im, interno);
    /* (D55) a socket under a read-only /dev: the kernel keeps the name */
    if (r == ERR(EROFS) && (modo & 0xF000u) == 0xC000u && ombra_ammessa(abs)) {
        VfsStat sd;

        r = (vfs_stat_nl("/dev", &sd) == 0 && sd.is_dir) ? ombra_crea(abs, modo) : ERR(EROFS);
        fs_rilascia();
        if (r == 0) inotify_avvisa(abs, IN_CREATE);
        return r;
    }
    if (r == 0 && g_posto[im]->m.tipo != VFS_FS_EXT2) r = ERR(EPERM);
    if (r == 0) {
        r = ext2_mknod(g_posto[im]->m.mnt, interno, modo, vfs_uid_corrente(), vfs_gid_corrente());
        r = r == 0 ? 0 : r == -2 ? ERR(EEXIST) : ERR(EIO);
    }
    fs_rilascia();
    if (r == 0) inotify_avvisa(abs, IN_CREATE);
    return r;
}

/* ! THE OLD NAME IS NOT FOLLOWED, as Linux's link(): a hard link to a
 * symbolic link is a second name for the link. */
int vfs_link(const char *esistente0, const char *nuovo0)
{
    char    es[VFS_PATH_MAX], nu[VFS_PATH_MAX], int_es[VFS_PATH_MAX], int_nu[VFS_PATH_MAX];
    VfsStat st;
    int     r, im_es, im_nu = -1;

    fs_prendi_n("link");
    r = segui_nl(esistente0, es, 0);
    if (r == 0) r = segui_nl(nuovo0, nu, 0);
    if (r == 0 && !cammino_ok(es)) r = ERR(EACCES);
    if (r == 0 && vfs_stat_nl(es, &st) != 0) r = ERR(ENOENT);
    if (r == 0 && st.is_dir) r = ERR(EPERM);
    if (r == 0) r = nuovo_nome_nl(nu, &im_nu, int_nu);
    if (r == 0) {
        im_es = instrada(es, int_es, sizeof(int_es));
        if (im_es != im_nu) r = ERR(EXDEV);
        else if (g_posto[im_nu]->m.tipo != VFS_FS_EXT2) r = ERR(EPERM);
    }
    if (r == 0) {
        r = ext2_link(g_posto[im_nu]->m.mnt, int_es, int_nu);
        r = r == 0 ? 0 : r == -2 ? ERR(EEXIST) : r == -3 ? ERR(EMLINK) : ERR(EIO);
    }
    fs_rilascia();
    if (r == 0) { inotify_avvisa(nu, IN_CREATE); avvisa_attributi(es); }
    return r;
}

/* statfs (voce 131): see VfsSpazio in vfs.h */
static int spazio_di(int im, VfsSpazio *s)
{
    VfsMount *m = &g_posto[im]->m;
    int r = 0;

    s->dim_blocco = 512; s->blocchi = s->liberi = s->disponibili = 0;
    s->inode = s->inode_liberi = 0; s->nome_max = 255;
    s->sola_lettura = m->sola_lettura ? 1u : 0u;
    s->tipo = 0;
    switch (m->tipo) {
    case VFS_FS_EXT2: r = ext2_spazio(m->mnt, s); s->tipo = 0xEF53u; break;
    case VFS_FS_FAT:  r = fat_spazio(m->mnt, s);  s->tipo = 0x4d44u; break;
    /* (0.379, voce 156) the CD's size from its PVD, in 2048-byte blocks:
     * the file manager's "/cdrom: 650 MB, sola lettura" */
    case VFS_FS_ISO:  s->sola_lettura = 1; s->tipo = 0x9660u;
                      s->dim_blocco = 2048; s->blocchi = iso_blocchi(m->mnt); break;
    case VFS_FS_PROC: s->sola_lettura = 1; s->tipo = 0x9fa0u; break;
    case VFS_FS_FAT12FD: s->tipo = 0x4d44u; break;    /* the boot floppy: no counts */
    default: break;
    }
    if (m->sola_lettura) { s->sola_lettura = 1; s->disponibili = 0; }
    return r != 0 ? ERR(EIO) : 0;
}

int vfs_statfs(const char *abs0, VfsSpazio *s)
{
    char interno[VFS_PATH_MAX], abs[VFS_PATH_MAX];
    VfsStat st;
    int  im, r;

    if (abs0 == NULL || s == NULL) return ERR(EINVAL);
    fs_prendi_n("statfs");
    r = segui_nl(abs0, abs, 1);
    if (r == 0) r = vfs_stat_nl(abs, &st);
    if (r == 0) {
        im = instrada(abs, interno, sizeof(interno));
        r = (im < 0) ? ERR(ENOENT) : spazio_di(im, s);
    }
    fs_rilascia();
    return r;
}

int vfs_fstatfs(int h, VfsSpazio *s)
{
    int r;

    if (s == NULL) return ERR(EINVAL);
    fs_prendi_n("fstatfs");
    r = (!VFS_H_VALIDO(h) || !g_file_(h).usato) ? ERR(EBADF) : spazio_di(g_file_(h).im, s);
    fs_rilascia();
    return r;
}

/* =============================================================================
 * vfs_tempi - the dates of a file (0.373; utimensat, futimens)
 *
 * ! WHO MAY: a date of one's choosing only the owner or root - otherwise
 * anybody could make a file look older than a backup; "now" also whoever
 * may write the file (POSIX: touching it would set it anyway). The change
 * time always becomes now, on ext.
 * FAT keeps the wall clock (local time, 2 seconds, the access as a date
 * only); ISO and /proc are read-only; the boot floppy keeps no dates.
 * ============================================================================= */
static int vfs_tempi_corpo(const char *abs, int h, const VfsTempi *t)
{
    char     interno[VFS_PATH_MAX];
    VfsStat  st;
    uint32_t uid = vfs_uid_corrente(), quali;
    int64_t  a, mt, adesso;
    int      im, r;

    if (t == NULL || (t->quali & ~15u)) return ERR(EINVAL);
    if ((t->quali & (VFS_TEMPI_A | VFS_TEMPI_A_ADESSO)) == (VFS_TEMPI_A | VFS_TEMPI_A_ADESSO) ||
        (t->quali & (VFS_TEMPI_M | VFS_TEMPI_M_ADESSO)) == (VFS_TEMPI_M | VFS_TEMPI_M_ADESSO))
        return ERR(EINVAL);
    r = abs ? vfs_stat_utente(abs, &st) : vfs_fstat(h, &st);
    if (r != 0) return r;
    if (t->quali == 0) return 0;                    /* both UTIME_OMIT */
    if (uid != 0 && st.uid != uid) {
        if (t->quali & (VFS_TEMPI_A | VFS_TEMPI_M)) return ERR(EPERM);
        if (!vfs_permesso(&st, P_SCRIVI))             return ERR(EACCES);
    }
    adesso = rtc_adesso_utc();
    a  = (t->quali & VFS_TEMPI_A_ADESSO) ? adesso : t->atime;
    mt = (t->quali & VFS_TEMPI_M_ADESSO) ? adesso : t->mtime;
    quali = 0;
    if (t->quali & (VFS_TEMPI_A | VFS_TEMPI_A_ADESSO)) quali |= 1u;
    if (t->quali & (VFS_TEMPI_M | VFS_TEMPI_M_ADESSO)) quali |= 2u;

    fs_prendi_n("tempi");
    if (abs) {
        im = instrada(abs, interno, sizeof(interno));
        if (im < 0) { fs_rilascia(); return ERR(ENOENT); }
    } else {
        if (!VFS_H_VALIDO(h) || !g_file_(h).usato) { fs_rilascia(); return ERR(EBADF); }
        im = g_file_(h).im;
        v_copia(interno, g_file_(h).interno, sizeof(interno));
    }
    if (g_posto[im]->m.sola_lettura) { fs_rilascia(); return ERR(EROFS); }
    switch (g_posto[im]->m.tipo) {
    case VFS_FS_EXT2: {
        /* i_atime and i_mtime are 32-bit: beyond them, the nearest end */
        uint32_t a32 = a  < 0 ? 0u : a  > 0xFFFFFFFFll ? 0xFFFFFFFFu : (uint32_t)a;
        uint32_t m32 = mt < 0 ? 0u : mt > 0xFFFFFFFFll ? 0xFFFFFFFFu : (uint32_t)mt;

        r = ext2_tempi(g_posto[im]->m.mnt, interno, a32, m32, quali) == 0 ? 0 : ERR(EIO);
        break;
    }
    case VFS_FS_FAT:
        r = fat_tempi(g_posto[im]->m.mnt, interno, a + rtc_scarto(a), mt + rtc_scarto(mt), quali);
        r = r == 0 ? 0 : r == -2 ? ERR(ENOSYS) : ERR(EIO);
        break;
    case VFS_FS_ISO:
    case VFS_FS_PROC: r = ERR(EROFS);  break;
    default:          r = ERR(ENOSYS); break;
    }
    fs_rilascia();
    return r;
}

int vfs_tempi(const char *abs0, int h, const VfsTempi *t)
{
    char vero[VFS_PATH_MAX];
    const char *abs = abs0;
    int r = 0;

    if (abs0 != NULL) { r = segui(abs0, vero, 1); abs = vero; }
    if (r == 0) r = vfs_tempi_corpo(abs, h, t);

    if (r == 0 && t->quali && inotify_attivo()) {
        if (abs) avvisa_attributi(abs);
        else {
            char *p;

            fs_prendi_n("inotify"); p = percorso_h_nl(h); fs_rilascia();
            if (p) { avvisa_attributi(p); kfree(p); }
        }
    }
    return r;
}

/* =============================================================================
 * Extended attributes (0.388, D29; sys_xattr, ext2_xattr_*). Linux's rules
 * without capabilities: user.* by the permission bits, on regular files and
 * folders only; trusted.* root's, hidden from the others; security.* read by
 * anyone, written by root; system.* - the POSIX ACLs - EOPNOTSUPP: here the
 * permissions are the mode bits, and an ACL kept but not obeyed would lie.
 * ext2/3/4 only: FAT, ISO 9660 and /proc EOPNOTSUPP, as Linux on vfat.
 * ============================================================================= */
int vfs_xattr(const char *abs0, int h, int segui_ultimo, int op, const char *nome,
              void *buf, uint32_t dim, int modo)
{
    char        vero[VFS_PATH_MAX], interno[VFS_PATH_MAX];
    const char *abs = NULL, *resto = NULL;
    VfsStat     st;
    uint32_t    indice = 0, tipo, visibili, uid = vfs_uid_corrente();
    int         im, r, mnt, scrive = (op == VFS_XA_SCRIVI || op == VFS_XA_TOGLI);

    if (abs0 != NULL) {
        r = segui(abs0, vero, segui_ultimo);
        if (r != 0) return r;
        abs = vero;
        r = segui_ultimo ? vfs_stat_utente(abs, &st) : vfs_lstat_utente(abs, &st);
    } else r = vfs_fstat(h, &st);
    if (r != 0) return r;
    tipo = st.modo & 0xF000u;

    if (op != VFS_XA_ELENCA) {
        uint32_t n = nome ? v_len(nome) : 0u;

        if (n == 0 || n > XA_NOME_MAX) return ERR(ERANGE);
        if (xa_dividi(nome, &indice, &resto) != 0) return ERR(EOPNOTSUPP);
        if (indice == 2u || indice == 3u || indice == 7u) return ERR(EOPNOTSUPP);
        if (xa_strlen(resto) > XA_NOME_MAX) return ERR(ERANGE);
    }
    visibili = (1u << 1) | (1u << 6) | (uid == 0 ? (1u << 4) : 0u);

    fs_prendi_n("xattr");
    if (abs) {
        im = instrada(abs, interno, sizeof(interno));
        if (im < 0) { fs_rilascia(); return ERR(ENOENT); }
    } else {
        if (!VFS_H_VALIDO(h) || !g_file_(h).usato) { fs_rilascia(); return ERR(EBADF); }
        if (g_file_(h).orfano) { fs_rilascia(); return ERR(ENOENT); }   /* no name left */
        im = g_file_(h).im;
        v_copia(interno, g_file_(h).interno, sizeof(interno));
    }
    if (im < 0 || g_posto[im]->m.tipo != VFS_FS_EXT2) { fs_rilascia(); return ERR(EOPNOTSUPP); }

    if (op != VFS_XA_ELENCA) {
        r = 0;
        switch (indice) {
        case 1u:
            if (tipo != 0x8000u && tipo != 0x4000u) r = scrive ? ERR(EPERM) : ERR(ENODATA);
            else if (!vfs_permesso(&st, scrive ? P_SCRIVI : P_LEGGI)) r = ERR(EACCES);
            break;
        case 4u:
            if (uid != 0) r = scrive ? ERR(EPERM) : ERR(ENODATA);
            break;
        case 6u:
            if (scrive && uid != 0) r = ERR(EPERM);
            break;
        }
        if (r != 0) { fs_rilascia(); return r; }
    }
    if (scrive && g_posto[im]->m.sola_lettura) { fs_rilascia(); return ERR(EROFS); }

    mnt = g_posto[im]->m.mnt;
    if (op == VFS_XA_LEGGI)
        r = ext2_xattr_leggi(mnt, interno, indice, resto, 0, (char *)buf, dim);
    else if (op == VFS_XA_ELENCA)
        r = ext2_xattr_leggi(mnt, interno, 0, NULL, visibili, (char *)buf, dim);
    else
        r = ext2_xattr_scrivi(mnt, interno, indice, resto,
                              op == VFS_XA_TOGLI ? NULL : buf, dim, modo);
    if (r == -1) r = ERR(EIO);                  /* the module's or the journal's plain no */
    fs_rilascia();

    if (r == 0 && scrive && inotify_attivo()) {
        if (abs) avvisa_attributi(abs);
        else {
            char *p;

            fs_prendi_n("inotify"); p = percorso_h_nl(h); fs_rilascia();
            if (p) { avvisa_attributi(p); kfree(p); }
        }
    }
    return r;
}


int vfs_fstat(int h, VfsStat *st)
{
    int r; fs_prendi_n("fstat"); r = vfs_fstat_nl(h, st); fs_rilascia(); return r;
}

int vfs_readdir(const char *abs0, VfsDirEntry *out, uint32_t max,
                uint32_t *count, uint32_t start)
{
    char abs[VFS_PATH_MAX];
    int r;

    fs_prendi_n("readdir");
    r = segui_nl(abs0, abs, 1);
    /* ! LISTING WANTS r ON THE FOLDER (and x on the path): until 0.354
     * readdir asked nothing, /root/privata 0700 listed for anybody */
    if (r == 0) {
        uint32_t i;

        for (i = 0; out != NULL && i < max; i++) out[i].collegamento = 0;
        r = permesso_su(abs, P_LEGGI) ? vfs_readdir_nl(abs, out, max, count, start) : ERR(EACCES);
    }
    fs_rilascia();
    return r;
}

int vfs_truncate(const char *abs0, uint64_t nuova_dim)
{
    char abs[VFS_PATH_MAX];
    int r; fs_prendi_n("truncate"); r = segui_nl(abs0, abs, 1); if (r == 0) r = vfs_truncate_nl(abs, nuova_dim); fs_rilascia();
    if (r == 0) inotify_avvisa(abs, IN_MODIFY);
    return r;
}

int vfs_ftruncate(int h, uint64_t nuova_dim)
{
    char *p = NULL;
    int   r;

    fs_prendi_n("ftruncate"); r = vfs_ftruncate_nl(h, nuova_dim);
    if (r == 0) p = percorso_h_nl(h);
    fs_rilascia();
    avvisa_h(p, IN_MODIFY);
    return r;
}

void vfs_sync(void)
{
    fs_prendi_n("sync"); vfs_sync_nl(); fs_rilascia();
}

void vfs_ogni_secondo(void)
{
    int i;

    fs_prendi_n("giornale");
    for (i = 0; i < g_posti_n; i++)
        if (g_posto[i]->m.usato && g_posto[i]->m.tipo == VFS_FS_EXT2)
            ext2_ogni_secondo(g_posto[i]->m.mnt);
    fs_rilascia();
}

/* The volume of one open file, not all of them (0.284): a database calls
 * fsync at every commit, and the other disks have nothing to do with it.
 * ISO and the RAM disk have nothing pending. */
static int vfs_fsync_nl(int h)
{
    int im, r = 0;

    if (!VFS_H_VALIDO(h) || !g_file_(h).usato) return ERR(EBADF);
    im = g_file_(h).im;
    switch (g_posto[im]->m.tipo) {
    case VFS_FS_FAT12FD: r = fat12_sync();               break;
    case VFS_FS_FAT:     r = fat_sync(g_posto[im]->m.mnt);    break;
    case VFS_FS_EXT2:    r = ext2_sync(g_posto[im]->m.mnt);   break;
    default:             break;
    }
    return r < 0 ? ERR(EIO) : 0;
}

/* ! ON ext2 THE DISK IS FLUSHED AFTER THE LOCK IS GIVEN BACK (0.285). The
 * flush is what costs (the disk empties its cache: on QEMU an fdatasync of
 * the host), and with the lock held every other thread's open, read and
 * write waited for it - with MariaDB that is every thread, at every commit.
 * What the volume keeps goes out under the lock (ext2_fsync_prepara); the
 * flush then covers it and anything written meanwhile, which is more than
 * fsync promises, never less. */
int vfs_cerca_buco(int h, uint64_t da, int buco, uint64_t *dove)
{
    VfsStat st;
    int     r;

    fm_riscrivi_di(h);                  /* before the lock: it writes files */
    fs_prendi_n("lseek");
    if (!VFS_H_VALIDO(h) || !g_file_(h).usato) r = ERR(EBADF);
    else if (g_posto[g_file_(h).im]->m.tipo == VFS_FS_EXT2 && !g_file_(h).cartella)
        r = ext2_cerca_buco(g_posto[g_file_(h).im]->m.mnt, g_file_(h).interno, da, buco, dove);
    else r = 1;
    fs_rilascia();
    if (r != 1) return r;
    r = vfs_fstat(h, &st);
    if (r != 0) return r;
    if (da >= st.dimensione) return ERR(ENXIO);
    *dove = buco ? st.dimensione : da;
    return 0;
}

int vfs_fsync(int h)
{
    int r, dev = -1;

    fs_prendi_n("fsync");
    if (VFS_H_VALIDO(h) && g_file_(h).usato &&
        g_posto[g_file_(h).im]->m.tipo == VFS_FS_EXT2) {
        dev = ext2_fsync_prepara(g_posto[g_file_(h).im]->m.mnt);
        r = dev < 0 ? ERR(EIO) : 0;
    } else {
        r = vfs_fsync_nl(h);
    }
    fs_rilascia();
    if (dev >= 0 && blk_flush(dev) != 0) r = ERR(EIO);
    return r;
}

/* =============================================================================
 * vfs_ext2_rivaluta — the ext2 write module has registered (kernel 0.263)
 *
 * Every ext2 mount that is read-only only because the driver could not write
 * it becomes writable if ext2 now says it can; one mounted with -r stays as
 * it was asked. Called by kernel/fs/ext2.c when the module registers, with
 * the lock taken HERE: the module's monta() may read the disk, and no other
 * operation may be using ext2's buffers meanwhile.
 * ============================================================================= */
void ext2_rivaluta_montaggi(void);

void vfs_ext2_rivaluta(void)
{
    int i;

    fs_prendi_n("ext2-modulo");
    /* ! IL SEGNO «IN USO» PRIMA che il modulo li prenda in mano: quelli che
     * restano in sola lettura tornano «puliti» allo smontaggio. */
    for (i = 0; i < g_posti_n; i++) {
        if (!g_posto[i]->m.usato || g_posto[i]->m.tipo != VFS_FS_EXT2) continue;
        if (g_posto[i]->ro_chiesto || g_posto[i]->segnato || !g_posto[i]->m.sola_lettura) continue;
        if (i == 0 && radice_e_base()) continue;
        g_posto[i]->segnato = (uint8_t)e2_segna(g_posto[i]->m.blkdev, 0);
    }
    ext2_rivaluta_montaggi();

    for (i = 0; i < g_posti_n; i++) {
        uint8_t ro;

        if (!g_posto[i]->m.usato || g_posto[i]->m.tipo != VFS_FS_EXT2) continue;
        ro = (g_posto[i]->ro_chiesto || ext2_sola_lettura(g_posto[i]->m.mnt)) ? 1 : 0;
        if (ro != g_posto[i]->m.sola_lettura)
            klog(LOG_INFO, "VFS: %s (%s) is now %s", g_posto[i]->m.punto, g_posto[i]->m.dev,
                 ro ? "read-only" : "read/write");
        g_posto[i]->m.sola_lettura = ro;
    }
    fs_rilascia();
}
