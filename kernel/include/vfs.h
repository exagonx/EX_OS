/* =============================================================================
 * kernel/include/vfs.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * Strato di montaggio: instrada un percorso assoluto verso il filesystem
 * che lo ospita.
 *
 * PERCHE' ESISTE. Fino alla 0.131 le syscall passavano il percorso
 * risolto direttamente a fat12_*: il filesystem del floppy era cablato
 * come unico e globale. Un disco montato sotto /disk non aveva alcun
 * punto in cui inserirsi.
 *
 * IL VINCOLO CHE NE DETTA LA FORMA: l'avvio da floppy che oggi funziona
 * non deve rompersi. Per questo il montaggio 0 e' SEMPRE la root sul
 * floppy via fat12.c — la strada collaudata, con la sua scrittura — e
 * tutto cio' che non combacia con un altro punto di montaggio finisce li'
 * esattamente come prima.
 *
 * Le decisioni e le trappole stanno in kernel/fs/vfs.c.
 * ============================================================================= */

#ifndef VFS_H
#define VFS_H

#include "kernel.h"
#include "blk.h"

/* ! NO VFS_MAX_MOUNT SINCE KERNEL 0.343: the mount table grows (posti.h);
 * vfs_posti() says how many slots there are now, used or not. */
/* 48 e non 24 (0.149): con il caricamento su richiesta OGNI processo
 * tiene aperto il proprio eseguibile per tutta la vita, quindi il tetto
 * non conta piu' i soli file aperti dai programmi ma anche i programmi
 * stessi — quattro shell e i loro figli ci arrivavano vicino. */
/* 256 e non 64 (kernel 0.233): 64 file aperti in TUTTO il sistema, e Firefox
 * da solo ne tiene decine (caratteri, database, cache): SQLite rispondeva
 * «unable to open database file». Un posto costa circa 330 byte. */
/* ! GONE IN KERNEL 0.282: the table grows (g_vfs_dir in vfs.c). */
#define VFS_PUNTO_MAX   24
#define VFS_PATH_MAX    320

#define VFS_FS_FAT12FD  1   /* kernel/fs/fat12.c   — il floppy di avvio */
#define VFS_FS_FAT      2   /* kernel/fs/fat.c     — FAT12/16/32 su blocchi */
#define VFS_FS_EXT2     3   /* kernel/fs/ext2.c    — ext2 */

/* 1 se la radice montata e' ext2, cioe' un filesystem che ha i proprietari.
 * E' la domanda che decide se il login e' obbligatorio: vedi vfs.c. */
/* Consegna un file a un altro utente. Solo root, e solo su ext2: su un
 * filesystem senza proprietari rende ENOSYS invece di fingere di aver fatto. */
int vfs_chown(const char *abs, uint32_t uid, uint32_t gid);
/* Cambia i permessi. Lo puo' fare il PROPRIETARIO, non solo root: cambiare i
 * propri permessi non toglie niente a nessuno. */
int vfs_chmod(const char *abs, uint32_t modo);
int vfs_fchmod(int h, uint32_t modo);                         /* 0.388 */
int vfs_fchown(int h, uint32_t uid, uint32_t gid);            /* 0.388 */

/* Si puo' eseguire? La chiama il caricatore ELF prima di aprire. 0 se si',
 * -EACCES se no. Vedi vfs.c: e' anche cio' che rende il varco *.drv una
 * barriera invece di una definizione. */
int vfs_eseguibile(const char *abs);

int vfs_radice_ext2(void);
int vfs_radice_ram(void);

/* L'identita' del processo che sta chiedendo. Senza processo corrente — cioe'
 * durante l'avvio — sono 0: il kernel che monta la radice non e' un utente. */
uint32_t vfs_uid_corrente(void);
uint32_t vfs_gid_corrente(void);
#define VFS_FS_ISO      4   /* kernel/fs/iso9660.c — CD/DVD, SOLA LETTURA */
#define VFS_FS_PROC     5   /* kernel/fs/procfs.c  — /proc, generato alla lettura */

/* Voce di directory neutra: le syscall non devono conoscere il layout
 * 8.3 di FAT, altrimenti aggiungere un filesystem non-FAT costringerebbe
 * a toccarle di nuovo. */
