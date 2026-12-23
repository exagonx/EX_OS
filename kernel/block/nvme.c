/* =============================================================================
 * kernel/block/nvme.c - disks behind an NVMe controller
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Source: NVM Express Base Specification and NVM Command Set Specification,
 * public. A PC made for UEFI often has no other disk, and without this file
 * EX-OS started on it from a stick and found nowhere to install itself.
 *
 * HOW IT WORKS
 *   - The controller's registers go at a FIXED LOW address (NVME_VIRT), in the
 *     page table every process shares, as AHCI's and the APIC's do.
 *   - Two pairs of queues: the admin one, to ask who the disk is, and one for
 *     reads and writes. One command at a time: the disk lock (ata_prendi) is
 *     one for all the disks, so a longer queue would have one entry in it.
 *   - The data go through a bounce buffer: the caller's memory need not be
 *     contiguous.
 *   - A disk is a namespace. EX-OS counts sectors of 512 bytes; one formatted
 *     with blocks of 4096 is read and written whole blocks at a time here, and
 *     nobody above has to know.
 * ============================================================================= */
#include "kernel.h"
#include "paging.h"
#include "pmm.h"
#include "crono.h"
#include "sched.h"
#include "smp.h"
#include "discoirq.h"
#include "ata.h"        /* ata_stato_lucchetto */
#include "nvme.h"

/* Two pages each, below AHCI_VIRT: the registers and the doorbells. */
#define NVME_VIRT           0x000D5000u
#define NVME_MAX_CTRL       4       /* hd0..hd3 are four */
#define NVME_MAX_DISCHI     4

#define R_CAP               0x00
#define R_VS                0x08
#define R_INTMS             0x0C    /* writing 1 masks the vector */
#define R_INTMC             0x10    /* writing 1 opens it */
#define R_CC                0x14
#define R_CSTS              0x1C
#define R_AQA               0x24
#define R_ASQ               0x28
#define R_ACQ               0x30
#define R_CAMPANELLI        0x1000

#define CC_EN               0x00000001u
#define CC_SHN              0x0000C000u
#define CC_SHN_NORMALE      0x00004000u
#define CC_CODE             0x00460000u     /* entries of 64 and 16 bytes */
#define CSTS_RDY            0x00000001u
#define CSTS_CFS            0x00000002u     /* the controller gave up */
#define CSTS_SHST           0x0000000Cu
#define CSTS_SHST_FATTO     0x00000008u

#define ADM_CREA_SQ         0x01
#define ADM_CREA_CQ         0x05
#define ADM_IDENTIFY        0x06
#define ADM_SET_FEATURES    0x09
#define IO_FLUSH            0x00
#define IO_WRITE            0x01
#define IO_READ             0x02

#define VOCI                16u             /* per queue, less if it says so */
#define RIMBALZO_BYTE       65536u
#define TMO_ADM_MS          10000u
#define TMO_IO_MS           30000u          /* Linux's nvme_io_timeout */


typedef struct {
    volatile uint32_t (*sq)[16];
    volatile uint32_t (*cq)[4];
    volatile uint32_t  *suona_sq, *suona_cq;
    uint32_t            coda, testa, fase;
} Coda;

typedef struct {
    volatile uint8_t *reg;
    uint32_t  bus, slot, fn;
    uint32_t  voci, passo, pronto_ms, max_byte;
    uint8_t   irq, irq_on, cache, morto, saggio;
    uint16_t  alzate;               /* the lines up while it was ringing */
    uint8_t  *mem;                  /* four pages: a queue must begin on one */
    Coda      adm, io;
    char      modello[41], seriale[21], firmware[9];
} Ctrl;

typedef struct {
    Ctrl     *c;
    uint32_t  nsid, sh;             /* block = 512 << sh */
    uint64_t  settori;
} Disco;

static Ctrl     g_c[NVME_MAX_CTRL];
static Disco    g_d[NVME_MAX_DISCHI];
static int      g_nc, g_nd;
/* Low pages, where an address is the same for the processor and for the
 * controller, taken only when a controller is there. */
static uint32_t *g_elenco;
static uint8_t  *g_rimbalzo;
static uint8_t  *g_mem;

void *memset(void *dst, int c, size_t n);
void *memcpy(void *dst, const void *src, size_t n);

