/* =============================================================================
 * bootloader/uefi/bootx64.c - \EFI\BOOT\BOOTX64.EFI, EX-OS from UEFI
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Voce 192 (the user, 22 December 2026: "a me interessa un immagine UEFI che
 * parte per i cdrom e usb a 64bit"). 64 bit only.
 *
 * It does what Stage 2 does with the BIOS, with the firmware's services: the
 * kernel, the base system (rdboot) and the root volume from the FAT partition
 * it was started from, the screen from GOP, the memory map as E820, and then
 * the kernel at 1 MB in 32-bit protected mode with BootInfo at 0xC000. So the
 * kernel has one contract, whoever loads it (kernel/include/kernel.h).
 *
 *     \EXOS\KERNEL.BIN    the kernel
 *     \EXOS\RDBOOT.IMG    the base system, /rdboot (not compressed)
 *     \EXOS\RADICE.IMG    the root volume, "rd0": only on the USB stick
 *
 * ! NO ABSOLUTE ADDRESS IN DATA (a table of pointers, a static char *): the
 * PE has no relocations, tools/elf2efi.py stops if one is needed.
 * ============================================================================= */
#include "uefi.h"
#define NULL ((void *)0)        /* kernel.h's types are not wanted here */

/* --- what the kernel wants: the same bytes as kernel/include/kernel.h ------- */
#define BOOTINFO_MAGIC 0x4D594F53u
#define RB_FIRMA       0x54424452u
#define LG_FIRMA       0x4F474F4Cu
#define UE_FIRMA       0x49464555u          /* "UEFI" */
#define DOVE_BOOTINFO  0xC000u
#define DOVE_E820      0x10000u             /* up to 0x20000: 3276 entries */
#define DOVE_KERNEL    0x100000u
#define E820_POSTI     1024

typedef struct __attribute__((packed)) {
    u32 magic; u8 boot_drive; u32 mem_lower, mem_upper, e820_count, e820_addr, kernel_size;
    u32 fb_addr, fb_pitch; u16 fb_width, fb_height; u8 fb_bpp;
    u32 rd_addr, rd_byte, modi_addr, modi_n, vid_addr;
    u32 rb_firma, rb_addr, rb_byte, lg_firma, lg_stato;
    u32 ue_firma, ue_fb_alto; u64 ue_rsdp;
} BootInfo;
typedef struct __attribute__((packed)) { u64 base, lung; u32 tipo; } E820;
typedef struct { u32 da, a, byte; } Copia;

extern u8 salto_inizio[], salto_fine[];

static EFI_SISTEMA *g_s;
static EFI_AVVIO   *g_a;
static BootInfo     g_info;
static E820         g_e820[E820_POSTI];

/* gcc may call them for a struct */
void *memset(void *d, int c, u64 n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, u64 n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }

static u8 porta_in(u16 p) { u8 v; __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(p)); return v; }
static void porta_out(u16 p, u8 v) { __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(p)); }

/* On the firmware's screen while it is there, and on COM1 (0x3F8): a board
 * without the port answers 0xFF and the wait is bounded. */
static void scrivi(const char *s)
{
    u16 r[2];

    for (; *s; s++) {
        int i;

        if (*s == '\n') scrivi("\r");
        for (i = 0; i < 20000 && !(porta_in(0x3FD) & 0x20); i++) ;
        porta_out(0x3F8, (u8)*s);
        if (g_a) { r[0] = (u8)*s; r[1] = 0; g_s->con_out->scrivi(g_s->con_out, r); }
    }
}
static void esa(u64 v)
{
    char b[19];
    int  i;

    b[0] = '0'; b[1] = 'x'; b[18] = 0;
    for (i = 0; i < 16; i++) { u32 c = (u32)(v >> (60 - 4 * i)) & 15; b[2 + i] = (char)(c < 10 ? '0' + c : 'a' + c - 10); }
    scrivi(b);
}
static void numero(u64 v)
{
    char b[21];
    int  n = 20;

    b[20] = 0;
    do { b[--n] = (char)('0' + v % 10); v /= 10; } while (v);
    scrivi(b + n);
}

static int uguali(const void *a, const void *b, u32 n)
{
    const u8 *x = a, *y = b;

    while (n--) if (*x++ != *y++) return 0;
    return 1;
}

/* The message stays on the screen for half a minute, then the firmware goes
 * on with the next thing in its boot list. */
static EFI_STATUS fermo(const char *che, EFI_STATUS s)
{
    scrivi("\nEX-OS UEFI: "); scrivi(che);
    if (s) { scrivi(" ("); esa(s); scrivi(")"); }
    scrivi("\n");
    g_a->aspetta(30000000);
    return s ? s : 0x8000000000000001ull;
}

