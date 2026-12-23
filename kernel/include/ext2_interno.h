/* =============================================================================
 * kernel/include/ext2_interno.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * What kernel/fs/ext2.c (reading, in the kernel) and /dev/ext4.mod (writing,
 * a module: kernel/moduli/ext4/) share. Nobody else includes this file.
 *
 * ! THE MODULE USES THE KERNEL'S BUFFERS AND ITS INDIRECT-BLOCK CACHE, not
 * copies of its own. The kernel keeps the last block of pointers it read in
 * b_ind: if the module rewrote that block through a buffer of its own, the
 * next read in the kernel would map the file with the old pointers. One
 * state, one cache, invalidated in one place (scrivi_blocco).
 *
 * ! THE LAYOUT IS A CONTRACT. A module built for another layout would read
 * Ext2Mount fields at the wrong offsets and write blocks computed from them.
 * The kernel's interface carries EXT2_IF_ABI and the sizes of Ext2Mount and
 * Ext2Stato; the module compares them with its own before touching
 * anything, and the trailer of the module (kernel/loader/modulo.c) ties it
 * to one kernel version anyway. Change a field here: raise EXT2_IF_ABI.
 * ============================================================================= */
#ifndef EXT2_INTERNO_H
#define EXT2_INTERNO_H

#include "kernel.h"
#include "ext2.h"

#define EXT2_IF_ABI         10u         /* 4: the journal hooks (kernel 0.265); 5: the mounts
                                           grow, the module's state hangs off each (0.343);
                                           6: tempi, the dates of a file (0.373);
                                           7: symlink and link (0.382);
                                           8: mknod, a socket's name (0.384);
                                           9: xattr, extended attributes; create and
                                              mkdir with the permissions (0.388) */
#define EXT2_BLOCCO_MAX     4096u   /* the largest block this driver accepts */

/* --- the on-disk format, as both halves need it ----------------------------- */
#define EXT2_MAGIC          0xEF53u
#define SUPER_OFFSET        1024u   /* il superblocco sta SEMPRE qui */
#define INODE_RADICE        2u
#define BLOCCO_MAX          EXT2_BLOCCO_MAX

#define COMPAT_DIR_PREALLOC 0x0001u
#define COMPAT_IMAGIC       0x0002u
#define COMPAT_HAS_JOURNAL  0x0004u
#define COMPAT_EXT_ATTR     0x0008u
#define COMPAT_RESIZE_INODE 0x0010u
#define COMPAT_DIR_INDEX    0x0020u
#define COMPAT_SPARSE_SUPER2 0x0200u
#define COMPAT_FAST_COMMIT  0x0400u
#define COMPAT_ORPHAN_FILE  0x1000u

#define INCOMPAT_FILETYPE   0x0002u
#define INCOMPAT_RECOVER    0x0004u
#define INCOMPAT_JOURNAL_DEV 0x0008u
#define INCOMPAT_META_BG    0x0010u
#define INCOMPAT_EXTENTS    0x0040u
#define INCOMPAT_64BIT      0x0080u
#define INCOMPAT_MMP        0x0100u
#define INCOMPAT_FLEX_BG    0x0200u
#define INCOMPAT_EA_INODE   0x0400u
#define INCOMPAT_DIRDATA    0x1000u
#define INCOMPAT_CSUM_SEED  0x2000u
#define INCOMPAT_LARGEDIR   0x4000u
#define INCOMPAT_INLINE     0x8000u

#define RO_COMPAT_SPARSE    0x0001u
#define RO_COMPAT_LARGEFILE 0x0002u
#define RO_COMPAT_BTREE_DIR 0x0004u
#define RO_COMPAT_HUGE_FILE 0x0008u
#define RO_COMPAT_GDT_CSUM  0x0010u
#define RO_COMPAT_DIR_NLINK 0x0020u
#define RO_COMPAT_EXTRA_ISIZE 0x0040u
#define RO_COMPAT_QUOTA     0x0100u
#define RO_COMPAT_BIGALLOC  0x0200u
#define RO_COMPAT_METADATA_CSUM 0x0400u
#define RO_COMPAT_READONLY  0x1000u
#define RO_COMPAT_PROJECT   0x2000u
#define RO_COMPAT_VERITY    0x8000u
#define RO_COMPAT_ORPHAN_PRESENT 0x10000u

#define INODE_FL_INDEX      0x00001000u     /* i_flags: a hashed-index directory */
#define INODE_FL_EXTENTS    0x00080000u     /* i_flags: i_block is an extent tree */
#define INODE_FL_INLINE     0x10000000u     /* i_flags: the data is in the inode */
#define EXTENT_MAGIC        0xF30Au