static uint32_t rl(const Ctrl *c, uint32_t off) { return *(volatile uint32_t *)(c->reg + off); }
static void     wl(const Ctrl *c, uint32_t off, uint32_t v) { *(volatile uint32_t *)(c->reg + off) = v; }

static uint32_t pci32(uint32_t b, uint32_t s, uint32_t f, uint32_t off)
{
    port_outl(0xCF8, 0x80000000u | (b << 16) | (s << 11) | (f << 8) | (off & 0xFC));
    return port_inl(0xCFC);
}

static void pci32_scrivi(uint32_t b, uint32_t s, uint32_t f, uint32_t off, uint32_t v)
{
    port_outl(0xCF8, 0x80000000u | (b << 16) | (s << 11) | (f << 8) | (off & 0xFC));
    port_outl(0xCFC, v);
}

/* CSTS & mask == wanted, within ms */
static int stato(const Ctrl *c, uint32_t maschera, uint32_t atteso, uint32_t ms)
{
    Cronometro t;

    crono_via(&t);
    for (;;) {
        uint32_t v = rl(c, R_CSTS);

        if (v == 0xFFFFFFFFu) return -1;            /* gone from the bus */
        if ((v & maschera) == atteso) return 0;
        if (crono_ms(&t) > ms) return -1;
        __asm__ volatile ("pause");
    }
}

/* ---------------------------------------------------------------------------
 * The interrupt. ! A LEVEL LINE STAYS UP UNTIL THE COMPLETION IS TAKEN, and
 * who takes it is the sleeper, later: here the vector is masked, and opened
 * again before the next command. Without that it was a storm.
 * ------------------------------------------------------------------------- */
static int c_e(const Coda *q) { return ((q->cq[q->testa][3] >> 16) & 1u) == q->fase; }

static int nvme_servi(void)
{
    int i, mio = 0;

    for (i = 0; i < g_nc; i++) {
        Ctrl *c = &g_c[i];

        if (!c->irq_on || c->morto || !(c_e(&c->io) || c_e(&c->adm))) continue;
        wl(c, R_INTMS, 1u);
        (void)rl(c, R_INTMS);               /* out of the bridge, before the EOI */
        mio = 1;
    }
    return mio;
}

/* What the two PICs have waiting, the masked lines too (OCW3, read IRR). */
static uint16_t linee_alzate(void)
{
    port_outb(0x20, 0x0A);
    port_outb(0xA0, 0x0A);
    return (uint16_t)(port_inb(0x20) | (uint16_t)port_inb(0xA0) << 8);
}

static int esegui(Ctrl *c, Coda *q, const uint32_t *cmd, uint32_t *risposta, uint32_t tmo);

/* ! THE NUMBER IN THE PCI REGISTER IS NOT BELIEVED, IT IS TRIED: the disk rings
 * once, interrupts off, and the line that comes up is the one. With a wrong
 * number the real line, shared with the network card, screamed at a driver
 * that had nothing to answer, and the machine stood still. */
static int linea_vera(Ctrl *c)
{
    uint32_t cmd[16] = { ADM_SET_FEATURES }, fl = read_eflags(), i;
    uint16_t prima, nuove;
    uint8_t  detta = c->irq;
    int      r;

    cmd[10] = 7;
    interrupts_disable();
    prima     = linee_alzate();
    c->saggio = 1;
    wl(c, R_INTMC, 1u);
    r = esegui(c, &c->adm, cmd, NULL, TMO_ADM_MS);
    wl(c, R_INTMS, 1u);
    c->saggio = 0;
    if (fl & 0x200u) interrupts_enable();
    if (r < 0) return -1;

    /* 0 timer, 1 keyboard, 2 cascade, 8 clock: not its own, they just came */
    nuove = (uint16_t)(c->alzate & ~prima & ~0x0107u);
    if (detta < 16u && ((c->alzate & ~0x0107u) >> detta) & 1u) return 0;
    for (i = 0; i < 16u; i++) if (nuove == (1u << i)) c->irq = (uint8_t)i;
    if (c->irq == detta) {
        klog(LOG_WARN, "NVMe: IRQ%u dichiarato, ma suonando non si alza (linee %04x): "
             "il disco si guarda a tempo", detta, nuove);
        return -1;
    }
    klog(LOG_WARN, "NVMe: IRQ%u dichiarato, ma suona sull'IRQ%u: uso quello", detta, c->irq);
    return 0;
}