/* A whole file in pages below `tetto`: 4 GB (the kernel is told 32-bit
 * addresses), 1 GB for the base system. 0 = there. */
static EFI_STATUS carica(EFI_FILE *rad, const u16 *nome, u64 tetto, u64 *dove, u64 *byte)
{
    EFI_FILE  *f;
    EFI_STATUS s = rad->apri(rad, &f, nome, 1, 0);
    u64        n, fatti = 0;

    *dove = tetto; *byte = 0;
    if (EFI_ERRORE(s)) return s;
    s = f->vai(f, ~0ull);
    if (!EFI_ERRORE(s)) s = f->dove(f, byte);
    if (!EFI_ERRORE(s)) s = f->vai(f, 0);
    if (!EFI_ERRORE(s)) s = g_a->alloca_pagine(AllocaSotto, MemCaricatoreDati, (*byte + 4095) / 4096 + 1, dove);
    /* by the megabyte: some firmwares choke on a big read from a stick */
    while (!EFI_ERRORE(s) && fatti < *byte) {
        n = *byte - fatti > 0x100000 ? 0x100000 : *byte - fatti;
        s = f->leggi(f, &n, (void *)(*dove + fatti));
        if (!EFI_ERRORE(s) && n == 0) s = 0x8000000000000007ull;      /* EFI_DEVICE_ERROR */
        fatti += n;
    }
    f->chiudi(f);
    return s;
}

/* Did we start from a CD? The device path of the partition has a CD-ROM media
 * node (type 4, subtype 2) then, whatever the drive hangs on. */
static int da_cd(EFI_HANDLE disp)
{
    static const EFI_GUID via_g = { 0x09576e91, 0x6d3f, 0x11d2, { 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b } };
    const u8 *n;

    if (EFI_ERRORE(g_a->protocollo(disp, &via_g, (void **)&n))) return 0;
    while (n[0] != 0x7F) {
        u32 l = n[2] | ((u32)n[3] << 8);

        if (n[0] == 4 && n[1] == 2) return 1;
        if (l < 4) break;
        n += l;
    }
    return 0;
}

/* The screen: the mode the firmware is in, if the kernel can draw in it
 * (blue-green-red-reserved, 32 bits, what VBE gives); else the largest that
 * is. No GOP: fb_addr stays 0 and the serial line is the only voice. */
static void schermo(void)
{
    static const EFI_GUID gop_g = { 0x9042a9de, 0x23dc, 0x4a38, { 0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a } };
    EFI_GOP   *g;
    EFI_STATUS s = g_a->trova_protocollo(&gop_g, NULL, (void **)&g);
    u32        i, meglio = ~0u, area = 0;

    if (EFI_ERRORE(s)) { scrivi("  niente schermo grafico (GOP)\n"); return; }
    if (!g->modo->info || g->modo->info->formato != 1) {
        for (i = 0; i < g->modo->modi; i++) {
            GOP_INFO *k;
            u64       n;

            if (EFI_ERRORE(g->chiedi(g, i, &n, &k)) || k->formato != 1) continue;
            if (k->largo * k->alto > area) { area = k->largo * k->alto; meglio = i; }
        }
        if (meglio == ~0u || EFI_ERRORE(g->metti(g, meglio))) { scrivi("  nessun modo video adatto\n"); return; }
    }
    g_info.fb_addr    = (u32)g->modo->fb;
    g_info.ue_fb_alto = (u32)(g->modo->fb >> 32);
    g_info.fb_pitch   = g->modo->info->per_riga * 4;
    g_info.fb_width   = (u16)g->modo->info->largo;
    g_info.fb_height  = (u16)g->modo->info->alto;
    g_info.fb_bpp     = 32;
    scrivi("  schermo "); numero(g_info.fb_width); scrivi("x"); numero(g_info.fb_height);
    scrivi(" a "); esa(g->modo->fb); scrivi("\n");
}

static void acpi(void)
{
    static const EFI_GUID a20 = { 0x8868e871, 0xe4f1, 0x11d3, { 0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81 } };
    static const EFI_GUID a10 = { 0xeb9d2d30, 0x2d88, 0x11d3, { 0x9a, 0x16, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d } };
    u64 i;

    for (i = 0; i < g_s->n_config; i++) {
        if (uguali(&g_s->config[i].guid, &a20, 16)) { g_info.ue_rsdp = (u64)g_s->config[i].tabella; break; }
        if (uguali(&g_s->config[i].guid, &a10, 16)) g_info.ue_rsdp = (u64)g_s->config[i].tabella;
    }
    scrivi("  RSDP "); esa(g_info.ue_rsdp); scrivi("\n");
}

