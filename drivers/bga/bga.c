/* =============================================================================
 * drivers/bga/bga.c - /dev/bga.drv, the Bochs/BGA display interface
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 * Voce 155 (the user, 3 December 2026, on the .102: "mancano i driver della
 * scheda grafica"; the user's choice D26: first this, then VMSVGA). The
 * .102 is a VirtualBox machine whose "VirtualBox VGA" (80ee:beef) ran on
 * the generic VESA of svga.drv, with only the BIOS's list of modes. The
 * card speaks the Bochs display interface (BGA, "DISPI"), and so does QEMU's
 * standard VGA (1234:1111): two I/O ports, 0x1CE the index and 0x1CF the
 * data, that set ANY width and height up to the card's maximum, at once,
 * without the BIOS and without a reboot. The framebuffer is BAR 0.
 *
 *     bga.drv -stato            the card, the interface's version, the mode
 *     bga.drv -modi             what fits (any WxH within the maximum)
 *     bga.drv -modo 1280x800    the mode now, the console follows
 *     bga.drv -install 1280x800 the same at every boot (/boot/avvio.sh)
 *     bga.drv -remove           the block taken away
 *     bga.drv -avvio 1280x800   avvio.sh's line: quiet, nothing to do when
 *                               the card is not there or the mode is set
 *     bga.drv -i                hwconfig's probe: 0 = the card is here
 *
 * ! NO 2D ENGINE TO OFFER: a dedicated driver gives the whole card (the
 * user's rule, sis.drv and nv50.drv offer their engines to wserver), but BGA
 * has none - it is a framebuffer and its geometry. The acceleration of
 * VirtualBox is VMSVGA (SVGA II), the next driver of voce 155.
 *
 * ! THE KERNEL MOVES FIRST, THE CARD AFTER (as nv50.drv): video_cambia says
 * no (EBUSY) while the desktop holds the screen, and then nothing has been
 * touched. When the card does not take the mode (read back different), the
 * old mode and the old geometry are put back.
 * ============================================================================= */
#include "libc.h"
#include "pci_proto.h"

EX_VERSIONE("bga.drv", "0.001");

#define P_INDICE        0x1CE
#define P_DATI          0x1CF

#define I_ID            0x0
#define I_XRES          0x1
#define I_YRES          0x2
#define I_BPP           0x3
#define I_ENABLE        0x4
#define I_VIRT_W        0x6
#define I_VIRT_H        0x7
#define I_XOFF          0x8
#define I_YOFF          0x9
#define I_MEM64K        0xA         /* QEMU, interface 0xB0C5 on: video memory in 64 KB */

#define EN_ACCESO       0x01
#define EN_CAPACITA     0x02        /* XRES/YRES/BPP read the maxima */
#define EN_LFB          0x40
#define EN_NON_AZZERARE 0x80

#define ID_MIN          0xB0C0
#define ID_MAX          0xB0CF

static unsigned short g_venditore;
static const struct { unsigned short v, d; const char *nome; } g_schede[] = {
    { 0x1234, 0x1111, "QEMU/Bochs VGA" },
    { 0x80EE, 0xBEEF, "VirtualBox VGA" },
};
#define N_SCHEDE (sizeof(g_schede) / sizeof(g_schede[0]))

static int          g_zitto;
static const char  *g_nome;
static unsigned int g_fb;           /* BAR 0, the linear framebuffer */
static unsigned int g_mem;          /* video memory in bytes, 0 = unknown */

#define TRACCIA(...)  do { if (!g_zitto) printf(__VA_ARGS__); } while (0)

static void scrivi(unsigned int i, unsigned int v)
{
    ioport_out16(P_INDICE, (unsigned short)i);
    ioport_out16(P_DATI, (unsigned short)v);
}

static unsigned int leggi(unsigned int i)
{
    ioport_out16(P_INDICE, (unsigned short)i);
    return ioport_in16(P_DATI);
}