typedef struct {
    /* 256 = il massimo di ext2. Vedi DIRENT_NAME_MAX in syscall.h: un nome
     * troncato non e' un nome accorciato, e' un nome che non apre niente. */
    char     nome[256];
    uint64_t dimensione;        /* 64 bits since 0.408 (listabug K10) */

/* La stessa identita' che stat() mette in VfsStat.ident, composta con la
 * stessa macro (VFS_IDENT in vfs.c). Ogni driver ce l'ha gia' pronta —
 * ext2 l'inode, ISO l'extent, FAT il primo cluster — e prima si fermava
 * qui: vfs_readdir_nl la leggeva e non la copiava, quindi la readdir()
 * della libc metteva zero in d_ino. Cosa costa quello zero sta scritto
 * accanto a DirEntry in kernel/include/syscall.h. */
    uint32_t ident;

    uint8_t  is_dir;
    uint8_t  collegamento;      /* (0.382) a symbolic link: d_type DT_LNK */
} VfsDirEntry;

typedef struct {
    uint64_t dimensione;        /* 64 bits since 0.408 (listabug K10) */

/* Identita' dell'oggetto, unica IN TUTTO IL SISTEMA e non solo dentro il
 * suo volume: ci sta dentro anche il montaggio. Vedi stat_interno() in
 * vfs.c per come si compone e per cosa ci si e' fatto male senza. */
    uint32_t ident;

    uint8_t  is_dir;
    uint8_t  sola_lettura;

/* ! DATA E ORA IN FORMATO FAT SU TUTTI I FILESYSTEM, e non e' pigrizia.
 * E' il formato che attraversa gia' la syscall (Stat.st_date/st_time in
 * kernel/include/syscall.h) e che la libc sa gia' convertire in time_t.
 * Farne passare uno diverso vorrebbe dire due conversioni invece di una,
 * e due occasioni di sbagliare il fuso o l'anno di partenza.
 *
 *   data  bit 15-9 anno-1980, 8-5 mese, 4-0 giorno
 *   ora   bit 15-11 ore, 10-5 minuti, 4-0 secondi/2
 *
 * ! ZERO SIGNIFICA «NON LA SO», non «1 gennaio 1980». La libc lo tratta
 * cosi' (vedi stat_da_grezzo) e i programmi stampano dei trattini: un
 * 1980 inventato sembrerebbe una data vera.
 *
 * ! IL LIMITE E' 1980-2107. Un file ext2 datato prima del 1980 esce con
 * data zero invece che con un anno negativo. */
    uint16_t data;
    uint16_t ora;

    /* ! IL PROPRIETARIO, e vale 0 sui filesystem che non ce l'hanno. FAT e ISO
     * 9660 non hanno proprietari: li' tutto risulta di root con permessi
     * pieni, che e' la verita' — su quei volumi chiunque puo' fare tutto, e
     * fingere il contrario sarebbe peggio che dirlo. */
    uint16_t modo;
    uint16_t uid;
    uint16_t gid;

    /* (0.339) Unix seconds, 0 = unknown, and the link count, for the Stat
     * of the syscall. ext2 gives its three times and i_links_count; FAT and
     * ISO 9660 only the date above (secondi_da_fat in vfs.c: local time on FAT,
     * the CD's own zone on ISO, 0.340) and nlink 1. */
    uint16_t nlink;
    int64_t  mtime;
    int64_t  atime;
    int64_t  ctime;
} VfsStat;

/* =============================================================================
 * statfs (voce 131, 26/11/2026): the room of the volume a path or an open
 * file is on, in blocks of dim_blocco. Until then no program could know it:
 * the libc's statvfs said zero blocks free, and Firefox's QuotaManager gave
 * every site a quota of zero (localStorage, indexedDB: QuotaExceededError).
 * ============================================================================= */
typedef struct {
    uint32_t dim_blocco;
    uint32_t blocchi, liberi, disponibili;     /* disponibili: without root's */
    uint32_t inode, inode_liberi;
    uint32_t sola_lettura;
    uint32_t nome_max;
    /* 0.373: Linux's f_type (0xEF53 ext2/3/4, 0x4d44 FAT, 0x9660 ISO, 0x9fa0
     * /proc, 0 the boot floppy). Only to a caller that asks for it with
     * VFS_SPAZIO_TIPO in the fourth argument: a libc of 0.372 has a struct
     * without it, and the kernel must not write past its end. */
    uint32_t tipo;
} VfsSpazio;
#define VFS_SPAZIO_TIPO 0x53505A02u     /* "SPZ" 2 */
/* (0.395, D57) Linux's own struct in place of VfsSpazio: struct statfs at 64
 * bit (120 bytes), struct statfs64 at 32 (84, packed at 4). What seccomp's
 * user-space broker writes for LNR_statfs(64) into the same buffer. */
