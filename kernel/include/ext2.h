/* =============================================================================
 * kernel/include/ext2.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * Driver ext2 in lettura e scrittura, sopra il livello a blocchi.
 *
 * La lettura e' stata scritta e provata per prima, da sola: leggere
 * richiede di capire il formato, scrivere richiede di non romperlo mai, e
 * farli insieme significa scoprire gli errori del primo dentro i danni del
 * secondo. Con il lettore gia' verificato contro volumi fatti da mke2fs,
 * ogni errore di scrittura si vede subito per quello che e'.
 *
 * ! NIENTE GIORNALE. ext2 non ne ha, e questo driver non ne inventa uno:
 * un'interruzione a meta' di un'operazione puo' lasciare i contatori dei
 * liberi indietro rispetto alle bitmap. E' la stessa finestra di ext2 su
 * Linux e la risposta e' la stessa, e2fsck. Cio' che NON puo' succedere e'
 * che un blocco risulti libero mentre e' gia' in uso: le bitmap si
 * scrivono sempre prima che il blocco venga consegnato.
 *
 * Le scelte e le trappole del formato stanno in kernel/fs/ext2.c.
 *
 * ! DAL KERNEL 0.263 LA SCRITTURA E' UN MODULO, /dev/ext4.mod
 * (kernel/moduli/ext4/): le funzioni di scrittura qui sotto controllano che
 * il volume sia scrivibile e chiamano il modulo; senza modulo ogni volume
 * ext2/3/4 e' in sola lettura. Quello che lettura e modulo condividono sta
 * in ext2_interno.h. I montaggi ext2 erano 4 (EXT2_MAX_MOUNT); dalla 0.343
 * la tabella cresce (posti.h, voce 50).
 * ============================================================================= */

#ifndef EXT2_H
#define EXT2_H

#include "kernel.h"
#include "vfs.h"        /* VfsSpazio: statfs (voce 131) */

#define EXT2_NOME_MAX       256     /* 255 caratteri + NUL: il massimo di ext2 */
#define EXT2_PERCORSO_MAX   320

typedef struct {
    char     nome[EXT2_NOME_MAX];
    uint64_t dimensione;
    uint32_t inode;
    uint8_t  is_dir;
    /* Convertite dal i_mtime dell'inode, che e' un tempo Unix. Vedi
     * VfsStat in vfs.h: il formato FAT e' quello che attraversa la
     * syscall, quindi la conversione si fa una volta sola, qui. */
    uint16_t data;
    uint16_t ora;

    /* =========================================================================
     * IL PROPRIETARIO — dal 17 agosto 2026
     *
     * ! I CAMPI C'ERANO GIA' NEL FORMATO e nessuno li guardava. ext2 tiene
     * i_uid a offset 2 e i_gid a offset 24 dell'inode, i_mode a offset 0: sono
     * li' dal 1993, e mkfs li scrive. Leggerli non cambia niente per chi non
     * li usa, e senza di loro un controllo di permesso non ha nulla su cui
     * decidere.
     *
     * ! LEGGERLI NON VUOL DIRE FARLI RISPETTARE, e le due cose sono
     * deliberatamente separate: leggere e' additivo e non puo' rompere niente,
     * far rispettare puo' chiudere fuori l'utente dal proprio sistema. La
     * seconda meta' e' un cambiamento a se', con le sue prove.
     * ========================================================================= */
    uint16_t modo;      /* i_mode: tipo nei 4 bit alti, permessi nei 9 bassi */
    uint16_t uid;
    uint16_t gid;

    /* (0.339) filled by ext2_stat only: i_links_count and the inode's
     * Unix times (i_atime, i_ctime, i_mtime at offsets 8, 12, 16) */
    uint16_t nlink;
    uint32_t atime, ctime, mtime;
} Ext2DirEntry;

/* Monta il volume sul dispositivo a blocchi `blkdev`.
 * Ritorna un handle >= 0, o <0 se non e' un ext2 leggibile. */
int  ext2_mount(int blkdev);
/* The same, saying whether the user asked for read-only (mount -r): then
 * the write module is never asked to open the volume, and no journal is
 * replayed - nothing writes the disk (kernel 0.265). */
int  ext2_mount_come(int blkdev, int ro_chiesto);
int  ext2_umount(int mnt);
void ext2_chiudi_scrittura(int mnt);
/* 1 when the volume uses ext3/ext4 features: readable, not writable here. */
int  ext2_sola_lettura(int mnt);

