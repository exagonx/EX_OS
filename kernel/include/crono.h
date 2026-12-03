/* =============================================================================
 * kernel/include/crono.h - a stopwatch that runs with the interrupts off
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Moved here from kernel/block/ahci.c on 2 December 2026: the IDE waits of
 * ata.c counted g_ticks, which does not move inside a system call (it enters
 * with the interrupts off), so a CD mount reached that way could wait for
 * ever on an empty drive (ata_attesa_ms in atapi_supporto). Now IDE, ATAPI
 * and AHCI wait on this.
 * ============================================================================= */
#ifndef CRONO_H
#define CRONO_H

#include "kernel.h"
#include "tsc.h"

/* -----------------------------------------------------------------------------
 * ! IL TEMPO NON SI CONTA CON g_ticks (21 ottobre 2026). Il passaggio
 * all'AHCI arriva da una chiamata di sistema, che entra con gli interrupt
 * spenti: il timer non avanza, e un'attesa la cui condizione non arriva mai
 * (il TFD che resta occupato dopo il reset del link, visto sul portatile
 * MCP77 il 14 ottobre) non finiva MAI - la macchina ferma. Il cronometro usa
 * il TSC; senza, conta letture della porta 0x80 (~1 us l'una), come le
 * attese di ata.c.
 * --------------------------------------------------------------------------- */
/* ! THREE WAYS THIS CLOCK LIED (1 November 2026, voce 58, the disk stopping on
 * the laptop at two cores). tsc_us() stops at 2^32 cycles, so at 2 GHz every
 * "8000 ms" ran out after 2.1 s: the log printed the constant, not the time.
 * A thread can stop and go on later, even on another processor whose TSC is
 * behind: the difference comes out enormous, an instant timeout. And time
 * spent not running was counted as time the disk had to answer. Hence it adds
 * up only the short steps between two looks: a longer one, or a negative one,
 * is this thread having been away, and proves nothing about the disk. */
#define CRONO_PASSO_MAX(hz) ((uint64_t)(hz) / 10u)      /* 100 ms */

typedef struct { uint64_t ult; uint64_t visti; uint32_t giri; } Cronometro;

static inline void crono_via(Cronometro *c)
{
    c->giri  = 0;
    c->visti = 0;
    c->ult   = tsc_c_e() ? tsc_leggi() : 0;
}

static inline uint32_t crono_ms(Cronometro *c)
{
    if (tsc_c_e()) {
        uint64_t ora = tsc_leggi(), passo = ora - c->ult;

        if (passo < CRONO_PASSO_MAX(tsc_hz())) c->visti += passo;
        c->ult = ora;
        return tsc_ms(c->visti);
    }
    (void)port_inb(0x80);
    return ++c->giri / 1000u;
}

#endif /* CRONO_H */