/* --- the card, from the PCI service ------------------------------------------ */
static int chiedi_pci(int pid, unsigned int ordinale, PciDispositivo *out)
{
    PciRichiesta  r;
    IpcMessage    meta;
    unsigned char buf[IPC_MSG_MAX_DATA];
    int           t;

    r.ordinale    = ordinale;
    r.classe      = 0x03;
    r.sottoclasse = PCI_QUALUNQUE;
    r.venditore   = PCI_QUALUNQUE;
    r.dispositivo = PCI_QUALUNQUE;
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

static int trova_scheda(void)
{
    PciDispositivo d;
    unsigned int   ord, k, id;
    int            pid = ipc_attendi(PCI_SERVIZIO, 5000), n = 0;

    if (pid <= 0) {
        TRACCIA("bga: il servizio PCI non c'e'. Avvialo:  pci.drv &\n");
        return -1;
    }
    g_nome = NULL;
    for (ord = 0; ord < 8 && !g_nome; ord++) {
        n = chiedi_pci(pid, ord, &d);
        if (n != 1) break;
        for (k = 0; k < N_SCHEDE; k++)
            if (d.venditore == g_schede[k].v && d.dispositivo == g_schede[k].d) {
                g_nome = g_schede[k].nome;
                g_venditore = d.venditore;
            }
    }
    if (!g_nome) {
        TRACCIA("bga: nessuna scheda con l'interfaccia Bochs (QEMU, VirtualBox VGA)\n");
        return -1;
    }
    if (d.bar[0] == 0 || d.bar_io[0]) {
        printf("bga: %s senza BAR0 di memoria\n", g_nome);
        return -1;
    }
    g_fb = d.bar[0];
    /* ! THREE PORTS: a word at 0x1CF spans 0x1CF-0x1D0, and the kernel
     * checks both bytes (0x1D0 is the old data port of the same interface) */
    if (ioport_bind(P_INDICE, 3) != 0) {
        printf("bga: le porte 0x%x-0x%x sono di un altro driver (errno %d)\n",
               P_INDICE, P_DATI + 1, errno);
        return -1;
    }
    id = leggi(I_ID);
    if (id < ID_MIN || id > ID_MAX) {
        printf("bga: %s ma l'interfaccia risponde 0x%04x, non 0xB0Cx\n", g_nome, id);
        return -1;
    }
    /* the video memory: QEMU says it in the interface; otherwise what the
     * VBE BIOS said to Stage 2 (VirtualBox), 0 = unknown (the kernel still
     * refuses a framebuffer that does not fit) */
    g_mem = 0;
    if (g_venditore == 0x1234 && id >= 0xB0C5) g_mem = leggi(I_MEM64K) << 16;
    if (g_mem == 0) {
        VideoScheda s;

        if (video_scheda(&s) == 0 && s.memoria_64k) g_mem = (unsigned int)s.memoria_64k << 16;
    }
    return 0;
}

/* the maxima, as the card says them with EN_CAPACITA (VBE_DISPI_GETCAPS) */
static void massimi(unsigned int *w, unsigned int *h, unsigned int *bpp)
{
    unsigned int prima = leggi(I_ENABLE);

    scrivi(I_ENABLE, prima | EN_CAPACITA);
    *w = leggi(I_XRES);
    *h = leggi(I_YRES);
    *bpp = leggi(I_BPP);
    scrivi(I_ENABLE, prima);
}

static int stato(void)
{
    unsigned int w, h, b, en = leggi(I_ENABLE);
    VideoInfo    v;

    massimi(&w, &h, &b);
    printf("Scheda: %s, interfaccia Bochs 0x%04x, framebuffer a 0x%08x\n",
           g_nome, leggi(I_ID), g_fb);
    if (g_mem) printf("Memoria video: %u MB\n", g_mem >> 20);
    else       printf("Memoria video: non la so\n");
    printf("Massimo: %ux%u a %u bit\n", w, h, b);
    if (en & EN_ACCESO)
        printf("Modo: %ux%u a %u bit (riga virtuale %u)\n",
               leggi(I_XRES), leggi(I_YRES), leggi(I_BPP), leggi(I_VIRT_W));
    else
        printf("Modo: spento (la VGA di sempre, o il modo del BIOS)\n");
    if (video_info(&v) == 0)
        printf("Console del kernel: %s", v.fisico ? "" : "in testo\n");
    if (video_info(&v) == 0 && v.fisico)
        printf("%ux%u a %u bit, framebuffer 0x%08x%s\n", v.larghezza, v.altezza, v.bit,
               v.fisico, v.fisico == g_fb ? "" : " (non e' quello di questa scheda)");
    return 0;
}

static int leggi_modo(const char *s, unsigned int *w, unsigned int *h)
{
    char *e;

    *w = (unsigned int)strtoul(s, &e, 10);
    if (*e != 'x' && *e != 'X') return -1;
    *h = (unsigned int)strtoul(e + 1, &e, 10);
    return (*e == '\0' && *w && *h) ? 0 : -1;
}

/* ! THE WIDTH IN STEPS OF 8: Bochs and VirtualBox round it otherwise, and
 * the kernel would draw with another stride than the card shows */
static const char *non_va(unsigned int w, unsigned int h)
{
    static char perche[96];
    unsigned int mw, mh, mb;

    massimi(&mw, &mh, &mb);
    if (w < 320 || h < 200) return "troppo piccolo (almeno 320x200)";
    if (w % 8) return "la larghezza deve essere un multiplo di 8";
    if (w > mw || h > mh) {
        snprintf(perche, sizeof(perche), "oltre il massimo della scheda, %ux%u", mw, mh);
        return perche;
    }
    if (mb < 32) return "la scheda non arriva a 32 bit";
    if (g_mem && w * h * 4 > g_mem) {
        snprintf(perche, sizeof(perche), "servono %u KB, la memoria video e' di %u KB",
                 w * h * 4 / 1024, g_mem / 1024);
        return perche;
    }
    return NULL;
}

static void modi(void)
{
    static const unsigned short m[][2] = {
        { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1152, 864 }, { 1280, 720 },
        { 1280, 800 }, { 1280, 1024 }, { 1366, 768 }, { 1440, 900 }, { 1600, 900 },
        { 1600, 1200 }, { 1680, 1050 }, { 1920, 1080 }, { 1920, 1200 }, { 2560, 1440 },
        { 2560, 1600 },
    };
    unsigned int i, mw, mh, mb;

    massimi(&mw, &mh, &mb);
    printf("bga: qualunque LxA a 32 bit con L multiplo di 8, fino a %ux%u. Per esempio:\n", mw, mh);
    for (i = 0; i < sizeof(m) / sizeof(m[0]); i++)
        if (!non_va(m[i][0], m[i][1])) printf("  %ux%u\n", m[i][0], m[i][1]);
    printf("(1366 non e' multiplo di 8: per un pannello 1366x768 si usa 1368x768)\n");
}

static void metti(unsigned int w, unsigned int h, unsigned int bpp, unsigned int en)
{
    scrivi(I_ENABLE, 0);
    scrivi(I_BPP, bpp);
    scrivi(I_XRES, w);
    scrivi(I_YRES, h);
    scrivi(I_VIRT_W, w);
    scrivi(I_XOFF, 0);
    scrivi(I_YOFF, 0);
    scrivi(I_ENABLE, en);
}

static int modo(unsigned int w, unsigned int h)
{
    VideoInfo    prima;
    VideoCambio  v;
    unsigned int pw = leggi(I_XRES), ph = leggi(I_YRES), pb = leggi(I_BPP), pe = leggi(I_ENABLE);
    const char  *perche = non_va(w, h);

    if (perche) { printf("bga: %ux%u: %s\n", w, h, perche); return 1; }
    memset(&prima, 0, sizeof(prima));
    video_info(&prima);
    memset(&v, 0, sizeof(v));
    v.fisico = g_fb; v.larghezza = w; v.altezza = h; v.passo = w * 4; v.bit = 32;
    if (video_cambia(&v) != 0) {
        printf("bga: il kernel non passa al modo nuovo (errno %d%s): non tocco la scheda.\n",
               errno, errno == 16 ? ", la scrivania tiene la grafica: chiudila" : "");
        return 1;
    }
    metti(w, h, 32, EN_ACCESO | EN_LFB);
    if (leggi(I_XRES) != w || leggi(I_YRES) != h || leggi(I_BPP) != 32) {
        unsigned int lw = leggi(I_XRES), lh = leggi(I_YRES);

        metti(pw, ph, pb, pe);
        if (prima.fisico) {
            v.fisico = prima.fisico; v.larghezza = prima.larghezza; v.altezza = prima.altezza;
            v.passo = prima.passo; v.bit = prima.bit;
            video_cambia(&v);
        }
        printf("bga: la scheda non ha preso %ux%u (rilegge %ux%u): rimesso il modo di prima\n",
               w, h, lw, lh);
        return 1;
    }
    TRACCIA("bga: %ux%u a 32 bit, framebuffer a 0x%08x\n", w, h, g_fb);
    return 0;
}

/* -install / -remove: the block in /boot/avvio.sh (avvio_blocco, libc). In
 * the foreground: avvio.sh waits, the desktop comes after on the new mode. */
static int installa(int togli, const char *quale)
{
    char righe[512];
    int  rc, pci;

    if (getuid() != 0) { printf("bga: -install e -remove solo da root\n"); return 1; }
    if (togli) {
        rc = avvio_blocco("bga.drv", NULL);
        if (rc < 0) { printf("bga: non riesco a scrivere /boot/avvio.sh (errno %d)\n", errno); return 1; }
        printf(rc ? "bga: tolto da /boot/avvio.sh: al prossimo avvio resta il modo di svga.drv\n"
                  : "bga: in /boot/avvio.sh non c'era\n");
        return 0;
    }
    {
        unsigned int w, h;
        const char  *perche;

        if (!quale || leggi_modo(quale, &w, &h) != 0) {
            printf("uso: bga.drv -install LxA   (bga.drv -modi dice quali)\n");
            return 1;
        }
        if (trova_scheda() != 0) return 1;
        if ((perche = non_va(w, h)) != NULL) { printf("bga: %s: %s\n", quale, perche); return 1; }
    }
    if (avvio_blocco("bga.drv", NULL) < 0) { printf("bga: non riesco a scrivere /boot/avvio.sh (errno %d)\n", errno); return 1; }
    pci = avvio_ha_riga("pci.drv") || avvio_ha_riga("/dev/pci.drv");
    snprintf(righe, sizeof(righe),
             "# Lo schermo a %s con l'interfaccia Bochs (QEMU, VirtualBox VGA),\n"
             "# prima del prompt e della scrivania. Esce zitto dove la scheda non c'e'.\n"
             "# `bga.drv -remove` toglie questo blocco.\n"
             "%s"
             "bga.drv -avvio %s\n", quale, pci ? "" : "pci.drv &\n", quale);
    if (avvio_blocco("bga.drv", righe) < 0) {
        printf("bga: non riesco a scrivere /boot/avvio.sh (errno %d)\n", errno);
        return 1;
    }
    printf("bga: in /boot/avvio.sh: al prossimo avvio lo schermo va a %s\n", quale);
    return 0;
}

static void uso(void)
{
    printf("uso: bga.drv -stato             la scheda e il modo di adesso\n");
    printf("     bga.drv -modi              i modi possibili\n");
    printf("     bga.drv -modo LxA          il modo adesso, la console ci passa\n");
    printf("                                (non con la scrivania accesa)\n");
    printf("     bga.drv -install LxA       il modo a ogni avvio (/boot/avvio.sh)\n");
    printf("     bga.drv -remove            toglie il blocco da /boot/avvio.sh\n");
    printf("     bga.drv -avvio LxA         la riga di avvio.sh: zitto, niente se la\n");
    printf("                                scheda non c'e' o il modo c'e' gia'\n");
}

int main(int argc, char **argv)
{
    unsigned int w, h;

    if (argc >= 2 && strcmp(argv[1], "-i") == 0) { g_zitto = 1; return trova_scheda() == 0 ? 0 : 1; }
    if (argc >= 2 && strcmp(argv[1], "-install") == 0) return installa(0, argc >= 3 ? argv[2] : NULL);
    if (argc >= 2 && strcmp(argv[1], "-remove") == 0)  return installa(1, NULL);
    if (argc >= 3 && strcmp(argv[1], "-avvio") == 0) {
        VideoInfo v;

        g_zitto = 1;
        if (getuid() != 0 || leggi_modo(argv[2], &w, &h) != 0 || trova_scheda() != 0) return 0;
        if (video_info(&v) == 0 && v.fisico == g_fb && v.larghezza == w && v.altezza == h &&
            v.bit == 32 && (leggi(I_ENABLE) & EN_ACCESO)) return 0;
        return modo(w, h);
    }
    if (argc >= 2 && strcmp(argv[1], "-stato") == 0) return trova_scheda() == 0 ? stato() : 1;
    if (argc >= 2 && strcmp(argv[1], "-modi") == 0) {
        if (trova_scheda() != 0) return 1;
        modi();
        return 0;
    }
    if (argc >= 3 && strcmp(argv[1], "-modo") == 0) {
        if (getuid() != 0) { printf("bga: -modo solo da root\n"); return 1; }
        if (leggi_modo(argv[2], &w, &h) != 0) { printf("bga: '%s' non e' LxA\n", argv[2]); return 1; }
        if (trova_scheda() != 0) return 1;
        return modo(w, h);
    }
    uso();
    return (argc >= 2 && strcmp(argv[1], "-h") == 0) ? 0 : 1;
}
