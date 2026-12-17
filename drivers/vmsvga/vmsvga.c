/* =============================================================================
 * drivers/vmsvga/vmsvga.c - /dev/vmsvga.drv, VMware SVGA II (VirtualBox VMSVGA)
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 * Voce 155, second half (the user's choice D26: first BGA, then VMSVGA with
 * the 2D acceleration). The card is 15ad:0405: VMware's SVGA II, the
 * "VMSVGA" of VirtualBox, QEMU's -vga vmware. Written from VMware's public
 * SVGA device documentation (svga_reg.h of the SVGA Developer Kit, MIT).
 *
 *     vmsvga.drv -stato            the card, its capabilities, the mode, the FIFO
 *     vmsvga.drv -modi             any WxH up to the maximum, examples
 *     vmsvga.drv -modo 1280x800    the mode now, the console follows, and the
 *                                  service below starts by itself
 *     vmsvga.drv -install 1280x800 the same at every boot (/boot/avvio.sh)
 *     vmsvga.drv -remove           the block taken away
 *     vmsvga.drv -avvio 1280x800   avvio.sh's line: quiet
 *     vmsvga.drv -servizio         the part that stays (see below)
 *     vmsvga.drv -2dprova          fill and copy through the service, read back
 *     vmsvga.drv -i                hwconfig's probe
 *
 * ! THE SCREEN SHOWS ONLY WHAT IT IS TOLD. In SVGA mode the host copies the
 * framebuffer to the window only for the rectangles named by SVGA_CMD_UPDATE
 * in the command FIFO. A pixel written and not announced is not seen. Hence
 * the service, with the user's choice (4/12/2026, "Ibrido"):
 *   - while the desktop holds the screen, wserver sends the rectangles it
 *     has just shown (ACC_MSG_MOSTRA, no answer): only what changed moves;
 *   - without it (the text console, the boot, Alt+Fn) the whole screen is
 *     announced 20 times a second;
 *   - and the 2D engine as sis.drv and nv50.drv offer theirs: RECT_FILL and
 *     RECT_COPY when the card has them (ACC_MSG_RIEMPI, ACC_MSG_COPIA).
 *
 * ! THE VALUE REGISTER IS AT BAR0 + 1, read and written 32 bits at a time:
 * unaligned, and real (vmwgfx does outl there). Kernel 0.381 allows it.
 *
 * ! THE KERNEL MOVES FIRST, THE CARD AFTER, as bga.drv: video_cambia says no
 * while the desktop holds the screen, and then nothing has been touched.
 * ============================================================================= */
#include "libc.h"
#include "pci_proto.h"
#include "accel_proto.h"
#include "video_proto.h"
#include "video_ferma.h"

EX_VERSIONE("vmsvga.drv", "0.003");   /* 0.003: the "video" service - the Video panel changes the mode live, -ferma (voce 184 A/B); 0.002: the engine's busy time in AccInfo (voce 143 D5) */

#define VMW_VEND        0x15AD
#define VMW_SVGA2       0x0405

#define P_INDICE        0
#define P_VALORE        1

#define SVGA_ID_2       0x90000002u

/* registers (svga_reg.h) */
#define R_ID            0
#define R_ENABLE        1
#define R_WIDTH         2
#define R_HEIGHT        3
#define R_MAX_WIDTH     4
#define R_MAX_HEIGHT    5
#define R_BPP           7
#define R_BYTES_LINE    12
#define R_FB_START      13
#define R_FB_OFFSET     14
#define R_VRAM_SIZE     15
#define R_FB_SIZE       16
#define R_CAPS          17
#define R_MEM_START     18
#define R_MEM_SIZE      19
#define R_CONFIG_DONE   20
#define R_SYNC          21
#define R_BUSY          22
#define R_GUEST_ID      23
#define R_PITCHLOCK     32

#define CAP_RECT_FILL   0x00000001u
#define CAP_RECT_COPY   0x00000002u
#define CAP_CURSOR      0x00000020u
#define CAP_ALPHA_CUR   0x00000200u
#define CAP_EXT_FIFO    0x00008000u
#define CAP_PITCHLOCK   0x00020000u

/* the FIFO's own registers, in dwords; commands start at F_MIN bytes */
#define F_MIN           0
#define F_MAX           1
#define F_NEXT          2
#define F_STOP          3
#define F_NUM_REGS      293         /* SVGA_FIFO_NUM_REGS: the dev kit's MIN */

#define CMD_UPDATE      1
#define CMD_RECT_FILL   2
#define CMD_RECT_COPY   3

#define GUEST_OTHER     0x5001      /* GUEST_OS_OTHER, as an unknown OS says it */

#define RINFRESCO_MS    50          /* 20 a second without the desktop */

/* ! THE PORTS ARE THE SERVICE'S while it runs (one card, one driver: kernel
 * 0.374), so -stato and -modo ask it, with these two of its own */
#define VMW_MSG_STATO   0x5601u
#define VMW_MSG_MODO    0x5602u
#define VMW_MSG_STATO_R 0x5681u
#define VMW_MSG_ESITO   0x5682u

typedef struct {
    unsigned int io, fb, fb_vis, fifo_fis, fifo_byte, vram, caps, maxw, maxh;
    unsigned int enable, w, h, bpp, passo, config;
    unsigned int f_min, f_max, f_next, f_stop;
    unsigned int servite, padrone, mostrati;
} VmwStato;

typedef struct { unsigned int w, h; } VmwModo;
typedef struct { int esito; } VmwEsito;

static int           g_zitto;
static unsigned int  g_io, g_fb, g_fifo_fis, g_fifo_byte, g_vram, g_caps;
static volatile unsigned int *g_fifo;
static unsigned int  g_w, g_h, g_passo;
static unsigned int  g_mostrati;    /* rectangles wserver announced */

