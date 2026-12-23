/* =============================================================================
 * kernel/block/gpt.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * See kernel/include/gpt.h. A table is believed only if the header's CRC, its
 * own address, the usable area and the CRC of all the entries agree: half a
 * table is worse than none, its windows would land on somebody's data.
 * ============================================================================= */

#include "kernel.h"
#include "gpt.h"
#include "kmalloc.h"

#define PEZZO       8u          /* sectors read at a time: 4 KB */
#define VOCE_MIN    128u        /* an entry: 128 bytes, or 128 * 2^n */
#define NUMERO_MAX  999u        /* hd0p999: the name has three digits */

typedef struct {
    uint64_t primo, ultimo;     /* usable area */
    uint64_t tabella;           /* first sector of the entries */
    uint32_t n, misura, somma;
} Testata;

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t le64(const uint8_t *p)
{
    return (uint64_t)le32(p) | ((uint64_t)le32(p + 4) << 32);
}

/* CRC-32 of IEEE 802.3, four bits at a time: 16 words instead of 1 KB. */
static uint32_t crc32(uint32_t c, const uint8_t *p, uint32_t n)
{
    static const uint32_t t[16] = {
        0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu,
        0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
        0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
        0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu
    };

    while (n--) {
        c ^= *p++;
        c = (c >> 4) ^ t[c & 15u];
        c = (c >> 4) ^ t[c & 15u];
    }
    return c;
}

/* The type GUIDs somebody here has a use for, as they lie on the disk, and
 * the MBR type that means the same. ! Only a hint, as the byte always was:
 * what is inside, vol_identifica reads from the partition. */
static uint8_t tipo_da_guid(const uint8_t *g)
{
    static const struct { uint8_t g[16]; uint8_t tipo; } noti[] = {
        /* EFI system partition C12A7328-F81F-11D2-BA4B-00A0C93EC93B */
        { { 0x28,0x73,0x2A,0xC1,0x1F,0xF8,0xD2,0x11,
            0xBA,0x4B,0x00,0xA0,0xC9,0x3E,0xC9,0x3B }, 0xEF },
        /* Microsoft basic data EBD0A0A2-B9E5-4433-87C0-68B6B72699C7 */
        { { 0xA2,0xA0,0xD0,0xEB,0xE5,0xB9,0x33,0x44,
            0x87,0xC0,0x68,0xB6,0xB7,0x26,0x99,0xC7 }, 0x07 },
        /* Linux filesystem 0FC63DAF-8483-4772-8E79-3D69D8477DE4 */
        { { 0xAF,0x3D,0xC6,0x0F,0x83,0x84,0x72,0x47,
            0x8E,0x79,0x3D,0x69,0xD8,0x47,0x7D,0xE4 }, 0x83 },
        /* Linux swap 0657FD6D-A4AB-43C4-84E5-0933C84B4F4F */
        { { 0x6D,0xFD,0x57,0x06,0xAB,0xA4,0xC4,0x43,
            0x84,0xE5,0x09,0x33,0xC8,0x4B,0x4F,0x4F }, 0x82 },
    };
    uint32_t i, k;

    for (i = 0; i < sizeof(noti) / sizeof(noti[0]); i++) {
        for (k = 0; k < 16 && noti[i].g[k] == g[k]; k++) ;
        if (k == 16) return noti[i].tipo;
    }
    return 0xDA;                                /* "non-FS data" */
}

/* The header at sector `qui`. 0 when every number in it holds. */
static int testata_leggi(MbrLettore leggi, void *ctx, uint64_t settori,
                         uint32_t sh, uint64_t qui, uint8_t *b, Testata *t)
{
    static const char firma[] = "EFI PART";
    uint64_t byte, lunga;
    uint32_t misura, somma, i;

    if (leggi(ctx, qui << sh, 1, b) != 0) return -1;
    for (i = 0; i < 8; i++) if (b[i] != (uint8_t)firma[i]) return -1;

    misura = le32(b + 12);
    if (misura < 92 || misura > 512) return -1;
    somma = le32(b + 16);
    b[16] = b[17] = b[18] = b[19] = 0;          /* summed with its own CRC at 0 */
    if ((crc32(~0u, b, misura) ^ ~0u) != somma) return -1;

    if (le64(b + 24) != qui) return -1;         /* a copy of another disk's */
    t->primo   = le64(b + 40);
    t->ultimo  = le64(b + 48);
    t->tabella = le64(b + 72);
    /* its numbers are blocks of the disk; from here on, 512 like the rest */
    if ((t->primo | t->ultimo | t->tabella) >> 56) return -1;
    t->primo   <<= sh;
    t->ultimo    = ((t->ultimo + 1) << sh) - 1;
    t->tabella <<= sh;
    t->n       = le32(b + 80);
    t->misura  = le32(b + 84);
    t->somma   = le32(b + 88);

    if (t->primo > t->ultimo || t->ultimo >= settori) return -1;
    if (t->misura < VOCE_MIN || t->misura > PEZZO * 512u ||
        (t->misura & (t->misura - 1)) != 0) return -1;

    /* The entries are outside the usable area and inside the disk. */
    byte  = (uint64_t)t->n * t->misura;
    lunga = (byte + 511u) >> 9;
    if (t->tabella < 2u << sh || t->tabella >= settori ||
        lunga > settori - t->tabella) return -1;
    if (t->tabella <= t->ultimo && t->tabella + lunga > t->primo) return -1;
    /* ! 16 MB is no table: a stick built to keep the kernel reading for hours
     * would say so. The specification asks for 16 KB. */
    if (byte > 16u * 1024u * 1024u) return -1;
    return 0;
}

