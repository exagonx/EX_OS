/* =============================================================================
 * drivers/net/net_anelli.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * How big a network card's rings are, and the queue towards ip.drv: the
 * same rule for every driver (voce 41, 28 October 2026).
 *
 * ! NO NUMBER IN THE CODE (the user's rule, voce 35): until e1000.drv 0.003
 * the rings had fixed sizes (e1000 96 receive descriptors, the most that
 * fitted in the 256 KB dma_alloc gave a process), and under 2048 clients
 * the e1000 lost 858521 frames with its ring full. Now, in this order:
 *
 *     1. the driver's option (-r N / -t N), for one start;
 *     2. netrx / nettx in [kernel] of /boot/kernel.cfg (SYS_GETENV);
 *     3. from the RAM: one receive descriptor per MB, a quarter of that
 *        for sending (2048 and 512 with 2 GB: 5 MB of DMA memory).
 *
 * and always within what the card allows (the minimum and the maximum the
 * driver passes, from the datasheet), in steps the card wants (the e1000
 * wants multiples of 8). If dma_alloc cannot give the contiguous memory,
 * the driver halves and asks again (net_anelli_dimezza).
 *
 * The queue of frames already out of the ring and waiting for ip.drv
 * (NetCoda) grows when it is full (doubling), up to four rings: the card can
 * refill its ring four times while ip.drv is busy before the oldest frame
 * goes, and the oldest because a stale frame is worth less than a new one.
 *
 * -r / -t are taken in nforce.drv (-r is its Realtek PHY), so every driver
 * reads -rx N / -tx N with net_anelli_opzione; the e1000 keeps -r / -t too.
 *
 * Only for the drivers (getenv, atoi, malloc and sysconf of the libc).
 * ========================================================================== */
#ifndef NET_ANELLI_H
#define NET_ANELLI_H

#include "libc.h"
#include "net_proto.h"

int getppid(void);       /* unistd.h; drivers include libc.h only */

/* The queue may hold this many rings of frames (see above). */
#define NET_CODA_PER_ANELLO  4u
#define NET_CODA_INIZIO      64

/* Rounds n down to a multiple of passo, within [min, max]. */
static inline unsigned int net_anelli_entro(unsigned int n, unsigned int min,
                                     unsigned int max, unsigned int passo)
{
    if (n > max) n = max;
    if (passo > 1) n -= n % passo;
    if (n < min) n = min;
    return n;
}

/* The receive descriptors: da_riga (the option, 0 = none), else netrx of
 * kernel.cfg, else one per MB of RAM. */
static inline unsigned int net_anelli_rx(unsigned int da_riga, unsigned int min,
                                  unsigned int max, unsigned int passo)
{
    const char *v = getenv("netrx");
    long        pagine;
    unsigned int n;

    if (da_riga != 0)                              n = da_riga;
    else if (v != NULL && v[0] >= '1' && v[0] <= '9') n = (unsigned int)atoi(v);
    else {
        pagine = sysconf(_SC_PHYS_PAGES);
        n = pagine > 0 ? (unsigned int)((unsigned long)pagine / 256ul) : min;
    }
    return net_anelli_entro(n, min, max, passo);
}

/* The send descriptors: da_riga, else nettx of kernel.cfg, else a quarter
 * of the receive ones. */
static inline unsigned int net_anelli_tx(unsigned int da_riga, unsigned int rx,
                                  unsigned int min, unsigned int max,
                                  unsigned int passo)
{
    const char *v = getenv("nettx");
    unsigned int n;

    if (da_riga != 0)                              n = da_riga;
    else if (v != NULL && v[0] >= '1' && v[0] <= '9') n = (unsigned int)atoi(v);
    else                                           n = rx / 4u;
    return net_anelli_entro(n, min, max, passo);
}

/* After a dma_alloc that failed: halves the larger ring. Returns 0 when
 * both are already at the minimum (nothing more to try). */
static inline int net_anelli_dimezza(unsigned int *rx, unsigned int *tx,
                              unsigned int rx_min, unsigned int tx_min,
                              unsigned int passo)
{
    if (*rx > rx_min && *rx >= *tx) {
        *rx = net_anelli_entro(*rx / 2u, rx_min, *rx, passo);
        return 1;
    }
    if (*tx > tx_min) {
        *tx = net_anelli_entro(*tx / 2u, tx_min, *tx, passo);
        return 1;
    }
    if (*rx > rx_min) {
        *rx = net_anelli_entro(*rx / 2u, rx_min, *rx, passo);
        return 1;
    }
    return 0;
}