#define TRACCIA(...)  do { if (!g_zitto) printf(__VA_ARGS__); } while (0)

static void scrivi(unsigned int i, unsigned int v)
{
    ioport_out32(g_io + P_INDICE, i);
    ioport_out32(g_io + P_VALORE, v);
}

static unsigned int leggi(unsigned int i)
{
    unsigned int v = 0;

    ioport_out32(g_io + P_INDICE, i);
    ioport_in32(g_io + P_VALORE, &v);
    return v;
}

/* --- the card --------------------------------------------------------------- */
static int chiedi_pci(int pid, unsigned int ord, PciDispositivo *out)
{
    PciRichiesta  r;
    IpcMessage    meta;
    unsigned char buf[IPC_MSG_MAX_DATA];
    int           t;

    memset(&r, 0, sizeof(r));
    r.ordinale    = ord;
    r.classe      = PCI_QUALUNQUE;
    r.sottoclasse = PCI_QUALUNQUE;
    r.venditore   = VMW_VEND;
    r.dispositivo = VMW_SVGA2;
    if (ipc_send((unsigned int)pid, PCI_MSG_CERCA, &r, sizeof(r)) < 0) return -1;
    for (t = 0; t < 8; t++) {
        if (ipc_recv_timeout(&meta, buf, sizeof(buf), 2000) < 0) return -1;
        if ((int)meta.sender_pid != pid) continue;
        if (meta.tipo == PCI_MSG_FINE) return 0;
        if (meta.tipo == PCI_MSG_DISPOSITIVO && meta.len >= sizeof(*out)) {
            memcpy(out, buf, sizeof(*out));
            return 1;
        }
        return -1;
    }
    return -1;
}

static int g_riprova_porte;      /* the service: -modo may still hold them */
static int g_srv;                /* the ports are the service's: ask it */
static VmwStato g_st;            /* what it said */

static int risposta_mia(const IpcMessage *meta, void *dato)
{
    if ((meta->tipo == VMW_MSG_STATO_R || meta->tipo == VMW_MSG_ESITO) &&
        meta->sender_pid == *(unsigned int *)dato) return IPC_MIO;
    return IPC_ALTRUI;
}

static int chiedi_stato(void)
{
    IpcMessage   meta;
    unsigned int chi = (unsigned int)g_srv;

    memset(&g_st, 0, sizeof(g_st));
    if (ipc_send(chi, VMW_MSG_STATO, &chi, sizeof(chi)) < 0 ||
        ipc_scegli(risposta_mia, &chi, &meta, &g_st, sizeof(g_st), 2000) < 0 ||
        meta.tipo != VMW_MSG_STATO_R) {
        printf("vmsvga: il servizio (PID %d) non risponde\n", g_srv);
        return -1;
    }
    g_io = g_st.io; g_fb = g_st.fb; g_fifo_fis = g_st.fifo_fis; g_fifo_byte = g_st.fifo_byte;
    g_vram = g_st.vram; g_caps = g_st.caps;
    return 0;
}

/* the service's answer to VMW_MSG_STATO, from the registers */
static void riempi_stato(VmwStato *t, unsigned int servite, unsigned int padrone);

static int trova_scheda(void)
{
    PciDispositivo d;
    int            pid = ipc_attendi(PCI_SERVIZIO, 5000);

    if (pid <= 0) {
        TRACCIA("vmsvga: il servizio PCI non c'e'. Avvialo:  pci.drv &\n");
        return -1;
    }
    if (chiedi_pci(pid, 0, &d) != 1) {
        TRACCIA("vmsvga: nessuna SVGA II (15ad:0405: VMware, VirtualBox VMSVGA, QEMU -vga vmware)\n");
        return -1;
    }
    if (!d.bar_io[0] || !d.bar[0] || d.bar_io[1] || !d.bar[1] || d.bar_io[2] || !d.bar[2]) {
        printf("vmsvga: 15ad:0405 senza le BAR attese (porte, framebuffer, FIFO)\n");
        return -1;
    }
    g_io = d.bar[0];
    {
        unsigned int inizio = uptime_ms();
        int          r;

        /* the service started by -modo waits for -modo to end and let go */
        while ((r = ioport_bind(g_io, 16)) != 0 && g_riprova_porte && uptime_ms() - inizio < 5000)
            usleep(100 * 1000);
        if (r != 0 && !g_riprova_porte && (g_srv = ipc_lookup(ACC_SERVIZIO)) > 0 &&
            chiedi_stato() == 0 && g_st.io == g_io)
            return 0;       /* the service holds them: everything goes through it */
        g_srv = 0;
        if (r != 0) {
            printf("vmsvga: le porte 0x%x-0x%x sono di un altro driver (%d)\n", g_io, g_io + 15, r);
            return -1;
        }
    }
    scrivi(R_ID, SVGA_ID_2);
    if (leggi(R_ID) != SVGA_ID_2) {
        printf("vmsvga: la scheda non parla la versione 2 dell'interfaccia (ID 0x%08x)\n",
               leggi(R_ID));
        return -1;
    }
    g_fb        = leggi(R_FB_START);
    g_vram      = leggi(R_VRAM_SIZE);
    g_fifo_fis  = leggi(R_MEM_START);
    g_fifo_byte = leggi(R_MEM_SIZE);
    g_caps      = leggi(R_CAPS);
    if (!g_fb) g_fb = d.bar[1];
    if (!g_fifo_fis) g_fifo_fis = d.bar[2];
    return 0;
}

