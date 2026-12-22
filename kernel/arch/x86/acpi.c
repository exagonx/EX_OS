/* =============================================================================
 * kernel/arch/x86/acpi.c — powering off and rebooting a real PC (ACPI)
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Until 14 October 2026 `shutdown` turned off emulators only (fixed ports of
 * QEMU, Bochs, VirtualBox: see power.c) and a real PC stopped on "E' ora
 * sicuro spegnere il computer" - the user's MCP77 laptop "just hangs". And
 * `reboot` knew the keyboard controller and a triple fault, which some
 * laptops ignore. The real ways are ACPI's:
 *
 *   - RSDP (in the BIOS area) -> RSDT or XSDT -> FADT ("FACP");
 *   - the FADT gives the PM1a/PM1b control ports, SMI_CMD and ACPI_ENABLE
 *     (to switch the chipset to ACPI mode if the firmware left it in legacy
 *     mode), the DSDT, and - from revision 2 - the RESET register;
 *   - the DSDT is AML bytecode; S5's sleep types are the two first values of
 *     the package named _S5_. They are found by the usual pattern, NameOp
 *     "_S5_" PackageOp, not by interpreting AML: no AML interpreter here.
 *   - power off = write SLP_TYP | SLP_EN to PM1a (and PM1b) control.
 *
 * acpi_init() reads all this at boot and LOGS it, so `dmesg` on a machine
 * says what shutdown will do there, before anyone tries it.
 *
 * The physical memory of the tables is read like smp.c reads the MADT: below
 * 1 MB directly, above through the paging window, a page at a time.
 * ============================================================================= */
#include "kernel.h"
#include "paging.h"
#include "pmm.h"
#include "acpi.h"
#include "sched.h"
#include "modulo.h"
#include "kmalloc.h"
#include "tsc.h"
#include "crono.h"

static struct {
    int      trovata;            /* a FADT was found                         */
    uint32_t pm1a_cnt, pm1b_cnt; /* control ports (I/O space)                */
    uint32_t smi_cmd;
    uint8_t  acpi_enable;
    uint32_t pm1a_evt, pm1b_evt; /* status + enable blocks (I/O space)       */
    uint8_t  pm1_evt_len;
    uint32_t gpe0;               /* GPE0 block: status half, enable half     */
    uint8_t  gpe0_len;
    uint16_t slp_a, slp_b;       /* SLP_TYP for S5, already shifted (<< 10)  */
    int      s5;                 /* the _S5_ package was found               */
    int      reset;              /* the reset register can be used           */
    uint8_t  reset_spazio;       /* 1 = I/O, 2 = PCI configuration           */
    uint64_t reset_ind;
    uint8_t  reset_val;
} g_acpi;

static paddr_t g_rsdp;           /* for /dev/acpi.mod (voce 149)          */

/* --- physical memory ------------------------------------------------------------ */
static void fis_copia(paddr_t fis, void *dove, uint32_t n)
{
    uint8_t *d = (uint8_t *)dove;

    while (n > 0) {
        uint32_t in_pagina = PAGE_SIZE - (uint32_t)(fis & (PAGE_SIZE - 1));
        uint32_t quanti    = n < in_pagina ? n : in_pagina, i;

        if (fis + quanti <= 0x100000u) {
            volatile const uint8_t *s = (volatile const uint8_t *)(uintptr_t)fis;
            for (i = 0; i < quanti; i++) d[i] = s[i];
        } else {
            const uint8_t *s = (const uint8_t *)paging_finestra_apri(fis);
            for (i = 0; i < quanti; i++) d[i] = s[i];
            paging_finestra_chiudi();
        }
        d += quanti; fis += quanti; n -= quanti;
    }
}