void nvme_irq_prepara(void)
{
    int i;

    for (i = 0; i < g_nc; i++)
        if (!g_c[i].morto && linea_vera(&g_c[i]) == 0 &&
            disco_irq_aggiungi(g_c[i].irq, nvme_servi, "NVMe") == 0)
            g_c[i].irq_on = 1;
}

static int puo_cedere(void)
{
    Process *p = proc_get_current();
    uint32_t chi, liv, att;

    if (p == NULL || !(read_eflags() & 0x200u)) return 0;
    ata_stato_lucchetto(&chi, &liv, &att);
    return chi == p->pid && liv > 0;
}

/* ---------------------------------------------------------------------------
 * One command, and its answer. 0 done, >0 the status the disk gave (type and
 * code, bit 14 = do not try again), -1 no answer.
 * ------------------------------------------------------------------------- */
static int esegui(Ctrl *c, Coda *q, const uint32_t *cmd, uint32_t *risposta, uint32_t tmo)
{
    Cronometro t;
    uint32_t   i, giri = 0, ms, st, id = q->coda, t0 = g_ticks;
    int        cede = puo_cedere();

    for (i = 0; i < 16; i++) q->sq[q->coda][i] = cmd[i];
    q->sq[q->coda][0] |= id << 16;
    if (++q->coda == c->voci) q->coda = 0;

    if (c->irq_on) wl(c, R_INTMC, 1u);
    disco_irq_prepara(c->irq_on ? c->irq : 0);
    __asm__ volatile ("" : : : "memory");           /* x86 keeps the order, gcc might not */
    *q->suona_sq = q->coda;

    crono_via(&t);
    while (!c_e(q)) {
        if ((ms = crono_ms(&t)) > tmo || (giri & 63u) == 63u) {
            uint32_t v = rl(c, R_CSTS);

            if (c_e(q)) break;
            if (ms > tmo || v == 0xFFFFFFFFu || (v & CSTS_CFS)) {
                klog(LOG_ERROR, "NVMe: comando %02x senza risposta dopo %u ms "
                     "(tick %u, CSTS %08x)", cmd[0] & 0xFFu, ms, g_ticks - t0, v);
                return -1;
            }
        }
        __asm__ volatile ("pause");
        giri++;
        /* ! WITHOUT A LINE, 1 ms OF LOOKING FIRST: on an idle machine a yield
         * comes back at the tick, 10 ms for a disk that wanted 0.1 */
        if (cede && (disco_irq_atteso() ? giri >= DISCO_GIRI_IRQ
                                        : (giri & 15u) == 0 && crono_ms(&t) >= 1u) &&
            !disco_irq_dormi()) sched_yield();
    }
    __asm__ volatile ("" : : : "memory");
    if (c->saggio) {                    /* it rings until the answer is taken */
        for (i = 0; i < 1000u; i++) (void)port_inb(0x80);
        c->alzate = linee_alzate();
    }
    st = q->cq[q->testa][3];
    if (risposta) *risposta = q->cq[q->testa][0];
    if (++q->testa == c->voci) { q->testa = 0; q->fase ^= 1u; }
    *q->suona_cq = q->testa;

    if ((st & 0xFFFFu) != id) {
        klog(LOG_ERROR, "NVMe: risposta al comando %u invece di %u", st & 0xFFFFu, id);
        return -1;
    }
    return (int)(st >> 17);
}

static void coda_nuova(Ctrl *c, Coda *q, uint32_t n)
{
    uint8_t *m = c->mem + n * 8192u;

    memset(m, 0, 8192u);
    q->sq       = (volatile uint32_t (*)[16])m;
    q->cq       = (volatile uint32_t (*)[4])(m + 4096u);
    q->suona_sq = (volatile uint32_t *)(c->reg + R_CAMPANELLI + 2u * n * c->passo);
    q->suona_cq = (volatile uint32_t *)(c->reg + R_CAMPANELLI + (2u * n + 1u) * c->passo);
    q->coda = q->testa = 0;
    q->fase = 1;
}

