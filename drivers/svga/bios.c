/* =============================================================================
 * drivers/svga/bios.c - the video BIOS called live, through x86emu
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 * Voce 184 step D (the user, 16 December 2026: "x86emu, ovunque"). A card
 * with no driver of its own speaks VBE through its BIOS, which runs only in
 * real mode: until now Stage 2 set the mode at boot and a change wanted a
 * reboot. Here the BIOS runs inside X.Org's emulator (drivers/x86emu), the
 * same at 32 and at 64 bit, in this process: it never touches the real
 * processor, only memory and ports we hand it.
 *
 * THE MACHINE IT SEES (1 MB + the HMA, as real mode does):
 *   0x00000-0x005FF  the vectors and the BIOS data area as Stage 2 left
 *                    them (SYS_BIOS_BASSA: the kernel copied them first)
 *   0x00600          HLT: where every call returns, and the emulator stops
 *   0x00600-0x9FFFF  zeroed RAM: the stack and the VBE buffers live here
 *   0xA0000-0xBFFFF  the real VGA window (mmio_map): the BIOS clears it
 *   0xC0000-0xFFFFF  a copy of the option ROMs and the system BIOS (writes
 *                    stay in the copy: some BIOSes keep data in their shadow)
 *   0x0046C          the tick counter is live (18.2 Hz from uptime_ms): a
 *                    BIOS that waits on it would wait for ever on the copy
 * Ports: bound as the BIOS touches them, eight at a time (one when eight
 * are refused); a port another driver owns reads 0xFF and drops writes.
 * The PCI configuration (0xCF8/0xCFC) is pci.drv's: reads go through it,
 * writes are dropped and counted.
 * ! A BIOS THAT NEVER RETURNS IS STOPPED after 5 seconds (alarm): the
 * caller gets -1 and the card may be in any state - the caller puts the
 * mode before back.
 * ============================================================================= */
#include "libc.h"
#include "pci_proto.h"
#include "x86emu.h"
#include "bios.h"

#define MEM_BYTE    0x110000u           /* 1 MB and the HMA */
#define STUB        0x0600u             /* HLT */
#define PILA        0x7000u
#define BUF_SEG     0x2000u             /* VBE buffers at 0x20000 */
#define VGA_BASE    0xA0000u
#define VGA_BYTE    0x20000u
#define ROM_BASE    0xC0000u
#define ROM_BYTE    0x40000u

static unsigned char          *g_mem;
static volatile unsigned char *g_vga;
static unsigned char           g_porta[65536 / 4];  /* 2 bits: 0 ?, 1 ours, 2 refused */
static unsigned int            g_cf8;
static unsigned int            g_pci_scritte;
static volatile int            g_scaduto;

/* --- memory ------------------------------------------------------------------ */
/* 18.2 Hz; 32-bit arithmetic (no __udivdi3 in a static driver at 32 bit) */
static unsigned int tick_bda(void)
{
    unsigned int ms = uptime_ms();

    return ms / 10000u * 182u + ms % 10000u * 182u / 10000u;
}

/* x86emu's messages (an illegal opcode, its debug output) go to the serial:
 * X.Org gives it this one through its own log */
void printk(const char *fmt, ...)
{
    char    r[160];
    __builtin_va_list a;
    size_t  n;

    __builtin_va_start(a, fmt);
    vsnprintf(r, sizeof(r), fmt, a);
    __builtin_va_end(a);
    n = strlen(r);
    while (n && r[n - 1] == '\n') r[--n] = 0;
    log_seriale(r);
}

static u8 X86API m_rdb(u32 a)
{
    if (a >= VGA_BASE && a < VGA_BASE + VGA_BYTE) return g_vga[a - VGA_BASE];
    if (a >= 0x46C && a < 0x470) return (u8)(tick_bda() >> ((a - 0x46C) * 8));
    if (a >= MEM_BYTE) return 0xFF;
    return g_mem[a];
}
static u16 X86API m_rdw(u32 a) { return (u16)(m_rdb(a) | (m_rdb(a + 1) << 8)); }
static u32 X86API m_rdl(u32 a) { return (u32)m_rdw(a) | ((u32)m_rdw(a + 2) << 16); }
static void X86API m_wrb(u32 a, u8 v)
{
    if (a >= VGA_BASE && a < VGA_BASE + VGA_BYTE) { g_vga[a - VGA_BASE] = v; return; }
    if (a >= MEM_BYTE) return;
    g_mem[a] = v;
}
static void X86API m_wrw(u32 a, u16 v) { m_wrb(a, (u8)v); m_wrb(a + 1, (u8)(v >> 8)); }
static void X86API m_wrl(u32 a, u32 v) { m_wrw(a, (u16)v); m_wrw(a + 2, (u16)(v >> 16)); }

