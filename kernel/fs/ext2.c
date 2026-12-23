/* =============================================================================
 * kernel/fs/ext2.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * Lettura di un filesystem ext2. Vedi kernel/include/ext2.h per il perche'
 * sia in sola lettura.
 *
 * -----------------------------------------------------------------------
 * QUALI VOLUMI ACCETTA, E PERCHE' RIFIUTARE E' PIU' SICURO CHE PROVARCI
 *
 * ext2 dichiara le proprie funzionalita' in tre insiemi, e la differenza
 * fra i tre e' precisamente cosa fare quando non le si conosce:
 *
 *   s_feature_compat     si puo' ignorare del tutto.
 *   s_feature_ro_compat  se non la conosci, monta in SOLA LETTURA.
 *   s_feature_incompat   se non la conosci, NON MONTARE.
 *
 * La terza e' la ragione per cui questo driver rifiuta invece di provarci:
 * una funzionalita' incompatibile cambia il significato dei campi che gia'
 * si sanno leggere. Un volume con COMPRESSION o con extent (ext4) ha
 * i_block che non contiene numeri di blocco: leggerlo "come se" restituisce
 * dati presi da posizioni arbitrarie del disco, in silenzio.
 *
 * Essendo in sola lettura, di ro_compat non ci importa niente: qualunque
 * cosa dichiari, noi non scriviamo comunque.
 *
 * -----------------------------------------------------------------------
 * LE TRAPPOLE DEL FORMATO
 *
 *   1. La dimensione del blocco NON e' fissa: 1024 << s_log_block_size.
 *      /bin/mkfs scrive sempre 1024, ma mke2fs usa 4096 sui volumi grandi,
 *      e un volume creato su Linux e' il caso normale, non l'eccezione.
 *
 *   2. s_first_data_block vale 1 con blocchi da 1024 e 0 con blocchi piu'
 *      grandi. Cambia il calcolo di dove comincia OGNI gruppo, quindi
 *      cablarlo a 1 produce un driver che funziona solo sui volumi che ci
 *      siamo formattati da soli.
 *
 *   3. La dimensione dell'inode e' 128 solo in revisione 0. In revisione 1
 *      la dice s_inode_size, e su ext2 moderni e' spesso 256: usare 128
 *      significa leggere ogni inode dispari a meta' del precedente.
 *
 *   4. i_blocks e' in unita' da 512 byte e NON dice quanti blocchi legge
 *      il file: comprende gli indiretti. La dimensione utile e' i_size.
 *
 *   5. Un file SPARSO ha voci i_block a zero in mezzo, e il blocco 0 non
 *      e' un blocco: significa "qui ci sono zeri". Leggerlo come blocco
 *      restituirebbe il record di avvio del volume dentro il file.
 *
 * -----------------------------------------------------------------------
 * NIENTE CACHE, E IL PREZZO CHE SI PAGA
 *
 * Ogni lettura va al livello a blocchi. Un file letto in sequenza rilegge
 * il blocco indiretto una volta per ogni blocco di dati — su un file da
 * 64 KB con blocchi da 1024 sono 64 letture in piu'.
 *
 * E' lento e volutamente cosi': una cache e' lo strato in cui un driver
 * appena scritto sbaglia in modo difficile da vedere, perche' l'errore si
 * manifesta come dati vecchi molto dopo l'operazione che li ha prodotti.
 * L'unica eccezione e' l'ULTIMO blocco indiretto letto, tenuto da parte:
 * costa quattro righe, elimina il grosso delle riletture, e non puo'
 * restituire dati stantii perche' il volume e' in sola lettura.
 * ============================================================================= */

#include "kernel.h"
#include "posti.h"
#include "ext2.h"
#include "ext2_interno.h"
#include "blk.h"
#include "vol.h"
#include "rtc.h"
#include "syscall.h"  /* ERR and the errno values: links (0.382) */
#include "kmalloc.h"
#include "ext2_xattr.h" /* extended attributes (0.388) */

/* =============================================================================
 * EXT3 AND EXT4, READ HERE, WRITTEN BY THE MODULE (@EXT4-MODULO, 2026-10)
 *
 * ext4 is backward compatible: a driver that reads ext4 also reads ext2 and
 * ext3, so this file grows instead of getting a twin. What a volume made by
 * Linux today needs, for READING:
 *   - EXTENTS: a file's blocks are runs (start, length) in a small tree
 *     whose root sits where i_block used to hold the pointers (extent_map);
 *   - 64BIT: group descriptors are s_desc_size bytes, not 32;
 *   - FLEX_BG: bitmaps and inode tables are elsewhere, but the descriptors
 *     say where, and that is all reading uses;
 *   - large inodes (256 bytes) were already handled;
 *   - indexed directories (dir_index) are read linearly: the index lives
 *     inside entries whose inode is 0 or whose length covers it, so a
 *     plain scan skips it. Same for the checksum tail of each block.
 *   - the journal (ext3) is read by the module when it mounts the volume
 *     for writing; read-only, a volume marked RECOVER is read as it is on
 *     disk, and the log says the newest changes may be missing.
 *
 * ! WRITING IS NOT HERE AT ALL (kernel 0.263). It is /dev/ext4.mod
 * (kernel/moduli/ext4/), loaded right after the root is mounted. Until it
 * registers, every ext2/3/4 volume is read-only (EXT2_RO_MODULO); when it
 * does, it says which features it can write, and each volume that has only
 * those - and that its monta() accepts - becomes writable (valuta()).
 * The write calls below are stubs: they check the volume is writable HERE,
 * in the kernel, and then call the module.
 *
 * Still refused at mount: COMPRESSION, JOURNAL_DEV (that is a journal, not
 * a file system), META_BG (descriptors scattered over the disk), ENCRYPT,
 * and any bit this list does not know. INLINE_DATA is accepted at mount, and
 * a file whose data is inside its inode is refused when read, with a message.
 * ============================================================================= */
#define INCOMPAT_LETTURA    (INCOMPAT_FILETYPE | INCOMPAT_RECOVER | INCOMPAT_EXTENTS | \
                             INCOMPAT_64BIT | INCOMPAT_MMP | INCOMPAT_FLEX_BG |       \
                             INCOMPAT_EA_INODE | INCOMPAT_CSUM_SEED | INCOMPAT_LARGEDIR | \
                             INCOMPAT_INLINE)

/* Grows (kernel 0.343, voce 50): it was Ext2Mount[4]; see posti.h. The
 * write module sees it through g_interfaccia, updated at every growth. */
static Ext2Mount **volatile g_mnt;
static volatile int g_mnt_n;
POSTI_CRESCI(ext2_posti_cresci_, Ext2Mount, g_mnt, g_mnt_n, 4)
static int ext2_posti_cresci(void);

/* =============================================================================
 * I BUFFER DI LAVORO, E PERCHE' SONO CINQUE E NON UNO
 *
 * Sono globali e non per montaggio perche' le syscall di EX-OS non si
 * annidano: un'operazione finisce prima che cominci la successiva (il
 * lucchetto del VFS). Se un giorno il kernel diventasse rientrante
 * andrebbero dentro Ext2Mount, ed e' scritto qui perche' quel giorno sia una
 * modifica e non una caccia.
 *
 * Ma sono CINQUE, uno per ogni genere di blocco, e questa e' la decisione
 * piu' importante di tutto il file.
 *
 * Con un buffer solo, ogni funzione che ne chiama un'altra perde cio' che
 * aveva in mano. Scorrere una directory e leggere l'inode di una voce si
 * pestano i piedi: al ritorno il "blocco della directory" contiene una
 * tabella di inode, e il ciclo continua a scorrerla credendo che siano
 * voci. In lettura il sintomo sono nomi inventati; in SCRITTURA la stessa
 * confusione fa scrivere una voce di directory dentro una tabella di
 * inode, cioe' corrompe il volume in un punto che non c'entra niente con
 * l'operazione richiesta.
 *
 * Con un buffer per genere il problema non puo' presentarsi: nessuna
 * funzione tocca il buffer di un'altra, e chi legge il codice vede dal
 * NOME quale contenuto sta guardando.
 *
 * ! SONO IN UNA STRUTTURA (Ext2Stato) perche' il modulo di scrittura lavora
 * sugli STESSI buffer e sulla stessa cache dell'indiretto: vedi
 * kernel/include/ext2_interno.h. I nomi restano quelli di sempre.
 * ============================================================================= */
static Ext2Stato g_st;

#define b_dati       (g_st.b_dati)
#define b_ind        (g_st.b_ind)
#define b_ino        (g_st.b_ino)
#define b_ext        (g_st.b_ext)
#define b_desc       (g_st.b_desc)
#define g_ind_num    (g_st.ind_num)
#define g_ind_mnt    (g_st.ind_mnt)
#define g_ind_sporco (g_st.ind_sporco)

/* The write module, once it has registered (ext2_registra). */
static const Ext2Ops *g_ops = NULL;

static Ext2Mount *prendi(int mnt)
{
    if (mnt < 0 || mnt >= g_mnt_n) return NULL;
    if (!g_mnt[mnt]->usato) return NULL;
    return g_mnt[mnt];
}

/* The volume's room, for statfs (voce 131): the counters the write module
 * keeps up to date (blocks reserved for a file being appended to count as
 * used, as they are on the disk). */
int ext2_spazio(int mnt, VfsSpazio *s)
{
    Ext2Mount *m = prendi(mnt);

    if (m == NULL) return -1;
    s->dim_blocco   = m->dim_blocco;
    s->blocchi      = m->n_blocchi;
    s->liberi       = m->blocchi_liberi;
    s->disponibili  = m->blocchi_liberi > m->riservati ? m->blocchi_liberi - m->riservati : 0;
    s->inode        = m->n_inode;
    s->inode_liberi = m->inode_liberi;
    s->sola_lettura = m->sola_lettura != 0;
    s->nome_max     = 255;
    return 0;
}