/* One reading for the sum and for the partitions; if the sum does not come
 * out the partitions go back. */
static int voci_leggi(MbrLettore leggi, void *ctx, const Testata *t,
                      uint32_t sh, uint8_t *b, TabellaPartizioni *out)
{
    uint32_t resta = t->n * t->misura, c = ~0u, i = 0, k;
    uint64_t lba = t->tabella;

    while (resta > 0) {
        uint32_t byte = resta < PEZZO * 512u ? resta : PEZZO * 512u;
        uint32_t sett = (byte + 511u) >> 9;

        if (leggi(ctx, lba, sett, b) != 0) goto male;
        c = crc32(c, b, byte);

        for (k = 0; k + t->misura <= byte; k += t->misura, i++) {
            const uint8_t *v = b + k;
            uint64_t da = le64(v + 32), a = le64(v + 40);
            uint32_t j;

            for (j = 0; j < 16 && v[j] == 0; j++) ;
            if (j == 16) continue;              /* free entry */
            if ((da | a) >> 56) { out->problemi |= PT_PROB_OLTRE_FINE; continue; }
            da <<= sh;
            a    = ((a + 1) << sh) - 1;

            if (da < t->primo || a > t->ultimo || da > a) {
                out->problemi |= PT_PROB_OLTRE_FINE;
                continue;
            }
            if (i + 1 > NUMERO_MAX) { out->problemi |= PT_PROB_TRONCATA; continue; }
            /* attribute bit 2: "legacy BIOS bootable", the 0x80 of here */
            mbr_aggiungi(out, (v[48] & 4u) ? 0x80 : 0x00, tipo_da_guid(v),
                         da, a - da + 1, 0, (int)(i + 1));
        }
        resta -= byte;
        lba   += sett;
    }
    if ((c ^ ~0u) == t->somma) return 0;
male:
    mbr_libera(out);
    out->problemi &= ~(uint32_t)(PT_PROB_OLTRE_FINE | PT_PROB_TRONCATA);
    return -1;
}

void gpt_leggi_da(MbrLettore leggi, void *ctx, uint64_t settori, uint32_t sh,
                  TabellaPartizioni *out)
{
    Testata  t;
    uint8_t *b;

    if (settori >> sh < 3) { out->problemi |= PT_PROB_GPT_ROTTA; return; }
    b = (uint8_t *)kmalloc(PEZZO * 512u);
    if (b == NULL) { out->problemi |= PT_PROB_TRONCATA; return; }

    /* ! The backup is looked for on the LAST SECTOR, not where the primary
     * says: whoever is here has a primary that cannot be believed. */
    if (testata_leggi(leggi, ctx, settori, sh, 1, b, &t) == 0 &&
        voci_leggi(leggi, ctx, &t, sh, b, out) == 0) {
        /* the good one */
    } else if (testata_leggi(leggi, ctx, settori, sh, (settori >> sh) - 1, b, &t) == 0 &&
               voci_leggi(leggi, ctx, &t, sh, b, out) == 0) {
        out->problemi |= PT_PROB_GPT_COPIA;
        klog(LOG_WARN, "GPT: la tabella principale e' rovinata, uso la copia "
                       "in fondo al disco");
    } else {
        out->problemi |= PT_PROB_GPT_ROTTA;
        klog(LOG_ERROR, "GPT: rovinate la tabella principale e la sua copia: "
                        "nessuna partizione");
    }
    kfree(b);
    out->problemi |= mbr_valida(out->p, out->n, settori);
}
