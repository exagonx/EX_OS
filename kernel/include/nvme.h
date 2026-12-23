/* =============================================================================
 * kernel/include/nvme.h - NVMe disks: see kernel/block/nvme.c
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Whoever uses them is kernel/block/ata.c, which puts them among hd0..hd3 next
 * to the others, as it does with AHCI's.
 * ============================================================================= */
#ifndef NVME_H
#define NVME_H

#include "kernel.h"

int         nvme_cerca(void);               /* how many disks (namespaces) */
void        nvme_irq_prepara(void);         /* before disco_irq_avvia */
const char *nvme_modello(int k);
const char *nvme_seriale(int k);
const char *nvme_firmware(int k);
uint64_t    nvme_settori(int k);            /* of 512 bytes, whatever the disk has */
uint32_t    nvme_sh(int k);                 /* its own block is 512 << sh bytes */
int         nvme_rw(int k, uint64_t lba, uint32_t n, void *buf, int scrivi);
int         nvme_flush(int k);
void        nvme_spegni(void);              /* the power is about to go */

#endif