/* The mount, for an operation that WRITES: NULL also when the volume is
 * read-only. The VFS already refuses with EROFS; this is the second lock,
 * for any path that reaches the driver directly - and it is in the kernel,
 * so a module cannot be asked to write what the kernel has not allowed. */
static Ext2Mount *prendi_scrivibile(int mnt)
{
    Ext2Mount *m = prendi(mnt);

    if (m != NULL && (m->sola_lettura || g_ops == NULL)) {
        klog(LOG_WARN, "EXT2: write refused, the volume is read-only (%s)",
             (m->sola_lettura & EXT2_RO_MODULO) ? "no write module" :
             (m->sola_lettura & EXT2_RO_GIORNALE) ? "journal not replayed" :
             (m->sola_lettura & EXT2_RO_CHIESTO) ? "mounted read-only" :
                                                     "features not writable");
        return NULL;
    }
    return m;
}

/* =============================================================================
 * Accesso ai blocchi
 * ============================================================================= */
static int leggi_blocco(Ext2Mount *m, uint32_t n, void *dst)
{
    if (n == 0 || n >= m->n_blocchi) {
        klog(LOG_ERROR, "EXT2: blocco %u fuori dal volume (%u)", n, m->n_blocchi);
        return -1;
    }
    if (blk_read(m->blkdev, (uint64_t)n * m->sett_per_blocco,
                 m->sett_per_blocco, dst) != 0) return -1;
    if (g_ops != NULL && g_ops->giornale_leggi != NULL)
        g_ops->giornale_leggi(m, n, 1u, dst);       /* ext3: see Ext2Ops */
    return 0;
}

/* ! I DATI DI UN FILE A CORSE (0.235, @EXILLA-DISCO): n blocchi consecutivi
 * sul disco in un solo comando, e senza passare dalla cache dei settori.
 * Firefox carica i suoi 275 MB e i suoi archivi un blocco da 4 KB per
 * comando ATA, ognuno con la sua attesa: le corse ne fanno uno ogni 256 KB.
 * CORSA_MAX sta in ext2_interno.h: la scrittura a corse e' del modulo. */

static int leggi_corsa(Ext2Mount *m, uint32_t n, uint32_t quanti, void *dst)
{
    if (n == 0 || n + quanti > m->n_blocchi) {
        klog(LOG_ERROR, "EXT2: corsa %u+%u fuori dal volume (%u)", n, quanti, m->n_blocchi);
        return -1;
    }
    if (blk_read_diretto(m->blkdev, (uint64_t)n * m->sett_per_blocco,
                         quanti * m->sett_per_blocco, dst) != 0) return -1;
    if (g_ops != NULL && g_ops->giornale_leggi != NULL)
        g_ops->giornale_leggi(m, n, quanti, dst);
    return 0;
}

/* See risolvi: g_ris_gen moves when a name may have changed (inside a
 * create/mkdir/rmdir/unlink/rename, a mount), g_ino_gen at every metadata
 * block written (an inode's size, times, pointers). */
static uint32_t g_ris_gen = 0;
static uint32_t g_ino_gen = 0;
static int      g_nomi    = 0;      /* >0: inside an operation on names */

static int scrivi_blocco(Ext2Mount *m, uint32_t n, const void *src)
{
    if (n == 0 || n >= m->n_blocchi) {
        klog(LOG_ERROR, "EXT2: scrittura del blocco %u fuori dal volume (%u)",
             n, m->n_blocchi);
        return -1;
    }

    /* La cache dei puntatori va invalidata QUI, non nei chiamanti.
     * Metterla nei chiamanti significa che il primo che se ne dimentica
     * legge un blocco indiretto vecchio subito dopo averlo riscritto, e
     * il file finisce a puntare ai blocchi che aveva prima. */
    if (g_ind_num == n && !g_ind_sporco) g_ind_mnt = -1;

    g_ino_gen++;        /* see risolvi */
    if (g_nomi > 0) g_ris_gen++;

    /* ext3: a metadata block goes into the open transaction, and reaches
     * its place on the disk only after the commit (see Ext2Ops). */
    if (g_ops != NULL && g_ops->giornale_scrivi != NULL) {
        int r = g_ops->giornale_scrivi(m, n, src);
        if (r <= 0) return r;
    }
    return blk_write(m->blkdev, (uint64_t)n * m->sett_per_blocco,
                     m->sett_per_blocco, src);
}

/* `quanti` consecutive blocks from `src` in one command (a file's data, see
 * leggi_corsa). The pointer cache is dropped if its block is among them,
 * for the same reason as in scrivi_blocco. */
volatile uint32_t g_ext2_dati_cmd, g_ext2_dati_sett;

static int scrivi_corsa(Ext2Mount *m, uint32_t n, uint32_t quanti, const void *src)
{
    if (n == 0 || quanti == 0 || quanti > CORSA_MAX || n + quanti > m->n_blocchi) {
        klog(LOG_ERROR, "EXT2: scrittura della corsa %u+%u fuori dal volume (%u)",
             n, quanti, m->n_blocchi);
        return -1;
    }
    if (g_ind_mnt >= 0 && g_ind_num >= n && g_ind_num < n + quanti) {
        if (g_ind_sporco) {
            klog(LOG_ERROR, "EXT2: a data run over the pending pointer block %u", g_ind_num);
            return -1;
        }
        g_ind_mnt = -1;
    }
    if (g_ops != NULL && g_ops->giornale_dati != NULL &&
        g_ops->giornale_dati(m, n, quanti) != 0) return -1;
    g_ext2_dati_cmd++;
    g_ext2_dati_sett += quanti * m->sett_per_blocco;
    return blk_write(m->blkdev, (uint64_t)n * m->sett_per_blocco,
                     quanti * m->sett_per_blocco, src);
}

/* Blocco di puntatori, con memoria dell'ultimo. Vedi la nota sulla cache
 * in testa al file. */
/* Mette sul disco il blocco di puntatori rimasto in memoria (vedi sopra). */
static int ind_riversa(Ext2Mount *m)
{
    if (!g_ind_sporco) return 0;
    g_ind_sporco = 0;
    g_ino_gen++;
    if (g_nomi > 0) g_ris_gen++;
    if (g_ind_mnt < 0) return -1;       /* non deve succedere: lo sporco e' sempre in cache */
    if (g_ops != NULL && g_ops->giornale_scrivi != NULL) {
        int r = g_ops->giornale_scrivi(m, g_ind_num, b_ind);
        if (r <= 0) return r;
    }
    return blk_write(m->blkdev, (uint64_t)g_ind_num * m->sett_per_blocco,
                     m->sett_per_blocco, b_ind);
}

static int leggi_indiretto(Ext2Mount *m, int mnt, uint32_t n)
{
    if (g_ind_mnt == mnt && g_ind_num == n) return 0;

    if (ind_riversa(m) != 0) { g_ind_mnt = -1; return -1; }

    if (leggi_blocco(m, n, b_ind) != 0) { g_ind_mnt = -1; return -1; }

    g_ind_mnt = mnt;
    g_ind_num = n;
    return 0;
}

/* =============================================================================
 * Inode
 * ============================================================================= */

/* Copia l'inode `numero` in `dst` (dim_inode byte, ma noi ne leggiamo 128:
 * i campi oltre i primi 128 byte sono estensioni che non usiamo).
 *
 * La formula e' quella della specifica, e le due divisioni sono il punto
 * in cui e' facile scambiarsi gli operandi:
 *   gruppo  = (numero - 1) / inode_per_gruppo
 *   indice  = (numero - 1) % inode_per_gruppo
 * L'inode 1 e' il PRIMO, non lo zero: dimenticare il -1 sposta ogni inode
 * di uno e fa leggere il file sbagliato con la massima naturalezza. */
static int leggi_inode(Ext2Mount *m, uint32_t numero, uint8_t *dst)
{
    uint32_t gruppo, indice, desc_blk, desc_off, itab, blk, off, i;

    if (numero == 0 || numero > m->n_inode) return -1;

    gruppo = (numero - 1u) / m->inode_per_gruppo;
    indice = (numero - 1u) % m->inode_per_gruppo;

    if (gruppo >= m->n_gruppi) return -1;

    /* Il descrittore del gruppo: 32 byte, nella tabella dei descrittori. */
    desc_blk = m->gdt_primo + (gruppo * m->dim_desc) / m->dim_blocco;
    desc_off = (gruppo * m->dim_desc) % m->dim_blocco;

    if (leggi_blocco(m, desc_blk, b_desc) != 0) return -1;
    itab = le32(b_desc + desc_off + 8);

    blk = itab + (indice * m->dim_inode) / m->dim_blocco;
    off = (indice * m->dim_inode) % m->dim_blocco;

    if (leggi_blocco(m, blk, b_ino) != 0) return -1;

    for (i = 0; i < 128u; i++) dst[i] = b_ino[off + i];

    /* ! A DIRECTORY'S SIZE IS CHECKED HERE, ONCE FOR EVERY LOOP THAT WALKS ONE
     * (0.407): whole blocks, and no more than the volume has. With 0xFFFFFFFF
     * on a rotten stick `off` wrapped to zero and the walk went round forever
     * with the VFS's lock in its pocket: nobody read a file any more. */
    if ((le16(dst) & MODE_TIPO) == MODE_DIR) {
        uint32_t dim = le32(dst + 4);

        if ((le32(dst + 32) & INODE_FL_INLINE)
                ? dim > m->dim_blocco
                : (dim % m->dim_blocco != 0 || dim / m->dim_blocco > m->n_blocchi)) {
            static uint32_t detto;

            if (detto != numero) {
                detto = numero;
                klog(LOG_ERROR, "EXT2: directory inode %u says %u bytes: damaged, "
                     "the volume needs e2fsck", numero, dim);
            }
            return -1;
        }
    }
    return 0;
}