static uint32_t fis(const volatile void *p) { return (uint32_t)(uintptr_t)p; }

static int identify(Ctrl *c, uint32_t che, uint32_t nsid)
{
    uint32_t cmd[16] = { ADM_IDENTIFY, nsid };

    memset(g_rimbalzo, 0, 4096);
    cmd[6]  = fis(g_rimbalzo);
    cmd[10] = che;
    return esegui(c, &c->adm, cmd, NULL, TMO_ADM_MS);
}

/* From off to a pair of queues for the data. Also the way back from a command
 * that never answered: the reset throws away everything it had in hand. */
static int accendi(Ctrl *c)
{
    int      r;
    uint32_t cmd[16];

    wl(c, R_INTMS, 0xFFFFFFFFu);
    /* ! NOT EN = 0 BEFORE THE FIRMWARE'S OWN START HAS ENDED: with EN = 1 and
     * RDY = 0 the spec leaves the result undefined */
    if (rl(c, R_CC) & CC_EN) {
        if (!(rl(c, R_CSTS) & CSTS_CFS)) (void)stato(c, CSTS_RDY, CSTS_RDY, c->pronto_ms);
        wl(c, R_CC, rl(c, R_CC) & ~(CC_EN | CC_SHN));
    }
    if (stato(c, CSTS_RDY, 0, c->pronto_ms) != 0) return -1;

    coda_nuova(c, &c->adm, 0);
    coda_nuova(c, &c->io,  1);
    wl(c, R_AQA, (c->voci - 1u) << 16 | (c->voci - 1u));
    wl(c, R_ASQ, fis(c->adm.sq)); wl(c, R_ASQ + 4, 0);
    wl(c, R_ACQ, fis(c->adm.cq)); wl(c, R_ACQ + 4, 0);
    wl(c, R_CC, CC_CODE);
    wl(c, R_CC, CC_CODE | CC_EN);
    if (stato(c, CSTS_RDY | CSTS_CFS, CSTS_RDY, c->pronto_ms) != 0) return -1;
    wl(c, R_INTMS, 0xFFFFFFFFu);                    /* the reset had opened them */

    memset(cmd, 0, sizeof(cmd));                    /* one queue and one, please */
    cmd[0] = ADM_SET_FEATURES; cmd[10] = 7;
    if (esegui(c, &c->adm, cmd, NULL, TMO_ADM_MS) < 0) return -1;

    memset(cmd, 0, sizeof(cmd));
    cmd[0]  = ADM_CREA_CQ;
    cmd[6]  = fis(c->io.cq);
    cmd[10] = (c->voci - 1u) << 16 | 1u;
    cmd[11] = 3u;                                   /* contiguous, with interrupt */
    r = esegui(c, &c->adm, cmd, NULL, TMO_ADM_MS);
    if (r != 0) { klog(LOG_ERROR, "NVMe: coda delle risposte rifiutata (%x)", r); return -1; }

    memset(cmd, 0, sizeof(cmd));
    cmd[0]  = ADM_CREA_SQ;
    cmd[6]  = fis(c->io.sq);
    cmd[10] = (c->voci - 1u) << 16 | 1u;
    cmd[11] = 1u << 16 | 1u;
    r = esegui(c, &c->adm, cmd, NULL, TMO_ADM_MS);
    if (r != 0) { klog(LOG_ERROR, "NVMe: coda dei comandi rifiutata (%x)", r); return -1; }
    return 0;
}

static void testo(char *d, const uint8_t *s, uint32_t n)
{
    uint32_t i;

    for (i = 0; i < n; i++) d[i] = (s[i] >= 0x20 && s[i] < 0x7F) ? (char)s[i] : ' ';
    while (n && d[n - 1] == ' ') n--;
    d[n] = '\0';
}

