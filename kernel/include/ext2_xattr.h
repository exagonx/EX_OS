/* =============================================================================
 * kernel/include/ext2_xattr.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * The extended attributes of ext2/3/4 (kernel 0.388, D29: OpenJDK's
 * UserDefinedFileAttributeView, GLib's metadata, Firefox's download origin),
 * as the format is on disk - the kernel reads them (ext2.c), the write
 * module writes them (moduli/ext4/scrittura.c): both use these helpers.
 *
 * A block named by the inode's i_file_acl: a 32-byte header (magic
 * 0xEA020000, refcount, blocks = 1, hash, checksum), then the entries from
 * byte 32 - 16 bytes each and the name, padded to 4 - ended by 4 zero
 * bytes; the values from the end of the block downwards, each padded to 4.
 * A large ext4 inode may keep some inside itself, after i_extra_isize: the
 * magic, then the same entries, values relative to the first entry.
 * Names are a prefix index and the rest: 1 "user.", 4 "trusted.",
 * 6 "security.", 7 "system.", 2 and 3 the POSIX ACLs (whole names).
 *
 * ! THE HASHES ARE CHECKED BY e2fsck, so they are Linux's to the bit:
 * the name's bytes as signed char (x86's char), then the value's 32-bit
 * little-endian words; the block's hash from its entries' in order.
 * ============================================================================= */

#ifndef EXT2_XATTR_H
#define EXT2_XATTR_H

#include "kernel.h"

#define XA_MAGIA          0xEA020000u
#define XA_TESTA          32u           /* the block's header */
#define XA_VOCE           16u           /* an entry, before its name */
#define XA_TONDO(n)       (((n) + 3u) & ~3u)
#define XA_NOME_MAX       255u          /* the part after the prefix */
#define XA_CREA           1             /* XATTR_CREATE: EEXIST if there */
#define XA_SOSTITUISCI    2             /* XATTR_REPLACE: ENODATA if not */

/* one entry, read from the disk's little-endian bytes */
typedef struct {
    uint8_t        lung, indice;
    uint16_t       val_pos;             /* in a block: from its start */
    uint32_t       val_inode;           /* ext4 ea_inode: not supported */
    uint32_t       val_lung;
    uint32_t       hash;
    const char    *nome;                /* not 0-terminated: lung bytes */
} XaVoce;

static inline uint32_t xa_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void xa_p32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

/* the prefixes Linux knows, by index; the ACLs are whole names */
static inline const char *xa_prefisso(uint32_t i)
{
    switch (i) {
    case 1:  return "user.";
    case 2:  return "system.posix_acl_access";
    case 3:  return "system.posix_acl_default";
    case 4:  return "trusted.";
    case 6:  return "security.";
    case 7:  return "system.";
    default: return 0;
    }
}

static inline uint32_t xa_strlen(const char *s) { uint32_t n = 0; while (s[n]) n++; return n; }

static inline int xa_comincia(const char *s, const char *p)
{
    while (*p) if (*s++ != *p++) return 0;
    return 1;
}

/* a full name into index and rest; -1 if no prefix Linux knows (EOPNOTSUPP) */
static inline int xa_dividi(const char *nome, uint32_t *indice, const char **resto)
{
    static const uint8_t ordine[] = { 2, 3, 1, 4, 6, 7 };   /* whole names first */
    uint32_t k;

    for (k = 0; k < sizeof(ordine); k++) {
        const char *p = xa_prefisso(ordine[k]);

        if (ordine[k] == 2 || ordine[k] == 3) {
            const char *a = nome, *b = p;

            while (*a && *a == *b) { a++; b++; }
            if (*a == 0 && *b == 0) { *indice = ordine[k]; *resto = a; return 0; }
            continue;
        }
        if (xa_comincia(nome, p) && nome[xa_strlen(p)] != 0) {
            *indice = ordine[k];
            *resto  = nome + xa_strlen(p);
            return 0;
        }
    }
    return -1;
}

/* Linux's ext4_xattr_hash_entry (char signed, as on x86) */
static inline uint32_t xa_hash_voce(const char *nome, uint32_t lung,
                                    const uint8_t *val, uint32_t val_lung)
{
    uint32_t h = 0, i;

    for (i = 0; i < lung; i++)
        h = (h << 5) ^ (h >> 27) ^ (uint32_t)(int32_t)(signed char)nome[i];
    for (i = 0; i < XA_TONDO(val_lung); i += 4) {
        uint8_t w[4] = { 0, 0, 0, 0 };
        uint32_t k;

        for (k = 0; k < 4 && i + k < val_lung; k++) w[k] = val[i + k];
        h = (h << 16) ^ (h >> 16) ^ xa_le32(w);
    }
    return h;
}

/* entry i of an area (the block from byte 32, or the inode's from after its
 * magic): 1 and *v filled, 0 at the end, -1 if it runs past `fine` */
static inline int xa_voce(const uint8_t *area, uint32_t dim, uint32_t *pos, XaVoce *v)
{
    const uint8_t *e;

    if (*pos + 4u > dim) return -1;
    e = area + *pos;
    if (xa_le32(e) == 0) return 0;                  /* the four zero bytes */
    if (*pos + XA_VOCE > dim) return -1;
    v->lung      = e[0];
    v->indice    = e[1];
    v->val_pos   = (uint16_t)(e[2] | (e[3] << 8));
    v->val_inode = xa_le32(e + 4);
    v->val_lung  = xa_le32(e + 8);
    v->hash      = xa_le32(e + 12);
    v->nome      = (const char *)(e + XA_VOCE);
    if (*pos + XA_VOCE + v->lung > dim) return -1;
    *pos += XA_TONDO(XA_VOCE + v->lung);
    return 1;
}

/* the block's hash from its entries (ext4_xattr_rehash): 0 if one has none */
static inline uint32_t xa_hash_blocco(const uint8_t *blocco, uint32_t dim)
{
    uint32_t pos = XA_TESTA, h = 0;
    XaVoce   v;
    int      r;

    while ((r = xa_voce(blocco, dim, &pos, &v)) == 1) {
        if (v.hash == 0) return 0;
        h = (h << 16) ^ (h >> 16) ^ v.hash;
    }
    return h;
}

/* does entry v carry this index and rest of name */
static inline int xa_stesso(const XaVoce *v, uint32_t indice, const char *resto)
{
    uint32_t n = xa_strlen(resto), i;

    if (v->indice != indice || v->lung != n) return 0;
    for (i = 0; i < n; i++) if (v->nome[i] != resto[i]) return 0;
    return 1;
}

#endif /* EXT2_XATTR_H */