static void massimi(unsigned int *w, unsigned int *h)
{
    if (g_srv) { *w = g_st.maxw; *h = g_st.maxh; return; }
    *w = leggi(R_MAX_WIDTH);
    *h = leggi(R_MAX_HEIGHT);
}

/* --- the FIFO ---------------------------------------------------------------- */
static int fifo_mappa(void)
{
    MmioZona m;

    if (g_fifo) return 0;
    if (g_fifo_byte < 4096) { printf("vmsvga: FIFO di %u byte?\n", g_fifo_byte); return -1; }
    m.fisico = g_fifo_fis;
    m.byte   = g_fifo_byte;
    if (mmio_map(&m) != 0) {
        printf("vmsvga: la FIFO a 0x%08x non si mappa (errno %d)\n", g_fifo_fis, errno);
        return -1;
    }
    g_fifo = (volatile unsigned int *)(unsigned long)m.virt;
    return 0;
}

/* the FIFO laid out, once per mode set (dev kit's SVGA_Enable) */
static int fifo_prepara(void)
{
    if (fifo_mappa() != 0) return -1;
    g_fifo[F_MIN]  = F_NUM_REGS * 4;
    g_fifo[F_MAX]  = g_fifo_byte;
    g_fifo[F_NEXT] = F_NUM_REGS * 4;
    g_fifo[F_STOP] = F_NUM_REGS * 4;
    scrivi(R_CONFIG_DONE, 1);
    return 0;
}

/* the host drains the FIFO: wait until it has (at most ms) */
static int sincronizza(unsigned int ms)
{
    unsigned int inizio = uptime_ms();

    scrivi(R_SYNC, 1);
    while (leggi(R_BUSY)) {
        if (uptime_ms() - inizio > ms) return -1;
        sched_yield();
    }
    return 0;
}

static unsigned int fifo_libero(void)
{
    unsigned int min = g_fifo[F_MIN], max = g_fifo[F_MAX];
    unsigned int next = g_fifo[F_NEXT], stop = g_fifo[F_STOP];

    return next >= stop ? (max - next) + (stop - min) : stop - next;
}

/* one command: the dwords first, NEXT_CMD last, so the host never sees half */
static int fifo_comando(const unsigned int *c, unsigned int n)
{
    unsigned int next, min, max, i;

    if (!g_fifo) return -1;
    if (fifo_libero() <= n * 4 + 4 && (sincronizza(500) != 0 || fifo_libero() <= n * 4 + 4))
        return -1;
    min = g_fifo[F_MIN]; max = g_fifo[F_MAX]; next = g_fifo[F_NEXT];
    for (i = 0; i < n; i++) {
        g_fifo[next / 4] = c[i];
        next += 4;
        if (next >= max) next = min;
    }
    __sync_synchronize();
    g_fifo[F_NEXT] = next;
    return 0;
}

static int aggiorna(unsigned int x, unsigned int y, unsigned int w, unsigned int h)
{
    unsigned int c[5];

    if (x >= g_w || y >= g_h || !w || !h) return 0;
    if (x + w > g_w) w = g_w - x;
    if (y + h > g_h) h = g_h - y;
    c[0] = CMD_UPDATE; c[1] = x; c[2] = y; c[3] = w; c[4] = h;
    return fifo_comando(c, 5);
}

/* --- modes -------------------------------------------------------------------- */
static int leggi_modo(const char *s, unsigned int *w, unsigned int *h)
{
    char *e;

    *w = (unsigned int)strtoul(s, &e, 10);
    if (*e != 'x' && *e != 'X') return -1;
    *h = (unsigned int)strtoul(e + 1, &e, 10);
    return (*e == '\0' && *w && *h) ? 0 : -1;
}

static const char *non_va(unsigned int w, unsigned int h)
{
    static char perche[96];
    unsigned int mw, mh;

    massimi(&mw, &mh);
    if (w < 320 || h < 200) return "troppo piccolo (almeno 320x200)";
    if (w > mw || h > mh) {
        snprintf(perche, sizeof(perche), "oltre il massimo della scheda, %ux%u", mw, mh);
        return perche;
    }
    if (g_vram && w * h * 4 > g_vram) {
        snprintf(perche, sizeof(perche), "servono %u KB, la memoria video e' di %u KB",
                 w * h * 4 / 1024, g_vram / 1024);
        return perche;
    }
    return NULL;
}

static int g_spenta;     /* the SVGA switched off by 0x0: the boot mode shows */

static const unsigned short g_comuni[][2] = {
    { 800, 600 }, { 1024, 768 }, { 1280, 720 }, { 1280, 800 }, { 1280, 1024 },
    { 1366, 768 }, { 1440, 900 }, { 1600, 900 }, { 1680, 1050 }, { 1920, 1080 },
    { 1920, 1200 }, { 2560, 1440 }, { 2560, 1600 }, { 3840, 2160 },
};

static void modi(void)
{
#define m g_comuni
    unsigned int i, mw, mh;

    massimi(&mw, &mh);
    printf("vmsvga: qualunque LxA a 32 bit fino a %ux%u. Per esempio:\n", mw, mh);
    for (i = 0; i < sizeof(m) / sizeof(m[0]); i++)
        if (!non_va(m[i][0], m[i][1])) printf("  %ux%u\n", m[i][0], m[i][1]);
#undef m
}

static int servizio_acceso(void)
{
    return ipc_lookup(ACC_SERVIZIO) > 0;
}

/* the service, started by -modo and -avvio: detached, it outlives us */
static void servizio_avvia(void)
{
    char *av[3];

    if (servizio_acceso()) return;
    av[0] = "/dev/vmsvga.drv";
    av[1] = "-servizio";
    av[2] = NULL;
    if (spawn(av[0], av) < 0)
        printf("vmsvga: il servizio non parte (errno %d): lo schermo non si aggiorna\n", errno);
}