/* --- ports ------------------------------------------------------------------- */
static int porta_stato(unsigned int p) { return (g_porta[p >> 2] >> ((p & 3) * 2)) & 3; }
static void porta_segna(unsigned int p, int s)
{
    g_porta[p >> 2] = (unsigned char)((g_porta[p >> 2] & ~(3 << ((p & 3) * 2))) | (s << ((p & 3) * 2)));
}

/* 1 = we may touch it */
static int porta_mia(unsigned int p)
{
    int s = porta_stato(p);
    unsigned int b, k;

    if (s) return s == 1;
    b = p & ~7u;
    if (ioport_bind(b, 8u | IOPORT_CONDIVISA) == 0) {
        for (k = 0; k < 8; k++) porta_segna(b + k, 1);
        return 1;
    }
    if (ioport_bind(p, 1u | IOPORT_CONDIVISA) == 0) { porta_segna(p, 1); return 1; }
    porta_segna(p, 2);
    {
        char r[80];

        snprintf(r, sizeof(r), "svga: il BIOS tocca la porta 0x%x, che e' di un altro driver", p);
        log_seriale(r);
    }
    return 0;
}

static int pci_mio(const IpcMessage *m, void *d)
{
    return (m->sender_pid == *(unsigned int *)d && m->tipo == PCI_MSG_VALORE) ? IPC_MIO : IPC_ALTRUI;
}

/* the 32 bits of configuration at the latched address, from pci.drv */
static unsigned int pci_leggi(void)
{
    PciAzione    q;
    PciValore    v;
    IpcMessage   meta;
    int          pid = ipc_lookup(PCI_SERVIZIO);
    unsigned int chi;

    if (pid <= 0 || !(g_cf8 & 0x80000000u)) return 0xFFFFFFFFu;
    memset(&q, 0, sizeof(q));
    q.bus = (unsigned char)(g_cf8 >> 16);
    q.slot = (unsigned char)((g_cf8 >> 11) & 0x1F);
    q.funzione = (unsigned char)((g_cf8 >> 8) & 7);
    q.offset = (unsigned short)(g_cf8 & 0xFC);
    chi = (unsigned int)pid;
    v.valore = 0xFFFFFFFFu;
    if (ipc_send(chi, PCI_MSG_LEGGI, &q, sizeof(q)) < 0 ||
        ipc_scegli(pci_mio, &chi, &meta, &v, sizeof(v), 2000) < 0) return 0xFFFFFFFFu;
    return v.valore;
}

static int pci_porta(unsigned int p) { return p >= 0xCF8 && p < 0xD00; }

static u32 entra(unsigned int p, int quanti)
{
    unsigned int v = 0;

    if (pci_porta(p)) {
        if (p >= 0xCF8 && p < 0xCFC) return (u32)(g_cf8 >> ((p - 0xCF8) * 8));
        return (u32)(pci_leggi() >> ((p - 0xCFC) * 8));
    }
    if (!porta_mia(p) || (quanti > 1 && !porta_mia(p + (unsigned int)quanti - 1)))
        return quanti == 1 ? 0xFFu : quanti == 2 ? 0xFFFFu : 0xFFFFFFFFu;
    if (quanti == 1) return (u32)ioport_in(p) & 0xFF;
    if (quanti == 2) return (u32)ioport_in16(p) & 0xFFFF;
    ioport_in32(p, &v);
    return v;
}

static void esce(unsigned int p, int quanti, u32 v)
{
    if (pci_porta(p)) {
        if (p == 0xCF8 && quanti == 4) g_cf8 = v;
        else if (p >= 0xCFC) {
            if (g_pci_scritte++ == 0)
                log_seriale("svga: il BIOS scrive la configurazione PCI: ignorata (e' di pci.drv)");
        }
        return;
    }
    if (!porta_mia(p) || (quanti > 1 && !porta_mia(p + (unsigned int)quanti - 1))) return;
    if (quanti == 1) ioport_out(p, v & 0xFF);
    else if (quanti == 2) ioport_out16(p, v & 0xFFFF);
    else ioport_out32(p, v);
}

static u8  X86API p_inb(X86EMU_pioAddr a) { return (u8)entra(a, 1); }
static u16 X86API p_inw(X86EMU_pioAddr a) { return (u16)entra(a, 2); }
static u32 X86API p_inl(X86EMU_pioAddr a) { return entra(a, 4); }
static void X86API p_outb(X86EMU_pioAddr a, u8 v)  { esce(a, 1, v); }
static void X86API p_outw(X86EMU_pioAddr a, u16 v) { esce(a, 2, v); }
static void X86API p_outl(X86EMU_pioAddr a, u32 v) { esce(a, 4, v); }

/* --- the machine ------------------------------------------------------------- */
static void scaduto(int s)
{
    (void)s;
    g_scaduto = 1;
    X86EMU_halt_sys();
}

