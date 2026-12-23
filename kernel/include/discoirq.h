/* kernel/include/discoirq.h - the disk's interrupt (kernel/block/discoirq.c)
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef DISCOIRQ_H
#define DISCOIRQ_H
#include "kernel.h"

/* Looks before sleeping when the interrupt will come. ! NOT THE 64 OR 128 OF
 * THE LOOP WITHOUT IT: a look is 1 us on iron and 30 in a virtual machine,
 * where the whole wait went by burning the processor (23 December 2026). */
#define DISCO_GIRI_IRQ 4u

/* Interrupts off. 1 = the device was asking, and it has been told to stop. */
typedef int (*DiscoServi)(void);

int      disco_irq_aggiungi(uint32_t irq, DiscoServi servi, const char *nome);
void     disco_irq_avvia(void);             /* opens the lines (kernel_main) */
int      disco_irq_linea(uint8_t irq);      /* 1 = open, with a disk on it */
int      disco_irq_arrivato(uint8_t irq);   /* irq_handler: 1 = served, stop there */
void     disco_irq_prepara(uint8_t irq);    /* before a command; 0 = it does not ring */
int      disco_irq_atteso(void);            /* 1 = the command given will ring */
int      disco_irq_dormi(void);             /* 1 = slept; 0 = cannot: yield */
uint32_t disco_irq_conto(uint8_t irq);      /* served, for /proc/interrupts */
#endif