/* i_mode: i quattro bit alti sono il tipo */
#define MODE_TIPO           0xF000u
#define MODE_DIR            0x4000u
#define MODE_FILE           0x8000u
#define MODE_LINK           0xA000u     /* a symbolic link (0.382) */
#define MODE_SOCK           0xC000u     /* a unix socket's name (0.384) */
#define MODE_FIFO           0x1000u

/* file_type nelle voci di directory, quando FILETYPE e' attiva */
#define DIRTIPO_FILE        1u
#define DIRTIPO_DIR         2u
#define DIRTIPO_LINK        7u

/* A FAST LINK keeps its target in i_block (60 bytes) and has no data block:
 * i_block is text there, never block numbers - whoever frees or maps the
 * blocks of an inode asks this first (0.382). i_blocks counts the extended
 * attributes' block too (i_file_acl), so that one is taken away. */
static inline int ext2_link_veloce(const uint8_t *inode, uint32_t dim_blocco)
{
    uint32_t modo = (uint32_t)inode[0] | ((uint32_t)inode[1] << 8);
    uint32_t b512 = (uint32_t)inode[28] | ((uint32_t)inode[29] << 8) |
                    ((uint32_t)inode[30] << 16) | ((uint32_t)inode[31] << 24);
    uint32_t acl  = (uint32_t)inode[104] | ((uint32_t)inode[105] << 8) |
                    ((uint32_t)inode[106] << 16) | ((uint32_t)inode[107] << 24);
    uint32_t flag = (uint32_t)inode[32] | ((uint32_t)inode[33] << 8) |
                    ((uint32_t)inode[34] << 16) | ((uint32_t)inode[35] << 24);

    if ((modo & MODE_TIPO) != MODE_LINK) return 0;
    if (flag & 0x10000000u) return 1;                   /* EXT4_INLINE_DATA_FL */
    if (acl != 0) b512 = b512 > dim_blocco / 512u ? b512 - dim_blocco / 512u : 0;
    return b512 == 0;
}

/* ! I DATI DI UN FILE A CORSE (0.235, @EXILLA-DISCO): up to this many
 * consecutive blocks in one disk command, read or written. */
#define CORSA_MAX           64u

/* --- lettura e scrittura little-endian non allineata ------------------------- */
static inline uint16_t le16(const uint8_t *p)
{
    return (uint16_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8));
}

static inline uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* The size of an inode, 64 bits (0.408): i_size_high is there for files
 * only, on an ext2 directory the same field is i_dir_acl. */
static inline uint64_t ext_misura(const uint8_t *inode)
{
    uint64_t alta = (le16(inode) & MODE_TIPO) == MODE_FILE ? le32(inode + 108) : 0u;

    return (alta << 32) | le32(inode + 4);
}

/* ! A DIRECTORY'S ENTRY AT p, WHOLE BEFORE THE BLOCK'S END (0.407)? Header,
 * rec_len and, when it is alive, its name: a damaged one had the driver read
 * past the block. No, and the walk of this block ends there. */
static inline int voce_intera(const uint8_t *b, uint32_t p, uint32_t fine)
{
    uint32_t rec;

    if (p + 8u > fine) return 0;
    rec = le16(b + p + 4);
    if (rec < 8u || p + rec > fine) return 0;
    return le32(b + p) == 0 || 8u + b[p + 6] <= rec;
}

static inline void p16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}

static inline void p32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;         p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

/* Why a volume is read-only (Ext2Mount.sola_lettura is their OR). */
#define EXT2_RO_FUNZIONI    0x01u   /* features the write module cannot handle */
#define EXT2_RO_MODULO      0x02u   /* no write module registered yet */
#define EXT2_RO_GIORNALE    0x04u   /* journal needs recovery, not replayed */
#define EXT2_RO_CHIUSO      0x10u   /* closed at shutdown: journal shut, no more writes */
#define EXT2_RO_CHIESTO     0x08u   /* mount -r: the module is never asked, and
                                       nothing - not even a journal replay -
                                       writes the disk (kernel 0.265) */