static int modo(unsigned int w, unsigned int h)
{
    VideoInfo    prima;
    VideoCambio  v;
    unsigned int pe, passo, off;
    const char  *perche = non_va(w, h);

    if (perche) { printf("vmsvga: %ux%u: %s\n", w, h, perche); return 1; }
    if (g_srv) {
        /* the service holds the ports: it changes the mode itself */
        VmwModo      m;
        VmwEsito     e;
        IpcMessage   meta;
        unsigned int chi = (unsigned int)g_srv;

        m.w = w; m.h = h;
        if (ipc_send(chi, VMW_MSG_MODO, &m, sizeof(m)) < 0 ||
            ipc_scegli(risposta_mia, &chi, &meta, &e, sizeof(e), 5000) < 0 ||
            meta.tipo != VMW_MSG_ESITO) {
            printf("vmsvga: il servizio non risponde al cambio di modo\n");
            return 1;
        }
        if (e.esito == -EBUSY)
            printf("vmsvga: il kernel non passa al modo nuovo: la scrivania tiene la grafica, chiudila\n");
        else if (e.esito == -EPERM)
            printf("vmsvga: -modo solo da root\n");
        else if (e.esito)
            printf("vmsvga: la scheda non ha preso %ux%u (%d): resta il modo di prima\n", w, h, e.esito);
        else
            TRACCIA("vmsvga: %ux%u a 32 bit (dal servizio)\n", w, h);
        return e.esito ? 1 : 0;
    }
    pe = leggi(R_ENABLE);
    memset(&prima, 0, sizeof(prima));
    video_info(&prima);
    memset(&v, 0, sizeof(v));
    v.fisico = g_fb; v.larghezza = w; v.altezza = h; v.passo = w * 4; v.bit = 32;
    if (video_cambia(&v) != 0) {
        TRACCIA("vmsvga: il kernel non passa al modo nuovo (errno %d%s): non tocco la scheda.\n",
                errno, errno == EBUSY ? ", la scrivania tiene la grafica: chiudila" : "");
        return errno == EBUSY ? -EBUSY : 1;
    }
    scrivi(R_GUEST_ID, GUEST_OTHER);
    if (g_caps & CAP_PITCHLOCK) scrivi(R_PITCHLOCK, w * 4);
    scrivi(R_WIDTH, w);
    scrivi(R_HEIGHT, h);
    scrivi(R_BPP, 32);
    scrivi(R_ENABLE, 1);
    if (leggi(R_WIDTH) != w || leggi(R_HEIGHT) != h || leggi(R_BPP) != 32 || fifo_prepara() != 0) {
        unsigned int lw = leggi(R_WIDTH), lh = leggi(R_HEIGHT);

        scrivi(R_ENABLE, pe);
        if (prima.fisico) {
            v.fisico = prima.fisico; v.larghezza = prima.larghezza; v.altezza = prima.altezza;
            v.passo = prima.passo; v.bit = prima.bit;
            video_cambia(&v);
        }
        TRACCIA("vmsvga: la scheda non ha preso %ux%u (rilegge %ux%u): rimesso il modo di prima\n",
                w, h, lw, lh);
        return 1;
    }
    /* ! THE CARD MAY ROUND THE LINE or move the start: the kernel draws with
     * what the card says, not with what we asked */
    passo = leggi(R_BYTES_LINE);
    off   = leggi(R_FB_OFFSET);
    if (passo != w * 4 || off != 0) {
        v.fisico = g_fb + off; v.passo = passo;
        video_cambia(&v);
    }
    g_w = w; g_h = h; g_passo = passo;
    aggiorna(0, 0, w, h);
    if (!g_riprova_porte) servizio_avvia();     /* (the service itself: it is on) */
    TRACCIA("vmsvga: %ux%u a 32 bit, framebuffer a 0x%08x, riga %u byte\n", w, h, g_fb + off, passo);
    return 0;
}

static void riempi_stato(VmwStato *t, unsigned int servite, unsigned int padrone)
{
    memset(t, 0, sizeof(*t));
    t->io = g_io; t->fb = g_fb; t->fb_vis = g_fb + leggi(R_FB_OFFSET);
    t->fifo_fis = g_fifo_fis; t->fifo_byte = g_fifo_byte; t->vram = g_vram; t->caps = g_caps;
    massimi(&t->maxw, &t->maxh);
    t->enable = leggi(R_ENABLE); t->w = leggi(R_WIDTH); t->h = leggi(R_HEIGHT);
    t->bpp = leggi(R_BPP); t->passo = leggi(R_BYTES_LINE); t->config = leggi(R_CONFIG_DONE);
    if (g_fifo) {
        t->f_min = g_fifo[F_MIN]; t->f_max = g_fifo[F_MAX];
        t->f_next = g_fifo[F_NEXT]; t->f_stop = g_fifo[F_STOP];
    }
    t->servite = servite; t->padrone = padrone; t->mostrati = g_mostrati;
}