static uint32_t le32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void spazio(Ctrl *c, uint32_t nsid)
{
    uint64_t blocchi;
    uint32_t f, lbaf, lbads;

    if (identify(c, 0, nsid) != 0) return;
    blocchi = le32(g_rimbalzo) | (uint64_t)le32(g_rimbalzo + 4) << 32;
    if (blocchi == 0) return;                       /* a number with nothing behind */
    f     = g_rimbalzo[26];
    f     = (f & 0x0Fu) | ((f >> 1) & 0x30u);
    lbaf  = le32(g_rimbalzo + 128 + 4u * f);
    lbads = (lbaf >> 16) & 0xFFu;
    if (lbads < 9 || lbads > 16 || (lbaf & 0xFFFFu) != 0) {
        klog(LOG_WARN, "NVMe: '%s' spazio %u: blocchi di 2^%u byte con %u di metadati, "
             "resta fuori (si riformatta con nvme format)", c->modello, nsid, lbads, lbaf & 0xFFFFu);
        return;
    }
    if (g_nd == NVME_MAX_DISCHI) {
        klog(LOG_WARN, "NVMe: i quattro posti sono presi, '%s' spazio %u resta fuori", c->modello, nsid);
        return;
    }
    g_d[g_nd].c       = c;
    g_d[g_nd].nsid    = nsid;
    g_d[g_nd].sh      = lbads - 9u;
    g_d[g_nd].settori = blocchi << (lbads - 9u);
    g_nd++;
}

/* ! A FIRMWARE THAT USED THE DISK MAY LEAVE MSI ON, and then the line never
 * rings: with it off the controller goes back to its pin. */
static void msi_via(uint32_t b, uint32_t s, uint32_t f)
{
    uint32_t p, giri = 0;

    if (!(pci32(b, s, f, 0x04) & 0x00100000u)) return;
    for (p = pci32(b, s, f, 0x34) & 0xFCu; p && giri < 48; giri++) {
        uint32_t v = pci32(b, s, f, p);

        if ((v & 0xFFu) == 0x05) pci32_scrivi(b, s, f, p, v & ~0x00010000u);
        if ((v & 0xFFu) == 0x11) pci32_scrivi(b, s, f, p, v & ~0x80000000u);
        p = (v >> 8) & 0xFCu;
    }
}

