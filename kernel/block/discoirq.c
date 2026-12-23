/* =============================================================================
 * kernel/block/discoirq.c - who waits for the disk sleeps (voce 194, step 1)
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The waits of ata.c and ahci.c looked at a register and yielded, over and
 * over: always ready, always in the way of whoever had something to compute.
 * Now they are off the run queue until the device's interrupt.
 *
 * ! THE LOOP IS STILL THERE, AND STILL THE ONE THAT DECIDES. The interrupt only
 * says "look again"; every sleep also ends at the next tick. A line that never
 * fires (a wrong number in the PCI register, a firmware that routes to the
 * I/O APIC only) is not a hang. ! BUT EVERY COMMAND SLEPT UP TO THE TICK, 10 ms
 * for what an SSD does in 0.1: after DI_MUTI commands like that in a row, with
 * not one ring, the line is given up and we look, as before it existed.
 *
 * ! ONE COMMAND AT A TIME: the disk lock (ata_prendi) is one for all the
 * disks, so there is one sleeper.
 *
 * ! A LINE NOBODY OPENED MAY HAVE A SCREAMER ON IT: a PCI device without a
 * driver, left asserting by the firmware. If interrupts keep coming, none is a
 * disk's and no driver owns the line, it is closed again and we go back to
 * looking, with a line in the log.
 * ============================================================================= */
#include "kernel.h"
#include "sched.h"
#include "isr.h"
#include "idt.h"
#include "discoirq.h"

#define DI_MAX       16u        /* 6 IDE channels, an AHCI and 4 NVMe fit */
#define DI_MUTI      32u
#define DI_VUOTI     2000u      /* that many for nothing within a second: closed */

static struct { DiscoServi servi; const char *nome; uint8_t irq; } g_di[DI_MAX];
static uint32_t          g_di_n;
static uint16_t          g_aperte;          /* one bit per line */
static uint8_t           g_resto[16];       /* see disco_irq_arrivato */
static uint32_t          g_vuoti[16], g_vuoti_dal[16], g_conto[16];
static volatile uint32_t g_atteso;          /* this command will ring */
static volatile uint32_t g_segno;           /* it came since disco_irq_prepara */
static volatile uint32_t g_dorme;           /* the sleeper's pid */
static volatile uint32_t g_suonato;         /* it rang for this command */
static uint32_t          g_a_vuoto;         /* this command slept a whole tick */
static uint8_t           g_ultimo, g_muti[16];

int disco_irq_aggiungi(uint32_t irq, DiscoServi servi, const char *nome)
{
    /* 0 timer, 1 keyboard, 2 cascade, 8 clock: not a disk's, whatever the
     * firmware wrote; 255 = none */
    if (irq < 3u || irq > 15u || irq == 8u || g_di_n >= DI_MAX) return -1;
    g_di[g_di_n].servi = servi;
    g_di[g_di_n].nome  = nome;
    g_di[g_di_n].irq   = (uint8_t)irq;
    g_di_n++;
    return 0;
}

void disco_irq_avvia(void)
{
    uint32_t i;

    for (i = 0; i < g_di_n; i++) {
        g_aperte |= (uint16_t)(1u << g_di[i].irq);
        pic_unmask_irq(g_di[i].irq);
        klog(LOG_INFO, "DISCO: %s con interrupt, IRQ%u", g_di[i].nome, g_di[i].irq);
    }
}

int      disco_irq_linea(uint8_t irq) { return irq < 16u && ((g_aperte >> irq) & 1u); }
uint32_t disco_irq_conto(uint8_t irq) { return irq < 16u ? g_conto[irq] : 0u; }

int disco_irq_arrivato(uint8_t irq)
{
    uint32_t i, mio = 0;

    if (!disco_irq_linea(irq)) return 0;
    for (i = 0; i < g_di_n; i++)
        if (g_di[i].irq == irq && g_di[i].servi()) mio = 1;

    if (mio) {
        uint32_t pid = g_dorme;

        g_conto[irq]++;
        g_vuoti[irq] = 0;
        g_segno = g_suonato = 1;
        g_dorme = 0;
        if (pid) sched_unblock_locked(pid);
        return 1;
    }
    /* ! A LEVEL LINE GIVES TWO: the EOI goes out before the device is told to
     * stop, and the PIC latches the line once more. That one is nobody's; if
     * another card really asks, its level brings it straight back. */
    if (g_resto[irq]) { g_resto[irq]--; return 1; }
    if (irq_proprietario(irq) != 0) return 0;

    if (g_ticks - g_vuoti_dal[irq] >= 100u) { g_vuoti_dal[irq] = g_ticks; g_vuoti[irq] = 0; }
    if (++g_vuoti[irq] >= DI_VUOTI) {
        g_aperte &= (uint16_t)~(1u << irq);
        pic_mask_irq(irq);
        klog(LOG_WARN, "DISCO: IRQ%u suona a vuoto (un'altra scheda senza driver?): "
             "chiuso, il disco si guarda a tempo", irq);
    }
    return 1;
}

/* ! irq 0 = A COMMAND THAT DOES NOT RING (PIO, a reset, a channel without a
 * line): its waits yield as before. Asleep until the tick with others ready to
 * run, it would come out slower than the old crap. */
void disco_irq_prepara(uint8_t irq)
{
    /* how did the last one go? */
    if (g_suonato) g_muti[g_ultimo] = 0;
    else if (g_a_vuoto && disco_irq_linea(g_ultimo) && ++g_muti[g_ultimo] >= DI_MUTI) {
        g_aperte &= (uint16_t)~(1u << g_ultimo);
        if (irq_proprietario(g_ultimo) == 0) pic_mask_irq(g_ultimo);
        klog(LOG_WARN, "DISCO: IRQ%u non suona mai (il numero del BIOS e' sbagliato?): "
             "il disco si guarda a tempo", g_ultimo);
    }
    g_suonato = g_a_vuoto = 0;
    g_ultimo  = irq & 15u;
    g_segno  = 0;
    g_atteso = (uint32_t)disco_irq_linea(irq);
    /* ! A FAST DISK ENDS BEFORE IT RINGS: the loop has seen the end and
     * cleaned the status, the interrupt finds nothing. That one and the
     * second of a level line are paid for by the command, not a storm. */
    if (irq < 16u) g_resto[irq] = 2;
}

int disco_irq_atteso(void) { return g_atteso != 0; }

int disco_irq_dormi(void)
{
    Process *p = proc_get_current();

    /* not at boot, not under a caller with the interrupts off, not the idle
     * class (it never blocks: see ata_prendi) */
    if (!g_atteso || g_aperte == 0 || p == NULL || p->priority == PRIO_IDLE || !(read_eflags() & 0x200u)) return 0;
    interrupts_disable();
    if (g_segno) {                      /* it came while we were looking */
        g_segno = 0;
        interrupts_enable();
        return 1;
    }
    g_dorme = p->pid;
    p->block_until = g_ticks + 1u ? g_ticks + 1u : 1u;     /* 0 means no deadline */
    sched_block(PROC_BLOCKED);          /* gives the interrupts back */
    interrupts_disable();
    p->block_until = 0;                 /* or the next wait inherits it */
    if (g_dorme == p->pid) g_dorme = 0;
    if (!g_segno) g_a_vuoto = 1;
    g_segno = 0;
    interrupts_enable();
    return 1;
}