static int stato(void)
{
    VideoInfo v;
    VmwStato  t;

    if (g_srv) {
        /* a FIFO drained by now: the service's answer is a snapshot */
        t = g_st;
    } else {
        if (leggi(R_ENABLE)) fifo_mappa();
        riempi_stato(&t, 0, 0);
    }

    printf("Scheda: SVGA II (15ad:0405), porte 0x%x, framebuffer 0x%08x, FIFO 0x%08x (%u KB)\n",
           t.io, t.fb, t.fifo_fis, t.fifo_byte / 1024);
    printf("Memoria video: %u MB, massimo %ux%u\n", t.vram >> 20, t.maxw, t.maxh);
    printf("Capacita': 0x%08x -%s%s%s%s%s\n", g_caps,
           g_caps & CAP_RECT_FILL ? " riempimento" : "",
           g_caps & CAP_RECT_COPY ? " copia" : "",
           g_caps & CAP_CURSOR ? " puntatore" : "",
           g_caps & CAP_ALPHA_CUR ? " puntatore-alfa" : "",
           g_caps & CAP_EXT_FIFO ? " FIFO-estesa" : "");
    if (t.enable)
        printf("Modo: %ux%u a %u bit, riga %u byte, configurata %s\n", t.w, t.h, t.bpp,
               t.passo, t.config ? "si'" : "no");
    else
        printf("Modo: SVGA spenta (la VGA di sempre, o il modo VESA)\n");
    if (t.enable && t.f_max)
        printf("FIFO: min %u max %u, prossimo %u, letto fin qui %u%s\n", t.f_min, t.f_max,
               t.f_next, t.f_stop, t.f_next == t.f_stop ? " (vuota: l'host ha letto tutto)" : "");
    if (g_srv)
        printf("Servizio %s: acceso (PID %d), %u disegni serviti, %u rettangoli dalla scrivania, %s\n",
               ACC_SERVIZIO, g_srv, t.servite, t.mostrati, t.padrone ? "lo schermo e' della scrivania" : "rinfresca tutto 20 volte al secondo");
    else
        printf("Servizio %s: %s\n", ACC_SERVIZIO, servizio_acceso() ? "acceso (di un'altra scheda)" : "spento");
    if (video_info(&v) == 0 && v.fisico)
        printf("Console del kernel: %ux%u a %u bit, framebuffer 0x%08x\n",
               v.larghezza, v.altezza, v.bit, v.fisico);
    return 0;
}

/* =============================================================================
 * -servizio: the part that stays while the SVGA mode is on
 * ============================================================================= */
static int proc_vivo(unsigned int pid)
{
    char p[32];

    snprintf(p, sizeof(p), "/proc/%u", pid);
    return access(p, F_OK) == 0;
}

static int riempi(const AccRiempi *r)
{
    unsigned int c[6];

    if (g_spenta || !(g_caps & CAP_RECT_FILL)) return -ENOSYS;
    c[0] = CMD_RECT_FILL; c[1] = r->colore & 0xFFFFFF; c[2] = r->x; c[3] = r->y; c[4] = r->w; c[5] = r->h;
    if (fifo_comando(c, 6) != 0 || aggiorna(r->x, r->y, r->w, r->h) != 0) return -EIO;
    /* ! THE ANSWER WAITS FOR THE HOST: the client writes the next row in the
     * same framebuffer (accel_proto.h, acc_riempi in wserver) */
    return sincronizza(200) == 0 ? 0 : -ETIMEDOUT;
}

static int copia(const AccCopia *k)
{
    unsigned int c[7];

    if (g_spenta || !(g_caps & CAP_RECT_COPY)) return -ENOSYS;
    c[0] = CMD_RECT_COPY; c[1] = k->sx; c[2] = k->sy; c[3] = k->dx; c[4] = k->dy; c[5] = k->w; c[6] = k->h;
    if (fifo_comando(c, 7) != 0 || aggiorna(k->dx, k->dy, k->w, k->h) != 0) return -EIO;
    return sincronizza(200) == 0 ? 0 : -ETIMEDOUT;
}

/* =============================================================================
 * THE "video" SERVICE (0.003, voce 184): the Video panel asks the modes and
 * changes them live (wserver pauses, VID_MSG_MODO, fb_map again); 0x0 and
 * VID_MSG_FERMA give the screen back to the boot mode - the SVGA switched
 * off, the VGA/VESA of Stage 2 again (its registers are untouched by the
 * SVGA) - and FERMA ends the service. While the SVGA is off the 2D engine
 * says -ENOSYS (wserver draws itself) and nothing is refreshed.
 * ============================================================================= */

static void video_modi_manda(unsigned int a, unsigned int da)
{
    VidModi      r;
    unsigned int i, tot = 0;

    memset(&r, 0, sizeof(r));
    strncpy(r.nome, "vmsvga", sizeof(r.nome) - 1);
    r.qualsiasi = 1;
    massimi(&r.max_w, &r.max_h);
    r.da = da;
    for (i = 0; i < sizeof(g_comuni) / sizeof(g_comuni[0]); i++) {
        if (non_va(g_comuni[i][0], g_comuni[i][1])) continue;
        if (tot >= da && r.n < VID_MODI_PEZZO) {
            r.modi[r.n].larghezza = g_comuni[i][0];
            r.modi[r.n].altezza   = g_comuni[i][1];
            r.modi[r.n].bit       = 32;
            r.n++;
        }
        tot++;
    }
    r.totale = tot;
    ipc_send(a, VID_MSG_MODI_R, &r, sizeof(r));
}

/* the boot mode back: the kernel first (it stops drawing on the SVGA's
 * framebuffer), then the card */
static int svga_spegni(int scrivania)
{
    VideoInfo   a;
    VideoCambio z;

    memset(&a, 0, sizeof(a));
    memset(&z, 0, sizeof(z));
    if (video_avvio(&a) != 0) return -ENOSYS;
    if (a.fisico == 0 && scrivania) return -EINVAL;   /* no desktop in text */
    if (video_cambia(&z) != 0) return -errno;
    sincronizza(200);
    scrivi(R_ENABLE, 0);
    g_spenta = 1;
    return 0;
}