/* Numero del blocco fisico che contiene il blocco logico `n` del file.
 *
 * Ritorna 0 se il blocco non e' allocato: e' un FILE SPARSO, e in ext2 il
 * blocco 0 non e' un blocco ma significa "qui ci sono zeri". Chi chiama
 * deve riempire di zeri, non leggere il blocco 0 — che e' il record di
 * avvio del volume. */
/* =============================================================================
 * extent_map — logical block n of a file whose i_block is an extent tree
 *
 * The tree: a 12-byte header (magic 0xF30A, entries, max, depth) followed
 * by 12-byte entries. At depth 0 the entries are LEAVES: first logical
 * block, length, physical start (48 bits). Above, they are INDEX entries:
 * first logical block and the physical block of the node below. At each
 * level the entry that matters is the last one whose first block is <= n.
 *
 * Returns 0 for a hole, for an extent marked "uninitialized" (allocated
 * but never written: it reads as zeros, length above 32768), and for
 * anything that does not look like a tree - a damaged node must not send
 * a read to a random place of the disk. A physical block above 4 G blocks
 * is refused the same way: this driver counts blocks in 32 bits.
 * ============================================================================= */
static uint32_t g_ext_resto = 0;    /* blocks of the extent from n on, n included */

/* ! 0 FROM THE MAP MEANS A HOLE, and a hole reads as zeros. A map that could not
 * read its own tree says so here, or a disk error becomes zeros handed over as
 * good data (voce 59). Under the lock of the filesystem, like g_ext_resto. */
static int g_mappa_errore = 0;

static uint32_t extent_map(Ext2Mount *m, const uint8_t *inode, uint32_t n)
{
    const uint8_t *nodo = inode + 40u;          /* the root, inside i_block */
    uint32_t       spazio = 60u;                /* bytes available to this node */
    uint32_t       livelli = 0;

    for (;;) {
        uint32_t voci, prof, i, scelta;

        if (le16(nodo) != EXTENT_MAGIC) { g_mappa_errore = 1; return 0; }
        voci = le16(nodo + 2);
        prof = le16(nodo + 6);
        if (voci == 0 || 12u + voci * 12u > spazio) return 0;

        /* the last entry starting at or before n (entries are sorted) */
        scelta = voci;
        for (i = 0; i < voci; i++) {
            if (le32(nodo + 12u + i * 12u) <= n) scelta = i;
            else break;
        }
        if (scelta == voci) return 0;           /* n is before the first one: a hole */

        {
            const uint8_t *e = nodo + 12u + scelta * 12u;

            if (prof == 0) {
                uint32_t primo = le32(e);
                uint32_t lung  = le16(e + 4);
                uint32_t alto  = le16(e + 6);
                uint32_t basso = le32(e + 8);

                if (lung > 32768u) return 0;    /* uninitialized: zeros */
                if (n - primo >= lung) return 0;
                if (alto != 0) return 0;        /* beyond 32-bit block numbers */
                g_ext_resto = lung - (n - primo);
                return basso + (n - primo);
            } else {
                uint32_t foglia = le32(e + 4);
                uint32_t alto   = le16(e + 8);

                if (alto != 0 || foglia == 0) return 0;
                if (++livelli > 5u) return 0;   /* ext4 trees are at most 5 deep */
                if (leggi_blocco(m, foglia, b_ext) != 0) { g_mappa_errore = 1; return 0; }
                nodo   = b_ext;
                spazio = m->dim_blocco;
            }
        }
    }
}

static uint32_t mappa_blocco(Ext2Mount *m, int mnt, const uint8_t *inode,
                             uint32_t n)
{
    uint32_t ppb = m->punt_per_blocco;
    uint32_t p;

    if (le32(inode + 32u) & INODE_FL_EXTENTS) return extent_map(m, inode, n);

    /* --- 12 blocchi diretti --- */
    if (n < 12u) return le32(inode + 40u + n * 4u);
    n -= 12u;

    /* --- indiretto semplice --- */
    if (n < ppb) {
        p = le32(inode + 40u + 12u * 4u);
        if (p == 0) return 0;
        if (leggi_indiretto(m, mnt, p) != 0) { g_mappa_errore = 1; return 0; }
        return le32(b_ind + n * 4u);
    }
    n -= ppb;

    /* --- indiretto doppio --- */
    if (n < ppb * ppb) {
        p = le32(inode + 40u + 13u * 4u);
        if (p == 0) return 0;
        if (leggi_indiretto(m, mnt, p) != 0) { g_mappa_errore = 1; return 0; }
        p = le32(b_ind + (n / ppb) * 4u);
        if (p == 0) return 0;
        if (leggi_indiretto(m, mnt, p) != 0) { g_mappa_errore = 1; return 0; }
        return le32(b_ind + (n % ppb) * 4u);
    }
    n -= ppb * ppb;
    if (n / (ppb * ppb) >= ppb) return 0;       /* past what three levels hold (0.408) */

    /* --- indiretto triplo ---
     * Serve davvero: con blocchi da 1024 il doppio indiretto si ferma a
     * ~64 MB, e /bin/mkfs formatta proprio a 1024. Un driver che si ferma
     * al doppio leggerebbe correttamente i primi 64 MB di un file e poi
     * darebbe zeri, che e' il modo peggiore di fallire. */
    p = le32(inode + 40u + 14u * 4u);
    if (p == 0) return 0;
    if (leggi_indiretto(m, mnt, p) != 0) { g_mappa_errore = 1; return 0; }
    p = le32(b_ind + (n / (ppb * ppb)) * 4u);
    if (p == 0) return 0;
    if (leggi_indiretto(m, mnt, p) != 0) { g_mappa_errore = 1; return 0; }
    p = le32(b_ind + ((n / ppb) % ppb) * 4u);
    if (p == 0) return 0;
    if (leggi_indiretto(m, mnt, p) != 0) { g_mappa_errore = 1; return 0; }
    return le32(b_ind + (n % ppb) * 4u);
}

/* =============================================================================
 * Percorsi
 *
 * A differenza di kernel/fs/fat12.c, che risolve un livello solo, qui i
 * percorsi sono profondi quanto si vuole: ext2 non ha la directory radice
 * a dimensione fissa che rendeva conveniente quella scorciatoia.
 * ============================================================================= */

/* Confronta `nome` (len byte, non terminato) col segmento in `seg`. */
static int nome_uguale(const uint8_t *nome, uint32_t len, const char *seg,
                       uint32_t seg_len)
{
    uint32_t i;

    if (len != seg_len) return 0;
    for (i = 0; i < len; i++) if ((char)nome[i] != seg[i]) return 0;
    return 1;
}

/* Cerca `seg` dentro la directory `inode_dir`. Ritorna il numero di inode,
 * o 0 se non c'e'. */
static uint32_t cerca_voce(Ext2Mount *m, int mnt, const uint8_t *inode_dir,
                           const char *seg, uint32_t seg_len)
{
    uint32_t dim = le32(inode_dir + 4);
    uint32_t off = 0;

    while (off < dim) {
        uint32_t blk = mappa_blocco(m, mnt, inode_dir, off / m->dim_blocco);
        uint32_t p   = 0;

        if (blk == 0) { off += m->dim_blocco; continue; }
        if (leggi_blocco(m, blk, b_dati) != 0) return 0;

        while (p + 8u <= m->dim_blocco) {
            uint32_t ino = le32(b_dati + p);
            uint32_t rec = le16(b_dati + p + 4);
            uint32_t len = b_dati[p + 6];

            /* Un rec_len di zero non avanza: il ciclo girerebbe per
             * sempre su una directory corrotta. Fermarsi e' l'unica
             * risposta giusta — un kernel che si pianta leggendo una
             * directory e' peggio di uno che dice "non trovato". */
            if (!voce_intera(b_dati, p, m->dim_blocco)) break;

            if (ino != 0 && nome_uguale(b_dati + p + 8, len, seg, seg_len))
                return ino;

            p += rec;
        }

        off += m->dim_blocco;
    }

    return 0;
}

/* (0.382) 1 when the last failed walk stopped on a symbolic link in the
 * middle of the path: ext2_link_primo walks again only then, and a path
 * that is simply missing (a library looked for along LD_LIBRARY_PATH)
 * costs no second walk. */
static int g_ris_su_link;

/* Risolve un percorso assoluto interno al volume. Ritorna il numero di
 * inode e lascia l'inode in `out` (128 byte). 0 se non esiste. */
static uint32_t risolvi_dal_disco(Ext2Mount *m, int mnt, const char *percorso,
                                  uint8_t *out)
{
    uint32_t ino = INODE_RADICE;
    uint32_t i = 0;

    g_ris_su_link = 0;

    if (leggi_inode(m, ino, out) != 0) return 0;
    if (percorso == NULL || percorso[0] != '/') return 0;

    i = 1;
    while (percorso[i]) {
        uint32_t inizio = i, len;

        while (percorso[i] && percorso[i] != '/') i++;
        len = i - inizio;

        if (len > 0) {
            /* Ogni segmento intermedio dev'essere una directory: senza
             * questo controllo "/file/altro" cercherebbe dentro i byte di
             * un file normale interpretandoli come voci di directory. */
            if ((le16(out) & MODE_TIPO) != MODE_DIR) {
                g_ris_su_link = (le16(out) & MODE_TIPO) == MODE_LINK;
                return 0;
            }

            ino = cerca_voce(m, mnt, out, percorso + inizio, len);
            if (ino == 0) return 0;
            if (leggi_inode(m, ino, out) != 0) return 0;
        }

        if (percorso[i] == '/') i++;
    }

    return ino;
}

