/* =============================================================================
 * kernel/include/gpt.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * Reading a GUID partition table (UEFI Specification 2.10, chapter 5).
 * Reading only: nothing here writes a sector. Voce 179 F.
 * ============================================================================= */

#ifndef GPT_H
#define GPT_H

#include "mbr.h"

/* Fills `out` (already empty, schema PT_SCHEMA_GPT) with the partitions of the
 * primary table, or of the backup at the end of the disk when the primary is
 * broken: then PT_PROB_GPT_COPIA is set. PT_PROB_GPT_ROTTA and no partitions
 * when neither holds. mbr_leggi_da calls it when it meets a protective MBR. */
void gpt_leggi_da(MbrLettore leggi, void *ctx, uint64_t settori, uint32_t sh,
                  TabellaPartizioni *out);

#endif /* GPT_H */