static int servizio(void)
{
    IpcMessage    meta;
    unsigned char buf[64];
    unsigned int  servite = 0, padrone = 0, ultimo = 0, guardato = 0;
    unsigned long long tsc_motore = 0;   /* voce 143 D5: see AccInfo */

    g_zitto = 1;
    g_riprova_porte = 1;
    if (trova_scheda() != 0) return 1;
    if (!leggi(R_ENABLE) || !leggi(R_CONFIG_DONE) || fifo_mappa() != 0) {
        printf("vmsvga: la SVGA non e' accesa: prima vmsvga.drv -modo LxA\n");
        return 1;
    }
    g_w = leggi(R_WIDTH); g_h = leggi(R_HEIGHT); g_passo = leggi(R_BYTES_LINE);
    if (ipc_register(ACC_SERVIZIO) < 0) {
        printf("vmsvga: il nome '%s' e' gia' preso: c'e' gia' un servizio\n", ACC_SERVIZIO);
        return 1;
    }
    /* only root and who sits at a console, as sis2d (kernel 0.359) */
    ipc_filtro(IPC_FILTRO_CONSOLE);
    /* the modes for the Video panel, unless another card serves them */
    if (ipc_lookup(VID_SERVIZIO) <= 0) ipc_register(VID_SERVIZIO);

    for (;;) {
        unsigned int ora;
        int n = ipc_recv_timeout(&meta, buf, sizeof(buf), RINFRESCO_MS);

        if (n >= 0) switch (meta.tipo) {
        case ACC_MSG_MOSTRA: {
            AccMostra m;

            if (meta.len < sizeof(m)) break;
            memcpy(&m, buf, sizeof(m));
            if (!g_spenta && aggiorna(m.x, m.y, m.w, m.h) == 0) g_mostrati++;
            break;
        }
        case ACC_MSG_SCHERMO: {
            AccSchermo s;

            if (meta.len < sizeof(s)) break;
            memcpy(&s, buf, sizeof(s));
            if (s.mio) padrone = meta.sender_pid;
            else if (padrone == meta.sender_pid) { padrone = 0; if (!g_spenta) aggiorna(0, 0, g_w, g_h); }
            break;
        }
        case ACC_MSG_RIEMPI: {
            AccRiempi r;
            AccEsito  e;

            if (meta.len < sizeof(r)) break;
            memcpy(&r, buf, sizeof(r));
            {
                unsigned long long t0 = acc_tsc();
                e.esito = riempi(&r);
                tsc_motore += acc_tsc() - t0;
            }
            if (e.esito == 0) servite++;
            ipc_send(meta.sender_pid, ACC_MSG_ESITO, &e, sizeof(e));
            break;
        }
        case ACC_MSG_COPIA: {
            AccCopia c;
            AccEsito e;

            if (meta.len < sizeof(c)) break;
            memcpy(&c, buf, sizeof(c));
            {
                unsigned long long t0 = acc_tsc();
                e.esito = copia(&c);
                tsc_motore += acc_tsc() - t0;
            }
            if (e.esito == 0) servite++;
            ipc_send(meta.sender_pid, ACC_MSG_ESITO, &e, sizeof(e));
            break;
        }
        case VMW_MSG_STATO: {
            VmwStato t;

            /* ! THE HOST READS THE FIFO WHEN IT LIKES (QEMU at its display
             * refresh): a snapshot without SYNC shows it half read. After a
             * SYNC an empty FIFO says the host takes our commands. */
            sincronizza(500);
            riempi_stato(&t, servite, padrone);
            ipc_send(meta.sender_pid, VMW_MSG_STATO_R, &t, sizeof(t));
            break;
        }
        case VMW_MSG_MODO: {
            VmwModo  m;
            VmwEsito e;

            if (meta.len < sizeof(m)) break;
            memcpy(&m, buf, sizeof(m));
            if (proc_uid((int)meta.sender_pid) != 0) e.esito = -EPERM;
            else if (non_va(m.w, m.h)) e.esito = -EINVAL;
            else {
                e.esito = modo(m.w, m.h);
                if (e.esito > 0) e.esito = -EIO;
                if (e.esito == 0) { padrone = 0; g_spenta = 0; }
            }
            ipc_send(meta.sender_pid, VMW_MSG_ESITO, &e, sizeof(e));
            break;
        }
        case VID_MSG_MODI: {
            VidChiediModi q = { 0 };

            if (meta.len >= sizeof(q)) memcpy(&q, buf, sizeof(q));
            video_modi_manda(meta.sender_pid, q.da);
            break;
        }
        case VID_MSG_MODO:
        case VID_MSG_FERMA: {
            VidModo   m;
            VidEsito  e;
            VideoInfo v;
            int       tenente = console_grafica(5);
            int       uid = proc_uid((int)meta.sender_pid);

            memset(&m, 0, sizeof(m));
            memset(&e, 0, sizeof(e));
            if (meta.tipo == VID_MSG_MODO && meta.len < sizeof(m)) break;
            if (meta.tipo == VID_MSG_MODO) memcpy(&m, buf, sizeof(m));
            if (meta.tipo == VID_MSG_FERMA ? uid != 0
                : (uid != 0 && (tenente <= 0 || (unsigned int)tenente != meta.sender_pid)))
                e.esito = -EPERM;
            else if (meta.tipo == VID_MSG_FERMA || (m.larghezza == 0 && m.altezza == 0)) {
                if (!g_spenta) e.esito = svga_spegni(tenente > 0);
                padrone = 0;
            } else if (m.bit && m.bit != 32) e.esito = -EINVAL;
            else if (non_va(m.larghezza, m.altezza)) e.esito = -EINVAL;
            else {
                e.esito = modo(m.larghezza, m.altezza);
                if (e.esito > 0) e.esito = -EIO;
                if (e.esito == 0) { padrone = 0; g_spenta = 0; }
            }
            memset(&v, 0, sizeof(v));
            video_info(&v);
            e.larghezza = v.larghezza; e.altezza = v.altezza; e.passo = v.passo; e.bit = v.bit;
            ipc_send(meta.sender_pid, VID_MSG_ESITO, &e, sizeof(e));
            if (meta.tipo == VID_MSG_FERMA && e.esito == 0) {
                log_seriale("vmsvga: servizio fermato, lo schermo e' al modo d'avvio");
                return 0;
            }
            break;
        }
        case ACC_MSG_INFO: {
            AccInfo i;

            memset(&i, 0, sizeof(i));
            i.larghezza = g_w;
            i.altezza   = g_h;
            i.bit       = 32;
            i.passo     = g_passo;
            i.servite   = servite;
            i.tsc_motore = tsc_motore;
            i.tsc_ora    = acc_tsc();
            i.vuole     = g_spenta ? 0 : ACC_VUOLE_MOSTRA;
            strcpy(i.nome, "vmsvga");
            ipc_send(meta.sender_pid, ACC_MSG_INFO_R, &i, sizeof(i));
            break;
        }
        default:
            break;
        }

        ora = uptime_ms();
        /* without the desktop, the whole screen 20 times a second */
        if (!padrone && !g_spenta && ora - ultimo >= RINFRESCO_MS) {
            aggiorna(0, 0, g_w, g_h);
            ultimo = ora;
        }
        /* twice a second: the desktop still alive, the mode still ours */
        if (ora - guardato >= 500) {
            VideoInfo v;

            guardato = ora;
            if (padrone && !proc_vivo(padrone)) padrone = 0;
            if (!g_spenta && (!leggi(R_ENABLE) || video_info(&v) != 0 || v.larghezza != g_w || v.altezza != g_h))
                return 0;       /* somebody else changed the mode: nothing to show */
        }
    }
}