static uint8_t fis_somma(paddr_t fis, uint32_t n)
{
    uint8_t buf[64], somma = 0;

    while (n > 0) {
        uint32_t quanti = n < sizeof(buf) ? n : (uint32_t)sizeof(buf), i;

        fis_copia(fis, buf, quanti);
        for (i = 0; i < quanti; i++) somma = (uint8_t)(somma + buf[i]);
        fis += quanti; n -= quanti;
    }
    return somma;
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t le64(const uint8_t *p) { return (uint64_t)le32(p) | ((uint64_t)le32(p + 4) << 32); }

static int uguali(const uint8_t *a, const char *b, uint32_t n)
{
    uint32_t i;

    for (i = 0; i < n; i++) if (a[i] != (uint8_t)b[i]) return 0;
    return 1;
}

static paddr_t g_rsdp_uefi;

void acpi_rsdp_uefi(uint64_t rsdp) { g_rsdp_uefi = (paddr_t)rsdp; }

/* the RSDP: 16-byte aligned, in the first KB of the EBDA or in 0xE0000-0xFFFFF */
static paddr_t cerca_rsdp(void)
{
    uint8_t  b[20];
    uint32_t ebda, zone[2][2], z, p;

    /* ! WITH UEFI THE FIRMWARE SAYS WHERE IT IS. No EBDA, no ROM at 0xE0000:
     * digging there finds whatever shit was left in that RAM. */
    if (g_uefi) {
        if (g_rsdp_uefi == 0) return 0;
        fis_copia(g_rsdp_uefi, b, 8);
        return uguali(b, "RSD PTR ", 8) && fis_somma(g_rsdp_uefi, 20) == 0 ? g_rsdp_uefi : 0;
    }

    fis_copia(0x40E, b, 2);
    ebda = (uint32_t)(b[0] | (b[1] << 8)) << 4;
    zone[0][0] = (ebda >= 0x80000u && ebda < 0xA0000u) ? ebda : 0;
    zone[0][1] = zone[0][0] + 1024;
    zone[1][0] = 0xE0000u;
    zone[1][1] = 0x100000u;
    for (z = 0; z < 2; z++) {
        if (zone[z][0] == 0) continue;
        for (p = zone[z][0]; p + 20 <= zone[z][1]; p += 16) {
            fis_copia(p, b, 8);
            if (uguali(b, "RSD PTR ", 8) && fis_somma(p, 20) == 0) return p;
        }
    }
    return 0;
}

/* a table by signature, from the RSDT (4-byte entries) or the XSDT (8-byte) */
static paddr_t cerca_tabella(paddr_t sdt, int larga, const char *firma)
{
    uint8_t  t[36], v[8];
    uint32_t lung, n, i, passo = larga ? 8u : 4u;

    fis_copia(sdt, t, 36);
    lung = le32(t + 4);
    if (lung < 36 || lung > 0x10000u || fis_somma(sdt, lung) != 0) return 0;
    n = (lung - 36) / passo;
    for (i = 0; i < n; i++) {
        paddr_t tab;

        fis_copia(sdt + 36 + i * passo, v, passo);
        tab = larga ? (paddr_t)le64(v) : (paddr_t)le32(v);
        if (tab == 0) continue;
        fis_copia(tab, t, 4);
        if (uguali(t, firma, 4)) return tab;
    }
    return 0;
}

uint64_t acpi_tabella(const char *firma)
{
    uint8_t r[36];
    paddr_t rsdp = cerca_rsdp(), t = 0;

    if (rsdp == 0) return 0;
    fis_copia(rsdp, r, 36);
    if (r[15] >= 2 && le64(r + 24) != 0) t = cerca_tabella((paddr_t)le64(r + 24), 1, firma);
    if (t == 0 && le32(r + 16) != 0)     t = cerca_tabella((paddr_t)le32(r + 16), 0, firma);
    return t;
}

/* _S5_ in the DSDT: NameOp (0x08, maybe after a '\') "_S5_" PackageOp (0x12)
 * PkgLength NumElements, then SLP_TYPa and SLP_TYPb as BytePrefix (0x0A) +
 * byte, or ZeroOp / OneOp. Read a page at a time with a 16-byte overlap so
 * a pattern across two pages is not missed. */
static void cerca_s5(paddr_t dsdt, uint32_t lung)
{
    uint8_t  buf[4096 + 32];
    uint32_t pos = 36;

    while (pos + 8 < lung) {
        uint32_t quanti = lung - pos < 4096u + 32u ? lung - pos : 4096u + 32u, i;

        fis_copia(dsdt + pos, buf, quanti);
        for (i = 2; i + 12 < quanti; i++) {
            uint8_t *s = buf + i;
            uint32_t k;

            if (!uguali(s, "_S5_", 4) || s[4] != 0x12) continue;
            if (!(s[-1] == 0x08 || (s[-2] == 0x08 && s[-1] == '\\'))) continue;
            k = 5 + ((s[5] & 0xC0u) >> 6) + 2;          /* PkgLength + NumElements */
            if (s[k] == 0x0A) k++;
            g_acpi.slp_a = (uint16_t)((s[k] & 7u) << 10);
            k++;
            if (s[k] == 0x0A) k++;
            g_acpi.slp_b = (uint16_t)((s[k] & 7u) << 10);
            g_acpi.s5 = 1;
            return;
        }
        if (quanti < 4096u + 32u) break;
        pos += 4096;
    }
}

void acpi_init(void)
{
    uint8_t  r[36], f[244];
    paddr_t  rsdp, sdt, fadt, dsdt;
    uint32_t flen;
    int      larga = 0;

    g_acpi.trovata = 0;
    rsdp = cerca_rsdp();
    g_rsdp = rsdp;
    if (rsdp == 0) { klog(LOG_INFO, "ACPI: nessuna tabella RSDP: spegnimento e riavvio senza ACPI"); return; }
    fis_copia(rsdp, r, 36);
    sdt = (paddr_t)le32(r + 16);
    if (r[15] >= 2 && fis_somma(rsdp, 36) == 0 && le64(r + 24) != 0) {
        sdt = (paddr_t)le64(r + 24);                     /* the XSDT, ACPI 2.0+ */
        larga = 1;
    }
    fadt = sdt ? cerca_tabella(sdt, larga, "FACP") : 0;
    if (fadt == 0 && larga) fadt = cerca_tabella((paddr_t)le32(r + 16), 0, "FACP");
    if (fadt == 0) { klog(LOG_WARN, "ACPI: RSDP a 0x%x ma nessuna FADT", (uint32_t)rsdp); return; }

    fis_copia(fadt, f, 36);
    flen = le32(f + 4);
    if (flen > sizeof(f)) flen = sizeof(f);
    fis_copia(fadt, f, flen);

    g_acpi.smi_cmd     = flen > 52 ? le32(f + 48) : 0;
    g_acpi.acpi_enable = flen > 52 ? f[52] : 0;
    g_acpi.pm1a_cnt    = flen > 68 ? le32(f + 64) : 0;
    g_acpi.pm1b_cnt    = flen > 72 ? le32(f + 68) : 0;
    g_acpi.trovata     = g_acpi.pm1a_cnt != 0;
    g_acpi.pm1a_evt    = flen > 60 ? le32(f + 56) : 0;
    g_acpi.pm1b_evt    = flen > 64 ? le32(f + 60) : 0;
    g_acpi.gpe0        = flen > 84 ? le32(f + 80) : 0;
    g_acpi.pm1_evt_len = flen > 88 ? f[88] : 0;
    g_acpi.gpe0_len    = flen > 92 ? f[92] : 0;

    /* the reset register: FADT revision 2+, flag RESET_REG_SUP (bit 10) */
    if (flen >= 129 && (le32(f + 112) & (1u << 10))) {
        g_acpi.reset_spazio = f[116];
        g_acpi.reset_ind    = le64(f + 120);
        g_acpi.reset_val    = f[128];
        g_acpi.reset = (g_acpi.reset_spazio == 1 || g_acpi.reset_spazio == 2) && g_acpi.reset_ind != 0;
    }

    dsdt = (paddr_t)le32(f + 40);
    if (flen >= 148 && le64(f + 140) != 0) dsdt = (paddr_t)le64(f + 140);
    if (dsdt) {
        uint8_t h[8];

        fis_copia(dsdt, h, 8);
        if (uguali(h, "DSDT", 4) && le32(h + 4) > 36 && le32(h + 4) < 0x100000u)
            cerca_s5(dsdt, le32(h + 4));
    }

    klog(LOG_INFO, "ACPI: FADT a 0x%x, PM1a_CNT 0x%x, PM1b_CNT 0x%x, SMI_CMD 0x%x/%02x",
         (uint32_t)fadt, g_acpi.pm1a_cnt, g_acpi.pm1b_cnt, g_acpi.smi_cmd, g_acpi.acpi_enable);
    klog(LOG_INFO, "ACPI: PM1a_EVT 0x%x (%u byte), GPE0 0x%x (%u byte), PM1a_CNT ora 0x%x",
         g_acpi.pm1a_evt, g_acpi.pm1_evt_len, g_acpi.gpe0, g_acpi.gpe0_len,
         g_acpi.pm1a_cnt ? port_inw((uint16_t)g_acpi.pm1a_cnt) : 0u);
    if (g_acpi.s5)
        klog(LOG_INFO, "ACPI: S5 (spegnimento) SLP_TYP a=%u b=%u", g_acpi.slp_a >> 10, g_acpi.slp_b >> 10);
    else
        klog(LOG_WARN, "ACPI: nella DSDT non trovo _S5_: lo spegnimento non si puo' fare");
    if (g_acpi.reset)
        klog(LOG_INFO, "ACPI: registro di reset nello spazio %u, 0x%x, valore 0x%02x",
             g_acpi.reset_spazio, (uint32_t)g_acpi.reset_ind, g_acpi.reset_val);
    else
        klog(LOG_INFO, "ACPI: nessun registro di reset (FADT revisione %u, %u byte, flag 0x%x, spazio %u)",
             f[8], flen, flen >= 116 ? le32(f + 112) : 0u, flen >= 117 ? f[116] : 0u);
}

/* the sleep register dance as ACPICA does it (hwsleep.c), minus the AML.
 * ! THE OLD WAY WROTE SLP_TYP|SLP_EN OVER THE WHOLE REGISTER: SCI_EN and the
 * other bits went to zero, and the MCP73 (.247) just sat there with the fans
 * on. Now: wake status cleared, GPEs off, read-modify-write, SLP_TYP first
 * and SLP_EN in a second write. */
static void pm1_scrivi(uint32_t porta, uint16_t slp)
{
    uint16_t v = port_inw((uint16_t)porta);

    v = (uint16_t)((v & ~((7u << 10) | (1u << 13))) | slp);
    port_outw((uint16_t)porta, v);
}

static void pm1_scrivi_en(uint32_t porta)
{
    port_outw((uint16_t)porta, (uint16_t)(port_inw((uint16_t)porta) | (1u << 13)));
}

static void acpi_spegni_modulo(void);

void acpi_spegni(void)
{
    uint32_t i;
    uint16_t prima;

    acpi_spegni_modulo();       /* ACPICA first, when it is there and ready */
    if (!g_acpi.trovata || !g_acpi.s5) return;

    /* SCI_EN (bit 0 of PM1 control) off = the chipset is still in legacy
     * mode: ask the firmware to switch, through SMI_CMD, and wait a bounded
     * while (counted reads: interrupts may be off here). */
    if (!(port_inw((uint16_t)g_acpi.pm1a_cnt) & 1u) && g_acpi.smi_cmd && g_acpi.acpi_enable) {
        port_outb((uint16_t)g_acpi.smi_cmd, g_acpi.acpi_enable);
        for (i = 0; i < 3000000u && !(port_inw((uint16_t)g_acpi.pm1a_cnt) & 1u); i++) { }
    }
    prima = port_inw((uint16_t)g_acpi.pm1a_cnt);

    /* GPEs off and their status cleared: a pending one wakes the box right
     * back up, or keeps it from sleeping at all */
    if (g_acpi.gpe0 && g_acpi.gpe0_len >= 2) {
        uint32_t meta = g_acpi.gpe0_len / 2u;

        for (i = 0; i < meta; i++) port_outb((uint16_t)(g_acpi.gpe0 + meta + i), 0);
        for (i = 0; i < meta; i++) port_outb((uint16_t)(g_acpi.gpe0 + i), 0xFF);
    }
    /* fixed status bits (WAK_STS included) cleared by writing ones */
    if (g_acpi.pm1a_evt && g_acpi.pm1_evt_len >= 4) port_outw((uint16_t)g_acpi.pm1a_evt, 0xFFFFu);
    if (g_acpi.pm1b_evt && g_acpi.pm1_evt_len >= 4) port_outw((uint16_t)g_acpi.pm1b_evt, 0xFFFFu);

    pm1_scrivi(g_acpi.pm1a_cnt, g_acpi.slp_a);
    if (g_acpi.pm1b_cnt) pm1_scrivi(g_acpi.pm1b_cnt, g_acpi.slp_b);
    pm1_scrivi_en(g_acpi.pm1a_cnt);
    if (g_acpi.pm1b_cnt) pm1_scrivi_en(g_acpi.pm1b_cnt);
    for (i = 0; i < 3000000u; i++) __asm__ volatile ("pause");

    /* still here: say what the chipset saw, for whoever photographs it */
    kprintf("  ACPI: S5 non riuscito: PM1a_CNT 0x%x prima, 0x%x ora, PM1a_STS 0x%x, GPE0 0x%x/%u\n",
            prima, port_inw((uint16_t)g_acpi.pm1a_cnt),
            g_acpi.pm1a_evt ? port_inw((uint16_t)g_acpi.pm1a_evt) : 0u,
            g_acpi.gpe0, g_acpi.gpe0_len);
}

int acpi_ha_reset(void) { return g_acpi.reset; }

void acpi_riavvia(void)
{
    uint32_t i;

    if (!g_acpi.reset) return;
    if (g_acpi.reset_spazio == 1) {
        port_outb((uint16_t)g_acpi.reset_ind, g_acpi.reset_val);
    } else {
        /* PCI configuration space of bus 0: device in bits 32-47, function
         * in 16-31, register in 0-15 (ACPI's GAS encoding) */
        uint32_t dev = (uint32_t)(g_acpi.reset_ind >> 32) & 0x1Fu;
        uint32_t fn  = (uint32_t)(g_acpi.reset_ind >> 16) & 0x7u;
        uint32_t reg = (uint32_t)g_acpi.reset_ind & 0xFFu;

        port_outl(0xCF8, 0x80000000u | (dev << 11) | (fn << 8) | (reg & 0xFCu));
        port_outb((uint16_t)(0xCFC + (reg & 3u)), g_acpi.reset_val);
    }
    for (i = 0; i < 3000000u; i++) __asm__ volatile ("pause");
}

/* =============================================================================
 * /dev/acpi.mod: ACPICA (voce 149, kernel 0.381). See acpi.h.
 *
 * ! THE MAPPINGS LIVE IN THE KERNEL'S ADDRESS SPACE ONLY: a window of 256 MB
 * that no process space has (32 bit: from 1 GB, where the kernel's own
 * directory has no program; 64 bit: PML4 slot 4, never copied). ACPICA keeps
 * pointers into the mapped DSDT for every method, so whoever runs AML must
 * run there: the "acpi" task (a kernel task, the kernel's directory) and
 * acpi_spegni, which loads the kernel's directory before calling it - the
 * scheduler is stopped by then, and the kernel and its stacks are in every
 * space alike.
 * ============================================================================= */
#if defined(__x86_64__)
#define FIN_BASE        ((vaddr_t)4u << 39)
#else
#define FIN_BASE        ((vaddr_t)0x40000000u)
#endif
#define FIN_PAGINE      65536u              /* 256 MB */

static uint8_t           *g_fin_uso;        /* one bit per window page */
static const AcpiModulo  *g_mod;
static volatile int       g_mod_pronto;     /* the task finished avvio() well */
static volatile int       g_mod_in_corso;   /* the task is inside avvio() */

static int fin_libera(uint32_t i) { return !(g_fin_uso[i >> 3] & (1u << (i & 7))); }
static void fin_segna(uint32_t i, int uso)
{
    if (uso) g_fin_uso[i >> 3] = (uint8_t)(g_fin_uso[i >> 3] | (1u << (i & 7)));
    else     g_fin_uso[i >> 3] = (uint8_t)(g_fin_uso[i >> 3] & ~(1u << (i & 7)));
}

static void *if_mappa(uint64_t fis, uint32_t byte)
{
    PDE      *kd = paging_get_kernel_directory();
    uint64_t  base = fis & ~(uint64_t)(PAGE_SIZE - 1);
    uint32_t  n, i, j, k;

#if !defined(__x86_64__)
    if (fis + byte > 0x100000000ull) return NULL;   /* PAE is not there */
#endif
    if (byte == 0) byte = 1;
    n = (uint32_t)((fis + byte - base + PAGE_SIZE - 1) / PAGE_SIZE);
    if (g_fin_uso == NULL) {
        g_fin_uso = (uint8_t *)kmalloc(FIN_PAGINE / 8u);
        if (g_fin_uso == NULL) return NULL;
        for (i = 0; i < FIN_PAGINE / 8u; i++) g_fin_uso[i] = 0;
    }
    for (i = 0; i + n <= FIN_PAGINE; i++) {
        for (j = 0; j < n && fin_libera(i + j); j++) { }
        if (j < n) { i += j; continue; }
        /* ! never over something already mapped there (a framebuffer the
         * firmware put this low, at 32 bit): skip it */
        for (j = 0; j < n; j++)
            if (paging_get_physical(kd, FIN_BASE + (vaddr_t)(i + j) * PAGE_SIZE) != 0) break;
        if (j < n) { fin_segna(i + j, 1); i += j; continue; }
        for (j = 0; j < n; j++) {
            if (paging_map_page(kd, FIN_BASE + (vaddr_t)(i + j) * PAGE_SIZE,
                                (paddr_t)(base + (uint64_t)j * PAGE_SIZE),
                                PG_PRESENT | PG_WRITABLE | PG_CACHE_DIS) != 0) {
                for (k = 0; k < j; k++) {
                    paging_unmap_page(kd, FIN_BASE + (vaddr_t)(i + k) * PAGE_SIZE);
                    fin_segna(i + k, 0);
                }
                return NULL;
            }
            fin_segna(i + j, 1);
        }
        return (void *)(uintptr_t)(FIN_BASE + (vaddr_t)i * PAGE_SIZE + (vaddr_t)(fis - base));
    }
    klog(LOG_ERROR, "ACPI: la finestra di %u MB e' piena (%u pagine chieste)",
         FIN_PAGINE / 256u, n);
    return NULL;
}

static void if_smappa(void *v, uint32_t byte)
{
    PDE      *kd = paging_get_kernel_directory();
    vaddr_t   a = (vaddr_t)(uintptr_t)v, base = a & ~(vaddr_t)(PAGE_SIZE - 1);
    uint32_t  n, i, prima;

    if (v == NULL || g_fin_uso == NULL || a < FIN_BASE ||
        a >= FIN_BASE + (vaddr_t)FIN_PAGINE * PAGE_SIZE) return;
    if (byte == 0) byte = 1;
    n = (uint32_t)((a + byte - base + PAGE_SIZE - 1) / PAGE_SIZE);
    prima = (uint32_t)((base - FIN_BASE) / PAGE_SIZE);
    for (i = 0; i < n && prima + i < FIN_PAGINE; i++) {
        paging_unmap_page(kd, base + (vaddr_t)i * PAGE_SIZE);
        fin_segna(prima + i, 0);
    }
}

static uint64_t if_rsdp(void) { return (uint64_t)g_rsdp; }

static int if_attese_vere(void)
{
    uintptr_t fl;

    __asm__ volatile ("pushf; pop %0" : "=r" (fl));
    return (fl & 0x200u) && !sched_fermo();
}

static void if_attendi_us(uint32_t us)
{
    if (tsc_c_e()) {
        uint64_t via = tsc_leggi(), cicli = (uint64_t)(tsc_hz() / 1000000u) * us;

        while (tsc_leggi() - via < cicli) __asm__ volatile ("pause");
    } else {
        uint32_t i;

        for (i = 0; i < us; i++) (void)port_inb(0x80);    /* about 1 us each */
    }
}

static void if_dormi_ms(uint32_t ms)
{
    if (if_attese_vere()) { sched_sleep(ms); return; }
    while (ms--) if_attendi_us(1000);
}

static void if_cedi(void) { if (if_attese_vere()) sched_yield(); }

/* ! NO 64-BIT DIVISION (a 32-bit kernel has no __udivdi3): the cycles go
 * into an accumulator in 32-bit steps, the remainder kept for the next call */
static uint64_t if_tempo_100ns(void)
{
    static uint64_t acc, ult;
    uint32_t        per;
    uint64_t        ora, d;

    if (!tsc_c_e() || tsc_hz() < 10000000u) return (uint64_t)g_ticks * 100000u;
    per = tsc_hz() / 10000000u;             /* cycles in 100 ns */
    ora = tsc_leggi();
    if (ult == 0) ult = ora;
    d = ora - ult;
    while (d >> 31) { acc += 0x80000000u / per; d -= 0x80000000u - 0x80000000u % per; }
    acc += (uint32_t)d / per;
    ult = ora - (uint32_t)d % per;
    return acc;
}

static uint32_t if_filo(void)
{
    Process *p = proc_get_current();

    return p ? p->pid : 0;
}

static int if_registra(const AcpiModulo *m)
{
    if (m == NULL || m->abi != ACPI_IF_ABI || m->dim < sizeof(AcpiModulo) ||
        m->avvio == NULL || m->spegni == NULL) return -1;
    g_mod = m;
    return 0;
}

static const AcpiInterfaccia g_if = {
    ACPI_IF_ABI,
    sizeof(AcpiInterfaccia),
    if_mappa,
    if_smappa,
    if_rsdp,
    if_dormi_ms,
    if_attendi_us,
    if_cedi,
    if_tempo_100ns,
    if_filo,
    if_registra,
};

const AcpiInterfaccia *acpi_interfaccia(void) { return &g_if; }

static void compito_acpi(void)
{
    int r;

    g_mod_in_corso = 1;
    r = g_mod->avvio();
    g_mod_in_corso = 0;
    if (r == 0) {
        g_mod_pronto = 1;
        klog(LOG_INFO, "ACPI: acpi.mod %s pronto: lo spegnimento passa da _PTS e _S5",
             g_mod->versione ? g_mod->versione : "?");
    } else {
        klog(LOG_WARN, "ACPI: acpi.mod non e' partito (%d): spegnimento alla vecchia "
                       "maniera (FADT e _S5_ cercato nella DSDT)", r);
    }
    proc_exit(0);
}

void acpi_modulo_avvio(int acceso)
{
    Process *t;
    int      r;

    if (!acceso) { klog(LOG_INFO, "ACPI: acpi = 0 in kernel.cfg: niente acpi.mod"); return; }
    if (g_rsdp == 0) return;
    r = modulo_carica("/dev/acpi.mod", 0);
    if (r == -2) {
        klog(LOG_WARN, "ACPI: /dev/acpi.mod manca: lo spegnimento non esegue _PTS. "
                       "netupdate -check -yes lo porta");
        return;
    }
    if (r != 0 || g_mod == NULL) {
        klog(LOG_WARN, "ACPI: /dev/acpi.mod non caricato (%d): spegnimento alla vecchia "
                       "maniera", r);
        return;
    }
    t = proc_create("acpi", IN_NUMERO(compito_acpi), PRIO_NORMAL, 1);
    if (t == NULL) klog(LOG_ERROR, "ACPI: il compito \"acpi\" non si crea");
}

static void acpi_spegni_modulo(void)
{
    if (g_mod == NULL) return;
    if (!g_mod_pronto) {
        if (g_mod_in_corso)
            kprintf("  ACPI: acpi.mod ancora in avvio: spegnimento senza _PTS\n");
        return;
    }
    /* the kernel's space, where the tables are mapped (see above) */
    kprintf("  ACPI: spengo con acpi.mod (_PTS, _S5)\n");
    paging_switch(paging_get_kernel_directory());
    g_mod->spegni();
    kprintf("  ACPI: S5 da acpi.mod non riuscito: provo la vecchia strada\n");
}