#define VFS_SPAZIO_LINUX 0x53505A03u    /* "SPZ" 3 */

int vfs_statfs(const char *abs, VfsSpazio *s);
int vfs_fstatfs(int h, VfsSpazio *s);

/* (0.373) the dates of a file: utimensat, futimens. Unix seconds (UTC). */
typedef struct {
    int64_t  atime;
    int64_t  mtime;
    uint32_t quali;         /* VFS_TEMPI_* */
    uint32_t riserva;
} VfsTempi;
#define VFS_TEMPI_A         1u      /* atime = .atime */
#define VFS_TEMPI_M         2u      /* mtime = .mtime */
#define VFS_TEMPI_A_ADESSO  4u      /* atime = now (UTIME_NOW) */
#define VFS_TEMPI_M_ADESSO  8u      /* mtime = now */
/* abs, or abs NULL and h an open file */
int vfs_tempi(const char *abs, int h, const VfsTempi *t);

/* stat for a program: -EACCES when a folder of the path has no x for it */
int vfs_stat_utente(const char *abs, VfsStat *st);
/* 0 if the current process may do voluto (4 r, 2 w, 1 x) on abs, path
 * included; -EACCES if not */
int vfs_puo(const char *abs, uint32_t voluto);
/* access(2): 0, ENOENT, EACCES, EROFS (0.397); voluto R 4, W 2, X 1, F 0 */
int vfs_accesso(const char *abs, uint32_t voluto);

/* SYMBOLIC AND HARD LINKS (kernel 0.382): every vfs_* above that takes a
 * path follows the links in it (see segui_nl in vfs.c); these do not
 * follow the last name. lstat; readlink -> the target's length, no NUL
 * counted; symlink (only ext2/ext4: EPERM elsewhere); link (the same
 * volume, EXDEV otherwise; not a folder). */
int vfs_lstat_utente(const char *abs, VfsStat *st);
int vfs_readlink(const char *abs, char *buf, uint32_t max);
int vfs_symlink(const char *dest, const char *abs);
int vfs_link(const char *esistente, const char *nuovo);
/* a socket's name or a fifo with its own type (0.384; ext2/ext4, EPERM
 * elsewhere): modo 0xC000 / 0x1000 | permissions */
int vfs_mknod(const char *abs, uint32_t modo);
/* (0.388) with the permissions of what is created, the umask already taken
 * away; vfs_open and vfs_mkdir create 0644 and 0755 */
int vfs_open_modo(const char *abs, uint32_t flags, uint32_t modo);
int vfs_mkdir_modo(const char *abs, uint32_t modo);
/* extended attributes (0.388, D29): op VFS_XA_*, by path (abs, the last
 * link followed when segui) or by handle h (abs NULL). nome NULL to list.
 * Bytes or 0, -errno. modo: XATTR_CREATE 1, XATTR_REPLACE 2. */
#define VFS_XA_LEGGI   0
#define VFS_XA_SCRIVI  1
#define VFS_XA_ELENCA  2
#define VFS_XA_TOGLI   3
int vfs_xattr(const char *abs, int h, int segui, int op, const char *nome,
              void *buf, uint32_t dim, int modo);

typedef struct {
    uint8_t usato;
    char    punto[VFS_PUNTO_MAX];   /* "/" oppure "/disk" */
    uint8_t tipo;                   /* VFS_FS_* */
    uint8_t sola_lettura;
    int     mnt;                    /* handle di fat.c; -1 sul floppy */
    int     blkdev;                 /* dispositivo a blocchi; -1 sul floppy */
    char    dev[BLK_NOME_MAX];      /* nome del dispositivo, per `mount` */
} VfsMount;

/* Registra il montaggio 0, cioe' la root.
 *
 * `boot_drive` e' quello passato da Stage 2 (BootInfo): sotto 0x80 e' un
 * floppy e la root e' il volume FAT12 del floppy; da 0x80 in su si e'
 * avviato da disco e la root e' la partizione ATTIVA del primo disco.
 *
 * Va chiamata dopo fat12_init() E dopo blk_init(). */