static void controller(uint32_t b, uint32_t s, uint32_t f)
{
    Ctrl    *c = &g_c[g_nc];
    uint32_t lo = pci32(b, s, f, 0x10), hi = 0, cmd, cap_lo, cap_hi, nn, i, prima;
    paddr_t  bar;

    if (lo & 1u) return;
    if ((lo & 6u) == 4u) hi = pci32(b, s, f, 0x14);
    if ((lo & 0xFFFFF000u) == 0 && hi == 0) {
        klog(LOG_WARN, "NVMe: PCI %u:%u.%u senza indirizzo (il BIOS non glielo ha dato)", b, s, f);
        return;
    }
    if (hi != 0 && sizeof(paddr_t) < 8) {
        klog(LOG_WARN, "NVMe: PCI %u:%u.%u sopra i 4 GB: serve il sistema a 64 bit, o "
             "spegnere «Above 4G Decoding» nel BIOS", b, s, f);
        return;
    }
    if (g_nc == NVME_MAX_CTRL) {
        klog(LOG_WARN, "NVMe: un controller in piu' (PCI %u:%u.%u) resta fuori", b, s, f);
        return;
    }
    bar = (paddr_t)(lo & 0xFFFFF000u);
#ifdef __x86_64__
    bar |= (paddr_t)hi << 32;
#endif
    memset(c, 0, sizeof(*c));
    c->bus = b; c->slot = s; c->fn = f;
    cmd = pci32(b, s, f, 0x04);
    if ((cmd & 0x406u) != 0x06u) pci32_scrivi(b, s, f, 0x04, (cmd & 0xFBFFu) | 0x06u);
    msi_via(b, s, f);
    c->irq = (uint8_t)pci32(b, s, f, 0x3C);
    c->reg = (volatile uint8_t *)paging_mappa_mmio_basso(NVME_VIRT + (uint32_t)g_nc * 0x2000u, bar, 2);

    cap_lo = rl(c, R_CAP);
    cap_hi = rl(c, R_CAP + 4);
    c->voci      = (cap_lo & 0xFFFFu) + 1u;
    if (c->voci > VOCI) c->voci = VOCI;
    c->passo     = 4u << (cap_hi & 0x0Fu);
    c->pronto_ms = ((cap_lo >> 24) + 1u) * 500u;
    if (cap_lo == 0xFFFFFFFFu || c->voci < 2 || c->passo > 1024u ||
        !(cap_hi & 0x20u) || (cap_hi & 0x000F0000u)) {
        klog(LOG_WARN, "NVMe: PCI %u:%u.%u non e' un controller che so usare (CAP %08x %08x)",
             b, s, f, cap_hi, cap_lo);
        return;
    }
    if (g_rimbalzo == NULL) {
        paddr_t m = pmm_alloc_pages_kernel(RIMBALZO_BYTE / 4096u + 1u);

        if (m == 0) { klog(LOG_ERROR, "NVMe: niente memoria bassa"); return; }
        g_rimbalzo = (uint8_t *)(uintptr_t)m;
        g_elenco   = (uint32_t *)(uintptr_t)(m + RIMBALZO_BYTE);
    }
    /* a controller that does not start leaves its four pages to the next */
    if (g_mem == NULL) g_mem = (uint8_t *)(uintptr_t)pmm_alloc_pages_kernel(4);
    if (g_mem == NULL) { klog(LOG_ERROR, "NVMe: niente memoria bassa"); return; }
    c->mem = g_mem;
    if (accendi(c) != 0 || identify(c, 1, 0) != 0) {
        klog(LOG_ERROR, "NVMe: PCI %u:%u.%u non si accende (CSTS %08x)", b, s, f, rl(c, R_CSTS));
        return;
    }
    g_nc++;
    g_mem = NULL;
    testo(c->seriale,  g_rimbalzo + 4,  20);
    testo(c->modello,  g_rimbalzo + 24, 40);
    testo(c->firmware, g_rimbalzo + 64, 8);
    c->cache    = g_rimbalzo[525] & 1u;
    c->max_byte = RIMBALZO_BYTE;
    if (g_rimbalzo[77] && g_rimbalzo[77] < 4) c->max_byte = 4096u << g_rimbalzo[77];
    nn    = le32(g_rimbalzo + 516);
    prima = (uint32_t)g_nd;

    /* the list of those really there (1.1 on); before, they are 1..NN */
    if (rl(c, R_VS) >= 0x00010100u && identify(c, 2, 0) == 0) {
        uint32_t chi[NVME_MAX_DISCHI + 1];

        for (i = 0; i <= NVME_MAX_DISCHI; i++) chi[i] = le32(g_rimbalzo + 4u * i);
        for (i = 0; i <= NVME_MAX_DISCHI && chi[i]; i++) spazio(c, chi[i]);
    } else {
        for (i = 1; i <= nn && i <= 256u && g_nd < NVME_MAX_DISCHI; i++) spazio(c, i);
    }
    klog(LOG_INFO, "NVMe: '%s' (PCI %u:%u.%u, versione %u.%u, IRQ%u): %u dischi", c->modello,
         b, s, f, rl(c, R_VS) >> 16, (rl(c, R_VS) >> 8) & 0xFFu, c->irq, (uint32_t)g_nd - prima);
}

int nvme_cerca(void)
{
    uint32_t b, s, f;

    if (g_nc) return g_nd;
    for (b = 0; b < 256; b++)
        for (s = 0; s < 32; s++)
            for (f = 0; f < 8; f++) {
                if ((pci32(b, s, f, 0x00) & 0xFFFFu) == 0xFFFFu) {
                    if (f == 0) break;
                    continue;
                }
                if ((pci32(b, s, f, 0x08) >> 8) == 0x010802u) controller(b, s, f);
                if (f == 0 && !(pci32(b, s, 0, 0x0C) & 0x00800000u)) break;
            }
    return g_nd;
}

const char *nvme_modello(int k)  { return k >= 0 && k < g_nd ? g_d[k].c->modello  : ""; }
const char *nvme_seriale(int k)  { return k >= 0 && k < g_nd ? g_d[k].c->seriale  : ""; }
const char *nvme_firmware(int k) { return k >= 0 && k < g_nd ? g_d[k].c->firmware : ""; }
uint64_t    nvme_settori(int k)  { return k >= 0 && k < g_nd ? g_d[k].settori     : 0; }

uint32_t    nvme_sh(int k)       { return k >= 0 && k < g_nd ? g_d[k].sh          : 0; }

/* A command for the data; on no answer the controller is started again, and
 * the command given once more: a read or a write twice is the same thing. */