/* =============================================================================
 * -2dprova: what wserver does, from outside, and the framebuffer read back
 * ============================================================================= */
static int esito_mio(const IpcMessage *meta, void *dato)
{
    if ((meta->tipo == ACC_MSG_ESITO || meta->tipo == ACC_MSG_INFO_R) &&
        meta->sender_pid == *(unsigned int *)dato) return IPC_MIO;
    return IPC_ALTRUI;
}

static int prova(void)
{
    unsigned int chi = (unsigned int)ipc_lookup(ACC_SERVIZIO), x, y, guasti = 0;
    IpcMessage   meta;
    AccInfo      inf;
    AccRiempi    r;
    AccCopia     k;
    AccEsito     e;
    MmioZona     m;
    volatile unsigned int *fb;

    if ((int)chi <= 0) { printf("vmsvga: il servizio non c'e': prima vmsvga.drv -modo LxA\n"); return 1; }
    memset(&inf, 0, sizeof(inf));
    if (ipc_send(chi, ACC_MSG_INFO, &chi, sizeof(chi)) < 0 ||
        ipc_scegli(esito_mio, &chi, &meta, &inf, sizeof(inf), 1000) < 0) {
        printf("vmsvga: il servizio non risponde a INFO\n");
        return 1;
    }
    printf("servizio '%s': %ux%u a %u bit, riga %u, vuole %u\n", inf.nome, inf.larghezza,
           inf.altezza, inf.bit, inf.passo, inf.vuole);
    m.fisico = g_srv ? g_st.fb_vis : g_fb + leggi(R_FB_OFFSET);
    m.byte   = inf.passo * inf.altezza;
    if (mmio_map_condivisa(&m) != 0) { printf("vmsvga: il framebuffer non si mappa (errno %d)\n", errno); return 1; }
    fb = (volatile unsigned int *)(unsigned long)m.virt;

    r.x = 40; r.y = 30; r.w = 200; r.h = 100; r.colore = 0x00C03020;
    if (ipc_send(chi, ACC_MSG_RIEMPI, &r, sizeof(r)) < 0 ||
        ipc_scegli(esito_mio, &chi, &meta, &e, sizeof(e), 1000) < 0) { printf("RIEMPI: nessuna risposta\n"); return 1; }
    if (e.esito == -ENOSYS) printf("RIEMPI: la scheda non ha RECT_FILL\n");
    else {
        for (y = r.y; y < r.y + r.h; y++)
            for (x = r.x; x < r.x + r.w; x++)
                if ((fb[y * (inf.passo / 4) + x] & 0xFFFFFF) != 0xC03020) guasti++;
        printf("RIEMPI 200x100: esito %d, %u pixel sbagliati\n", e.esito, guasti);
    }
    if (e.esito == 0 && !guasti) {
        k.sx = 40; k.sy = 30; k.dx = 300; k.dy = 200; k.w = 200; k.h = 100;
        if (ipc_send(chi, ACC_MSG_COPIA, &k, sizeof(k)) < 0 ||
            ipc_scegli(esito_mio, &chi, &meta, &e, sizeof(e), 1000) < 0) { printf("COPIA: nessuna risposta\n"); return 1; }
        if (e.esito == -ENOSYS) printf("COPIA: la scheda non ha RECT_COPY\n");
        else {
            for (y = 0; y < k.h; y++)
                for (x = 0; x < k.w; x++)
                    if ((fb[(k.dy + y) * (inf.passo / 4) + k.dx + x] & 0xFFFFFF) != 0xC03020) guasti++;
            printf("COPIA 200x100: esito %d, %u pixel sbagliati\n", e.esito, guasti);
        }
    }
    /* the info again: the count of what the service did */
    if (ipc_send(chi, ACC_MSG_INFO, &chi, sizeof(chi)) == 0 &&
        ipc_scegli(esito_mio, &chi, &meta, &inf, sizeof(inf), 1000) == 0)
        printf("servite: %u\n", inf.servite);
    printf(guasti || e.esito ? "2dprova: NO\n" : "2dprova: a posto\n");
    return guasti || e.esito ? 1 : 0;
}