void vfs_init(uint8_t boot_drive);

/* The base system (@RDBOOT step 2): if Stage 2 loaded rdboot ("rdb0"), mount
 * its /rdboot directory on /rdboot. From then on `umount /` puts the whole
 * base volume back as the root (if nothing is open on the disk) and
 * `mount <dev> /` puts a disk on top again. 0, or a negative errno when
 * there is no base: the system goes on as before. */
int vfs_monta_base(void);

/* /proc (voce 45): in a slot of its own, on no device. */
int vfs_monta_proc(void);

/* @RDBOOT step 3: the system partition taken out from under / at boot (the
 * base becomes the root; the "sistema" task checks and remounts it), its
 * name, whether it was found not cleanly unmounted, and the shutdown sync
 * that marks every ext2 volume clean. */
int         vfs_sistema_rimanda(void);
const char *vfs_sistema_dev(void);
int         vfs_sistema_sporco(void);
void        vfs_spegnimento(void);

/* `dev` e' un nome del livello a blocchi ("hd0p1"), `punto` un percorso
 * assoluto ("/disk"). Con `sola_lettura` a 1 il montaggio rifiuta ogni
 * modifica anche se il driver saprebbe scrivere. Ritorna 0, o un errno
 * negativo. */
int  vfs_mount(const char *dev, const char *punto, int sola_lettura);
int  vfs_umount(const char *punto);

/* Il punto di montaggio di un file aperto, o di un percorso (il montaggio
 * col prefisso piu' lungo). 0, o -1. Per chi usa un montaggio (`ps -m`). */
int  vfs_punto_di_handle(int h, char *punto, uint32_t max);
int  vfs_punto_di_percorso(const char *abs, char *punto, uint32_t max);

int  vfs_conta(void);
int  vfs_posti(void);      /* slots of the mount table, used or not (0.343) */
const VfsMount *vfs_get(int i);

/* --- operazioni sui percorsi: `abs` e' sempre assoluto e gia' risolto --- */
int  vfs_open   (const char *abs, uint32_t flags);

/* Aprire SENZA controllo dei permessi, perche' non e' un utente a chiedere ma
 * il kernel per se'. Un solo uso legittimo: `sys_su` che legge `/boot/ombra`
 * per verificare una password, file che l'utente non puo' e non deve poter
 * aprire da solo. Ogni altro uso e' quasi certamente un errore. */
int  vfs_open_autorita(const char *abs, uint32_t flags);
int  vfs_read   (int h, void *buf, uint32_t size, uint64_t offset);
int  vfs_write  (int h, const void *buf, uint32_t size, uint64_t offset);
/* O_APPEND: writes at the end, found under the same lock; *dove = where */
/* `limite`: the writer's RLIMIT_FSIZE; the end past it is -EFBIG (0.409) */
int  vfs_accoda (int h, const void *buf, uint32_t size, uint64_t *dove, uint64_t limite);
/* writev: n pieces of a program's memory, `tot` bytes of them at most, one
 * after the other at *dove (or at the end, which goes in *dove) */
typedef struct { uintptr_t p, n; } VfsPezzo;
int  vfs_scrivi_pezzi(int h, const VfsPezzo *v, uint32_t n, uint32_t tot, uint64_t *dove,
                      int in_fondo, uint64_t limite);
/* the same without the shared mappings' pages (mm/filemap.c reads and
 * writes the file with these) */
int  vfs_read_grezza (int h, void *buf, uint32_t size, uint64_t offset);
int  vfs_write_grezza(int h, const void *buf, uint32_t size, uint64_t offset);
int  vfs_close  (int h);

/* File locks (kernel 0.291, voce 38). `chi` is the owner: the descriptor table,
 * so that the threads of a program are one owner. `da` and `a` are inclusive
 * bytes. tipo is F_RDLCK, F_WRLCK or F_UNLCK.
 *   vfs_lucchetto  takes or leaves: 0, -EAGAIN, -ENOLCK
 *   vfs_luc_chi    who would stand in the way: 0 and *tipo F_UNLCK if nobody
 *   vfs_close_di   the close of a program: POSIX wants every lock it holds on
 *                  the file gone, whichever descriptor is closed */