/* =============================================================================
 * ! A read() OF 4 KB WALKED THE WHOLE PATH (kernel 0.305, 2 November 2026).
 * The VFS names a file by its path, so each read started from the root: for
 * every directory the group descriptor, the inode table, the directory blocks.
 * On the laptop reading a 215 MB file 4 KB at a time copied 26 GB of metadata
 * out of the sector cache, 512 KB for each 4 KB of file, and came to 9 MB/s
 * with not one command to the disk.
 *
 * So the last paths found are kept with their inode. Failures are not kept.
 * Under the VFS lock, like b_desc and the other buffers of this file.
 *
 * ! UNTIL 0.333 ANY METADATA BLOCK WRITTEN FORGOT THEM ALL (analisi_kernel
 * voce 56): MariaDB writing a table rewrote the inode (size, mtime) and the
 * bitmaps at every write(), so every read() and write() after walked the
 * path from the root again. Now two counters:
 *   g_ris_gen  the NAME -> inode number: moves only inside an operation on
 *              names (VIA_NOMI: create, mkdir, rmdir, unlink, rename - at
 *              every block they write, as before, and before and after) and
 *              at a mount. Nothing else changes a directory: write() and
 *              truncate() of a directory are refused by the VFS.
 *   g_ino_gen  the inode's 128 bytes: moves at every metadata block written
 *              (scrivi_blocco, ind_riversa). A hit with an old g_ino_gen keeps
 *              the number and reads the inode again: two blocks from the
 *              sector cache instead of the whole path.
 * ============================================================================= */
#define RIS_VOCI  16u
#define RIS_NOME  116u

typedef struct {
    int      mnt;
    uint32_t gen, igen, ino;
    uint8_t  inode[128];
    char     nome[RIS_NOME];
} VoceRisolvi;

static VoceRisolvi g_ris[RIS_VOCI];
static uint32_t    g_ris_prossima = 0;

static uint32_t risolvi(Ext2Mount *m, int mnt, const char *percorso, uint8_t *out)
{
    uint32_t i, k, ino, lung = 0;

    if (percorso != NULL)
        while (percorso[lung] != 0 && lung < RIS_NOME) lung++;
    if (percorso == NULL || lung >= RIS_NOME)
        return risolvi_dal_disco(m, mnt, percorso, out);

    for (i = 0; i < RIS_VOCI; i++) {
        VoceRisolvi *v = &g_ris[i];

        if (v->ino == 0 || v->gen != g_ris_gen || v->mnt != mnt) continue;
        for (k = 0; k <= lung && v->nome[k] == percorso[k]; k++) {}
        if (k <= lung) continue;
        if (v->igen != g_ino_gen) {
            if (leggi_inode(m, v->ino, v->inode) != 0) { v->ino = 0; break; }
            v->igen = g_ino_gen;
        }
        for (k = 0; k < 128u; k++) out[k] = v->inode[k];
        return v->ino;
    }

    ino = risolvi_dal_disco(m, mnt, percorso, out);
    if (ino != 0) {
        VoceRisolvi *v = &g_ris[g_ris_prossima];

        g_ris_prossima = (g_ris_prossima + 1u) % RIS_VOCI;
        v->mnt = mnt;
        v->gen = g_ris_gen;
        v->igen = g_ino_gen;
        v->ino = ino;
        for (k = 0; k < 128u; k++) v->inode[k] = out[k];
        for (k = 0; k <= lung; k++) v->nome[k] = percorso[k];
    }
    return ino;
}

/* =============================================================================
 * CAN THIS VOLUME BE WRITTEN? (kernel 0.263)
 *
 * Three answers, in this order, each one a bit of sola_lettura:
 *   no module registered          EXT2_RO_MODULO
 *   a feature the module does     EXT2_RO_FUNZIONI - every bit of the three
 *   not write                     sets must be among the module's: an
 *                                 unknown compat bit is safe to READ past,
 *                                 not to write past (dir_index is one)
 *   the module's monta() says no  EXT2_RO_GIORNALE - a journal it could not
 *                                 replay, a check that failed
 * ============================================================================= */
/* The module's monta() may replay a journal over directories already
 * resolved (valuta runs again when the module registers): an operation on
 * names for risolvi. */
static int monta_modulo(int mnt)
{
    int r;

    g_nomi++;
    g_ris_gen++;
    r = g_ops->monta(mnt);
    g_ris_gen++;
    g_nomi--;
    return r;
}

static void valuta(int mnt)
{
    Ext2Mount *m  = g_mnt[mnt];
    uint8_t    ro = 0;

    if (m->ro_chiesto) {
        ro = EXT2_RO_CHIESTO;
    } else if (g_ops == NULL) {
        ro = EXT2_RO_MODULO;
    } else if ((m->compat & ~g_ops->compat) || (m->incompat & ~g_ops->incompat) ||
               (m->ro_compat & ~g_ops->ro_compat)) {
        ro = EXT2_RO_FUNZIONI;
        klog(LOG_WARN, "EXT2: features %s cannot write (compat 0x%x, incompat 0x%x, "
                       "ro_compat 0x%x): READ-ONLY", g_ops->nome,
             m->compat & ~g_ops->compat, m->incompat & ~g_ops->incompat,
             m->ro_compat & ~g_ops->ro_compat);
    } else if (g_ops->monta != NULL && monta_modulo(mnt) != 0) {
        ro = EXT2_RO_GIORNALE;
        klog(LOG_WARN, "EXT2: %s refused to write volume '%s': READ-ONLY",
             g_ops->nome, m->etichetta);
    }
    m->sola_lettura = ro;
}

void vfs_ext2_rivaluta(void);

/* The write module registers here (through Ext2Interfaccia). Once: a second
 * module for the same job would leave two sets of write code with their own
 * private state on the same volumes. Every mounted volume is asked again,
 * and the VFS lifts read-only where it can. */
static int ext2_registra(const Ext2Ops *ops)
{

    if (ops == NULL || ops->abi != EXT2_IF_ABI) return -1;
    if (g_ops != NULL) {
        klog(LOG_ERROR, "EXT2: a write module (%s) is already registered", g_ops->nome);
        return -1;
    }
    if (!ops->create || !ops->chown || !ops->chmod || !ops->mkdir || !ops->rmdir ||
        !ops->unlink || !ops->rename || !ops->write || !ops->truncate || !ops->sync ||
        !ops->tempi || !ops->symlink || !ops->link || !ops->mknod || !ops->xattr)
        return -1;

    g_ops = ops;
    klog(LOG_INFO, "EXT2: write module %s registered", ops->nome);

    /* ! UNDER THE VFS LOCK: monta() may read the disk (a journal), and a
     * read in progress on the same volume uses the same buffers. */
    vfs_ext2_rivaluta();
    return 0;
}

/* Every mounted volume asked again (valuta). Only from vfs_ext2_rivaluta,
 * which holds the VFS lock. */
void ext2_rivaluta_montaggi(void)
{
    int i;

    for (i = 0; i < g_mnt_n; i++)
        if (g_mnt[i]->usato) valuta(i);
}

/* =============================================================================
 * Montaggio
 * ============================================================================= */
int ext2_mount(int blkdev)
{
    return ext2_mount_come(blkdev, 0);
}

int ext2_mount_come(int blkdev, int ro_chiesto)
{
    g_ris_gen++;        /* a mount number is used again: see risolvi */
    g_ino_gen++;

    Ext2Mount *m = NULL;
    uint8_t    sb[1024];
    uint32_t   log_bs, incompat, rev, i;
    int        slot = -1;

    for (i = 0; i < (uint32_t)g_mnt_n; i++)
        if (!g_mnt[i]->usato) { slot = (int)i; break; }

    if (slot < 0) {
        slot = g_mnt_n;
        if (ext2_posti_cresci() != 0) {
            klog(LOG_ERROR, "EXT2: niente memoria per un altro montaggio");
            return -1;
        }
    }

    m = g_mnt[slot];
    m->indice = slot;

    /* Il superblocco sta all'offset 1024 del volume, SEMPRE, qualunque sia
     * la dimensione del blocco. E' l'unica cosa che si puo' leggere prima
     * di sapere com'e' fatto il resto. */
    if (blk_read(blkdev, SUPER_OFFSET / 512u, 1024u / 512u, sb) != 0) {
        klog(LOG_ERROR, "EXT2: superblocco illeggibile");
        return -1;
    }

    if (le16(sb + 56) != EXT2_MAGIC) return -1;    /* non e' un ext2 */

    log_bs = le32(sb + 24);
    if (log_bs > 2u) {
        klog(LOG_ERROR, "EXT2: blocchi da 2^%u KB: oltre il massimo di %u byte",
             log_bs, BLOCCO_MAX);
        return -1;
    }

    rev      = le32(sb + 76);
    incompat = (rev >= 1u) ? le32(sb + 96) : 0u;

    /* Vedi in testa al file: una incompat sconosciuta cambia il
     * significato di campi che crediamo di saper leggere. Rifiutare e'
     * l'unica risposta corretta, e va DETTO quale bit ha fermato tutto,
     * altrimenti l'utente vede solo "non montabile". */
    if (incompat & ~(uint32_t)INCOMPAT_LETTURA) {
        klog(LOG_ERROR, "EXT2: incompatible features 0x%x not handled: mount refused",
             incompat & ~(uint32_t)INCOMPAT_LETTURA);
        return -1;
    }

    /* 64BIT: descriptors of s_desc_size bytes, and block counts that may
     * have a high half. A volume that needs it (above 16 TB with 4 KB
     * blocks) is refused: this driver counts blocks in 32 bits. */
    m->dim_desc = 32u;
    if (incompat & INCOMPAT_64BIT) {
        uint32_t dd = le16(sb + 254);

        if (dd >= 64u && dd <= 1024u && (dd & (dd - 1u)) == 0) m->dim_desc = dd;
        if (le32(sb + 0x150) != 0) {
            klog(LOG_ERROR, "EXT2: more than 2^32 blocks: mount refused");
            return -1;
        }
    }

    m->compat    = (rev >= 1u) ? le32(sb + 92)  : 0u;
    m->incompat  = incompat;
    m->ro_compat = (rev >= 1u) ? le32(sb + 100) : 0u;

    m->blkdev             = blkdev;
    m->dim_blocco         = 1024u << log_bs;
    m->sett_per_blocco    = m->dim_blocco / 512u;
    m->punt_per_blocco    = m->dim_blocco / 4u;
    m->n_inode            = le32(sb + 0);
    m->n_blocchi          = le32(sb + 4);
    m->blocchi_liberi     = le32(sb + 12);
    m->riservati          = le32(sb + 8);
    m->inode_liberi       = le32(sb + 16);
    m->primo_dato         = le32(sb + 20);

    /* s_first_ino esiste solo dalla revisione 1. In revisione 0 i primi
     * inode liberi cominciano dall'11 per convenzione fissa. */
    m->primo_inode = (rev >= 1u) ? le32(sb + 84) : 11u;
    if (m->primo_inode < 11u) m->primo_inode = 11u;

    m->blocchi_per_gruppo = le32(sb + 32);
    m->inode_per_gruppo   = le32(sb + 40);

    /* In revisione 0 la dimensione dell'inode non e' scritta e vale 128
     * per definizione. Leggere s_inode_size su un volume rev 0 significa
     * leggere un campo che non esiste. */
    m->dim_inode = (rev >= 1u) ? le16(sb + 88) : 128u;

    if (m->blocchi_per_gruppo == 0 || m->inode_per_gruppo == 0 ||
        m->dim_inode < 128u || m->dim_inode > m->dim_blocco) {
        klog(LOG_ERROR, "EXT2: superblocco incoerente: montaggio rifiutato");
        return -1;
    }

    m->n_gruppi = (m->n_blocchi - m->primo_dato + m->blocchi_per_gruppo - 1u)
                / m->blocchi_per_gruppo;

    /* La tabella dei descrittori sta nel blocco SUBITO DOPO il
     * superblocco. Con blocchi da 1024 il superblocco e' il blocco 1 e la
     * tabella comincia dal 2; con blocchi piu' grandi il superblocco vive
     * dentro il blocco 0 e la tabella comincia dall'1. Cablare "2"
     * funziona solo sui volumi che ci siamo formattati da soli. */
    m->gdt_primo = m->primo_dato + 1u;

    for (i = 0; i < 16u; i++) m->etichetta[i] = (char)sb[120 + i];
    m->etichetta[16] = '\0';

    m->ro_chiesto = ro_chiesto ? 1u : 0u;
    m->usato  = 1;
    g_ind_mnt = -1;

    klog(LOG_INFO, "EXT2: montato dispositivo %d: %u blocchi da %u byte, "
                   "%u inode da %u byte, %u gruppi, '%s'",
         blkdev, m->n_blocchi, m->dim_blocco, m->n_inode, m->dim_inode,
         m->n_gruppi, m->etichetta);

    valuta(slot);
    if (m->sola_lettura && (m->incompat & INCOMPAT_RECOVER))
        klog(LOG_WARN, "EXT2: the volume was not unmounted cleanly and its "
                       "journal is not replayed: the latest changes may be missing");

    return slot;
}