typedef struct {
    uint8_t  usato;
    int      blkdev;

    uint32_t dim_blocco;
    uint32_t sett_per_blocco;
    uint32_t primo_dato;
    uint32_t blocchi_per_gruppo;
    uint32_t inode_per_gruppo;
    uint32_t dim_inode;
    uint32_t n_gruppi;
    uint32_t n_blocchi;
    uint32_t n_inode;
    uint32_t blocchi_liberi;
    uint32_t inode_liberi;
    uint32_t primo_inode;          /* s_first_ino: sotto sono riservati */
    uint32_t punt_per_blocco;      /* dim_blocco / 4 */
    uint32_t gdt_primo;            /* primo blocco della tabella descrittori */
    uint32_t dim_desc;             /* bytes per group descriptor: 32, or s_desc_size (64BIT) */
    uint32_t compat;               /* the superblock's three feature sets, */
    uint32_t incompat;             /* as read at mount: the module decides */
    uint32_t ro_compat;            /* from these what it can write */
    uint8_t  sola_lettura;         /* EXT2_RO_* bits; 0 = writable */
    uint8_t  ro_chiesto;           /* 1: mounted with -r (EXT2_RO_CHIESTO) */

    char     etichetta[17];

    /* 0.343 (voce 50): the mount table grows and its slots are apart, so a
     * mount carries its own index, and the write module keeps its state for
     * the volume here instead of in tables of its own as long as the old
     * ceiling. The kernel never reads the three below; they start at 0. */
    int      indice;
    void    *mod_vol;               /* the module's Ext4Vol */
    void    *mod_gio;               /* the module's Giornale, NULL = none */
    uint8_t  mod_super_sporco;      /* the module owes a superblock write */
    uint32_t riservati;             /* s_r_blocks_count: root's only (voce 131,
                                       statfs); at the end, the module's
                                       offsets above stay as they were */
} Ext2Mount;

/* The kernel's working buffers - one per kind of block, see "I BUFFER DI
 * LAVORO" in ext2.c - and the cache of the last block of pointers. */
typedef struct {
    uint8_t  b_dati[EXT2_BLOCCO_MAX];   /* file data, or a directory block */
    uint8_t  b_ind [EXT2_BLOCCO_MAX];   /* a block of pointers (cached) */
    uint8_t  b_ino [EXT2_BLOCCO_MAX];   /* a block of the inode table */
    uint8_t  b_ext [EXT2_BLOCCO_MAX];   /* a block of the extent tree */
    uint8_t  b_desc[EXT2_BLOCCO_MAX];   /* a block of group descriptors */
    uint32_t ind_num;                   /* which block b_ind holds... */
    int      ind_mnt;                   /* ...of which mount; -1 = none */
    int      ind_sporco;                /* b_ind has pointers not yet on disk */
} Ext2Stato;

/* What the write module gives the kernel (Ext2Interfaccia.registra). The
 * three masks are the features it can WRITE; monta() is asked for every
 * volume that has only those, and says yes (0) or no (<0, with a reason in
 * the log) - a journal to replay, a checksum it cannot verify. */