/* -rx N and -tx N: returns 1 if argv[*i] was one of them. */
static inline int net_anelli_opzione(int argc, char **argv, int *i,
                                     unsigned int *rx, unsigned int *tx)
{
    if (*i + 1 >= argc) return 0;
    if (strcmp(argv[*i], "-rx") == 0) *rx = (unsigned int)atoi(argv[++*i]);
    else if (strcmp(argv[*i], "-tx") == 0) *tx = (unsigned int)atoi(argv[++*i]);
    else return 0;
    return 1;
}

/* For a card that takes the logarithm of the size (the pcnet): the exponent
 * of the largest power of two not above n. */
static inline unsigned int net_anelli_log2(unsigned int n)
{
    unsigned int l = 0;

    while ((n >> (l + 1)) != 0) l++;
    return l;
}

/* -----------------------------------------------------------------------------
 * The frames waiting for ip.drv
 * --------------------------------------------------------------------------- */
typedef struct {
    unsigned char *frame;           /* n frames of NET_FRAME_MAX bytes */
    unsigned int  *len;
    int            n, max;          /* places now, places at most */
    int            testa, conta;
} NetCoda;

#define NET_CODA_FRAME(c, i)  ((c)->frame + (unsigned int)(i) * NET_FRAME_MAX)

/* For a card with rings of `anello` receive descriptors. Returns 0 if there
 * is no memory: the caller says so and gives up. */
static inline int net_coda_inizia(NetCoda *c, unsigned int anello)
{
    c->max   = (int)(NET_CODA_PER_ANELLO * anello);
    c->n     = NET_CODA_INIZIO < c->max ? NET_CODA_INIZIO : c->max;
    c->testa = c->conta = 0;
    c->frame = malloc((unsigned int)c->n * NET_FRAME_MAX);
    c->len   = malloc((unsigned int)c->n * sizeof(unsigned int));
    return c->frame != NULL && c->len != NULL;
}

/* Doubles the queue, keeping the frames in order from place 0. Returns 0 at
 * the maximum or without memory (the queue stays as it was). */
static inline int net_coda_cresci(NetCoda *c)
{
    int            n = c->n * 2, i;
    unsigned char *f;
    unsigned int  *l;

    if (n > c->max) n = c->max;
    if (n <= c->n) return 0;
    f = malloc((unsigned int)n * NET_FRAME_MAX);
    l = malloc((unsigned int)n * sizeof(unsigned int));
    if (f == NULL || l == NULL) { free(f); free(l); return 0; }

    for (i = 0; i < c->conta; i++) {
        int k = (c->testa + i) % c->n;

        memcpy(f + (unsigned int)i * NET_FRAME_MAX, NET_CODA_FRAME(c, k), c->len[k]);
        l[i] = c->len[k];
    }
    free(c->frame);
    free(c->len);
    c->frame = f;
    c->len   = l;
    c->n     = n;
    c->testa = 0;
    return 1;
}

/* A place for a frame of len bytes (at most NET_FRAME_MAX): the caller fills
 * it. Full and unable to grow: the oldest goes, and *persi counts it. */
static inline unsigned char *net_coda_posto(NetCoda *c, unsigned int len,
                                            unsigned int *persi)
{
    int slot;

    if (c->conta == c->n && !net_coda_cresci(c)) {
        c->testa = (c->testa + 1) % c->n;
        c->conta--;
        (*persi)++;
    }
    slot = (c->testa + c->conta) % c->n;
    c->len[slot] = len;
    c->conta++;
    return NET_CODA_FRAME(c, slot);
}

/* The oldest frame stays in the queue until net_coda_togli. */
static inline const unsigned char *net_coda_primo(const NetCoda *c)
{
    return NET_CODA_FRAME(c, c->testa);
}

static inline unsigned int net_coda_primo_len(const NetCoda *c)
{
    return c->len[c->testa];
}

static inline void net_coda_togli(NetCoda *c)
{
    c->testa = (c->testa + 1) % c->n;
    c->conta--;
}

/* =============================================================================
 * EVERY CARD OF THE MODEL, ONE PROCESS EACH (9 December 2026, voce 101)
 *
 * The user: "se 3 schede sono uguali il driver le deve riconoscere tutte e 3
 * e renderle operative". The driver started by avvio.sh finds all the cards
 * of its model, drives the first and starts one copy of itself for each of
 * the others (-scheda K): one card, one process, one IRQ, one mailbox, as
 * before - nothing inside a driver had to learn about a second card.
 *
 * ! THE FIRST FREE NAME, AND THE COPIES ONLY AFTER: the first process takes
 * rete0 as it always did, then starts the copies one at a time and waits
 * for each to take its name - so the cards of a model get rete0, rete1...
 * in bus order. A name from the bus place instead (tried first) gave the
 * only card of a machine "rete1" when another model sat before it on the
 * bus, and ip.drv, netdetect and the rest wait for rete0: no network.
 * ============================================================================= */