/* Nonzero if the volume is read-only (EXT2_RO_* bits): the VFS mounts it
 * read-only, and asks again when the write module registers. */
int ext2_sola_lettura(int mnt)
{
    Ext2Mount *m = prendi(mnt);
    return m ? m->sola_lettura : 1;
}

int ext2_umount(int mnt)
{
    Ext2Mount *m = prendi(mnt);

    if (m == NULL) return -1;
    if (g_ops != NULL && !m->sola_lettura && g_ops->smonta != NULL) g_ops->smonta(mnt);
    m->usato = 0;
    if (g_ind_mnt == mnt) g_ind_mnt = -1;
    return 0;
}

/* Shutdown, with a file still open on the volume: as an unmount for the disk
 * (last transaction, needs_recovery off), but the mount stays and can still
 * be read. Nothing writes to it any more. */
void ext2_chiudi_scrittura(int mnt)
{
    Ext2Mount *m = prendi(mnt);

    if (m == NULL) return;
    if (g_ops != NULL && !m->sola_lettura && g_ops->smonta != NULL) g_ops->smonta(mnt);
    m->sola_lettura |= EXT2_RO_CHIUSO;
}

uint32_t ext2_blocchi(int mnt)
{
    Ext2Mount *m = prendi(mnt);
    return m ? m->n_blocchi : 0;
}

uint32_t ext2_blocchi_liberi(int mnt)
{
    Ext2Mount *m = prendi(mnt);
    return m ? m->blocchi_liberi : 0;
}

uint32_t ext2_dim_blocco(int mnt)
{
    Ext2Mount *m = prendi(mnt);
    return m ? m->dim_blocco : 0;
}

uint32_t ext2_generazione(int mnt)
{
    Ext2Mount *m = prendi(mnt);
    return m ? ext_generazione(m->compat, m->incompat, m->ro_compat) : 2u;
}

const char *ext2_etichetta(int mnt)
{
    Ext2Mount *m = prendi(mnt);
    return m ? m->etichetta : "";
}

/* =============================================================================
 * Operazioni
 * ============================================================================= */
/* =============================================================================
 * Da tempo Unix a data e ora in formato FAT
 *
 * ! NON E' UNA CONVERSIONE APPROSSIMATA: l'algoritmo dei giorni civili e'
 * quello esatto, bisestili compresi (regola dei 400 anni). L'unica perdita
 * e' sui secondi, che in FAT hanno risoluzione di due — e' il formato di
 * destinazione a essere fatto cosi'.
 *
 * ! PRIMA DEL 1980 SI RESTITUISCE ZERO, che significa «non la so». Un
 * anno negativo scritto nei sette bit dell'anno diventerebbe una data del
 * futuro, cioe' una bugia invece di un'assenza.
 * ============================================================================= */
static void data_fat_da_unix(uint32_t t, uint16_t *data, uint16_t *ora)
{
    uint32_t giorni = t / 86400u;
    uint32_t resto  = t % 86400u;
    uint32_t anno, mese, giorno;
    int32_t  era, doe, yoe, doy, mp;

    *data = 0;
    *ora  = 0;
    if (t == 0) return;

    /* Giorni dal 1970-01-01 -> data civile. Si sposta l'origine al
     * 0000-03-01 perche' cosi' il 29 febbraio finisce in fondo all'anno e
     * il conto dei mesi diventa una formula invece di una tabella. */
    {
        int32_t z = (int32_t)giorni + 719468;

        era = (z >= 0 ? z : z - 146096) / 146097;
        doe = z - era * 146097;
        yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
        doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
        mp  = (5 * doy + 2) / 153;

        giorno = (uint32_t)(doy - (153 * mp + 2) / 5 + 1);
        mese   = (uint32_t)(mp < 10 ? mp + 3 : mp - 9);
        anno   = (uint32_t)(yoe + era * 400 + (mese <= 2 ? 1 : 0));
    }

    if (anno < 1980u || anno > 2107u) return;

    *data = (uint16_t)(((anno - 1980u) << 9) | (mese << 5) | giorno);
    *ora  = (uint16_t)(((resto / 3600u) << 11) |
                       (((resto / 60u) % 60u) << 5) |
                       ((resto % 60u) / 2u));
}

int ext2_stat(int mnt, const char *percorso, Ext2DirEntry *out)
{
    Ext2Mount *m = prendi(mnt);
    uint8_t    inode[128];
    uint32_t   ino;

    if (m == NULL || out == NULL) return -1;

    ino = risolvi(m, mnt, percorso, inode);
    if (ino == 0) return -1;

    out->nome[0]     = '\0';
    out->inode       = ino;
    out->dimensione  = ext_misura(inode);
    out->is_dir      = ((le16(inode) & MODE_TIPO) == MODE_DIR) ? 1 : 0;
    /* i_mtime sta all'offset 16 dell'inode ed e' un tempo Unix. */
    /* the FAT-style date is local time, as on FAT (0.340) */
    {
        uint32_t m = le32(inode + 16);
        data_fat_da_unix(m ? (uint32_t)((int64_t)m + rtc_scarto(m)) : 0, &out->data, &out->ora);
    }

    /* ! IL PROPRIETARIO, agli offset che ext2 usa dal 1993. mkfs li scrive
     * gia': qui si smette solo di ignorarli. */
    out->modo = le16(inode + 0);
    out->uid  = le16(inode + 2);
    out->gid  = le16(inode + 24);

    out->nlink = le16(inode + 26);
    out->atime = le32(inode + 8);
    out->ctime = le32(inode + 12);
    out->mtime = le32(inode + 16);
    return 0;
}

/* =============================================================================
 * SYMBOLIC LINKS (kernel 0.382, voce 144 - the user's choice: real links).
 *
 * The VFS follows them (vfs.c, segui_nl), because a link may lead to another
 * volume; this file only says where the first one is and what it holds.
 * A fast link (target < 60 bytes) is text in i_block; a slow one has its
 * target in its first data block, mapped like any file (extents or not).
 * ! UNTIL 0.381 A LINK WAS A FILE OF ITS OWN: open read its target as data
 * and the VFS refused it with EPERM - fontconfig's conf.d, made of links,
 * read none of its rules.
 * ============================================================================= */
static int leggi_link(Ext2Mount *m, int mnt, const uint8_t *inode, char *dst, uint32_t max)
{
    uint32_t dim = le32(inode + 4), i;
    const uint8_t *da;

    if (dim == 0 || dim >= max || dim >= m->dim_blocco) return ERR(ENAMETOOLONG);
    if (ext2_link_veloce(inode, m->dim_blocco)) {
        if (dim > 60u) return ERR(EIO);         /* inline data past i_block: not read here */
        da = inode + 40;
    } else {
        uint32_t blk = mappa_blocco(m, mnt, inode, 0);

        if (blk == 0 || leggi_blocco(m, blk, b_dati) != 0) return ERR(EIO);
        da = b_dati;
    }
    for (i = 0; i < dim; i++) {
        if (da[i] == 0) return ERR(EIO);        /* a NUL inside: a broken link */
        dst[i] = (char)da[i];
    }
    dst[dim] = '\0';
    return (int)dim;
}

