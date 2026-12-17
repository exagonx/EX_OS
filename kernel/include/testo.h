/* =============================================================================
 * kernel/include/testo.h — who writes over the kernel's code (0.393)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * See kernel/arch/x86/testo.c.
 * ============================================================================= */
#ifndef TESTO_H
#define TESTO_H

#include "kernel.h"

void testo_fotografa(void);        /* after the heap, before disks and CPUs */
void testo_tick(void);             /* IRQ0: a few pieces at a time */
void testo_dici(uintptr_t ip);     /* a panic: what changed, the bytes at ip */

#endif /* TESTO_H */