#define NET_NOME_MAX     16
#define NET_ATTESA_COPIA 20000   /* ms: a real card negotiating its link */

/* Registers this process as the first free reteN; 0 and the name, or <0. */
static inline int net_registra(char *nome)
{
    int n, rc;

    for (n = 0; ; n++) {
        snprintf(nome, NET_NOME_MAX, "rete%d", n);
        rc = ipc_register(nome);
        if (rc != -EEXIST) return rc;
    }
}

/* 1 if pid holds some reteN (holes up to NET_BUCHI, see below) */
static inline int net_ha_nome(int pid);

/* The copies for cards 1 .. quante-1, after this process has its name. */
static inline void net_altre_schede(const char *drv, const char *percorso, int quante)
{
    int k;

    for (k = 1; k < quante; k++) {
        char  num[12];
        char *av[4];
        int   pid, t, st;

        snprintf(num, sizeof(num), "%d", k);
        av[0] = (char *)percorso; av[1] = (char *)"-scheda"; av[2] = num; av[3] = 0;
        pid = spawn(percorso, av);
        if (pid < 0) {
            printf("%s: la copia per la scheda %d non parte (%d)\n", drv, k, pid);
            continue;
        }
        /* its name before the next one starts: the order is the bus's */
        for (t = 0; t < NET_ATTESA_COPIA; t += 50) {
            if (net_ha_nome(pid)) break;
            if (waitpid(pid, &st, WNOHANG) == pid) break;   /* it said why */
            usleep(50000);
        }
    }
}

/* =============================================================================
 * A SECOND DRIVER MUST NOT TOUCH A CARD ALREADY DRIVEN (30/11/2026, voce 133)
 *
 * ioport_bind and mmio_map are not exclusive. A second e1000.drv (netdetect
 * -c on a system whose boot already started the network) took the
 * registers, laid its own DMA rings into the card, reset it, and only then
 * found 'rete0' taken and exited: the card was left writing frames into
 * memory given back to the kernel, and the running driver received nothing
 * more. Called right before the first step that changes the card; the
 * read-only modes (-i, -l, registers) stay usable alongside.
 *
 * ! WITH MANY CARDS (voce 101) "rete0 exists" no longer says "my card is
 * driven": every live reteN is asked its NetStato and the card is told by
 * its PCI place (bus, slot), an ISA card by its ports. NET_BUCHI names
 * missing in a row end the search: a driver that died leaves a hole, it does
 * not cap how many cards there are.
 * ============================================================================= */
#define NET_BUCHI  16

static inline int net_ha_nome(int pid)
{
    int n, buchi = 0;

    for (n = 0; buchi < NET_BUCHI; n++) {
        char nome[NET_NOME_MAX];
        int  p;

        snprintf(nome, sizeof(nome), "rete%d", n);
        p = ipc_lookup(nome);
        if (p < 0) { buchi++; continue; }
        buchi = 0;
        if (p == pid) return 1;
    }
    return 0;
}

static inline int net_scheda_servita(const char *drv, unsigned int bus,
                                     unsigned int slot, unsigned int base)
{
    int n, buchi = 0, io = getpid(), padre = getppid();

    for (n = 0; buchi < NET_BUCHI; n++) {
        char          nome[NET_NOME_MAX];
        unsigned char buf[IPC_MSG_MAX_DATA];
        IpcMessage    meta;
        NetStato      st;
        int           pid, t;

        snprintf(nome, sizeof(nome), "rete%d", n);
        pid = ipc_lookup(nome);
        if (pid < 0) { buchi++; continue; }
        buchi = 0;
        /* not myself, nor the first process that started this copy: it
         * drives another card and is busy waiting for this one's name */
        if (pid == io || pid == padre) continue;
        memset(&meta, 0, sizeof(meta));
        if (ipc_send((unsigned int)pid, NET_MSG_INFO, 0, 0) < 0) continue;
        for (t = 0; t < 8; t++) {
            if (ipc_recv_timeout(&meta, buf, sizeof(buf), 1000) < 0) break;
            if ((int)meta.sender_pid == pid) break;
        }
        if ((int)meta.sender_pid != pid || meta.tipo != NET_MSG_STATO ||
            meta.len < sizeof(st)) continue;
        memcpy(&st, buf, sizeof(st));
        if (bus != 0xFFFFFFFFu ? (st.bus == bus && st.slot == slot)
                               : (st.bus == 0xFFFFFFFFu && st.porta_base == base)) {
            printf("%s: la scheda e' gia' guidata ('%s'): esco senza toccarla.\n",
                   drv, nome);
            return 1;
        }
    }
    return 0;
}

#endif /* NET_ANELLI_H */