int ext2_link_primo(int mnt, const char *percorso, int ultimo, uint32_t *fine,
                    char *dest, uint32_t max)
{
    Ext2Mount *m = prendi(mnt);
    uint8_t    inode[128];
    uint32_t   ino, i, len;
    int        r;

    if (m == NULL || percorso == NULL || percorso[0] != '/') return 0;

    /* ! THE COMMON CASE COSTS ONE LOOK IN risolvi's CACHE: a path that
     * resolves has no link in the middle (a link is not a directory, the
     * walk stops on it), and the operation that follows finds it cached. */
    ino = risolvi(m, mnt, percorso, inode);
    if (ino != 0) {
        if ((le16(inode) & MODE_TIPO) != MODE_LINK) return 0;
        for (len = 0; percorso[len]; len++) {}
        while (len > 1 && percorso[len - 1] == '/') len--;
        if (!ultimo && percorso[len] == '\0') return 0;   /* "/a/l/" follows anyway */
        r = leggi_link(m, mnt, inode, dest, max);
        if (r < 0) return r;
        *fine = len;
        return 1;
    }

    /* It does not resolve: missing, or a link on the way. Only for the
     * second, walk it again and stop at the first link (the same steps as
     * risolvi_dal_disco; a failure is never cached, so the flag is the
     * walk just done). */
    if (!g_ris_su_link) return 0;
    if (leggi_inode(m, INODE_RADICE, inode) != 0) return ERR(EIO);
    i = 1;
    while (percorso[i]) {
        uint32_t inizio = i;

        while (percorso[i] && percorso[i] != '/') i++;
        len = i - inizio;
        if (len > 0) {
            if ((le16(inode) & MODE_TIPO) != MODE_DIR) return 0;   /* ENOTDIR: the op says it */
            ino = cerca_voce(m, mnt, inode, percorso + inizio, len);
            if (ino == 0) return 0;
            if (leggi_inode(m, ino, inode) != 0) return ERR(EIO);
            if ((le16(inode) & MODE_TIPO) == MODE_LINK) {
                if (!ultimo && percorso[i] == '\0') return 0;
                r = leggi_link(m, mnt, inode, dest, max);
                if (r < 0) return r;
                *fine = i;
                return 1;
            }
        }
        if (percorso[i] == '/') i++;
    }
    return 0;
}

int ext2_readlink(int mnt, const char *percorso, char *dest, uint32_t max)
{
    Ext2Mount *m = prendi(mnt);
    uint8_t    inode[128];

    if (m == NULL || dest == NULL) return ERR(EINVAL);
    if (risolvi(m, mnt, percorso, inode) == 0) return ERR(ENOENT);
    if ((le16(inode) & MODE_TIPO) != MODE_LINK) return ERR(EINVAL);
    return leggi_link(m, mnt, inode, dest, max);
}

int ext2_readdir(int mnt, const char *percorso, Ext2DirEntry *out,
                 uint32_t max, uint32_t start)
{
    Ext2Mount *m = prendi(mnt);
    uint8_t    inode[128];
    uint32_t   ino, dim, off = 0, visti = 0, scritti = 0;

    if (m == NULL || out == NULL || max == 0) return -1;

    ino = risolvi(m, mnt, percorso, inode);
    if (ino == 0) return -1;
    if ((le16(inode) & MODE_TIPO) != MODE_DIR) return -1;

    dim = le32(inode + 4);

    while (off < dim && scritti < max) {
        uint32_t blk = mappa_blocco(m, mnt, inode, off / m->dim_blocco);
        uint32_t p   = 0;

        if (blk == 0) { off += m->dim_blocco; continue; }
        if (leggi_blocco(m, blk, b_dati) != 0) return -1;

        while (p + 8u <= m->dim_blocco && scritti < max) {
            uint32_t vino = le32(b_dati + p);
            uint32_t rec  = le16(b_dati + p + 4);
            uint32_t len  = b_dati[p + 6];
            uint32_t tipo = b_dati[p + 7];

            if (!voce_intera(b_dati, p, m->dim_blocco)) break;

            /* Le voci con inode 0 sono spazio libero dentro la directory,
             * non file cancellati da mostrare. */
            if (vino == 0) { p += rec; continue; }

            /* "." e ".." esistono sul volume ma non sono contenuto: farle
             * comparire in `ls` costringerebbe ogni chiamante a filtrarle,
             * e chi se ne dimentica ricorre all'infinito su "..". */
            if ((len == 1u && b_dati[p + 8] == '.') ||
                (len == 2u && b_dati[p + 8] == '.' && b_dati[p + 9] == '.')) {
                p += rec;
                continue;
            }

            if (visti++ < start) { p += rec; continue; }

            {
                Ext2DirEntry *o = &out[scritti++];
                uint32_t k, n = len;

                if (n > EXT2_NOME_MAX - 1u) n = EXT2_NOME_MAX - 1u;
                for (k = 0; k < n; k++) o->nome[k] = (char)b_dati[p + 8 + k];
                o->nome[n] = '\0';

                o->inode = vino;

                /* Tipo e dimensione si prendono dall'INODE, non dalla
                 * voce. Il byte file_type della voce esiste solo se il
                 * volume dichiara FILETYPE — che e' facoltativa, e un
                 * volume senza la dichiara comunque leggibile — e la
                 * dimensione nella voce non c'e' affatto. Fidarsi del
                 * byte darebbe directory scambiate per file sui volumi
                 * che quella funzionalita' non ce l'hanno. */
                {
                    uint8_t sub[128];
                    if (leggi_inode(m, vino, sub) == 0) {
                        o->is_dir     = ((le16(sub) & MODE_TIPO) == MODE_DIR);
                        o->dimensione = ext_misura(sub);
                        o->modo       = le16(sub);      /* a link: DT_LNK (0.382) */
                    } else {
                        o->is_dir     = (tipo == DIRTIPO_DIR);
                        o->dimensione = 0;
                        o->modo       = tipo == DIRTIPO_LINK ? MODE_LINK : 0;
                    }
                }

                /* Nessuna rilettura del blocco della directory: leggi_inode()
                 * lavora su b_ino e b_desc, e b_dati resta quello che era.
                 * E' esattamente la ragione per cui i buffer sono cinque. */
            }

            p += rec;
        }

        off += m->dim_blocco;
    }

    return (int)scritti;
}

/* =============================================================================
 * SEEK_DATA AND SEEK_HOLE (listabug K11)
 *
 * tratto(): what logical block n is (its physical block, 0 = hole) and in
 * *resto how many blocks from n on are KNOWN to be the same, never less than
 * 1. ! A HOLE IS JUMPED, NOT WALKED: a sparse disk image of a terabyte is
 * 268 million blocks of bugger all, and asking the map for each of them
 * would hold the VFS for minutes. A missing pointer block says how much it
 * would have covered; in an extent tree the next entry says where the hole
 * ends. Without data on the disk nothing is read more than once per call.
 * ============================================================================= */
static uint32_t estesi_tratto(Ext2Mount *m, const uint8_t *inode, uint32_t n, uint32_t *resto)
{
    const uint8_t *nodo = inode + 40u;
    uint32_t       spazio = 60u, livelli = 0;
    uint32_t       prossimo = 0xFFFFFFFFu;      /* where the hole must end */

    for (;;) {
        uint32_t voci, prof, i, scelta;
        const uint8_t *e;

        if (le16(nodo) != EXTENT_MAGIC) { g_mappa_errore = 1; return 0; }
        voci = le16(nodo + 2);
        prof = le16(nodo + 6);
        if (12u + voci * 12u > spazio) { g_mappa_errore = 1; return 0; }
        scelta = voci;
        for (i = 0; i < voci; i++) {
            uint32_t primo = le32(nodo + 12u + i * 12u);

            if (primo <= n) { scelta = i; continue; }
            if (primo < prossimo) prossimo = primo;
            break;
        }
        *resto = prossimo - n;
        if (scelta == voci) return 0;           /* before the first one, or empty */
        e = nodo + 12u + scelta * 12u;
        if (prof == 0) {
            uint32_t primo = le32(e), lung = le16(e + 4);
            int      vuoto = lung > 32768u;     /* allocated, never written */

            if (vuoto) lung -= 32768u;
            if (n - primo >= lung) return 0;
            *resto = lung - (n - primo);
            return vuoto ? 0 : 1;               /* only "there is data" matters */
        }
        if (le16(e + 8) != 0 || le32(e + 4) == 0 || ++livelli > 5u ||
            leggi_blocco(m, le32(e + 4), b_ext) != 0) { g_mappa_errore = 1; return 0; }
        nodo   = b_ext;
        spazio = m->dim_blocco;
    }
}

static uint32_t tratto(Ext2Mount *m, int mnt, const uint8_t *inode, uint32_t n, uint32_t *resto)
{
    uint32_t ppb = m->punt_per_blocco;
    uint64_t copre;                     /* blocks under the pointer looked at */
    uint32_t p, liv;

    *resto = 1;
    if (le32(inode + 32u) & INODE_FL_EXTENTS) return estesi_tratto(m, inode, n, resto);
    if (n < 12u) return le32(inode + 40u + n * 4u);
    n -= 12u;
    copre = ppb;
    for (liv = 0; liv < 3u && n >= copre; liv++) { n -= (uint32_t)copre; copre *= ppb; }
    if (liv == 3u) { *resto = 0xFFFFFFFFu; return 0; }
    p = le32(inode + 40u + (12u + liv) * 4u);
    for (;;) {
        if (p == 0) {
            uint64_t q = copre - n;

            *resto = q > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)q;
            return 0;
        }
        if (copre == 1u) return p;
        if (leggi_indiretto(m, mnt, p) != 0) { g_mappa_errore = 1; return 0; }
        copre >>= __builtin_ctz(ppb);
        p = le32(b_ind + (n >> __builtin_ctzll(copre)) * 4u);
        n &= (uint32_t)copre - 1u;
    }
}