int bios_apri(void)
{
    static X86EMU_memFuncs m = { m_rdb, m_rdw, m_rdl, m_wrb, m_wrw, m_wrl };
    static X86EMU_pioFuncs p = { p_inb, p_inw, p_inl, p_outb, p_outw, p_outl };
    MmioZona z;

    if (g_mem) return 0;
    g_mem = (unsigned char *)calloc(1, MEM_BYTE);
    if (!g_mem) { printf("svga: niente memoria per il BIOS\n"); return -1; }
    if (bios_bassa(g_mem) != 0) {
        printf("svga: il kernel non da' i vettori del BIOS (errno %d, serve la 0.393)\n", errno);
        free(g_mem); g_mem = 0;
        return -1;
    }
    memset(&z, 0, sizeof(z));
    z.fisico = VGA_BASE; z.byte = VGA_BYTE;
    if (mmio_map(&z) != 0) { printf("svga: la finestra VGA non si mappa (errno %d)\n", errno); return -1; }
    g_vga = (volatile unsigned char *)(uintptr_t)z.virt;
    memset(&z, 0, sizeof(z));
    z.fisico = ROM_BASE; z.byte = ROM_BYTE;
    if (mmio_map(&z) != 0) { printf("svga: la ROM non si mappa (errno %d)\n", errno); return -1; }
    memcpy(g_mem + ROM_BASE, (const void *)(uintptr_t)z.virt, ROM_BYTE);
    g_mem[STUB] = 0xF4;                         /* HLT */
    memset(&M, 0, sizeof(M));
    M.mem_base = (unsigned long)(uintptr_t)g_mem;
    M.mem_size = MEM_BYTE;
    X86EMU_setupMemFuncs(&m);
    X86EMU_setupPioFuncs(&p);
    return 0;
}

int bios_int10(unsigned int *ax, unsigned int *bx, unsigned int cx,
               unsigned int dx, unsigned int es, unsigned int di)
{
    if (!g_mem && bios_apri() != 0) return -1;
    memset(&M.x86, 0, sizeof(M.x86));
    M.x86.R_EAX = *ax; M.x86.R_EBX = *bx; M.x86.R_ECX = cx; M.x86.R_EDX = dx;
    M.x86.R_ES = (u16)es; M.x86.R_EDI = di;
    M.x86.R_DS = 0x40;
    M.x86.R_SS = 0; M.x86.R_ESP = PILA;
    M.x86.R_CS = 0; M.x86.R_IP = STUB;
    M.x86.R_FLG = 0x0202;                       /* IF, and the bit always on */
    X86EMU_prepareForInt(0x10);
    g_scaduto = 0;
    signal(SIGALRM, scaduto);
    alarm(5);
    X86EMU_exec();
    alarm(0);
    if (g_scaduto) {
        log_seriale("svga: il BIOS video non e' tornato entro 5 s: fermato");
        return -1;
    }
    *ax = M.x86.R_AX;
    *bx = M.x86.R_BX;
    return 0;
}

int bios_vbe_info(unsigned int modo, BiosModo *m)
{
    unsigned int ax = 0x4F01, bx = 0, b = BUF_SEG << 4;

    if (!g_mem && bios_apri() != 0) return -1;
    memset(g_mem + b, 0, 256);
    if (bios_int10(&ax, &bx, modo, 0, BUF_SEG, 0) != 0 || ax != 0x004F) return -1;
    memset(m, 0, sizeof(*m));
    m->attributi = m_rdw(b);
    m->passo     = m_rdw(b + 0x10);
    m->larghezza = m_rdw(b + 0x12);
    m->altezza   = m_rdw(b + 0x14);
    m->bit       = g_mem[b + 0x19];
    m->fisico    = m_rdl(b + 0x28);
    /* VBE 3: the linear framebuffer may have its own line length */
    if (m_rdw(b + 0x32)) m->passo = m_rdw(b + 0x32);
    if (!(m->attributi & 0x80)) m->fisico = 0;  /* no linear framebuffer */
    return 0;
}

int bios_vbe_metti(unsigned int modo)
{
    unsigned int ax = 0x4F02, bx = (modo & 0x1FF) | 0x4000;

    if (bios_int10(&ax, &bx, 0, 0, 0, 0) != 0) return -1;
    return ax == 0x004F ? 0 : -1;
}

int bios_vbe_attuale(void)
{
    unsigned int ax = 0x4F03, bx = 0;

    if (bios_int10(&ax, &bx, 0, 0, 0, 0) != 0 || ax != 0x004F) return -1;
    return (int)(bx & 0x3FFF);
}

int bios_testo(void)
{
    unsigned int ax = 0x0003, bx = 0;

    return bios_int10(&ax, &bx, 0, 0, 0, 0);
}