/* What is RAM for the kernel. The firmware's runtime services are never
 * called by EX-OS, their memory stays reserved all the same: SMM and the
 * tables point into it. */
static u32 tipo_e820(u32 t)
{
    switch (t) {
    case MemCaricatoreCodice: case MemCaricatoreDati: case MemAvvioCodice: case MemAvvioDati: case MemLibera: return 1;
    case MemAcpiReclaim: return 3;
    case MemAcpiNvs:     return 4;
    case MemRotta:       return 5;
    default:             return 2;
    }
}

/* From the firmware's map (in address order or not) to E820: sorted, the
 * neighbours of one type joined. 0 if it does not fit. */
static int mappa(const u8 *m, u64 byte, u64 passo)
{
    u64 o;
    u32 n = 0, i, j;

    for (o = 0; o + passo <= byte; o += passo) {
        const EFI_MEMORIA *e = (const EFI_MEMORIA *)(m + o);
        E820 v;

        v.base = e->fisico; v.lung = e->pagine * 4096; v.tipo = tipo_e820(e->tipo);
        if (!v.lung) continue;
        for (i = n; i > 0 && g_e820[i - 1].base > v.base; i--) ;
        if (i > 0 && g_e820[i - 1].tipo == v.tipo && g_e820[i - 1].base + g_e820[i - 1].lung == v.base) {
            g_e820[i - 1].lung += v.lung;
            continue;
        }
        if (n == E820_POSTI) return 0;
        for (j = n; j > i; j--) g_e820[j] = g_e820[j - 1];
        g_e820[i] = v;
        n++;
    }
    for (i = 0, j = 0; i < n; i++) {        /* joined from the right too */
        if (j && g_e820[j - 1].tipo == g_e820[i].tipo && g_e820[j - 1].base + g_e820[j - 1].lung == g_e820[i].base)
            g_e820[j - 1].lung += g_e820[i].lung;
        else g_e820[j++] = g_e820[i];
    }
    g_info.e820_count = j;
    g_info.mem_upper = 0;
    for (i = 0; i < j; i++)
        if (g_e820[i].tipo == 1 && g_e820[i].base >= 0x100000 && g_e820[i].base < 0x100000000ull)
            g_info.mem_upper += (u32)(g_e820[i].lung / 1024);
    return 1;
}