typedef struct {
    uint32_t    abi;                    /* EXT2_IF_ABI */
    const char *nome;

    uint32_t    compat, incompat, ro_compat;

    int  (*monta)   (int mnt);
    void (*smonta)  (int mnt);

    int  (*create)  (int mnt, const char *p, uint32_t uid, uint32_t gid, uint32_t modo);
    int  (*chown)   (int mnt, const char *p, uint32_t uid, uint32_t gid);
    int  (*chmod)   (int mnt, const char *p, uint32_t modo);
    int  (*mkdir)   (int mnt, const char *p, uint32_t uid, uint32_t gid, uint32_t modo);
    int  (*rmdir)   (int mnt, const char *p);
    int  (*unlink)  (int mnt, const char *p);
    int  (*rename)  (int mnt, const char *da, const char *a);
    int  (*write)   (int mnt, const char *p, const void *buf, uint32_t size,
                     uint64_t offset);          /* ABI 10 (0.408): 64 bits, -EFBIG past the end */
    int  (*truncate)(int mnt, const char *p, uint64_t nuova_dim);
    int  (*sync)    (int mnt);
    /* A file of this volume was closed (its last descriptor). What the
     * module keeps between write()s - blocks set aside for a file being
     * appended to, the superblock's counters - goes to the disk here. */
    void (*chiudi)  (int mnt);
    /* The last descriptor of a file went: what is kept between write()s goes,
     * the journal may wait. tempo: every second, from the kernel. */
    void (*file_chiuso)(int mnt);
    void (*tempo)   (int mnt);

    /* THE JOURNAL HOOKS (kernel 0.265, ext3). The kernel's block functions
     * call them for every volume; the module answers at once for a volume
     * it does not journal. NULL = no journal anywhere.
     *   giornale_leggi   after a read of blocks n..n+quanti-1 into dst: the
     *                    copies the open transaction holds go over it -
     *                    a metadata block is on the disk only after commit;
     *   giornale_scrivi  instead of writing metadata block n: 0 = it is in
     *                    the transaction, 1 = not journaled (the kernel
     *                    writes it), <0 = error;
     *   giornale_dati    before a data run is written straight to the
     *                    disk: if a block of it is in the transaction, the
     *                    module commits first. 0 = go on, <0 = error. */
    void (*giornale_leggi) (Ext2Mount *m, uint32_t n, uint32_t quanti, void *dst);
    int  (*giornale_scrivi)(Ext2Mount *m, uint32_t n, const void *src);
    int  (*giornale_dati)  (Ext2Mount *m, uint32_t n, uint32_t quanti);
    /* (ABI 6, kernel 0.373) the dates of a file: utimensat, futimens. quali:
     * EXT2_TEMPI_A sets i_atime, EXT2_TEMPI_M i_mtime; i_ctime becomes now. */
    int  (*tempi)  (int mnt, const char *p, uint32_t atime, uint32_t mtime,
                    uint32_t quali);
    /* (ABI 7, kernel 0.382) a symbolic link p -> dest, owned by uid/gid; and
     * a second name `nuovo` for the file `esistente` (a hard link, the same
     * volume). 0, -2 the name is taken, -3 too many links, -1 otherwise. */
    int  (*symlink)(int mnt, const char *p, const char *dest, uint32_t uid, uint32_t gid);
    int  (*link)   (int mnt, const char *esistente, const char *nuovo);
    /* (ABI 8, kernel 0.384) a name with no data and a type of its own:
     * modo = MODE_SOCK or MODE_FIFO | permissions. A bound unix socket's
     * name is one, as on Linux - LibreOffice clears an orphan single-instance
     * socket only when stat() says S_IFSOCK. 0, -2 the name is taken, -1
     * otherwise (another type included). */
    int  (*mknod)  (int mnt, const char *p, uint32_t modo, uint32_t uid, uint32_t gid);
    /* (ABI 9, kernel 0.388) extended attributes: set indice.nome to
     * val[0..lung) or, val NULL, take it away; modo XATTR_CREATE 1,
     * XATTR_REPLACE 2. 0 or -errno (ENODATA, EEXIST, ENOSPC, EIO). The
     * format: ext2_xattr.h. */
    int  (*xattr)  (int mnt, const char *p, uint32_t indice, const char *nome,
                    const void *val, uint32_t lung, int modo);
} Ext2Ops;
#define EXT2_TEMPI_A 1u
#define EXT2_TEMPI_M 2u

/* What the kernel gives the write module: found by name ("ext2") through
 * the module table (modulo.h). Everything a write needs from the read side,
 * so the module does not carry a second copy of the reading code. */
typedef struct {
    uint32_t    abi;                    /* EXT2_IF_ABI */
    uint32_t    dim_mount;              /* sizeof(Ext2Mount) */
    uint32_t    dim_stato;              /* sizeof(Ext2Stato) */
    volatile uint32_t   max_mount;      /* slots now: grows (0.343) */

    Ext2Mount **volatile mnt;           /* [max_mount], each slot apart */
    Ext2Stato  *st;

    int      (*leggi_blocco)   (Ext2Mount *m, uint32_t n, void *dst);
    int      (*scrivi_blocco)  (Ext2Mount *m, uint32_t n, const void *src);
    int      (*scrivi_corsa)   (Ext2Mount *m, uint32_t n, uint32_t quanti,
                                const void *src);
    int      (*leggi_indiretto)(Ext2Mount *m, int mnt, uint32_t n);
    int      (*ind_riversa)    (Ext2Mount *m);
    int      (*leggi_inode)    (Ext2Mount *m, uint32_t numero, uint8_t *dst);
    uint32_t (*mappa_blocco)   (Ext2Mount *m, int mnt, const uint8_t *inode,
                                uint32_t n);
    uint32_t (*cerca_voce)     (Ext2Mount *m, int mnt, const uint8_t *inode_dir,
                                const char *seg, uint32_t seg_len);
    uint32_t (*risolvi)        (Ext2Mount *m, int mnt, const char *percorso,
                                uint8_t *out);

    int      (*blk_read)       (int dev, uint64_t lba, uint32_t n, void *buf);
    int      (*blk_write)      (int dev, uint64_t lba, uint32_t n, const void *buf);
    int      (*blk_flush)      (int dev);
    uint32_t (*ora_unix)       (void);

    int      (*registra)       (const Ext2Ops *ops);
} Ext2Interfaccia;

#endif /* EXT2_INTERNO_H */