int ext2_cerca_buco(int mnt, const char *percorso, uint64_t da, int buco, uint64_t *dove)
{
    Ext2Mount *m = prendi(mnt);
    uint8_t    inode[128];
    uint32_t   giro, n;
    uint64_t   dim, blocchi;

    if (m == NULL || risolvi(m, mnt, percorso, inode) == 0 ||
        (le16(inode) & MODE_TIPO) != MODE_FILE) return ERR(EIO);
    dim = ext_misura(inode);
    if (da >= dim) return ERR(ENXIO);
    if (le32(inode + 32u) & INODE_FL_INLINE) { *dove = buco ? dim : da; return 0; }
    giro    = (uint32_t)__builtin_ctz(m->dim_blocco);
    blocchi = (dim + m->dim_blocco - 1u) >> giro;
    if (blocchi > 0xFFFFFFFFull) blocchi = 0xFFFFFFFFull;

    g_mappa_errore = 0;
    for (n = (uint32_t)(da >> giro); n < blocchi; ) {
        uint32_t resto, blk = tratto(m, mnt, inode, n, &resto);

        if (g_mappa_errore) return ERR(EIO);
        if ((blk == 0) == (buco != 0)) {
            uint64_t qui = (uint64_t)n << giro;

            *dove = qui > da ? qui : da;        /* da may be inside block n */
            return 0;
        }
        if (resto >= blocchi - n) break;
        n += resto;
    }
    if (!buco) return ERR(ENXIO);
    *dove = dim;                                /* the hole after the end */
    return 0;
}

int ext2_read(int mnt, const char *percorso, void *buf, uint32_t size,
              uint64_t offset)
{
    Ext2Mount *m = prendi(mnt);
    uint8_t    inode[128];
    uint8_t   *dst = (uint8_t *)buf;
    uint32_t   ino, letti = 0, giro;
    uint64_t   dim;
    int        errore = 0;

    if (m == NULL || buf == NULL) return -1;

    ino = risolvi(m, mnt, percorso, inode);
    if (ino == 0) return -1;
    if ((le16(inode) & MODE_TIPO) != MODE_FILE) return -1;
    if (le32(inode + 32u) & INODE_FL_INLINE) {
        klog(LOG_WARN, "EXT2: '%s' keeps its data inside the inode (ext4 "
                       "inline_data), which this driver does not read", percorso);
        return -1;
    }

    /* (0.408) all of it; a logical block is 32 bits, a damaged size stops there */
    giro = (uint32_t)__builtin_ctz(m->dim_blocco);
    dim  = ext_misura(inode);
    if ((dim >> giro) > 0xFFFFFFFEull) dim = 0xFFFFFFFEull << giro;
    if (offset >= dim) return 0;
    if (size > dim - offset) size = (uint32_t)(dim - offset);

    g_mappa_errore = 0;
    while (letti < size) {
        uint32_t log  = (uint32_t)((offset + letti) >> giro);
        uint32_t in   = (uint32_t)(offset + letti) & (m->dim_blocco - 1u);
        uint32_t q    = m->dim_blocco - in;
        uint32_t blk, k;

        if (q > size - letti) q = size - letti;

        blk = mappa_blocco(m, mnt, inode, log);
        if (g_mappa_errore) { errore = 1; break; }

        if (blk == 0) {
            /* File SPARSO: il blocco non e' allocato e significa zeri.
             * Leggere il blocco 0 restituirebbe il record di avvio del
             * volume dentro il file. */
            for (k = 0; k < q; k++) dst[letti + k] = 0;
        } else if (in == 0 && q == m->dim_blocco) {
            /* Blocchi interi: quanti ne seguono contigui sul disco, e una
             * lettura sola dritta nel buffer di chi chiede. */
            uint32_t n = 1, max = (size - letti) / m->dim_blocco;

            if (max > CORSA_MAX) max = CORSA_MAX;
            /* inside one extent the run is known: mapping block by block
             * read the node of the tree again for each of them */
            if (le32(inode + 32u) & INODE_FL_EXTENTS)
                n = g_ext_resto < max ? g_ext_resto : max;
            while (n < max && mappa_blocco(m, mnt, inode, log + n) == blk + n) n++;
            if (leggi_corsa(m, blk, n, dst + letti) != 0) { errore = 1; break; }
            letti += n * m->dim_blocco;
            continue;
        } else {
            if (leggi_blocco(m, blk, b_dati) != 0) { errore = 1; break; }
            for (k = 0; k < q; k++) dst[letti + k] = b_dati[in + k];
        }

        letti += q;
    }

    /* ! 0 HERE WOULD SAY END OF FILE, and a loader would take it for one. */
    if (errore && letti == 0) return -1;
    return (int)letti;
}

/* =============================================================================
 * L'ora corrente come tempo Unix, o zero se l'orologio non risponde.
 *
 * ! QUI PRIMA NON C'ERA NIENTE, e le marche temporali restavano a zero. Il
 * commento che lo spiegava diceva «EX-OS non ha un orologio letto dal
 * kernel» — vero quando e' stato scritto, **falso da quando esiste
 * rtc_read()**, che FAT12 usa gia' per datare i propri file (vedi
 * fat12_ora_corrente in kernel/fs/fat12.c). Era rimasto indietro un
 * filesystem su due.
 *
 * ! E NON ERA UN DETTAGLIO ESTETICO. Un file senza data non e' un file
 * senza un dato accessorio: e' un file che `make` non sa CONFRONTARE. Con
 * tutti gli oggetti a zero, `bin/fbc` (zero) non risulta mai piu' vecchio
 * dei .o (zero), quindi:
 *
 *     make: Nothing to be done for 'compiler'.
 *
 * dopo aver ricompilato tutti e centoquarantacinque i sorgenti. make
 * funzionava soltanto quando il bersaglio NON ESISTEVA — cioe' era un
 * costruttore da zero, non un ricostruttore. Ed e' proprio la cosa per cui
 * make esiste.
 *
 * ! SE L'OROLOGIO NON RISPONDE SI LASCIA ZERO, come fa FAT12: su hardware
 * col CMOS scarico una data inventata sarebbe peggio di nessuna data,
 * perche' zero vuol dire «non la so» e un 1970 sembra un fatto.
 * ============================================================================= */
/* (0.340) UTC through the zone of rtc.c: the CMOS clock is local time, and
 * an inode keeps UTC, as Linux writes it. */
static uint32_t unix_ora_corrente(void)
{
    int64_t t = rtc_adesso_utc();

    return t > 0 && t <= 0xFFFFFFFFll ? (uint32_t)t : 0;
}

/* =============================================================================
 * THE WRITE CALLS: checked here, done by the module.
 *
 * ! THE KERNEL DECIDES WHETHER A VOLUME MAY BE WRITTEN, not the module:
 * prendi_scrivibile() refuses a read-only volume before the module is
 * called at all. The module's own checks are a second lock, not the first.
 * ============================================================================= */
/* =============================================================================
 * EXTENDED ATTRIBUTES, READ (0.388, D29; the format: ext2_xattr.h; written
 * by the module, ext2_xattr in moduli/ext4/scrittura.c). Linux's order: the
 * inode's own area of a large inode first, then the block of i_file_acl.
 *   nome != NULL: the value of indice.nome into buf; its length, -ENODATA,
 *                 -ERANGE when dim is too small (dim 0 = the length only);
 *   nome == NULL: the names whose index has its bit in `visibili`, each
 *                 with its prefix and a 0; the length of the list, -ERANGE.
 * ============================================================================= */
static int xa_area(const uint8_t *area, uint32_t dim, uint32_t primo,
                   uint32_t indice, const char *nome, uint32_t visibili,
                   char *buf, uint32_t cap, uint32_t *tot)
{
    uint32_t pos = primo, k;
    XaVoce   v;
    int      r;

    while ((r = xa_voce(area, dim, &pos, &v)) == 1) {
        if (nome != NULL) {
            if (!xa_stesso(&v, indice, nome)) continue;
            if (v.val_inode != 0 || (v.val_lung && (v.val_lung > dim || v.val_pos > dim - v.val_lung)))
                return -EIO;
            if (cap == 0) return (int)v.val_lung;
            if (cap < v.val_lung) return -ERANGE;
            for (k = 0; k < v.val_lung; k++) buf[k] = (char)area[v.val_pos + k];
            return (int)v.val_lung;
        } else {
            const char *pre = xa_prefisso(v.indice);
            uint32_t    lp, n;

            if (pre == NULL || v.indice >= 32u || !(visibili & (1u << v.indice))) continue;
            lp = xa_strlen(pre);
            n  = lp + v.lung + 1u;
            if (cap) {
                if (*tot + n > cap) return -ERANGE;
                for (k = 0; k < lp; k++)     buf[*tot + k] = pre[k];
                for (k = 0; k < v.lung; k++) buf[*tot + lp + k] = v.nome[k];
                buf[*tot + n - 1u] = 0;
            }
            *tot += n;
        }
    }
    return r < 0 ? -EIO : -ENODATA;             /* not here (or the list goes on) */
}