/* Diagnostica del volume montato. */
uint32_t    ext2_blocchi(int mnt);
uint32_t    ext2_blocchi_liberi(int mnt);
uint32_t    ext2_dim_blocco(int mnt);
uint32_t    ext2_generazione(int mnt);      /* 2, 3 or 4 */
const char *ext2_etichetta(int mnt);
int ext2_spazio(int mnt, VfsSpazio *s);         /* statfs (voce 131) */

/* `percorso` e' interno al volume ("/" oppure "/bin/sh"). A differenza di
 * fat12.c i percorsi possono avere piu' livelli. */
int  ext2_readdir(int mnt, const char *percorso, Ext2DirEntry *out,
                  uint32_t max, uint32_t start);
int  ext2_stat(int mnt, const char *percorso, Ext2DirEntry *out);

/* SYMBOLIC LINKS (kernel 0.382). ext2_link_primo: the first link met along
 * `percorso` - an intermediate component always, the last only if `ultimo`
 * (or the path ends in '/'). 1 with *fine = the offset in percorso just
 * after that component and its target in dest (NUL-terminated); 0 = no
 * link (the path may still not exist: the operation will say so); <0 errno.
 * ext2_readlink: the target of the link `percorso` itself, its length, or
 * -EINVAL when it is not a link. */
int  ext2_link_primo(int mnt, const char *percorso, int ultimo, uint32_t *fine,
                     char *dest, uint32_t max);
int  ext2_readlink(int mnt, const char *percorso, char *dest, uint32_t max);

/* Legge `size` byte dal file a partire da `offset`.
 * Ritorna i byte letti (0 = fine file), <0 su errore. */
int  ext2_read(int mnt, const char *percorso, void *buf,
               uint32_t size, uint64_t offset);

/* SEEK_DATA (buco 0) and SEEK_HOLE (buco 1) from `da`: 0 and the position,
 * -ENXIO past the end or with no data after it, -EIO. (K11) */
int  ext2_cerca_buco(int mnt, const char *percorso, uint64_t da, int buco,
                     uint64_t *dove);

/* =============================================================================
 * Scrittura
 *
 * Stessa convenzione dei ritorni di kernel/include/fat.h, e non per
 * simmetria: il VFS li tratta con lo stesso codice, e due convenzioni
 * diverse costringerebbero a ricordarsi quale driver si sta chiamando.
 *
 *   0 (o i byte scritti)  riuscito
 *   -1                    errore generico
 *   -2                    il caso che il chiamante deve distinguere:
 *                         "esiste gia'" per create/mkdir, "non vuota" per
 *                         rmdir. Senza, EEXIST e ENOTEMPTY diventerebbero
 *                         un generico "non riuscito".
 *
 * A differenza di fat.c NON c'e' cache in scrittura: ogni operazione
 * arriva al disco prima di ritornare. ext2_sync() esiste per completare
 * l'interfaccia — un VFS che deve sapere quali filesystem hanno un sync e
 * quali no e' un VFS che tira a indovinare.
 *
 * ext2_truncate() accetta qualunque dimensione, in su e in giu'.
 * ALLUNGARE non alloca niente: lo spazio in mezzo diventa un buco, che in
 * ext2 e' legittimo e si legge come zeri. ACCORCIARE libera la coda della
 * catena di blocchi lasciando intatta la testa — indiretti parziali
 * compresi, che e' il caso in cui e' facile buttare via i puntatori ai
 * blocchi che restano. Vedi pota_indiretto() in kernel/fs/ext2.c.
 * ============================================================================= */
/* ! IL PROPRIETARIO E' UN PARAMETRO, NON UNO STATO NASCOSTO. Un «uid corrente»
 * tenuto in una variabile del modulo andrebbe impostato prima di ogni
 * chiamata, e la volta che qualcuno se ne dimenticasse il file nascerebbe di
 * root senza che nessuno lo dica. Un parametro non si puo' dimenticare. */
int  ext2_create  (int mnt, const char *percorso, uint32_t uid, uint32_t gid, uint32_t modo);
/* Cambia il proprietario di un file che esiste gia'. Chi puo' farlo lo decide
 * la VFS, non questo file: qui si sa solo scrivere un inode. */