/* --- -install / -remove ---------------------------------------------------------- */
static int installa(int togli, const char *quale)
{
    char righe[512];
    int  rc, pci;

    if (getuid() != 0) { printf("vmsvga: -install e -remove solo da root\n"); return 1; }
    if (togli) {
        rc = avvio_blocco("vmsvga.drv", NULL);
        if (rc < 0) { printf("vmsvga: non riesco a scrivere /boot/avvio.sh (errno %d)\n", errno); return 1; }
        printf(rc ? "vmsvga: tolto da /boot/avvio.sh: al prossimo avvio resta il modo di svga.drv\n"
                  : "vmsvga: in /boot/avvio.sh non c'era\n");
        return 0;
    }
    {
        unsigned int w, h;
        const char  *perche;

        if (!quale || leggi_modo(quale, &w, &h) != 0) {
            printf("uso: vmsvga.drv -install LxA   (vmsvga.drv -modi dice quali)\n");
            return 1;
        }
        if (trova_scheda() != 0) return 1;
        if ((perche = non_va(w, h)) != NULL) { printf("vmsvga: %s: %s\n", quale, perche); return 1; }
    }
    if (avvio_blocco("vmsvga.drv", NULL) < 0) { printf("vmsvga: non riesco a scrivere /boot/avvio.sh (errno %d)\n", errno); return 1; }
    pci = avvio_ha_riga("pci.drv") || avvio_ha_riga("/dev/pci.drv");
    snprintf(righe, sizeof(righe),
             "# Lo schermo a %s con la SVGA II (VirtualBox VMSVGA, VMware), prima del\n"
             "# prompt e della scrivania; il servizio che la fa vedere e il suo motore 2D\n"
             "# partono da soli. Esce zitto dove la scheda non c'e'.\n"
             "# `vmsvga.drv -remove` toglie questo blocco.\n"
             "%s"
             "vmsvga.drv -avvio %s\n", quale, pci ? "" : "pci.drv &\n", quale);
    if (avvio_blocco("vmsvga.drv", righe) < 0) {
        printf("vmsvga: non riesco a scrivere /boot/avvio.sh (errno %d)\n", errno);
        return 1;
    }
    printf("vmsvga: in /boot/avvio.sh: al prossimo avvio lo schermo va a %s\n", quale);
    return 0;
}

static void uso(void)
{
    printf("uso: vmsvga.drv -stato             la scheda, le capacita', il modo, la FIFO\n");
    printf("     vmsvga.drv -modi              i modi possibili\n");
    printf("     vmsvga.drv -modo LxA          il modo adesso (non con la scrivania accesa)\n");
    printf("     vmsvga.drv -install LxA       il modo a ogni avvio (/boot/avvio.sh)\n");
    printf("     vmsvga.drv -remove            toglie il blocco da /boot/avvio.sh\n");
    printf("     vmsvga.drv -ferma             il modo d'avvio, la SVGA spenta, il servizio fermato\n");
    printf("     vmsvga.drv -2dprova           riempimento e copia del servizio, riletti\n");
}

int main(int argc, char **argv)
{
    unsigned int w, h;

    if (argc >= 2 && strcmp(argv[1], "-i") == 0) { g_zitto = 1; return trova_scheda() == 0 ? 0 : 1; }
    if (argc >= 2 && strcmp(argv[1], "-install") == 0) return installa(0, argc >= 3 ? argv[2] : NULL);
    if (argc >= 2 && strcmp(argv[1], "-remove") == 0)  return installa(1, NULL);
    if (argc >= 2 && strcmp(argv[1], "-servizio") == 0) return servizio();
    if (argc >= 2 && strcmp(argv[1], "-ferma") == 0) return video_ferma("vmsvga");
    if (argc >= 3 && strcmp(argv[1], "-avvio") == 0) {
        VideoInfo v;

        g_zitto = 1;
        if (getuid() != 0 || leggi_modo(argv[2], &w, &h) != 0 || trova_scheda() != 0) return 0;
        if (video_info(&v) == 0 && v.larghezza == w && v.altezza == h && v.bit == 32 &&
            (g_srv ? g_st.enable && g_st.w == w && g_st.h == h
                   : leggi(R_ENABLE) && leggi(R_WIDTH) == w && leggi(R_HEIGHT) == h)) {
            servizio_avvia();       /* `system -load` reruns avvio.sh */
            return 0;
        }
        return modo(w, h);
    }
    if (argc >= 2 && strcmp(argv[1], "-stato") == 0) return trova_scheda() == 0 ? stato() : 1;
    if (argc >= 2 && strcmp(argv[1], "-modi") == 0) {
        if (trova_scheda() != 0) return 1;
        modi();
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "-2dprova") == 0) return trova_scheda() == 0 ? prova() : 1;
    if (argc >= 3 && strcmp(argv[1], "-modo") == 0) {
        if (getuid() != 0) { printf("vmsvga: -modo solo da root\n"); return 1; }
        if (leggi_modo(argv[2], &w, &h) != 0) { printf("vmsvga: '%s' non e' LxA\n", argv[2]); return 1; }
        if (trova_scheda() != 0) return 1;
        return modo(w, h);
    }
    uso();
    return (argc >= 2 && strcmp(argv[1], "-h") == 0) ? 0 : 1;
}