static int dati(Disco *d, uint32_t op, uint64_t blocco, uint32_t n)
{
    Ctrl    *c = d->c;
    uint32_t cmd[16], byte = (n << d->sh) * 512u, i, giro;
    int      r = -1;

    memset(cmd, 0, sizeof(cmd));
    cmd[0] = op;
    cmd[1] = d->nsid;
    if (byte) {
        cmd[6] = fis(g_rimbalzo);
        if (byte > 8192u) {                         /* the pages after the first */
            for (i = 0; i < (byte - 1u) / 4096u; i++) {
                g_elenco[2u * i]      = fis(g_rimbalzo) + (i + 1u) * 4096u;
                g_elenco[2u * i + 1u] = 0;
            }
            cmd[8] = fis(g_elenco);
        } else if (byte > 4096u) cmd[8] = fis(g_rimbalzo) + 4096u;
        cmd[10] = (uint32_t)blocco;
        cmd[11] = (uint32_t)(blocco >> 32);
        cmd[12] = n - 1u;
    }
    for (giro = 0; giro < 2; giro++) {
        if (c->morto) return -1;
        r = esegui(c, &c->io, cmd, NULL, TMO_IO_MS);
        if (r == 0) return 0;
        if (r > 0) {
            klog(LOG_ERROR, "NVMe: comando %02x al blocco %u rifiutato (tipo %u, codice %02x)",
                 op, (uint32_t)blocco, ((uint32_t)r >> 8) & 7u, (uint32_t)r & 0xFFu);
            if (r & 0x4000) return -1;              /* it says: do not insist */
        } else if (accendi(c) != 0) {
            c->morto = 1;
            klog(LOG_ERROR, "NVMe: '%s' non riparte: il disco e' perso fino al riavvio", c->modello);
        } else klog(LOG_WARN, "NVMe: '%s' riacceso, ripeto il comando", c->modello);
    }
    return -1;
}

int nvme_rw(int k, uint64_t lba, uint32_t n, void *buf, int scrivi)
{
    Disco   *d;
    uint8_t *p = (uint8_t *)buf;

    if (k < 0 || k >= g_nd || n == 0) return -1;
    d = &g_d[k];
    if (lba + n > d->settori || lba + n < lba) return -1;

    while (n > 0) {
        uint32_t max = d->c->max_byte / 512u, per = 1u << d->sh;
        uint32_t dentro = (uint32_t)lba & (per - 1u), ora, nb;
        uint64_t blocco = lba >> d->sh;

        if (max < per) return -1;                   /* a block bigger than a transfer */
        ora = max - dentro < n ? max - dentro : n;
        nb  = (dentro + ora + per - 1u) >> d->sh;

        /* ! PART OF A BLOCK: the rest of it is somebody else's sectors, read
         * first and written back as they were */
        if (!scrivi || dentro || ((dentro + ora) & (per - 1u)))
            if (dati(d, IO_READ, blocco, nb) != 0) return -1;
        if (scrivi) {
            memcpy(g_rimbalzo + dentro * 512u, p, ora * 512u);
            if (dati(d, IO_WRITE, blocco, nb) != 0) return -1;
        } else memcpy(p, g_rimbalzo + dentro * 512u, ora * 512u);

        lba += ora; n -= ora; p += ora * 512u;
    }
    return 0;
}

int nvme_flush(int k)
{
    if (k < 0 || k >= g_nd) return -1;
    if (!g_d[k].c->cache) return 0;                 /* no cache to empty */
    return dati(&g_d[k], IO_FLUSH, 0, 0);
}

/* The shutdown the spec asks for: without it the disk counts an "unsafe
 * shutdown" and rebuilds its tables at the next power on. */
void nvme_spegni(void)
{
    int i;

    for (i = 0; i < g_nc; i++) {
        Ctrl *c = &g_c[i];

        if (c->morto) continue;
        wl(c, R_CC, (rl(c, R_CC) & ~CC_SHN) | CC_SHN_NORMALE);
        if (stato(c, CSTS_SHST, CSTS_SHST_FATTO, 5000u) != 0)
            klog(LOG_WARN, "NVMe: '%s' non conferma lo spegnimento", c->modello);
        c->morto = 1;
    }
}
