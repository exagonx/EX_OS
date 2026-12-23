/* =============================================================================
 * EX-OS -- kernel/include/tempofine.h
 *
 * THE FINE TIMER (voce 179 J, listabug K8, kernel 0.409): deadlines in
 * microseconds instead of 10 ms ticks. See kernel/sched/tempofine.c.
 * ============================================================================= */
#ifndef TEMPOFINE_H
#define TEMPOFINE_H

#include "kernel.h"

struct Process;

/* Microseconds since the boot, never going back: CLOCK_MONOTONIC. */
uint64_t tempo_us(void);
void     tempo_battito(void);            /* at every tick of the PIT, once counted */
/* The deadline `us` from now, never 0 (0 = no deadline). Without a TSC the
 * clock stands still between two ticks: one tick more, never early. */
uint64_t tempo_fra(uint64_t us);
/* n / d and the rest, with no 64-bit division (no __udivdi3 at 32 bit) */
uint64_t tempo_dividi(uint64_t n, uint32_t d, uint32_t *resto);

/* sched_block puts whoever has scade_us in the list, and takes it out when it
 * comes back; proc_attesa_togli takes out who dies asleep. Interrupts off. */
void     tempo_attende(struct Process *p);
void     tempo_togli(struct Process *p);
/* a new nearest deadline outside the list (the timers of segnali.c) */
void     tempo_avvisa(uint64_t scade);
/* who is due wakes, the timer is armed on the next one: at every tick and at
 * every shot. Interrupts off, kernel lock held. */
void     tempo_guarda(void);
/* Sleep until `fino`: 0, or 1 if a signal (or the end) cut it short. */
int      tempo_dormi(uint64_t fino);

/* --- the shot, in kernel/arch/x86/smp.c ------------------------------------ */
void     smp_fine_avvia(void);          /* once, after smp_init, interrupts on */
void     smp_fine_arma(uint32_t us);    /* one shot in `us`, on processor 0 */
uint32_t smp_fine_scatti(void);         /* /proc/interrupts */

#endif