int ext2_xattr_leggi(int mnt, const char *percorso, uint32_t indice, const char *nome,
                     uint32_t visibili, char *buf, uint32_t cap)
{
    Ext2Mount *m;
    uint8_t    inode[128], *b;
    uint32_t   ino, blk, tot = 0, gruppo, ix, dblk, ioff, a;
    int        r = -ENODATA;

    if (mnt < 0 || mnt >= g_mnt_n || !g_mnt[mnt]->usato) return -EIO;
    m = g_mnt[mnt];
    ino = risolvi(m, mnt, percorso, inode);
    if (ino == 0) return -ENOENT;
    b = (uint8_t *)kmalloc(m->dim_blocco);
    if (b == NULL) return -ENOMEM;

    /* the inode's area: the inode's whole block, as leggi_inode reads it */
    if (m->dim_inode > 128u) {
        gruppo = (ino - 1u) / m->inode_per_gruppo;
        ix     = (ino - 1u) % m->inode_per_gruppo;
        dblk   = m->gdt_primo + (gruppo * m->dim_desc) / m->dim_blocco;
        if (leggi_blocco(m, dblk, b_desc) != 0) { r = -EIO; goto fine; }
        dblk = le32(b_desc + (gruppo * m->dim_desc) % m->dim_blocco + 8) +
               (ix * m->dim_inode) / m->dim_blocco;
        ioff = (ix * m->dim_inode) % m->dim_blocco;
        if (leggi_blocco(m, dblk, b) != 0) { r = -EIO; goto fine; }
        a = 128u + le16(b + ioff + 0x80);
        if (a + 4u <= m->dim_inode && le32(b + ioff + a) == XA_MAGIA) {
            r = xa_area(b + ioff + a + 4u, m->dim_inode - a - 4u, 0, indice, nome,
                        visibili, buf, cap, &tot);
            if (r != -ENODATA) goto fine;
        }
    }
    blk = le32(inode + 104);
    if (blk != 0) {
        if (blk >= m->n_blocchi || leggi_blocco(m, blk, b) != 0 || le32(b) != XA_MAGIA) {
            r = -EIO;
            goto fine;
        }
        r = xa_area(b, m->dim_blocco, XA_TESTA, indice, nome, visibili, buf, cap, &tot);
        if (r != -ENODATA) goto fine;
    }
    r = nome ? -ENODATA : (int)tot;
fine:
    kfree(b);
    return r;
}

#define VIA_MODULO(chiamata) \
    do { if (prendi_scrivibile(mnt) == NULL) return -1; return g_ops->chiamata; } while (0)

/* An operation on names: see risolvi (g_ris_gen). */
static int nomi_fine(int r)
{
    g_ris_gen++;
    g_nomi--;
    return r;
}
#define VIA_NOMI(chiamata) \
    do { if (prendi_scrivibile(mnt) == NULL) return -1; \
         g_nomi++; g_ris_gen++; return nomi_fine(g_ops->chiamata); } while (0)

int ext2_create(int mnt, const char *p, uint32_t uid, uint32_t gid, uint32_t modo)
{ VIA_NOMI(create(mnt, p, uid, gid, modo)); }

int ext2_chown(int mnt, const char *p, uint32_t uid, uint32_t gid)
{ VIA_MODULO(chown(mnt, p, uid, gid)); }

int ext2_chmod(int mnt, const char *p, uint32_t modo)
{ VIA_MODULO(chmod(mnt, p, modo)); }

int ext2_mkdir(int mnt, const char *p, uint32_t uid, uint32_t gid, uint32_t modo)
{ VIA_NOMI(mkdir(mnt, p, uid, gid, modo)); }

int ext2_rmdir(int mnt, const char *p)
{ VIA_NOMI(rmdir(mnt, p)); }

int ext2_unlink(int mnt, const char *p)
{ VIA_NOMI(unlink(mnt, p)); }

int ext2_rename(int mnt, const char *da, const char *a)
{ VIA_NOMI(rename(mnt, da, a)); }

int ext2_write(int mnt, const char *p, const void *buf, uint32_t size, uint64_t offset)
{ VIA_MODULO(write(mnt, p, buf, size, offset)); }

int ext2_truncate(int mnt, const char *p, uint64_t nuova_dim)
{ VIA_MODULO(truncate(mnt, p, nuova_dim)); }

int ext2_tempi(int mnt, const char *p, uint32_t atime, uint32_t mtime, uint32_t quali)
{ VIA_MODULO(tempi(mnt, p, atime, mtime, quali)); }

int ext2_symlink(int mnt, const char *p, const char *dest, uint32_t uid, uint32_t gid)
{ VIA_NOMI(symlink(mnt, p, dest, uid, gid)); }

int ext2_link(int mnt, const char *esistente, const char *nuovo)
{ VIA_NOMI(link(mnt, esistente, nuovo)); }

int ext2_mknod(int mnt, const char *p, uint32_t modo, uint32_t uid, uint32_t gid)
{ VIA_NOMI(mknod(mnt, p, modo, uid, gid)); }

int ext2_xattr_scrivi(int mnt, const char *p, uint32_t indice, const char *nome,
                      const void *val, uint32_t lung, int modo)
{ VIA_MODULO(xattr(mnt, p, indice, nome, val, lung, modo)); }

#undef VIA_MODULO
#undef VIA_NOMI

int ext2_sync(int mnt)
{
    Ext2Mount *m = prendi(mnt);

    if (m == NULL) return -1;

    /* A read-only volume has nothing pending; a writable one may (the
     * module's journal), and the module flushes the disk itself. */
    if (g_ops != NULL && !m->sola_lettura) return g_ops->sync(mnt);
    return blk_flush(m->blkdev);
}

/* fsync's half under the VFS lock (0.285): what the module keeps goes to the
 * disk (blocks set aside for an append, the journal's open transaction -
 * the module's chiudi, i.e. its sync without the flush). Returns the block
 * device to flush, which vfs_fsync does after giving the lock back: the
 * disk emptying its cache is the slow part, and no file operation of any
 * other thread needs to wait for it. -1 for a mount that is not there. */
int ext2_fsync_prepara(int mnt)
{
    Ext2Mount *m = prendi(mnt);

    if (m == NULL) return -1;
    if (g_ops != NULL && !m->sola_lettura && g_ops->chiudi != NULL)
        g_ops->chiudi(mnt);
    return m->blkdev;
}

void ext2_chiudi(int mnt)
{
    Ext2Mount *m = prendi(mnt);

    if (m != NULL && g_ops != NULL && !m->sola_lettura && g_ops->file_chiuso != NULL)
        g_ops->file_chiuso(mnt);
}

void ext2_ogni_secondo(int mnt)
{
    Ext2Mount *m = prendi(mnt);

    if (m != NULL && g_ops != NULL && !m->sola_lettura && g_ops->tempo != NULL)
        g_ops->tempo(mnt);
}

/* =============================================================================
 * The interface the write module asks for by name ("ext2"): see
 * kernel/include/ext2_interno.h and kernel/loader/modulo.c.
 * ============================================================================= */
static Ext2Interfaccia g_interfaccia = {
    EXT2_IF_ABI,
    sizeof(Ext2Mount),
    sizeof(Ext2Stato),
    0,                  /* max_mount and mnt: ext2_posti_cresci */
    NULL,
    &g_st,
    leggi_blocco,
    scrivi_blocco,
    scrivi_corsa,
    leggi_indiretto,
    ind_riversa,
    leggi_inode,
    mappa_blocco,
    cerca_voce,
    risolvi,
    blk_read,
    blk_write,
    blk_flush,
    unix_ora_corrente,
    ext2_registra,
};

/* The table grows, and the module learns where it is now. */
static int ext2_posti_cresci(void)
{
    if (ext2_posti_cresci_() != 0) return -1;
    g_interfaccia.mnt = g_mnt;
    __sync_synchronize();
    g_interfaccia.max_mount = (uint32_t)g_mnt_n;
    return 0;
}

const Ext2Interfaccia *ext2_interfaccia(void)
{
    return &g_interfaccia;
}

/* =============================================================================
 * La mappa dei settori di un file. Il contratto e il perche' di una LISTA
 * stanno in kernel/include/ext2.h.
 * ============================================================================= */
int ext2_estensioni(int mnt, const char *percorso, uint32_t *lba,
                    uint32_t *cnt, uint32_t max, uint32_t *n_out)
{
    Ext2Mount *m = prendi(mnt);
    uint8_t    inode[128];
    uint32_t   num, dim, n_blocchi, sett_totali, spb, i, usati = 0, emessi = 0;

    if (m == NULL || lba == NULL || cnt == NULL || n_out == NULL) return -1;
    if (max == 0) return -1;

    *n_out = 0;

    num = risolvi(m, mnt, percorso, inode);
    if (num == 0) return -1;
    if ((le16(inode) & MODE_TIPO) != MODE_FILE) return -1;

    dim = le32(inode + 4);
    if (dim == 0 || le32(inode + 108) != 0) return -1;

    spb         = m->dim_blocco / 512u;
    n_blocchi   = (dim + m->dim_blocco - 1u) / m->dim_blocco;
    sett_totali = (dim + 511u) / 512u;

    for (i = 0; i < n_blocchi; i++) {
        uint32_t b = mappa_blocco(m, mnt, inode, i);
        uint32_t q;

        if (b == 0) {
            klog(LOG_ERROR, "EXT2: '%s' e' sparso: chi legge settori non sa "
                            "che nel buco devono esserci zeri", percorso);
            return -1;
        }

        /* L'ultimo blocco si tronca alla dimensione vera del file: leggere
         * fino in fondo al blocco tirerebbe in memoria i byte che stanno
         * oltre, che appartengono a un altro file. */
        q = spb;
        if (emessi + q > sett_totali) q = sett_totali - emessi;
        if (q == 0) break;

        /* Consecutivo al precedente: si allunga l'intervallo invece di
         * aprirne uno nuovo. E' cio' che fa stare un kernel intero in due
         * voci e non in centoquarantacinque. */
        if (usati > 0 && b * spb == lba[usati - 1u] + cnt[usati - 1u]) {
            cnt[usati - 1u] += q;
            emessi += q;
            continue;
        }

        if (usati >= max) {
            klog(LOG_ERROR, "EXT2: '%s' e' spezzato in piu' di %u intervalli",
                 percorso, max);
            return -2;
        }

        lba[usati] = b * spb;
        cnt[usati] = q;
        usati++;
        emessi += q;
    }

    *n_out = usati;
    return 0;
}