int  ext2_chown   (int mnt, const char *percorso, uint32_t uid, uint32_t gid);
/* Cambia i nove bit di permesso lasciando intatto il TIPO nei quattro alti. */
int  ext2_chmod   (int mnt, const char *percorso, uint32_t modo);
int  ext2_mkdir   (int mnt, const char *percorso, uint32_t uid, uint32_t gid, uint32_t modo);
int  ext2_rmdir   (int mnt, const char *percorso);
int  ext2_unlink  (int mnt, const char *percorso);
/* Cambia il NOME di una voce senza spostare i dati. ! SOLO nella stessa
 * directory: -3 se differiscono, -2 se la destinazione esiste gia'. Vedi
 * il commento esteso in kernel/fs/ext2.c. */
int  ext2_rename  (int mnt, const char *da, const char *a);
int  ext2_write   (int mnt, const char *percorso, const void *buf,
                   uint32_t size, uint64_t offset);
int  ext2_truncate(int mnt, const char *percorso, uint64_t nuova_dim);
/* (0.373) the dates: atime and/or mtime (quali: 1 = a, 2 = m), Unix seconds */
int  ext2_tempi   (int mnt, const char *percorso, uint32_t atime, uint32_t mtime,
                   uint32_t quali);
/* (0.382) a symbolic link and a hard link: see Ext2Ops in ext2_interno.h */
int  ext2_symlink (int mnt, const char *percorso, const char *dest, uint32_t uid, uint32_t gid);
int  ext2_link    (int mnt, const char *esistente, const char *nuovo);
int  ext2_mknod   (int mnt, const char *percorso, uint32_t modo, uint32_t uid, uint32_t gid);
/* extended attributes (0.388): read by the kernel, written by the module */
int  ext2_xattr_leggi (int mnt, const char *percorso, uint32_t indice, const char *nome,
                       uint32_t visibili, char *buf, uint32_t cap);
int  ext2_xattr_scrivi(int mnt, const char *percorso, uint32_t indice, const char *nome,
                       const void *val, uint32_t lung, int modo);
int  ext2_sync    (int mnt);
/* fsync (0.285): ext2_sync without the disk flush; returns the block
 * device for the caller to flush outside the VFS lock, -1 if none. */
int  ext2_fsync_prepara(int mnt);
/* The last descriptor of a file on this volume was closed (vfs.c): the
 * write module puts back what it kept for the next write() (0.264). */
void ext2_chiudi  (int mnt);
void ext2_ogni_secondo(int mnt);

/* =============================================================================
 * La mappa dei settori di un file, per chi non sa leggere un filesystem
 *
 * Serve al settore di avvio e a Stage 2: leggono SETTORI, non file, e
 * l'unica cosa che possono ricevere e' "da qui, per tanti".
 *
 * PERCHE' UNA LISTA E NON UN INTERVALLO UNICO, come su FAT. Un file ext2
 * non e' quasi mai contiguo, e non per frammentazione: il blocco di
 * PUNTATORI viene allocato in mezzo ai dati, perche' serve prima del
 * tredicesimo blocco. Un kernel da 147 KB appena copiato su un volume
 * vergine sta cosi':
 *
 *     (0-11):74-85, (IND):86, (12-144):87-219
 *
 * cioe' due tratti contigui separati dall'indiretto. Pretendere un
 * intervallo unico significherebbe rifiutare ogni file oltre i 12 blocchi,
 * cioe' ogni kernel.
 *
 * `lba` e `cnt` sono in SETTORI da 512 byte, relativi al volume. Il totale
 * e' troncato alla dimensione reale del file: leggere fino alla fine
 * dell'ultimo blocco tirerebbe in memoria byte di un altro file.
 *
 * Ritorna 0, -2 se servirebbero piu' di `max` intervalli, -1 su errore o
 * se il file e' SPARSO — un buco non e' caricabile da chi legge settori:
 * non sa che li' devono esserci zeri.
 * ============================================================================= */
int  ext2_estensioni(int mnt, const char *percorso, uint32_t *lba,
                     uint32_t *cnt, uint32_t max, uint32_t *n_out);

/* Commands and sectors of file DATA written by ext2/ext3/ext4 (scrivi_corsa):
 * the VFS's long-hold line tells them from metadata and journal (voce 123). */
extern volatile uint32_t g_ext2_dati_cmd, g_ext2_dati_sett;

#endif /* EXT2_H */