int  vfs_lucchetto(int h, const void *chi, uint32_t pid, int tipo, uint64_t da, uint64_t a);
int  vfs_luc_chi  (int h, const void *chi, int *tipo, uint64_t *da, uint64_t *a, uint32_t *pid);
int  vfs_close_di (int h, const void *chi);
/* flock (0.409, listabug K3): the whole file, the owner is the open file h
 * itself; it goes with its last close. 0, -EAGAIN, -ENOLCK, -EBADF */
int  vfs_flock    (int h, uint32_t pid, int tipo);

/* The position of an open file, shared by every descriptor that came from
 * the same open (dup, dup2, spawn, fork), as POSIX wants (0.326, voce 94).
 * `di` = pid of who is moving it now, 0 = nobody (see fd_posizione_prendi). */
typedef struct {
    uint64_t          pos;
    volatile uint32_t di;
} VfsPosizione;
VfsPosizione *vfs_posizione(int h);
char *vfs_percorso_h(int h);   /* (0.395) kmalloc'd path of an open file, or NULL */
int  vfs_stat   (const char *abs, VfsStat *st);

/* Dichiara un descrittore in piu' sullo stesso file aperto: ritorna `h`
 * stesso, non un handle nuovo. Ci vuole una vfs_close() per ognuno, e solo
 * l'ultima arriva al driver — vedi il conteggio dei riferimenti in vfs.c.
 * E' cio' che rende possibile dup()/dup2(). */
int  vfs_dup    (int h);
/* the references of an open handle, -1 if the slot is free (diagnostics) */
int  vfs_rif    (int h);

/* Come vfs_stat ma su un file GIA' APERTO.
 *
 * Serve a lseek(SEEK_END), che deve sapere quanto e' lungo il file e non
 * ha in mano un percorso: ha un handle. Ripassare dal percorso non era
 * un'alternativa — il descrittore lo conserva, ma un file rinominato o
 * cancellato mentre e' aperto darebbe la dimensione sbagliata o nessuna,
 * e la posizione di scrittura verrebbe calcolata su quel numero. */
int  vfs_fstat  (int h, VfsStat *st);
int  vfs_readdir(const char *abs, VfsDirEntry *out, uint32_t max,
                 uint32_t *count, uint32_t start);
int  vfs_mkdir  (const char *abs);
int  vfs_rmdir  (const char *abs);
int  vfs_unlink (const char *abs);
/* Rinomina NELLA STESSA DIRECTORY e nello stesso montaggio, senza spostare
 * i dati. ENOSYS per tutto il resto, EEXIST se la destinazione c'e' gia'.
 * Vedi il commento esteso in kernel/fs/vfs.c. */
int  vfs_rename (const char *da, const char *a);

/* Cambia la dimensione di un file. Allungare crea un buco che si legge
 * come zeri; accorciare libera i blocchi in coda. Il floppy (fat12.c) non
 * la sa fare e risponde ENOSYS: e' l'unico driver senza troncamento, e
 * dirlo e' meglio che fingere di aver fatto qualcosa. */
int  vfs_truncate(const char *abs, uint64_t nuova_dim);
/* La stessa cosa su un file APERTO (ftruncate): il file e' quello del
 * descrittore anche se nel frattempo e' stato rinominato. */
int  vfs_ftruncate(int h, uint64_t nuova_dim);
void vfs_sync   (void);
void vfs_ogni_secondo(void);
/* fsync (0.284): the volume of an open file writes out what it keeps and the
 * disk empties its write cache. 0, -EBADF, -EIO. */
int  vfs_fsync  (int h);
/* lseek's SEEK_DATA (buco 0) and SEEK_HOLE (buco 1), K11: 0 and *dove, or a
 * negative error. Where holes cannot exist the file is all data. */
int  vfs_cerca_buco(int h, uint64_t da, int buco, uint64_t *dove);

/* chroot (0.397), in kernel/syscall/syscall_impl.c: the current program's
 * root ("" = the real one), a real path normalized with ".." stopping at a
 * root, and an absolute path of the program joined to its root. */
const char *radice_corrente(void);
void        path_normalizza_in(char *p, const char *rad);
int32_t     percorso_in_radice(const char *rad, const char *in, char *out, uint32_t max);

#endif /* VFS_H */