/* is [da, da+n) all usable RAM? The kernel at 1 MB is not negotiable */
static int libera(u64 da, u64 n)
{
    u32 i;

    for (i = 0; i < g_info.e820_count; i++)
        if (g_e820[i].tipo == 1 && g_e820[i].base <= da && g_e820[i].base + g_e820[i].lung >= da + n) return 1;
    return 0;
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE io, EFI_SISTEMA *s)
{
    static const EFI_GUID img_g = { 0x5b1b31a1, 0x9562, 0x11d2, { 0x8e, 0x3f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b } };
    static const EFI_GUID fs_g  = { 0x964e5b22, 0x6459, 0x11d2, { 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b } };
    static const u16 n_kernel[] = u"\\EXOS\\KERNEL.BIN", n_base[] = u"\\EXOS\\RDBOOT.IMG", n_rad[] = u"\\EXOS\\RADICE.IMG";
    EFI_IMMAGINE *img;
    EFI_FS       *fs;
    EFI_FILE     *rad;
    EFI_STATUS    r;
    u64  k, kb, b, bb, d, db, pag = 0xFFFFFFFFull, m = 0xFFFFFFFFull, mb, mposti, chiave, passo;
    u32  versione, giro;
    Copia *c;

    g_s = s; g_a = s->avvio;
    g_a->cane(0, 0, 0, NULL);
    scrivi("\nEX-OS UEFI, 64 bit\n");

    r = g_a->protocollo(io, &img_g, (void **)&img);
    if (!EFI_ERRORE(r)) r = g_a->protocollo(img->dispositivo, &fs_g, (void **)&fs);
    if (!EFI_ERRORE(r)) r = fs->radice(fs, &rad);
    if (EFI_ERRORE(r)) return fermo("non leggo la partizione da cui sono partito", r);

    r = carica(rad, n_kernel, 0xFFFFFFFFull, &k, &kb);
    if (EFI_ERRORE(r)) return fermo("manca \\EXOS\\KERNEL.BIN, o non si legge", r);
    scrivi("  kernel "); numero(kb); scrivi(" byte\n");
    /* ! BELOW 1 GB: the kernel reads it before paging_init, on the tables of
     * entry.asm, and those map one gigabyte and not a byte more */
    r = carica(rad, n_base, 0x3FFFFFFFull, &b, &bb);
    if (EFI_ERRORE(r)) { scrivi("  manca \\EXOS\\RDBOOT.IMG, proseguo\n"); bb = 0; }
    r = carica(rad, n_rad, 0xFFFFFFFFull, &d, &db);
    if (EFI_ERRORE(r)) db = 0;

    g_info.magic = BOOTINFO_MAGIC;
    /* what the BIOS's drive number says to vfs_init: 0 = the root is rd0 or
     * the CD, 0x80 = the first partition of a disk that holds a system */
    g_info.boot_drive = db || da_cd(img->dispositivo) ? 0 : 0x80;
    g_info.mem_lower = 640;
    g_info.kernel_size = (u32)kb;
    g_info.e820_addr = DOVE_E820;
    g_info.rb_firma = RB_FIRMA; g_info.rb_addr = bb ? (u32)b : 0; g_info.rb_byte = (u32)bb;
    g_info.rd_addr = db ? (u32)d : 0; g_info.rd_byte = (u32)db;
    g_info.lg_firma = LG_FIRMA; g_info.lg_stato = 0;
    g_info.ue_firma = UE_FIRMA;
    schermo();
    acpi();

    /* two pages for the jump and its list, the map with room to grow */
    r = g_a->alloca_pagine(AllocaSotto, MemCaricatoreDati, 2, &pag);
    mb = 0;
    g_a->mappa_memoria(&mb, NULL, &chiave, &passo, &versione);
    mposti = mb + 64 * passo;
    if (!EFI_ERRORE(r)) r = g_a->alloca_pagine(AllocaSotto, MemCaricatoreDati, (mposti + 4095) / 4096, &m);
    if (EFI_ERRORE(r)) return fermo("niente memoria sotto i 4 GB", r);

    /* checked once while there is still a screen to complain on */
    mb = mposti;
    r = g_a->mappa_memoria(&mb, (EFI_MEMORIA *)m, &chiave, &passo, &versione);
    if (EFI_ERRORE(r) || !mappa((const u8 *)m, mb, passo)) return fermo("la mappa della memoria non si legge", r);
    if (!libera(DOVE_KERNEL, 0x500000)) return fermo("la memoria da 1 a 6 MB e' del firmware", 0);
    if (!libera(DOVE_BOOTINFO, 0x1000) || !libera(DOVE_E820, 0x10000)) return fermo("la memoria sotto 1 MB e' del firmware", 0);
    scrivi("  memoria "); numero(g_info.mem_upper / 1024); scrivi(" MB sotto i 4 GB, "); numero(g_info.e820_count); scrivi(" zone\n");

    /* ! THE MAP'S KEY GOES STALE AT ANY CALL: after a failed exit only the
     * map may be asked again, nothing else, not even a character printed */
    for (giro = 0; giro < 8; giro++) {
        mb = mposti;
        r = g_a->mappa_memoria(&mb, (EFI_MEMORIA *)m, &chiave, &passo, &versione);
        if (!EFI_ERRORE(r)) r = g_a->esci(io, chiave);
        if (!EFI_ERRORE(r)) break;
    }
    if (EFI_ERRORE(r)) return r;
    g_a = NULL;                             /* the firmware's screen is gone */
    __asm__ volatile("cli");
    mappa((const u8 *)m, mb, passo);

    memcpy((void *)pag, salto_inizio, (u64)(salto_fine - salto_inizio));
    c = (Copia *)(pag + 4096);
    /* g_info and g_e820 are in our own image, which may be above 4 GB: they
     * go through the page after the list */
    memcpy((void *)(pag + 4096 + 512), &g_info, sizeof(g_info));
    memcpy((void *)m, g_e820, g_info.e820_count * sizeof(E820));
    c[0].da = (u32)k;                  c[0].a = DOVE_KERNEL;   c[0].byte = (u32)kb;
    c[1].da = (u32)(pag + 4096 + 512); c[1].a = DOVE_BOOTINFO; c[1].byte = sizeof(g_info);
    c[2].da = (u32)m;                  c[2].a = DOVE_E820;     c[2].byte = g_info.e820_count * (u32)sizeof(E820);
    c[3].byte = 0;
    scrivi("EX-OS UEFI: al kernel\n");
    ((void (EFIAPI *)(u64, u64))pag)(pag, pag + 4096);
    for (;;) __asm__ volatile("hlt");
}
