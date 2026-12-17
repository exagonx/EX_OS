/* =============================================================================
 * kernel/arch/x86/testo.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * WHO WRITES OVER THE KERNEL'S CODE (0.393, voci 177 and 181)
 *
 * Twice a boot stopped on an exception an instruction cannot raise: at 64
 * bit a write fault on "sub $0x8,%rsp" (voce 177), at 32 bit a #UD on a
 * valid "mov $0x40,%eax" in fc_leggi (17 December). Both near the first disk
 * reads, both once in many boots. An instruction that is not the one in the
 * ELF means somebody wrote over the code - a DMA with a bad address, a
 * stray pointer - and the panic shows only the victim.
 *
 * So the code is photographed right after the heap is up (before disks,
 * drivers and the other processors): one sum per 256 bytes. The timer checks
 * a few pieces at every tick (the whole code in about two seconds, a few
 * microseconds a tick) and says the first time a piece changed, with its
 * address; a panic checks everything and prints the bytes at the faulting
 * address, to compare with objdump. The sums only tell; they repair nothing.
 * ============================================================================= */

#include "kernel.h"
#include "testo.h"
#include "kmalloc.h"

extern char _testo_inizio[], _testo_fine[];

#define PEZZO      256u
#define PER_TICK   8u

static uint32_t *g_somme;
static uint32_t  g_pezzi;
static uint32_t  g_prossimo;
static uint8_t   g_detto;              /* the tick says it once */

static uint32_t somma(uint32_t k)
{
    const uint8_t *p = (const uint8_t *)_testo_inizio + k * PEZZO;
    uint32_t h = 2166136261u, i;       /* FNV-1a */

    for (i = 0; i < PEZZO; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

void testo_fotografa(void)
{
    uint32_t n = (uint32_t)(_testo_fine - _testo_inizio) / PEZZO, k;
    uint32_t *s = (uint32_t *)kmalloc(n * sizeof(uint32_t));

    if (s == NULL || n == 0) { klog(LOG_WARN, "TESTO: niente fotografia del codice"); return; }
    for (k = 0; k < n; k++) s[k] = somma(k);
    g_pezzi = n;
    g_somme = s;
    klog(LOG_INFO, "TESTO: codice del kernel fotografato, %u KB in %u pezzi",
         n * PEZZO / 1024u, n);
}

void testo_tick(void)
{
    uint32_t i;

    if (g_somme == NULL || g_detto) return;
    for (i = 0; i < PER_TICK; i++) {
        uint32_t k = g_prossimo;

        g_prossimo = (k + 1u < g_pezzi) ? k + 1u : 0;
        if (somma(k) != g_somme[k]) {
            g_detto = 1;
            klog(LOG_ERROR, "TESTO: il codice del kernel e' cambiato a 0x%08x-0x%08x: "
                 "qualcuno ci ha scritto sopra", (uint32_t)(uintptr_t)(_testo_inizio + k * PEZZO),
                 (uint32_t)(uintptr_t)(_testo_inizio + (k + 1u) * PEZZO));
            return;
        }
    }
}

void testo_dici(uintptr_t ip)
{
    uint32_t k, cambiati = 0;

    if (g_somme == NULL) return;
    for (k = 0; k < g_pezzi; k++) {
        if (somma(k) == g_somme[k]) continue;
        if (cambiati < 8)
            kprintf("  TESTO cambiato: 0x%08x-0x%08x\n",
                    (uint32_t)(uintptr_t)(_testo_inizio + k * PEZZO),
                    (uint32_t)(uintptr_t)(_testo_inizio + (k + 1u) * PEZZO));
        cambiati++;
    }
    kprintf("  TESTO: %u pezzi da %u byte cambiati su %u%s\n", cambiati, PEZZO, g_pezzi,
            cambiati ? "" : " (il codice e' quello dell'avvio)");
    if (ip >= (uintptr_t)_testo_inizio && ip + 16u <= (uintptr_t)_testo_fine) {
        const uint8_t *p = (const uint8_t *)ip;

        kprintf("  TESTO all'EIP 0x%08x:", (uint32_t)ip);
        for (k = 0; k < 16; k++) kprintf(" %02x", p[k]);
        kprintf("\n");
    }
}
