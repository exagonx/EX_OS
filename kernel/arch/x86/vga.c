/* =============================================================================
 * kernel/arch/x86/vga.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * VGA in modo testo, e le CONSOLE VIRTUALI.
 *
 * Fino ad agosto 2026 qui c'era un solo schermo: le variabili vga_row,
 * vga_col e vga_color erano globali, e chiunque scrivesse finiva sugli
 * stessi 4000 byte a 0xB8000. Bastava finché un programma alla volta
 * teneva la console — che è esattamente il motivo per cui la shell
 * aspettava in waitpid() e non c'era modo di tornare al prompt senza
 * chiudere il programma in esecuzione.
 *
 * Ora ci sono VGA_N_CONSOLE schermi indipendenti. Ognuno ha il proprio
 * buffer da 4000 byte, il proprio cursore, il proprio colore e il
 * proprio stato del parser ANSI; uno solo per volta è VISIBILE, cioè
 * copiato nella memoria video vera. Scrivere su una console nascosta è
 * legittimo e non si vede: il programma continua a lavorare e ritrova
 * il proprio schermo intatto quando ci si torna sopra.
 *
 * Perché lo stato del parser ANSI è per-console e non globale: due
 * programmi su due console diverse possono avere ciascuno una sequenza
 * di escape a metà nello stesso istante — uno preemptato dopo aver
 * scritto "ESC[" e l'altro schedulato subito dopo. Con un parser solo,
 * i parametri del secondo verrebbero attribuiti alla sequenza del primo.
 *
 * Chi decide su quale console finisce una scrittura è il CHIAMANTE, che
 * la passa come parametro: sys_write usa proc->console. Non c'è una
 * variabile globale "console corrente" proprio perché il kernel è
 * preemptabile — il timer può interrompere una scrittura a metà e dare
 * la CPU a un processo di un'altra console, che quella variabile la
 * troverebbe cambiata sotto i piedi.
 * ============================================================================= */

#include "kernel.h"
#include "pmm.h"
#include "paging.h"
#include "vga.h"
#include "rtc.h"      /* the log ring stamps each line with the time */
#include "sched.h"    /* ... and with the pid of who wrote it */
#include "kmalloc.h"  /* the boot logo's picture */
void tty_console_risposta(uint32_t console, const char *s, uint32_t n);   /* drivers/tty/tty.c */
#include "rdlz4.h"    /* ... is an EXLZ block, as rdboot.lz4 */

/* =============================================================================
 * Costanti VGA
 * ============================================================================= */
#define VGA_BASE        ((volatile uint16_t *)0xB8000)  /* Indirizzo memoria VGA */
/* ! LE DIMENSIONI SONO A RUNTIME, e non lo erano fino ad agosto 2026.
 * In modo testo restano 80x25, che e' cio' che la scheda offre; in
 * modalita' grafica VESA le decide la risoluzione: 640x480 da' 80x30,
 * 800x600 da' 100x37, 1024x768 da' 128x48 — con il font 8x16 di
 * font8x16.c. E' tutto il punto di avere una modalita' grafica: piu'
 * testo, non testo piu' grande.
 * 170 e non 128 dal 23 ottobre 2026: il pannello del CQ60 a 1366x768 nativi
 * (nv50.drv) sono 170 colonne, e con 128 il testo si fermava a 1024 pixel. */
#define VGA_MAX_COLS    170
#define VGA_MAX_ROWS    48
#define VGA_MAX_TOTAL   (VGA_MAX_COLS * VGA_MAX_ROWS)

static uint32_t g_cols   = 80;
static uint32_t g_righe  = 25;
static uint32_t g_totale = 80 * 25;

/* =============================================================================
 * THE STATUS BAR (@EXTASKBAR, 16 October 2026)
 *
 * When /bin/extaskbar shows its bar, the LAST line of the screen is the
 * bar's and no console's: every console scrolls above it, a program asking
 * the terminal's size gets one row less, and the bar is drawn on whichever
 * text console is visible. Its 80 cells are the bar's own - it works in 80
 * columns only, as the user asked; on a wider screen the rest of the line
 * takes the colour of the bar's last cell. Hidden, the line goes back to the
 * consoles, blank.
 * ============================================================================= */
static uint8_t  g_barra_on;
static uint16_t g_barra[80];
#define BARRA_COL   80u
#define RIGHE_C     (g_righe - g_barra_on)          /* the rows a console uses */
#define TOTALE_C    (RIGHE_C * g_cols)

/* Porte hardware cursore VGA */
#define VGA_CTRL_PORT   0x3D4   /* Control register index */
#define VGA_DATA_PORT   0x3D5   /* Control register data */
#define VGA_CURSOR_HIGH 0x0E    /* Registro posizione cursore (byte alto) */
#define VGA_CURSOR_LOW  0x0F    /* Registro posizione cursore (byte basso) */

/* =============================================================================
 * Stato di una console
 * ============================================================================= */
typedef enum { ANSI_NONE, ANSI_ESC, ANSI_CSI, ANSI_SALTA } AnsiState;

typedef struct {
    /* Dimensionato al MASSIMO, non alla risoluzione corrente: la memoria
     * delle console si alloca una volta sola, all'avvio, prima che si sappia
     * quale modalita' verra' impostata. 170*48*2 byte per console, due volte
     * (cella e alt), 160 KB in tutto per cinque: il prezzo di non avere un
     * allocatore qui dentro. */
    uint16_t  cella[VGA_MAX_TOTAL];
    uint8_t   row, col;
    uint8_t   colore;
    uint8_t   cursore_on;

    /* Parser CSI: ESC [ [?] <param>[;<param>...] <finale>
     *
     * Nato minimale per il solo SGR (i colori del prompt della shell).
     * Da agosto 2026 copre anche posizionamento del cursore e
     * cancellazioni, perché senza quelli un programma a schermo intero
     * non può esistere: /bin/gfedit disegna passando di qui, e
     * nient'altro in ring3 può raggiungere la memoria VGA (che nello
     * spazio utente non è mappata). */
    AnsiState state;
    int       params[8];
    uint8_t   param_count;
    uint8_t   cur_param_empty;
    uint8_t   privata;            /* '?' subito dopo il '[' */

    /* The alternate screen (ESC[?1049h / l, also 47 and 1047): a full-screen
     * program draws on a blank screen and, when it leaves, the console comes
     * back as it was - extaskbar -menu and -details, which must not touch what
     * is written on the console (@EXTASKBAR). */
    uint16_t  alt[VGA_MAX_TOTAL];
    uint8_t   alt_row, alt_col, alt_colore, alt_on;
    uint8_t   lf_nudo;            /* termios without OPOST+ONLCR: LF only goes down */

    /* What curses needs of a terminal (0.279, the "vga" terminfo entry):
     * reverse video (SGR 7), a scrolling region (DECSTBM, ESC[t;br; 0 in
     * reg_basso means down to the last row), a saved cursor (ESC 7 / 8). */
    uint8_t   inverso;
    uint8_t   lampo;      /* SGR 5: bit 7 of the attribute, whatever ground comes after */
    uint8_t   reg_alto, reg_basso;
    uint8_t   sal_row, sal_col, sal_colore, sal_inverso;
} Console;

static Console  g_console[VGA_N_CONSOLE];
static uint32_t g_visibile = 0;

/* =============================================================================
 * THE TEXT OF A CONSOLE, FOR WHOEVER CANNOT SEE IT (@EXWIN-LOG, 26 Sept 2026)
 *
 * Since 22 September the console of the graphics keeps its text in its cells
 * and no longer paints it over the windows. That text is the desktop's log —
 * wserver's messages, and whatever the programs started from the menu print
 * — and until now nobody could read it. Only the character byte is copied:
 * colours mean nothing to a list in a window.
 * ============================================================================= */
uint32_t vga_console_testo(uint32_t n, char *out, uint32_t max)
{
    const Console *c;
    uint32_t r, k, w = 0, fine = 0, ultima = 0;

    if (n >= VGA_N_CONSOLE || max == 0) return 0;
    c = &g_console[n];

    /* The last row that has something: rows below it are not sent. */
    for (r = 0; r < RIGHE_C; r++)
        for (k = 0; k < g_cols; k++) {
            char ch = (char)(c->cella[r * g_cols + k] & 0xFF);
            if (ch != ' ' && ch != 0) { ultima = r + 1; break; }
        }

    for (r = 0; r < ultima; r++) {
        uint32_t lun = g_cols;

        while (lun > 0) {
            char ch = (char)(c->cella[r * g_cols + lun - 1] & 0xFF);
            if (ch != ' ' && ch != 0) break;
            lun--;
        }
        if (w + lun + 1 > max) break;
        for (k = 0; k < lun; k++) {
            char ch = (char)(c->cella[r * g_cols + k] & 0xFF);
            out[w++] = ch ? ch : ' ';
        }
        out[w++] = '\n';
        fine = w;
    }
    return fine;
}

/* =============================================================================
 * THE LOG RING (@EXWIN-LOG, 27 September 2026)
 *
 * The cells above are ONE SCREEN: what scrolls off is lost. So everything
 * written to the graphics console is also copied here, into a ring of
 * REG_DIM bytes — about four hundred lines of eighty columns — and every
 * line starts with the time and the pid of whoever began it:
 *
 *     18:55:02    41  wserver: 800x600, 32 bit
 *
 * ! THE CEILING IS DECLARED AND FIXED: 32 KB of kernel memory, taken at
 * build time, whatever happens. A log that grows with what programs print
 * would give any program a way to eat the kernel's memory.
 *
 * ! ESCAPE SEQUENCES ARE DROPPED: colours and cursor moves mean something to
 * a screen, and in a list they would be garbage. \r and \b too.
 * ============================================================================= */
#define REG_DIM 32768

static char     g_reg[REG_DIM];
static uint32_t g_reg_scritti = 0;  /* bytes ever written; the end is % REG_DIM */
static uint8_t  g_reg_capo    = 1;  /* the next character starts a line */
static uint8_t  g_reg_esc     = 0;  /* 1 after ESC, 2 inside ESC [ ... */

static void reg_byte(char ch)
{
    g_reg[g_reg_scritti % REG_DIM] = ch;
    g_reg_scritti++;
}

static void reg_numero(uint32_t v, int cifre, char riempi)
{
    char t[10];
    int  i;

    for (i = cifre - 1; i >= 0; i--) {
        t[i] = (i == cifre - 1 || v) ? (char)('0' + v % 10) : riempi;
        v /= 10;
    }
    for (i = 0; i < cifre; i++) reg_byte(t[i]);
}

static void reg_metti(char ch)
{
    if (g_reg_esc == 1) { g_reg_esc = (ch == '[') ? 2 : 0; return; }
    if (g_reg_esc == 2) { if (ch >= '@' && ch <= '~') g_reg_esc = 0; return; }
    if (ch == 27) { g_reg_esc = 1; return; }
    if (ch == '\r' || ch == '\b' || ch == 0 || ch == 7) return;

    if (g_reg_capo && ch != '\n') {
        RtcTime  t;
        Process *p = proc_get_current();

        if (rtc_read(&t) != 0) t.ora = t.minuto = t.secondo = 0;
        reg_numero(t.ora, 2, '0');    reg_byte(':');
        reg_numero(t.minuto, 2, '0'); reg_byte(':');
        reg_numero(t.secondo, 2, '0');
        reg_numero(p ? p->pid : 0, 6, ' ');
        reg_byte(' '); reg_byte(' ');
        g_reg_capo = 0;
    }
    reg_byte(ch);
    if (ch == '\n') g_reg_capo = 1;
}

/* ! WHAT WAS WRITTEN BEFORE THE CLAIM IS ON THE SCREEN, NOT IN THE RING:
 * wserver prints its first lines («servizio attivo»...) and only then calls
 * console_grafica(1). So at the claim the console's cells go into the ring,
 * after a line that marks where a graphics session starts. Called by
 * sys_console_grafica. */
void vga_registro_semina(uint32_t n)
{
    const Console *c;
    const char    *s = "--- la grafica si accende ---\n";
    uint32_t       r, k, ultima = 0;

    if (n >= VGA_N_CONSOLE) return;
    c = &g_console[n];
    if (!g_reg_capo) reg_metti('\n');
    while (*s) reg_metti(*s++);

    for (r = 0; r < RIGHE_C; r++)
        for (k = 0; k < g_cols; k++) {
            char ch = (char)(c->cella[r * g_cols + k] & 0xFF);
            if (ch != ' ' && ch != 0) { ultima = r + 1; break; }
        }
    for (r = 0; r < ultima; r++) {
        uint32_t lun = g_cols;

        while (lun > 0) {
            char ch = (char)(c->cella[r * g_cols + lun - 1] & 0xFF);
            if (ch != ' ' && ch != 0) break;
            lun--;
        }
        for (k = 0; k < lun; k++) {
            char ch = (char)(c->cella[r * g_cols + k] & 0xFF);
            reg_metti(ch ? ch : ' ');
        }
        reg_metti('\n');
    }
}

uint32_t vga_console_registro(char *out, uint32_t max)
{
    uint32_t n = g_reg_scritti < REG_DIM ? g_reg_scritti : REG_DIM;
    uint32_t da, i = 0, w = 0;

    if (n > max) n = max;
    da = g_reg_scritti - n;

    /* Cut at the front (the ring went round, or `max` is small): start on
     * a whole line, not in the middle of one. */
    if (da > 0) {
        while (i < n && g_reg[(da + i) % REG_DIM] != '\n') i++;
        if (i < n) i++;
    }
    for (; i < n; i++) out[w++] = g_reg[(da + i) % REG_DIM];
    return w;
}
static volatile uint16_t *vga_buf = VGA_BASE;

/* Specchio seriale dell'output: vedi vga_set_serial_mirror(). */
static uint8_t serial_mirror = 1;

static Console *cons(uint32_t n);

/* termios (kernel 0.279): with OPOST+ONLCR off a program moves the cursor
 * down with LF and keeps the column, as ncurses in raw mode expects. */
void vga_lf_nudo(uint32_t n, int si)
{
    if (n < VGA_N_CONSOLE) g_console[n].lf_nudo = (uint8_t)(si != 0);
}

static Console *cons(uint32_t n)
{
    if (n >= VGA_N_CONSOLE) n = 0;
    return &g_console[n];
}

/* La console 0 è quella di SISTEMA: ci finiscono i messaggi del kernel
 * (klog, kprintf) e tutto ciò che viene scritto prima che esista un
 * processo. Le API storiche senza numero di console lavorano su questa,
 * così ogni chiamante già esistente continua a comportarsi come prima. */
#define SISTEMA (&g_console[0])

/* =============================================================================
 * Console seriale di debug (COM1, 38400 8N1)
 * Specchia l'output della console di sistema sulla porta seriale, così
 * il log completo di boot resta leggibile anche dopo lo scroll dello schermo
 * (QEMU: -serial file:log.txt). Nessun effetto sul comportamento del kernel.
 * ============================================================================= */
#define COM1_BASE       0x3F8

static void serial_init(void)
{
    port_outb(COM1_BASE + 1, 0x00);   /* interrupt off */
    port_outb(COM1_BASE + 3, 0x80);   /* DLAB on */
    port_outb(COM1_BASE + 0, 0x03);   /* divisor lo: 115200/3 = 38400 baud */
    port_outb(COM1_BASE + 1, 0x00);   /* divisor hi */
    port_outb(COM1_BASE + 3, 0x03);   /* DLAB off, 8N1 */
    port_outb(COM1_BASE + 2, 0xC7);   /* FIFO on, clear, 14-byte threshold */
    port_outb(COM1_BASE + 4, 0x03);   /* DTR + RTS */
}

static void serial_putchar(char c)
{
    uint32_t spin = 0;

    if (!serial_mirror) return;

    /* Attende che il THR sia libero, con guardia per non bloccare il kernel
     * se la seriale non esiste (hardware reale senza COM1). */
    while (!(port_inb(COM1_BASE + 5) & 0x20)) {
        if (++spin > 100000) return;
    }
    port_outb(COM1_BASE, (uint8_t)c);

    if (c == '\n') serial_putchar('\r');
}

/* =============================================================================
 * vga_make_entry — Combina carattere e attributo in un word VGA
 * ============================================================================= */
static inline uint16_t vga_make_entry(char c, uint8_t color)
{
    return (uint16_t)((uint16_t)color << 8) | (uint16_t)(uint8_t)c;
}

/* =============================================================================
 * vga_make_color — Combina colori fg e bg in un attributo VGA
 * ============================================================================= */
static inline uint8_t vga_make_color(uint8_t fg, uint8_t bg)
{
    return (uint8_t)(fg | (bg << 4));
}

/* Mappa i 8 colori ANSI di base (indice 0-7) ai colori VGA equivalenti */
static const uint8_t ansi_to_vga[8] = {
    VGA_COLOR_BLACK, VGA_COLOR_RED, VGA_COLOR_GREEN, VGA_COLOR_BROWN,
    VGA_COLOR_BLUE,  VGA_COLOR_MAGENTA, VGA_COLOR_CYAN, VGA_COLOR_LIGHT_GREY
};

/* =============================================================================
 * Riversamento sulla memoria video
 *
 * Una console scrive SEMPRE nel proprio buffer; sulla memoria video ci
 * finisce solo se è quella visibile. È tutta qui la differenza fra uno
 * schermo in primo piano e uno che continua a lavorare in disparte.
 * ============================================================================= */
/* =============================================================================
 * BACKEND GRAFICO — la stessa console, disegnata invece che scritta
 *
 * In modo testo una cella e' due byte in memoria video e la scheda ci mette
 * il glifo. In modalita' grafica non esiste nessun glifo: la cella e' 8x16
 * pixel che qualcuno deve accendere uno per uno, ed e' cio' che fa
 * disegna_cella() con il font di font8x16.c.
 *
 * ! IL RESTO DEL FILE NON SE NE ACCORGE. Tutta la console — lo scorrimento,
 * il parser ANSI, le quattro console virtuali, le cancellazioni — lavora sul
 * proprio array di celle e chiama riversa_cella()/riversa_tutto() per farle
 * arrivare allo schermo. Sono quelle due funzioni, e il cursore, a sapere
 * dove finiscono davvero: e' il motivo per cui aggiungere la grafica non ha
 * richiesto di toccare niente di tutto il resto.
 *
 * ! IL FRAMEBUFFER SI MAPPA, NON C'E' GIA'. Sta dove lo mette la scheda —
 * su QEMU 0xFD000000 — cioe' molto sopra la RAM, in una regione che
 * paging_init() non mappa perche' non e' memoria. Va mappato a mano, ed e'
 * il motivo per cui la grafica si accende DOPO il PASSO 9 e non dentro
 * vga_init(): prima della paginazione l'indirizzo funzionerebbe, subito
 * dopo darebbe un page fault al primo carattere stampato.
 * ============================================================================= */

extern const uint8_t font8x16[256 * 16];
/* ! THE CP437 GLYPHS font8x16 HAS NOT (0.387, voce 167): the double frames,
 * half blocks, Greek, the PC's glyphs under 32. The console on the
 * framebuffer drew "OUUI" for a BBS's double frame; text mode had them right
 * (the card's own glyphs). font8x16 stays as it is: exwin.so draws Latin-1
 * letters with those slots. tools/font8x16-cp437.py makes the table. */
#include "font8x16_cp437.h"

#define CELLA_W  8
#define CELLA_H  16

static uint8_t  *g_fb       = 0;     /* 0 = modo testo */
static uint32_t  g_fb_pitch = 0;
static uint32_t  g_fb_bpp   = 0;
/* ! LA GEOMETRIA SI TIENE ANCHE SE LA CONSOLE NON LA USA. Serve a chi in
 * ring 3 vuole disegnare: senza larghezza e altezza, un framebuffer mappato
 * e' un blocco di byte di cui non si sa la forma. Vedi vga_info_fb(). */
static uint32_t  g_fb_w     = 0;
static uint32_t  g_fb_h     = 0;
static uint32_t  g_cur_cella = 0;    /* dove sta disegnato il cursore */
static uint8_t   g_cur_disegnato = 0;
static int  g_logo_on;           /* the boot logo: see vga_logo_inizia() */
/* 1 = mode 12h (voce 184 step E): g_fb is the VGA's window at 0xA0000, four
 * planes, one bit per pixel in each. ! ONLY THE CONSOLE KNOWS: to programs
 * this is text mode (vga_fb_fisico 0), there is nothing linear to map. */
static int  g_piani = 0;
static void logo_tutto(void);


/* I 16 colori del testo VGA in RGB. Sono quelli veri della tavolozza,
 * non un'approssimazione: il prompt della shell li usa gia' e deve
 * restare lo stesso colore in entrambe le modalita'. */
static const uint32_t vga_rgb[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA,
    0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF,
    0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF
};

static inline void pixel(uint32_t x, uint32_t y, uint32_t rgb)
{
    uint8_t *p = g_fb + y * g_fb_pitch + x * (g_fb_bpp >> 3);

    if (g_fb_bpp == 32) {
        *(volatile uint32_t *)p = rgb;
    } else if (g_fb_bpp == 24) {
        p[0] = (uint8_t)rgb;
        p[1] = (uint8_t)(rgb >> 8);
        p[2] = (uint8_t)(rgb >> 16);
    } else {
        /* 5-6-5: si buttano i bit bassi di ogni componente. */
        *(volatile uint16_t *)p = (uint16_t)
            (((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x001F));
    }
}

/* =============================================================================
 * THE FOUR PLANES. A byte written goes to the planes of the sequencer's map
 * mask, so what is drawn is a plane at a time, and nothing is ever read back.
 *
 * ! WITH INTERRUPTS OFF, each of them: the map mask is one for the whole card,
 * and a system call can be preempted by another program that prints. Half of
 * its letters would land in the planes of ours.
 * ========================================================================== */
#define PIANI_APRI(f)   do { __asm__ volatile ("pushf; pop %0; cli" : "=r"(f)); } while (0)
#define PIANI_CHIUDI(f) do { piani(0x0F); if ((f) & 0x200) __asm__ volatile ("sti"); } while (0)

static inline void piani(uint32_t maschera)
{
    port_outw(0x3C4, (uint16_t)(0x02 | (maschera << 8)));
}

/* A cell: one byte wide, sixteen rows. Planes with the same pattern go in one
 * writing: grey on black is two, whatever the letter. */
static void piani_cella(uint32_t i, const uint8_t *g, uint32_t fg, uint32_t bg)
{
    volatile uint8_t *p = g_fb + (i / g_cols) * CELLA_H * g_fb_pitch + i % g_cols;
    uint32_t  r, k;
    uintptr_t f;

    PIANI_APRI(f);
    for (k = 0; k < 4; k++) {           /* bit 0 of k: the ink's, bit 1: the paper's */
        uint32_t m = ((k & 1) ? fg : ~fg) & ((k & 2) ? bg : ~bg) & 0x0F;

        if (m == 0) continue;
        piani(m);
        for (r = 0; r < CELLA_H; r++)
            p[r * g_fb_pitch] = k == 0 ? 0x00 : k == 1 ? g[r] : k == 2 ? (uint8_t)~g[r] : 0xFF;
    }
    PIANI_CHIUDI(f);
}

/* A row of colours 0-15; x and w are multiples of 8. */
static void piani_riga(uint32_t x, uint32_t y, const uint8_t *c, uint32_t w)
{
    volatile uint8_t *p = g_fb + y * g_fb_pitch + x / 8;
    uint32_t  k, i, b;
    uintptr_t f;

    PIANI_APRI(f);
    for (k = 0; k < 4; k++) {
        piani(1u << k);
        for (i = 0; i < w / 8; i++) {
            uint32_t v = 0;

            for (b = 0; b < 8; b++) v = (v << 1) | ((c[i * 8 + b] >> k) & 1u);
            p[i] = (uint8_t)v;
        }
    }
    PIANI_CHIUDI(f);
}

static void disegna_cella(uint32_t i, uint16_t cella)
{
    uint32_t x0 = (i % g_cols) * CELLA_W;
    uint32_t y0 = (i / g_cols) * CELLA_H;
    uint8_t  ch   = (uint8_t)(cella & 0xFF);
    uint8_t  attr = (uint8_t)(cella >> 8);
    uint32_t fg = vga_rgb[attr & 0x0F];
    /* bit 7: blink on the VGA text mode, as DOS; drawn here, the bright
     * background of the BBSes' iCE colours (0.387) */
    uint32_t bg = vga_rgb[(attr >> 4) & 0x0F];
    const uint8_t *g = cp437_dove[ch] ? &cp437_glifi[(uint32_t)(cp437_dove[ch] - 1) * CELLA_H]
                                      : &font8x16[(uint32_t)ch * CELLA_H];
    uint32_t r, b;

    if (g_piani) { piani_cella(i, g, attr & 0x0F, (attr >> 4) & 0x0F); return; }
    for (r = 0; r < CELLA_H; r++) {
        uint8_t riga = g[r];
        for (b = 0; b < CELLA_W; b++)
            pixel(x0 + b, y0 + r, (riga & (0x80u >> b)) ? fg : bg);
    }
}

/* Il cursore e' due righe di pixel in fondo alla cella, del colore del
 * testo. Si cancella ridisegnando la cella che ci stava sotto: e' il
 * motivo per cui serve ricordarsi DOVE era. */
static void disegna_cursore(const Console *c, int acceso)
{
    uint32_t x0, y0, r, b;
    uint32_t colore;

    if (!g_fb || g_logo_on) return;

    if (g_cur_disegnato) {
        disegna_cella(g_cur_cella, c->cella[g_cur_cella]);
        g_cur_disegnato = 0;
    }
    if (!acceso) return;

    g_cur_cella = (uint32_t)c->row * g_cols + c->col;
    if (g_cur_cella >= g_totale) return;

    if (g_piani) {      /* the cell again, its last two rows all ink */
        uint16_t cella = c->cella[g_cur_cella];
        uint8_t  g[CELLA_H], ch = (uint8_t)cella;
        const uint8_t *da = cp437_dove[ch] ? &cp437_glifi[(uint32_t)(cp437_dove[ch] - 1) * CELLA_H]
                                           : &font8x16[(uint32_t)ch * CELLA_H];

        for (r = 0; r < CELLA_H; r++) g[r] = r < CELLA_H - 2 ? da[r] : 0xFF;
        piani_cella(g_cur_cella, g, (cella >> 8) & 0x0F, (cella >> 12) & 0x0F);
        g_cur_disegnato = 1;
        return;
    }
    colore = vga_rgb[c->cella[g_cur_cella] >> 8 & 0x0F];
    x0 = (g_cur_cella % g_cols) * CELLA_W;
    y0 = (g_cur_cella / g_cols) * CELLA_H;
    for (r = CELLA_H - 2; r < CELLA_H; r++)
        for (b = 0; b < CELLA_W; b++) pixel(x0 + b, y0 + r, colore);
    g_cur_disegnato = 1;
}

/* =============================================================================
 * ! THE CONSOLE OF THE DESKTOP IS NEVER VISIBLE AS TEXT — 22 September 2026
 *
 * A graphics server draws on the same framebuffer as this file. Whatever a
 * program printed on its console — wserver itself, and every application
 * started from the desktop menu, which inherits that console — was drawn
 * over the windows, and at the bottom line it scrolled the whole desktop up
 * by one row of cells, leaving a black row behind. Reported as «some apps
 * print black lines that push the whole screen up» (@EXWIN-LOG).
 *
 * Now that console keeps its text in its cells and nothing more: when the
 * server gives the console back (or dies), the text is there to be seen.
 * ============================================================================= */
static inline int e_visibile(const Console *c)
{
    int32_t g;

    if (g_logo_on) return 0;        /* the logo covers every console */

    if (c != &g_console[g_visibile]) return 0;
    g = console_grafica_attuale();
    return g < 0 || c != &g_console[g];
}

static inline void riversa_cella(const Console *c, uint32_t i)
{
    if (!e_visibile(c) || i >= TOTALE_C) return;
    if (g_fb) disegna_cella(i, c->cella[i]);
    else      vga_buf[i] = c->cella[i];
}

/* the bar's line, on the visible text console */
static void barra_disegna(void)
{
    uint32_t k, base = (g_righe - 1) * g_cols;
    uint16_t cella;

    if (!g_barra_on || g_logo_on) return;
    for (k = 0; k < g_cols; k++) {
        cella = k < BARRA_COL ? g_barra[k] : (uint16_t)((g_barra[BARRA_COL - 1] & 0xFF00) | ' ');
        if (g_fb) disegna_cella(base + k, cella);
        else      vga_buf[base + k] = cella;
    }
}

static void riversa_tutto(const Console *c)
{
    uint32_t i;

    if (!e_visibile(c)) return;
    if (g_fb) {
        g_cur_disegnato = 0;   /* quello di prima e' stato ricoperto */
        for (i = 0; i < TOTALE_C; i++) disegna_cella(i, c->cella[i]);
    } else {
        for (i = 0; i < TOTALE_C; i++) vga_buf[i] = c->cella[i];
    }
    barra_disegna();
}

/* =============================================================================
 * ! THE BOOT LOGO (voce 150, kernel 0.378, 3 December 2026)
 *
 * The user: "agli utenti non servono i messaggi di diagnostica e caricamento"
 * - with logo = 1 (kernel.cfg, the default) the screen shows the crystal of
 * ex_os_logo with a bar that grows as the boot goes on, and the graphical
 * login comes after it. The messages are NOT thrown away: every console
 * keeps writing its cells as always (e_visibile says no while the logo is
 * up), the serial port gets everything, and the logo ends - the text drawn
 * whole - at Esc (kbd.drv), at Alt+F1..F4, at a kernel panic, when
 * kernel.cfg says logo = 0 or verboseboot = 1, when login gives up on the
 * graphics. When the desktop takes its console the logo just goes: the
 * server draws over it.
 *
 * /boot/logo.exl is the picture, made by tools/logo-exl.py from the PNG:
 * palette and one EXLZ block of indices (the format of rdboot.lz4, the same
 * lz4_blocco). Read at PASSO 13b, when /boot is there; before that the
 * screen is the logo's night blue and the bar.
 * =========================================================================== */
static int       g_logo_on = 0;        /* the logo is what the screen shows */
static int       g_logo_voluto = 0;    /* kernel.cfg logo = 1 (or not read yet) */
static uint32_t  g_logo_perm = 0;      /* the bar, per thousand */
static uint32_t  g_logo_fondo = 0x060A18;
static uint8_t  *g_logo_ix = 0;        /* indices, w*h, while the logo is up */
static uint32_t  g_logo_w = 0, g_logo_h = 0;
static uint32_t  g_logo_tav[256];
/* where it sits on the screen, computed by logo_misura() */
static uint32_t  g_lx, g_ly, g_lw, g_lh, g_bx, g_by, g_bw, g_bh;

#define LOGO_BORDO  0x5AC8FF   /* the crystal's light edge */
#define LOGO_VUOTO  0x101C38   /* the bar not yet filled */
#define LOGO_PIENO1 0x2A6CE8   /* the filling, from deep blue ... */
#define LOGO_PIENO2 0x7FE6FF   /* ... to the light at its tip */

/* The logo on four planes: a colour becomes one of the sixteen blues by its
 * brightness, and between two of them the 4x4 grid says which one here. */
static uint8_t g_logo_riga[640];

static uint8_t logo_blu(uint32_t x, uint32_t y, uint32_t r, uint32_t g, uint32_t b)
{
    static const uint8_t griglia[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    uint32_t l = (r * 77 + g * 150 + b * 29) >> 8, k = 0, a, z;

    while (k < VGA_LOGO_LIVELLI - 1) {      /* the two steps l is between */
        z = (vga_logo_rampa[k + 1][0] * 77u + vga_logo_rampa[k + 1][1] * 150u +
             vga_logo_rampa[k + 1][2] * 29u) >> 6;
        if (l < z) break;
        k++;
    }
    if (k == VGA_LOGO_LIVELLI - 1) return (uint8_t)k;
    a = (vga_logo_rampa[k][0] * 77u + vga_logo_rampa[k][1] * 150u + vga_logo_rampa[k][2] * 29u) >> 6;
    if (l > a && (l - a) * 16 > (z - a) * griglia[(y & 3) * 4 + (x & 3)] + (z - a) / 2) k++;
    return (uint8_t)k;
}

/* A flat rectangle; x and w multiples of 8, as logo_misura leaves them: other
 * edges would need the pixels next to them, and nothing is read back. */
static void piani_rett(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    uint32_t i, j;

    for (j = y; j < y + h && j < g_fb_h; j++) {
        for (i = 0; i < w && x + i < g_fb_w; i++)
            g_logo_riga[i] = rgb ? logo_blu(x + i, j, rgb >> 16, (rgb >> 8) & 0xFF, rgb & 0xFF) : 0;
        piani_riga(x, j, g_logo_riga, w);
    }
}

static void logo_rett(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    uint32_t i, j;

    if (!g_fb) return;
    if (g_piani) { piani_rett(x, y, w, h, rgb); return; }
    for (j = y; j < y + h && j < g_fb_h; j++)
        for (i = x; i < x + w && i < g_fb_w; i++) pixel(i, j, rgb);
}

/* The logo about half the screen's height, never enlarged (an enlarged
 * palette picture shows its squares); the bar under it. */
static void logo_misura(void)
{
    uint32_t alto = g_fb_h * 52 / 100;

    g_lw = g_logo_w; g_lh = g_logo_h;
    if (g_lh > alto && g_lh) { g_lw = g_logo_w * alto / g_logo_h; g_lh = alto; }
    if (g_lw > g_fb_w * 9 / 10 && g_lw) { g_lh = g_lh * (g_fb_w * 9 / 10) / g_lw; g_lw = g_fb_w * 9 / 10; }
    g_bw = g_fb_w * 36 / 100;
    if (g_lw && g_bw > g_lw * 3 / 4) g_bw = g_lw * 3 / 4;
    if (g_bw < 120) g_bw = g_fb_w > 160 ? 120 : g_fb_w / 2;
    g_bh = g_fb_h >= 700 ? 10 : 8;
    g_lx = (g_fb_w - g_lw) / 2;
    g_ly = g_fb_h > g_lh + g_bh + 40 ? (g_fb_h - g_lh - g_bh - 40) / 2 : 0;
    g_bx = (g_fb_w - g_bw) / 2;
    g_by = g_lh ? g_ly + g_lh + 28 : g_fb_h * 2 / 3;
    if (g_by + g_bh >= g_fb_h) g_by = g_fb_h - g_bh - 1;
    if (g_piani) {                  /* everything starts and ends on a byte */
        g_lx &= ~7u; g_lw &= ~7u; g_bx &= ~7u; g_bw &= ~7u;
    }
}

/* The picture, reduced by averaging the source pixels that fall in each
 * screen pixel (a box filter): the thin orbit lines survive the reduction,
 * which picking one pixel in two would break into dots. */
static void logo_immagine(void)
{
    uint32_t x, y, sx0, sx1, sy0, sy1, i, j;

    if (!g_fb || !g_logo_ix || !g_lw || !g_lh) return;
    for (y = 0; y < g_lh; y++) {
        sy0 = y * g_logo_h / g_lh;
        sy1 = (y + 1) * g_logo_h / g_lh;
        if (sy1 <= sy0) sy1 = sy0 + 1;
        for (x = 0; x < g_lw; x++) {
            uint32_t r = 0, g = 0, b = 0, n = 0, c;

            sx0 = x * g_logo_w / g_lw;
            sx1 = (x + 1) * g_logo_w / g_lw;
            if (sx1 <= sx0) sx1 = sx0 + 1;
            for (j = sy0; j < sy1; j++)
                for (i = sx0; i < sx1; i++) {
                    c = g_logo_tav[g_logo_ix[j * g_logo_w + i]];
                    r += c >> 16; g += (c >> 8) & 0xFF; b += c & 0xFF; n++;
                }
            if (g_piani) g_logo_riga[x] = logo_blu(x, y, r / n, g / n, b / n);
            else pixel(g_lx + x, g_ly + y, ((r / n) << 16) | ((g / n) << 8) | (b / n));
        }
        if (g_piani) piani_riga(g_lx, g_ly + y, g_logo_riga, g_lw);
    }
}

static void logo_barra(void)
{
    uint32_t pieno, i, j, t, rgb;

    if (!g_fb || !g_bw) return;
    if (g_piani) {                  /* the frame: above and below, no sides */
        logo_rett(g_bx, g_by - 2, g_bw, 1, LOGO_BORDO);
        logo_rett(g_bx, g_by + g_bh + 1, g_bw, 1, LOGO_BORDO);
    } else {
    logo_rett(g_bx - 2, g_by - 2, g_bw + 4, 1, LOGO_BORDO);
    logo_rett(g_bx - 2, g_by + g_bh + 1, g_bw + 4, 1, LOGO_BORDO);
    logo_rett(g_bx - 2, g_by - 1, 1, g_bh + 2, LOGO_BORDO);
    logo_rett(g_bx + g_bw + 1, g_by - 1, 1, g_bh + 2, LOGO_BORDO);
    }
    pieno = g_bw * (g_logo_perm > 1000 ? 1000 : g_logo_perm) / 1000;
    for (i = 0; i < g_bw; i++) {
        if (i < pieno) {
            /* from deep blue to light along the whole bar: the tip is lit */
            t = i * 255 / (g_bw ? g_bw : 1);
            rgb = ((((LOGO_PIENO1 >> 16) * (255 - t) + (LOGO_PIENO2 >> 16) * t) / 255) << 16)
                | (((((LOGO_PIENO1 >> 8) & 0xFF) * (255 - t) + ((LOGO_PIENO2 >> 8) & 0xFF) * t) / 255) << 8)
                | (((LOGO_PIENO1 & 0xFF) * (255 - t) + (LOGO_PIENO2 & 0xFF) * t) / 255);
        } else {
            rgb = LOGO_VUOTO;
        }
        if (g_piani) { g_logo_riga[i] = logo_blu(0, 0, rgb >> 16, (rgb >> 8) & 0xFF, rgb & 0xFF); continue; }
        for (j = 0; j < g_bh; j++) pixel(g_bx + i, g_by + j, rgb);
    }
    if (g_piani) for (j = 0; j < g_bh; j++) piani_riga(g_bx, g_by + j, g_logo_riga, g_bw);
}

static void logo_tutto(void)
{
    logo_misura();
    if (g_piani) vga_hw_tavolozza(1);
    logo_rett(0, 0, g_fb_w, g_fb_h, g_logo_fondo);
    logo_immagine();
    logo_barra();
}

/* PASSO 9a: Stage 2 says the logo is on (BootInfo lg_stato bit 0). */
/* ! STRAIGHT TO THE SERIAL, NOT klog: after PASSO 13b, with verboseboot =
 * 0, an INFO line is only kept in the ring, and the tests wait for these */
static void logo_seriale(const char *s)
{
    while (*s) serial_putchar(*s++);
}

void vga_logo_inizia(const BootInfo *info)
{
    if (!g_fb || info == NULL || info->lg_firma != LG_FIRMA || !(info->lg_stato & 1)) return;
    g_logo_voluto = 1;
    g_logo_on = 1;
    g_logo_perm = 20;
    logo_tutto();
    logo_seriale("LOGO: acceso\n");
}

/* PASSO 13b: what kernel.cfg says. logo = 0, or verboseboot = 1 (the
 * person wants the messages): the text comes back. logo = 1 with a Stage 2
 * that did not start it (older than voce 150, graphics from svga): it
 * starts here. */
void vga_logo_configura(int logo, int verboso)
{
    g_logo_voluto = logo;
    if (!logo || verboso) { vga_logo_fine(1); return; }
    if (!g_logo_on && g_fb) {
        g_logo_on = 1;
        if (g_logo_perm < 300) g_logo_perm = 300;
        logo_tutto();
        logo_seriale("LOGO: acceso\n");
    }
}

/* /boot/logo.exl, read by kernel_main. 0, or -1 if it is not one. */
int vga_logo_immagine(const uint8_t *d, uint32_t n)
{
    uint32_t w, h, nc, i, orig, comp;
    const uint8_t *z;
    uint8_t *ix;

    if (!g_logo_on || d == NULL || n < 24) return -1;
    if (d[0] != 'E' || d[1] != 'X' || d[2] != 'L' || d[3] != 'O' || d[4] != 'G' ||
        d[5] != 'O' || d[6] != '1' || d[7] != 0) return -1;
    w  = (uint32_t)d[8]  | ((uint32_t)d[9]  << 8);
    h  = (uint32_t)d[10] | ((uint32_t)d[11] << 8);
    nc = (uint32_t)d[16] | ((uint32_t)d[17] << 8);
    if (w == 0 || h == 0 || w > 4096 || h > 4096 || nc == 0 || nc > 256) return -1;
    if (n < 24 + nc * 3 + 16) return -1;
    z = d + 24 + nc * 3;
    if (z[0] != 'E' || z[1] != 'X' || z[2] != 'L' || z[3] != 'Z') return -1;
    orig = (uint32_t)z[4] | ((uint32_t)z[5] << 8) | ((uint32_t)z[6] << 16) | ((uint32_t)z[7] << 24);
    comp = (uint32_t)z[8] | ((uint32_t)z[9] << 8) | ((uint32_t)z[10] << 16) | ((uint32_t)z[11] << 24);
    if (orig != w * h || comp > n - (uint32_t)(z + 16 - d)) return -1;
    ix = (uint8_t *)kmalloc(orig);
    if (ix == NULL) return -1;
    if (lz4_blocco(z + 16, comp, ix, orig) != (int)orig) { kfree(ix); return -1; }
    {
        uint32_t somma = 0, attesa;

        for (i = 0; i < orig; i++) somma += ix[i];
        attesa = (uint32_t)z[12] | ((uint32_t)z[13] << 8) | ((uint32_t)z[14] << 16) | ((uint32_t)z[15] << 24);
        if (somma != attesa) { kfree(ix); return -1; }
    }
    for (i = 0; i < nc; i++)
        g_logo_tav[i] = ((uint32_t)d[24 + i * 3] << 16) | ((uint32_t)d[25 + i * 3] << 8) | d[26 + i * 3];
    for (; i < 256; i++) g_logo_tav[i] = 0;
    g_logo_fondo = (uint32_t)d[12] | ((uint32_t)d[13] << 8) | ((uint32_t)d[14] << 16);
    if (g_logo_ix) kfree(g_logo_ix);
    g_logo_ix = ix;
    g_logo_w = w;
    g_logo_h = h;
    logo_tutto();
    return 0;
}

/* The bar moves forward, never back. */
void vga_logo_avanza(uint32_t perm)
{
    if (!g_logo_on || perm <= g_logo_perm) return;
    g_logo_perm = perm > 1000 ? 1000 : perm;
    logo_barra();
}

/* A program started while the logo is up: avvio.sh is a list of them, and
 * how many is not known in advance - each one takes a sixteenth of what is
 * left up to 95%, so the bar always moves and never says "done" early. */
void vga_logo_programma(void)
{
    if (!g_logo_on || g_logo_perm >= 950) return;
    vga_logo_avanza(g_logo_perm + (950 - g_logo_perm) / 16 + 1);
}

/* The logo goes. testo = 1: the visible console is drawn (the screen
 * cleared first: the cells do not reach the last pixels); 0: someone else
 * draws (the desktop's console). */
void vga_logo_fine(int testo)
{
    if (!g_logo_on) return;
    g_logo_on = 0;
    if (g_piani) vga_hw_tavolozza(0);
    if (g_logo_ix) { kfree(g_logo_ix); g_logo_ix = 0; }
    /* on the serial: the tests wait for it (tools/qemu_drive.py, Esc) */
    logo_seriale(testo ? "LOGO: tolto (testo)\n" : "LOGO: tolto (grafica)\n");
    if (testo && g_fb && e_visibile(&g_console[g_visibile])) {
        logo_rett(0, 0, g_fb_w, g_fb_h, 0);
        riversa_tutto(&g_console[g_visibile]);
    }
}

/* SYS_LOGO's question: bit 0 logo = 1 in kernel.cfg, bit 1 the logo is on
 * the screen, bit 2 the screen is in graphics (a desktop can start). */
uint32_t vga_logo_stato(void)
{
    return (g_logo_voluto ? 1u : 0u) | (g_logo_on ? 2u : 0u) | (g_fb && !g_piani ? 4u : 0u);
}

/* =============================================================================
 * vga_update_cursor — Aggiorna la posizione del cursore hardware
 *
 * Il cursore è uno solo — è hardware — quindi lo muove solo la console
 * visibile. Le altre tengono il proprio in c->row/c->col e se lo
 * ritrovano quando tornano in primo piano.
 * ============================================================================= */
static void vga_update_cursor(const Console *c)
{
    uint16_t pos;

    if (!e_visibile(c)) return;

    if (g_fb) { disegna_cursore(c, c->cursore_on); return; }

    pos = (uint16_t)(c->row * g_cols + c->col);
    port_outb(VGA_CTRL_PORT, VGA_CURSOR_HIGH);
    port_outb(VGA_DATA_PORT, (uint8_t)((pos >> 8) & 0xFF));
    port_outb(VGA_CTRL_PORT, VGA_CURSOR_LOW);
    port_outb(VGA_DATA_PORT, (uint8_t)(pos & 0xFF));
}

/* =============================================================================
 * cursore_hw — Accende o spegne il cursore hardware
 *
 * Bit 5 del registro CRTC 0x0A (Cursor Start): 1 = cursore NASCOSTO. Il
 * resto del registro è la riga di scansione iniziale del glifo e va
 * conservata, altrimenti il cursore riappare di forma diversa.
 * ============================================================================= */
static void cursore_hw(int on)
{
    uint8_t start;

    /* In grafica il cursore lo disegniamo noi: non c'e' nessun registro
     * CRTC da toccare, e toccarlo comunque scriverebbe su una scheda che
     * in questo momento sta mostrando tutt'altro. */
    if (g_fb) { disegna_cursore(SISTEMA, on); return; }

    port_outb(VGA_CTRL_PORT, 0x0A);
    start = port_inb(VGA_DATA_PORT);

    if (on) start = (uint8_t)(start & ~0x20);
    else    start = (uint8_t)(start |  0x20);

    port_outb(VGA_CTRL_PORT, 0x0A);
    port_outb(VGA_DATA_PORT, start);
}

/* one cell, drawn only if it changed */
static void metti_cella(Console *c, uint32_t i, uint16_t v)
{
    if (i >= TOTALE_C || c->cella[i] == v) return;
    c->cella[i] = v;
    riversa_cella(c, i);
}

/* =============================================================================
 * Cancellazioni — le celle azzerate prendono il colore CORRENTE della
 * console, non il nero: è il comportamento ANSI, e permette di dipingere
 * uno sfondo (barra dei menu, riquadro di un dialogo) con una sola ESC[K.
 * ============================================================================= */
static void erase_cells(Console *c, uint32_t da, uint32_t a)
{
    uint16_t blank = vga_make_entry(' ', c->colore);

    if (a > TOTALE_C) a = TOTALE_C;
    /* only the cells that change: a curses program erases a line at every
     * update, and the whole screen redrawn each time is slow in graphics */
    while (da < a) metti_cella(c, da++, blank);
}

/* =============================================================================
 * vga_scroll — Scrolla la console di una riga verso l'alto
 * ============================================================================= */
/* the scrolling region, 0-based and inclusive, always inside the screen */
static uint32_t reg_basso(const Console *c)
{
    return (c->reg_basso && c->reg_basso < RIGHE_C) ? c->reg_basso : RIGHE_C - 1;
}

static uint32_t reg_alto(const Console *c)
{
    return c->reg_alto < reg_basso(c) ? c->reg_alto : 0;
}

/* =============================================================================
 * scorri — rows alto..basso move n rows up (giu=0) or down (giu=1); the
 * rows left behind are blank. Same idea as vga_scroll below: the cells are
 * in RAM, so only the cells that change are drawn, and the screen is never
 * read. IL, DL, RI and a scrolling region go through here.
 * ============================================================================= */
static void scorri(Console *c, uint32_t alto, uint32_t basso, uint32_t n, int giu)
{
    uint16_t blank = vga_make_entry(' ', c->colore);
    int      disegna = (g_fb != 0) && e_visibile(c);
    uint32_t righe, k, r, x, i;

    if (basso >= RIGHE_C || alto > basso) return;
    righe = basso - alto + 1;
    if (n > righe) n = righe;
    if (n == 0) return;
    if (disegna) disegna_cursore(c, 0);

    for (k = 0; k < righe; k++) {
        int vuota;
        uint32_t da;

        r     = giu ? basso - k : alto + k;     /* never overwrite a source */
        vuota = giu ? (r < alto + n) : (r + n > basso);
        da    = giu ? r - n : r + n;
        for (x = 0; x < g_cols; x++) {
            uint16_t v = vuota ? blank : c->cella[da * g_cols + x];

            i = r * g_cols + x;
            if (disegna && c->cella[i] != v) disegna_cella(i, v);
            c->cella[i] = v;
        }
    }

    if (!e_visibile(c)) return;
    if (g_fb) { g_cur_disegnato = 0; return; }
    for (i = alto * g_cols; i < (basso + 1) * g_cols; i++) vga_buf[i] = c->cella[i];
}

/* the cursor goes down one row: at the bottom of the region the region scrolls */
static void scendi(Console *c)
{
    uint32_t b = reg_basso(c);

    if (c->row == b)               scorri(c, reg_alto(c), b, 1, 0);
    else if (c->row + 1u < RIGHE_C) c->row++;
}

static void vga_scroll(Console *c)
{
    uint16_t blank = vga_make_entry(' ', c->colore);
    uint32_t i;
    /* ! ONLY THE VISIBLE CONSOLE TOUCHES THE SCREEN: a shell on another
     * console reaching its last line must not move what is shown. Its cells
     * are updated here and it is drawn whole when it becomes visible. */
    int      disegna = (g_fb != 0) && e_visibile(c);

    /* =========================================================================
     * ! IN GRAFICA NON SI LEGGE MAI DALLO SCHERMO (8 ottobre 2026).
     *
     * Fino a ieri lo scorrimento copiava la memoria video su se stessa, una
     * riga di celle piu' in su: «una copia sola». Ma quella copia LEGGE dalla
     * scheda, e leggere dalla memoria video e' la cosa piu' lenta che una
     * macchina sappia fare: misurato con fbprova sul PC di prova (Core 2 Quad,
     * video integrato NVIDIA, 1024x768x32) sono 28 MB/s contro 10.000 della
     * RAM, cioe' un decimo di secondo PER OGNI RIGA che scorre. Era la console
     * «piuttosto lenta» di chi l'ha guardata.
     *
     * E ridisegnare tutto, il primo tentativo di allora, sono mezzo milione di
     * scritture a riga. La strada giusta sta in mezzo: le celle le abbiamo in
     * RAM, quindi si sa cosa c'e' sullo schermo SENZA guardarlo. Dopo lo
     * scorrimento la cella i deve mostrare quel che mostrava la cella sotto:
     * si ridisegna solo dove le due sono diverse. Su una schermata di testo,
     * fatta di spazi e di righe che si somigliano, sono poche celle su
     * seimila, e sono tutte scritture.
     * ========================================================================= */
    if (disegna) disegna_cursore(c, 0);     /* finche' e' ancora al suo posto */

    for (i = 0; i < (RIGHE_C - 1) * g_cols; i++) {
        uint16_t sotto = c->cella[i + g_cols];

        if (disegna && c->cella[i] != sotto) disegna_cella(i, sotto);
        c->cella[i] = sotto;
    }
    for (i = (RIGHE_C - 1) * g_cols; i < TOTALE_C; i++) {
        if (disegna && c->cella[i] != blank) disegna_cella(i, blank);
        c->cella[i] = blank;
    }

    c->row = (uint8_t)(RIGHE_C - 1);

    if (!e_visibile(c)) return;
    if (g_fb) {
        g_cur_disegnato = 0;
        return;
    }

    riversa_tutto(c);
}

/* =============================================================================
 * ansi_apply_sgr — Applica i parametri SGR raccolti (ESC[...m) al colore
 * corrente. Supporta i codici standard 0/1/30-37/39/40-47/49,
 * l'estensione bright 90-97 e 100-107, 5/25 come sfondo brillante (0.387); altri codici (underline ecc.) sono ignorati
 * perché non rappresentabili nell'attributo VGA testuale.
 * ============================================================================= */
static void ansi_apply_sgr(Console *c)
{
    uint8_t fg = c->colore & 0x0F;
    uint8_t bg = (c->colore >> 4) & 0x0F;
    uint8_t i;

    if (c->param_count == 0) {
        /* ESC[m senza parametri equivale a ESC[0m: reset */
        fg = VGA_COLOR_WHITE;
        bg = VGA_COLOR_BLACK;
        c->inverso = 0;
        c->lampo = 0;
    }

    for (i = 0; i < c->param_count; i++) {
        int p = c->params[i];
        if (p == 0) {
            fg = VGA_COLOR_WHITE;
            bg = VGA_COLOR_BLACK;
            c->inverso = 0;
            c->lampo = 0;
        } else if (p == 1) {
            fg |= 0x08;
        } else if (p == 22) {
            fg &= 0x07;
        } else if (p == 7) {
            c->inverso = 1;
        } else if (p == 27) {
            c->inverso = 0;
        } else if (p >= 30 && p <= 37) {
            fg = ansi_to_vga[p - 30];
        } else if (p == 39) {
            fg = VGA_COLOR_WHITE;
        } else if (p >= 40 && p <= 47) {
            bg = ansi_to_vga[p - 40];
        } else if (p == 49) {
            bg = VGA_COLOR_BLACK;
        } else if (p >= 90 && p <= 97) {
            fg = ansi_to_vga[p - 90] | 0x08;
        } else if (p >= 100 && p <= 107) {
            bg = ansi_to_vga[p - 100] | 0x08;
        } else if (p == 5 || p == 6) {
            /* ! BLINK IS BIT 7 OF THE ATTRIBUTE, as ANSI.SYS (0.387): it
             * blinks on the VGA text mode, as on DOS, and the console on
             * the framebuffer draws it as the bright background of the
             * BBSes' "iCE colours" (ESC[5;44m, a light blue ground) */
            c->lampo = 1;
        } else if (p == 25) {
            if (c->lampo) bg &= 0x07;
            c->lampo = 0;
        }
    }

    /* ! AFTER THE LOOP: ESC[5;44m sets the ground after the blink, and the
     * 44 used to wipe the bit out */
    if (c->lampo) bg |= 0x08;
    c->colore = vga_make_color(fg, bg);
}

/* =============================================================================
 * ansi_param — Parametro idx della sequenza corrente, o 'def' se assente.
 *
 * Uno zero esplicito è indistinguibile da un parametro vuoto (il parser
 * accumula su un accumulatore azzerato), ed è giusto così: per le
 * sequenze di movimento lo standard ANSI fa già valere 0 come 1, e per
 * quelle di cancellazione il valore predefinito È zero.
 * ============================================================================= */
static int ansi_param(const Console *c, uint8_t idx, int def)
{
    if (idx >= c->param_count) return def;
    return c->params[idx];
}

/* =============================================================================
 * ansi_apply_csi — Applica una sequenza CSI diversa da SGR
 *
 * Coperte: CUU/CUD/CUF/CUB (movimento relativo), CUP/HVP (posizione
 * assoluta), ED (cancella schermo), EL (cancella riga), e la privata
 * DECTCEM (ESC[?25h/l, cursore visibile).
 *
 * From 0.279, what the Linux console has and curses uses (the "vga"
 * terminfo entry): ICH '@', DCH 'P', ECH 'X', IL 'L', DL 'M', CHA 'G' and
 * HPA '`', VPA 'd', CNL 'E', CPL 'F', DECSTBM 'r', save/restore 's'/'u'.
 * ============================================================================= */
static void salva_cursore(Console *c)
{
    c->sal_row = c->row; c->sal_col = c->col;
    c->sal_colore = c->colore; c->sal_inverso = c->inverso;
}

static void riprendi_cursore(Console *c)
{
    c->row = c->sal_row; c->col = c->sal_col;
    c->colore = c->sal_colore; c->inverso = c->sal_inverso;
    if (c->row >= RIGHE_C) c->row = (uint8_t)(RIGHE_C - 1);
    if (c->col >= g_cols)  c->col = (uint8_t)(g_cols - 1);
}

static void ansi_apply_csi(Console *c, char finale)
{
    int n;

    if (c->privata) {
        /* Sequenze private DEC: il cursore, e lo schermo alternativo. */
        int p = ansi_param(c, 0, 0);

        if ((finale == 'h' || finale == 'l') && p == 25) {
            c->cursore_on = (finale == 'h');
            if (e_visibile(c)) cursore_hw(c->cursore_on);
        }
        if ((finale == 'h' || finale == 'l') && (p == 1049 || p == 1047 || p == 47)) {
            uint32_t i;

            if (finale == 'h' && !c->alt_on) {
                for (i = 0; i < g_totale; i++) c->alt[i] = c->cella[i];
                c->alt_row = c->row; c->alt_col = c->col; c->alt_colore = c->colore;
                c->alt_on = 1;
                erase_cells(c, 0, TOTALE_C);            /* draws it too */
            } else if (finale == 'l' && c->alt_on) {
                for (i = 0; i < g_totale; i++) c->cella[i] = c->alt[i];
                c->row = c->alt_row; c->col = c->alt_col; c->colore = c->alt_colore;
                if (c->row >= RIGHE_C) c->row = (uint8_t)(RIGHE_C - 1);
                c->alt_on = 0;
                riversa_tutto(c);
                vga_update_cursor(c);
            }
        }
        return;
    }

    /* ! THE CONSOLE ANSWERS, as Linux's (0.389, voce 173): DSR 5n "ok", 6n
     * the cursor 1-based, DA c a VT102 ("\033[?6c", Linux's own). The bytes
     * go into this console's input before any key (tty.c). FreeBASIC asks
     * 6n at start and waited for ever. */
    if (finale == 'n' || finale == 'c') {
        char     r[24];
        uint32_t k = 0, v[2], i;
        int      p = ansi_param(c, 0, 0);
        uint32_t quale = (uint32_t)(c - g_console);

        if (finale == 'c') {
            if (p == 0) tty_console_risposta(quale, "\033[?6c", 5);
            return;
        }
        if (p == 5) { tty_console_risposta(quale, "\033[0n", 4); return; }
        if (p != 6) return;
        v[0] = (uint32_t)c->row + 1u; v[1] = (uint32_t)c->col + 1u;
        r[k++] = 0x1B; r[k++] = '[';
        for (i = 0; i < 2; i++) {
            char     cif[10];
            uint32_t m = 0, x = v[i];

            do { cif[m++] = (char)('0' + x % 10u); x /= 10u; } while (x);
            while (m) r[k++] = cif[--m];
            r[k++] = i == 0 ? ';' : 'R';
        }
        tty_console_risposta(quale, r, k);
        return;
    }

    switch (finale) {
        case 'A':   /* CUU — su */
            n = ansi_param(c, 0, 1); if (n < 1) n = 1;
            if (n > (int)RIGHE_C) n = (int)RIGHE_C;
            c->row = (uint8_t)((c->row > n) ? (c->row - n) : 0);
            break;

        case 'B':   /* CUD — giù */
            n = ansi_param(c, 0, 1); if (n < 1) n = 1;
            if (n > (int)RIGHE_C) n = (int)RIGHE_C;
            n += c->row;
            c->row = (uint8_t)((n >= (int)RIGHE_C) ? ((int)RIGHE_C - 1) : n);
            break;

        case 'C':   /* CUF — avanti */
            n = ansi_param(c, 0, 1); if (n < 1) n = 1;
            if (n > (int)g_cols) n = (int)g_cols;
            n += c->col;
            c->col = (uint8_t)((n >= (int)g_cols) ? ((int)g_cols - 1) : n);
            break;

        case 'D':   /* CUB — indietro */
            n = ansi_param(c, 0, 1); if (n < 1) n = 1;
            if (n > (int)g_cols) n = (int)g_cols;
            c->col = (uint8_t)((c->col > n) ? (c->col - n) : 0);
            break;

        case 'H':   /* CUP */
        case 'f': { /* HVP — sinonimo */
            int riga = ansi_param(c, 0, 1);
            int col  = ansi_param(c, 1, 1);
            if (riga < 1) riga = 1;
            if (col  < 1) col  = 1;
            /* I parametri ANSI sono 1-based, lo stato interno 0-based.
             * Fuori schermo si aggancia al bordo invece di rifiutare: la
             * sequenza arriva da un programma utente, e un parametro
             * sbagliato non deve poter scrivere fuori dal buffer. */
            if (riga > (int)RIGHE_C) riga = (int)RIGHE_C;
            if (col  > (int)g_cols) col  = (int)g_cols;
            c->row = (uint8_t)(riga - 1);
            c->col = (uint8_t)(col - 1);
            break;
        }

        case 'J': { /* ED — cancella nello schermo */
            uint32_t pos = (uint32_t)c->row * g_cols + c->col;
            switch (ansi_param(c, 0, 0)) {
                case 0: erase_cells(c, pos, TOTALE_C); break;
                case 1: erase_cells(c, 0, pos + 1);     break;
                case 2:
                default:
                    erase_cells(c, 0, TOTALE_C);
                    /* ESC[2J non muove il cursore: chi vuole anche
                     * l'angolo scrive ESC[2J ESC[H, come da standard. */
                    break;
            }
            break;
        }

        case 'K': { /* EL — cancella nella riga */
            uint32_t inizio = (uint32_t)c->row * g_cols;
            switch (ansi_param(c, 0, 0)) {
                case 0: erase_cells(c, inizio + c->col, inizio + g_cols); break;
                case 1: erase_cells(c, inizio, inizio + c->col + 1);        break;
                case 2:
                default: erase_cells(c, inizio, inizio + g_cols);         break;
            }
            break;
        }

        case '@':   /* ICH — insert blanks, the rest of the row moves right */
        case 'P': { /* DCH — delete characters, the rest moves left */
            uint32_t base = (uint32_t)c->row * g_cols, x;
            uint16_t blank = vga_make_entry(' ', c->colore);

            n = ansi_param(c, 0, 1); if (n < 1) n = 1;
            if (n > (int)(g_cols - c->col)) n = (int)(g_cols - c->col);
            if (finale == '@') {
                for (x = g_cols - 1; x >= (uint32_t)c->col + (uint32_t)n; x--)
                    metti_cella(c, base + x, c->cella[base + x - (uint32_t)n]);
                for (x = c->col; x < (uint32_t)c->col + (uint32_t)n; x++)
                    metti_cella(c, base + x, blank);
            } else {
                for (x = c->col; x + (uint32_t)n < g_cols; x++)
                    metti_cella(c, base + x, c->cella[base + x + (uint32_t)n]);
                for (; x < g_cols; x++) metti_cella(c, base + x, blank);
            }
            break;
        }

        case 'X': { /* ECH — erase characters, the cursor stays */
            uint32_t i = (uint32_t)c->row * g_cols + c->col;
            n = ansi_param(c, 0, 1); if (n < 1) n = 1;
            if (n > (int)(g_cols - c->col)) n = (int)(g_cols - c->col);
            erase_cells(c, i, i + (uint32_t)n);
            break;
        }

        case 'L':   /* IL — insert lines at the cursor, inside the region */
        case 'M': { /* DL — delete lines */
            uint32_t a = reg_alto(c), b = reg_basso(c);

            n = ansi_param(c, 0, 1); if (n < 1) n = 1;
            if (n > (int)RIGHE_C) n = (int)RIGHE_C;
            if (c->row >= a && c->row <= b)
                scorri(c, c->row, b, (uint32_t)n, finale == 'L');
            c->col = 0;
            break;
        }

        case 'G':   /* CHA — column */
        case '`':   /* HPA */
            n = ansi_param(c, 0, 1); if (n < 1) n = 1;
            if (n > (int)g_cols) n = (int)g_cols;
            c->col = (uint8_t)(n - 1);
            break;

        case 'd':   /* VPA — row */
            n = ansi_param(c, 0, 1); if (n < 1) n = 1;
            if (n > (int)RIGHE_C) n = (int)RIGHE_C;
            c->row = (uint8_t)(n - 1);
            break;

        case 'E':   /* CNL — down n rows, column 1 */
        case 'F':   /* CPL — up n rows, column 1 */
            n = ansi_param(c, 0, 1); if (n < 1) n = 1;
            if (n > (int)RIGHE_C) n = (int)RIGHE_C;
            if (finale == 'E') n += c->row;
            else               n = c->row - n;
            if (n < 0) n = 0;
            if (n >= (int)RIGHE_C) n = (int)RIGHE_C - 1;
            c->row = (uint8_t)n;
            c->col = 0;
            break;

        case 'r': { /* DECSTBM — scrolling region, 1-based; then home */
            int alto  = ansi_param(c, 0, 1);
            int basso = ansi_param(c, 1, (int)RIGHE_C);
            if (alto < 1) alto = 1;
            if (basso < 1 || basso > (int)RIGHE_C) basso = (int)RIGHE_C;
            if (alto < basso) {
                c->reg_alto  = (uint8_t)(alto - 1);
                c->reg_basso = (uint8_t)(basso == (int)RIGHE_C ? 0 : basso - 1);
            }
            c->row = 0;
            c->col = 0;
            break;
        }

        case 's': salva_cursore(c);    break;
        case 'u': riprendi_cursore(c); break;

        default:
            return;     /* terminatore non gestito: sequenza scartata */
    }

    vga_update_cursor(c);
}

/* =============================================================================
 * putchar_su — il vero motore di scrittura, su una console qualunque
 * ============================================================================= */
/* ! NOBODY SWITCHES IN THE MIDDLE OF A CHARACTER. Row, column, cells and pixels
 * belong to all the programs of that console, and the kernel is preemptible:
 * a scroll cut in two by another program's scroll left pieces of old lines on
 * the screen for good. sched_battito_comune() waits for the next tick while
 * this is not zero. Interrupts stay on: a scroll can take a while. */
volatile uint32_t g_console_scrive;

static void putchar_dentro(Console *c, char ch);

static void putchar_su(Console *c, char ch)
{
    g_console_scrive++;
    putchar_dentro(c, ch);
    g_console_scrive--;
}

static void putchar_dentro(Console *c, char ch)
{
    /* Parser sequenze ANSI: intercetta i caratteri della sequenza prima
     * che finiscano stampati come testo letterale (era il bug per cui il
     * prompt mostrava "<-[32m" invece di applicare il colore verde). */
    if (c->state == ANSI_NONE) {
        if (ch == '\x1B') {
            c->state = ANSI_ESC;
            return;
        }
    } else if (c->state == ANSI_ESC) {
        if (ch == '[') {
            c->state           = ANSI_CSI;
            c->param_count     = 0;
            c->params[0]       = 0;
            c->cur_param_empty = 1;
            c->privata         = 0;
            return;
        }
        /* The two-byte sequences of the Linux console (0.279) */
        c->state = ANSI_NONE;
        switch (ch) {
            case '7': salva_cursore(c);    break;           /* DECSC */
            case '8': riprendi_cursore(c); break;           /* DECRC */
            case 'D': scendi(c);           break;           /* IND */
            case 'E': c->col = 0; scendi(c); break;         /* NEL */
            case 'M':                                       /* RI */
                if (c->row == reg_alto(c)) scorri(c, reg_alto(c), reg_basso(c), 1, 1);
                else if (c->row > 0)       c->row--;
                break;
            case 'c':                                       /* RIS */
                c->colore = vga_make_color(VGA_COLOR_WHITE, VGA_COLOR_BLACK);
                c->inverso = 0;
                c->lampo = 0;
                c->reg_alto = c->reg_basso = 0;
                erase_cells(c, 0, TOTALE_C);
                c->row = c->col = 0;
                break;
            case '(': case ')': case '#': case '%':
                c->state = ANSI_SALTA;  /* character sets: one more byte, ignored */
                return;
            default:
                /* Sequenza non riconosciuta: scarta e riprendi */
                goto testo;
        }
        vga_update_cursor(c);
        return;
    } else if (c->state == ANSI_SALTA) {
        c->state = ANSI_NONE;
        return;
    } else if (c->state == ANSI_CSI) {
        /* '?' introduce le sequenze private DEC, e può stare solo in
         * testa ai parametri: ESC[?25l. */
        if (ch == '?' && c->param_count == 0 && c->cur_param_empty) {
            c->privata = 1;
            return;
        }
        /* ESC[>c, ESC[=... : other private markers, no meaning here */
        if ((ch == '>' || ch == '=' || ch == '<') && c->param_count == 0 && c->cur_param_empty) {
            c->privata = 2;
            return;
        }
        if (ch >= '0' && ch <= '9') {
            /* ! NO CEILING, NO END (analisi voce 64): "ESC[2147483600B"
             * wrapped the sum in 'B'/'C' negative, row went to 255 and the
             * next character landed 43000 cells past the console, in the
             * kernel. Past 10000 the number just stops growing. */
            if (c->param_count < 8 && c->params[c->param_count] < 10000) {
                c->params[c->param_count] =
                    c->params[c->param_count] * 10 + (ch - '0');
                c->cur_param_empty = 0;
            }
            return;
        }
        if (ch == ';') {
            if (c->param_count < 7) {
                c->param_count++;
                c->params[c->param_count] = 0;
            }
            c->cur_param_empty = 1;
            return;
        }
        /* Qualunque lettera chiude la sequenza. La normalizzazione del
         * conteggio dei parametri è la stessa per tutti i terminatori:
         * l'ultimo accumulatore conta come parametro se ha ricevuto
         * cifre, oppure se era preceduto da un ';' (ESC[1; ha due
         * parametri, il secondo vuoto). */
        if (ch >= 0x40 && ch <= 0x7E) {     /* the final byte, ECMA-48 */
            if (!c->cur_param_empty || c->param_count > 0) {
                c->param_count++;
            }
            if (c->privata == 2) { c->state = ANSI_NONE; return; }
            if (ch == 'm' && !c->privata) ansi_apply_sgr(c);
            else                          ansi_apply_csi(c, ch);
            c->state = ANSI_NONE;
            return;
        }
        return;  /* Parametro malformato: continua a scartare */
    }

testo:
    /* safety net: whatever moved the cursor, it is inside the console */
    if (c->row >= RIGHE_C) c->row = (uint8_t)(RIGHE_C - 1);
    if (c->col >= g_cols)  c->col = (uint8_t)(g_cols - 1);
    switch (ch) {
        case '\n':  /* Newline: CR LF, unless the termios says LF alone (0.279) */
            if (!c->lf_nudo) c->col = 0;
            scendi(c);
            break;

        case '\r':  /* Carriage return */
            c->col = 0;
            break;

        case '\t':  /* Tab: allinea alla prossima tabulazione di 8 */
            c->col = (uint8_t)((c->col + 8) & ~7);
            if (c->col >= g_cols) {
                c->col = 0;
                scendi(c);
            }
            break;

        case '\b':  /* Backspace */
            if (c->col > 0) {
                uint32_t i;
                c->col--;
                i = (uint32_t)c->row * g_cols + c->col;
                if (i < TOTALE_C) {
                    c->cella[i] = vga_make_entry(' ', c->colore);
                    riversa_cella(c, i);
                }
            }
            break;

        default: {  /* Carattere normale */
            uint32_t i = (uint32_t)c->row * g_cols + c->col;
            uint8_t  a = c->inverso
                       ? (uint8_t)(((c->colore & 0x07) << 4) | ((c->colore >> 4) & 0x0F))
                       : c->colore;
            if (i < TOTALE_C) {
                c->cella[i] = vga_make_entry(ch, a);
                riversa_cella(c, i);
            }
            c->col++;

            if (c->col >= g_cols) {
                c->col = 0;
                scendi(c);
            }
            break;
        }
    }

    /* Scrolla se necessario */
    if (c->row >= RIGHE_C) {
        vga_scroll(c);
    }

    vga_update_cursor(c);
}

/* =============================================================================
 * API PUBBLICA
 *
 * Le funzioni senza numero di console lavorano sulla console di SISTEMA
 * (la 0): sono quelle che il kernel usava già prima che ne esistesse più
 * d'una, e continuano a comportarsi esattamente come allora.
 * ============================================================================= */

void vga_init(void)
{
    uint32_t n, i;

    serial_init();

    for (n = 0; n < VGA_N_CONSOLE; n++) {
        Console *c = &g_console[n];
        c->colore     = vga_make_color(VGA_COLOR_WHITE, VGA_COLOR_BLACK);
        c->row        = 0;
        c->col        = 0;
        c->cursore_on = 1;
        c->state      = ANSI_NONE;
        for (i = 0; i < g_totale; i++) {
            c->cella[i] = vga_make_entry(' ', c->colore);
        }
    }

    g_visibile = 0;

    /* Abilita cursore hardware (shape: linea solida, righe 14-15) */
    port_outb(VGA_CTRL_PORT, 0x0A);
    port_outb(VGA_DATA_PORT, (port_inb(VGA_DATA_PORT) & 0xC0) | 14);
    port_outb(VGA_CTRL_PORT, 0x0B);
    port_outb(VGA_DATA_PORT, (port_inb(VGA_DATA_PORT) & 0xE0) | 15);

    riversa_tutto(SISTEMA);
    vga_update_cursor(SISTEMA);
}

/* =============================================================================
 * vga_init_grafica — passa la console al framebuffer, se ce n'e' uno
 *
 * ! VA CHIAMATA DOPO LA PAGINAZIONE, e non e' un dettaglio d'ordine: il
 * framebuffer sta fuori dalla RAM, in una regione che paging_init() non
 * mappa, e qui la si mappa. Chiamarla prima del PASSO 9 sembrerebbe
 * funzionare — senza paginazione ogni indirizzo fisico e' raggiungibile — e
 * si romperebbe al primo carattere stampato dopo, con un page fault su un
 * indirizzo che nessuno collegherebbe allo schermo.
 *
 * Quello che era stato stampato prima non si perde: ogni console tiene le
 * proprie celle, e riversa_tutto() le ridisegna tutte sul framebuffer.
 * ============================================================================= */
/* 1 = the screen comes from UEFI's GOP: there is no VGA behind it, mode 3 by
 * registers would show nothing (voce 192) */
static int g_fb_uefi = 0;

/* The consoles start again blank: their cells were laid out for another row
 * length. The boot's log is on the serial port all the same. */
static void console_da_capo(void)
{
    uint32_t n, i;

    for (n = 0; n < VGA_N_CONSOLE; n++) {
        Console *c = &g_console[n];

        for (i = 0; i < g_totale; i++) c->cella[i] = vga_make_entry(' ', c->colore);
        c->row = 0;
        c->col = 0;
        c->alt_on = 0;              /* the saved screen had the old geometry */
        c->reg_alto = c->reg_basso = 0;
    }
}

/* Mode 12h (voce 184 step E). 0, or -1 with no VGA: text stays. */
static int vga_init_piani(void)
{
    uintptr_t f;

    __asm__ volatile ("pushf; pop %0; cli" : "=r"(f));
    if (vga_hw_modo12() != 0) {
        if (f & 0x200) __asm__ volatile ("sti");
        klog(LOG_WARN, "VGA: nessuna VGA risponde ai registri: niente 640x480");
        return -1;
    }
    g_fb       = (uint8_t *)0xA0000;
    g_piani    = 1;
    g_fb_pitch = 80;
    g_fb_bpp   = 4;
    g_fb_w     = 640;
    g_fb_h     = 480;
    g_cols     = 80;
    g_righe    = 30;
    g_totale   = 80 * 30;
    g_cur_disegnato = 0;
    console_da_capo();
    riversa_tutto(cons(g_visibile));
    if (f & 0x200) __asm__ volatile ("sti");
    klog(LOG_INFO, "VGA: console 80x30 (640x480 a 16 colori, per registri)");
    return 0;
}

void vga_init_grafica(const BootInfo *info)
{
    uint32_t righe, colonne, byte_tot, a;
    paddr_t  fis;

    if (info == NULL) return;
    fis = (paddr_t)info->fb_addr;
    if (fis == 0 && info->lg_firma == LG_FIRMA && (info->lg_stato & 4) &&
        info->ue_firma != UE_FIRMA) {
        (void)vga_init_piani();
        return;
    }
#if defined(__x86_64__)
    if (info->ue_firma == UE_FIRMA) fis |= (paddr_t)info->ue_fb_alto << 32;
#endif
    if (fis == 0 || info->fb_width == 0) return;         /* modo testo */
    if (info->fb_bpp != 16 && info->fb_bpp != 24 && info->fb_bpp != 32) return;

    colonne = info->fb_width  / CELLA_W;
    righe   = info->fb_height / CELLA_H;
    if (colonne < 40 || righe < 10) return;              /* non ci si scrive */
    if (colonne > VGA_MAX_COLS) colonne = VGA_MAX_COLS;
    if (righe   > VGA_MAX_ROWS) righe   = VGA_MAX_ROWS;

    /* Mappatura identita' del framebuffer. Scrittura sì, utente no: in
     * ring3 non deve essere raggiungibile, come non lo e' 0xB8000. */
    byte_tot = info->fb_pitch * info->fb_height;
    pat_imposta();      /* prima della mappa: la PTE prende pat_flag_wc() */
    if (paging_mappa_framebuffer(fis, byte_tot) != 0) {
        klog(LOG_ERROR, "VGA: framebuffer 0x%08x non mappabile - "
                        "resto in modo testo", info->fb_addr);
        return;
    }
    /* Scrivere a raffica nella memoria video, dove il BIOS non l'ha gia'
     * disposto: rinuncia da solo, e lo dice nel log, se qualcosa non torna.
     * Vedi mtrr.c; si legge con `dmesg MTRR`. */
    if (fis == (paddr_t)(uint32_t)fis) (void)mtrr_framebuffer_wc((uint32_t)fis, byte_tot);
    (void)a;

    g_fb       = (uint8_t *)paging_framebuffer_virt(fis);
    g_piani    = 0;
    if (info->ue_firma == UE_FIRMA) g_fb_uefi = 1;
    g_fb_pitch = info->fb_pitch;
    g_fb_bpp   = info->fb_bpp;
    g_fb_w     = info->fb_width;
    g_fb_h     = info->fb_height;
    g_cols     = colonne;
    g_righe    = righe;
    g_totale   = colonne * righe;

    /* Le console erano state riempite a 80x25: le loro celle stanno ancora
     * dove le ha messe il vecchio passo di riga, che ora e' diverso. Si
     * riparte pulito — il log di avvio resta comunque sulla seriale. */
    console_da_capo();

    riversa_tutto(SISTEMA);
    if (g_logo_on) logo_tutto();    /* a driver changed the mode under the logo */
    klog(LOG_INFO, "VGA: console grafica %ux%u caratteri (%ux%u pixel, %u bpp)",
         g_cols, g_righe, info->fb_width, info->fb_height, info->fb_bpp);
}

/* =============================================================================
 * vga_cambia_fb — il framebuffer si e' spostato (SYS_VIDEO_CAMBIA, 23 ottobre
 * 2026)
 *
 * Un driver della scheda ha acceso un modo suo (nv50.drv: 1366x768 sul pannello
 * del portatile, dove il BIOS dava 1280x720) e qui si passa a disegnare li'.
 * E' vga_init_grafica con un BootInfo fatto apposta: la stessa mappatura, la
 * stessa misura delle console, la stessa ripartenza pulita delle celle.
 *
 * ! A INTERRUPT CHIUSI, per la ragione scritta per esteso in
 * vga_ripristina_testo: fra il cambio dei numeri e il ridisegno chi scrive
 * sulla console disegnerebbe col passo vecchio dentro il framebuffer nuovo.
 * ============================================================================= */
/* 1 = the framebuffer came from a driver (video_cambia): the mode is the
 * driver's, and the legacy VGA registers don't reach the screen any more. */
static int g_fb_del_driver = 0;

int vga_cambia_fb(paddr_t fisico, uint32_t w, uint32_t h, uint32_t pitch,
                  uint32_t bpp)
{
    BootInfo  b;
    uint8_t  *p = (uint8_t *)&b;
    uint32_t  i;
    uintptr_t eflags;

    for (i = 0; i < sizeof(b); i++) p[i] = 0;
    b.fb_addr   = (uint32_t)fisico;
#if defined(__x86_64__)
    b.ue_fb_alto = (uint32_t)(fisico >> 32);    /* read only with the mark */
    if (b.ue_fb_alto) b.ue_firma = UE_FIRMA;
#endif
    b.fb_pitch  = pitch;
    b.fb_width  = (uint16_t)w;
    b.fb_height = (uint16_t)h;
    b.fb_bpp    = (uint8_t)bpp;

    __asm__ volatile ("pushf; pop %0" : "=r"(eflags));
    __asm__ volatile ("cli");
    g_cur_disegnato = 0;        /* il cursore salvato era nel framebuffer di prima */
    vga_init_grafica(&b);
    if (eflags & 0x200) __asm__ volatile ("sti");

    if (g_fb == (uint8_t *)paging_framebuffer_virt(fisico) && g_fb_w == w &&
        g_fb_h == h && g_fb_pitch == pitch) {
        g_fb_del_driver = 1;
        return 0;
    }
    return -1;
}

/* =============================================================================
 * vga_ripristina_testo — rimette lo schermo, e funziona anche se il server
 * grafico e' morto
 *
 * Gradino 0 punto 4 di DIREZIONE.md. Il pezzo che parla all'hardware sta in
 * kernel/arch/x86/vga_modo3.c — li' c'e' il perche' per esteso; qui c'e' la
 * meta' che riguarda la console.
 *
 * ! UNA STRADA SOLA PER I DUE CASI, ed e' una decisione. Il sistema puo'
 * trovarsi in modo testo (una scheda riprogrammata da qualcuno) oppure dentro
 * una VESA lineare con la console disegnata nel framebuffer. Si potrebbe
 * distinguere e, nel secondo caso, limitarsi a ridisegnare — ma se si e'
 * arrivati qui e' perche' lo stato della scheda NON e' noto, e ridisegnare
 * dentro una modalita' che qualcun altro ha cambiato sotto di noi vuol dire
 * scrivere pixel dove non c'e' piu' niente. Il modo 3 e' l'unico stato che si
 * puo' RAGGIUNGERE senza sapere da dove si parte.
 *
 * ! LA CONSOLE TORNA A 80x25, e le celle di prima non si conservano. Erano
 * disposte per un passo di riga diverso: tenerle vorrebbe dire testo
 * mescolato. Si riparte pulito, come fa vga_init_grafica nel verso opposto —
 * e il log completo resta sulla seriale, che di tutto questo non si accorge.
 * ========================================================================== */
void vga_ripristina_testo(void)
{
    uint32_t n, i;
    uintptr_t eflags;       /* largo come la pila: vale a 32 e a 64 bit */

    vga_logo_fine(0);       /* no framebuffer after this: no logo */

    /* =====================================================================
     * ! DA QUI IN GIU' NON DEVE ENTRARE NESSUNO, e non e' prudenza: e' la
     * differenza fra rimettere il testo e riempire lo schermo di colori.
     *
     * `int 0x80` passa da un TRAP gate (vedi idt.c): durante una syscall gli
     * interrupt restano ACCESI, quindi il timer puo' togliere la CPU proprio
     * qui in mezzo e darla a un altro processo — che magari sta scrivendo
     * sulla console. E in mezzo ci sono due momenti in cui una scrittura
     * fatta da qualcun altro non e' un carattere fuori posto, e' un guasto:
     *
     *   - fra il cambio di modalita' e l'azzeramento di g_fb, chi scrive
     *     disegna PIXEL dentro una memoria video che ormai e' letta come
     *     testo — ottanta colonne di simboli e colori casuali;
     *   - dentro carattere_ricarica(), che apre il solo piano 2 a 0xA0000
     *     per ricopiarci i disegni dei caratteri. Una scrittura a 0xB8000
     *     mentre la maschera dei piani e' quella finisce DENTRO il generatore
     *     di caratteri: da li' in poi ogni lettera e' un disegno diverso.
     *
     * ! E CHI VOLESSE SCRIVERE PROPRIO ADESSO NON E' UN CASO RARO. Uscendo
     * dalla scrivania, `exwin --attendi` sta interrogando il kernel ogni
     * mezzo secondo per sapere se la grafica e' finita, e quando se ne
     * accorge chiama console_switch(), che ridisegna una console intera.
     *
     * ! ONESTA': QUESTA FINESTRA NON SI E' MAI VISTA SBATTERE. I colori
     * casuali dopo l'uscita dalla scrivania — 26 agosto 2026 — venivano da
     * tutt'altro: dal PMM che restituiva all'allocatore le pagine del
     * framebuffer (vedi pmm_init, Passo 1). Questa e' una porta trovata
     * aperta mentre si cercava quella, e chiusa per quello che e': una
     * funzione che riprogramma la scheda non deve poter essere interrotta
     * da chi scrive sulla scheda.
     *
     * Il costo e' qualche millisecondo a interrupt chiusi, una volta per
     * ripristino. Si rimette IF com'era invece di farlo a `sti`: questa
     * funzione la si chiama anche da posti dove era gia' chiuso.
     * ===================================================================== */
    __asm__ volatile ("pushf; pop %0" : "=r"(eflags));
    __asm__ volatile ("cli");

    /* ! A MODE SET BY A DRIVER IS NOT LEFT FOR MODE 3 (0.329, voce 99). nv50.drv
     * and nv40.drv drive the display themselves (the N210's DAC, the C73's
     * CRTC) and the legacy registers don't reach the screen: on the .247 the
     * monitor kept the desktop's last frame, the console went on in 0xB8000
     * where nobody looks, and leaving ExWin looked like a frozen machine.
     * Here the framebuffer IS the known state: wipe it, redraw the consoles. */
    if ((g_fb_del_driver || g_fb_uefi) && g_fb) {
        uint32_t y;

        for (y = 0; y < g_fb_h; y++) {
            uint32_t *r = (uint32_t *)(g_fb + y * g_fb_pitch), x;

            for (x = 0; x < g_fb_pitch / 4; x++) r[x] = 0;
        }
        g_cur_disegnato = 0;
        for (n = 0; n < VGA_N_CONSOLE; n++) {
            Console *c = &g_console[n];

            for (i = 0; i < g_totale; i++)
                c->cella[i] = vga_make_entry(' ', c->colore);
            c->row = 0;
            c->col = 0;
            c->alt_on = 0;
            c->reg_alto = c->reg_basso = 0;
        }
        {
            Console *c = cons(g_visibile);
            riversa_tutto(c);
            cursore_hw(c->cursore_on);
            vga_update_cursor(c);
        }
        if (eflags & (1u << 9)) __asm__ volatile ("sti");
        klog(LOG_INFO, "VGA: console ridisegnata nel framebuffer del driver (%ux%u): "
             "il modo e' suo, la VGA non si tocca", g_fb_w, g_fb_h);
        return;
    }

    /* ! PRIMA SI SMETTE DI CREDERE AL FRAMEBUFFER, POI SI TOCCA LA SCHEDA.
     * L'ordine inverso lasciava una finestra in cui il kernel disegnava
     * ancora pixel su una scheda gia' tornata al testo. Adesso, se anche
     * qualcosa riuscisse a scrivere qui in mezzo, scriverebbe caratteri a
     * 0xB8000 — cioe' la cosa giusta, magari un po' presto: riversa_tutto()
     * qui sotto ridisegna comunque tutto. */
    g_fb       = 0;             /* da qui in poi si scrive a 0xB8000 */
    g_piani    = 0;
    g_fb_pitch = 0;
    g_fb_w     = 0;
    g_fb_h     = 0;
    g_fb_bpp   = 0;
    g_cur_disegnato = 0;

    g_cols   = 80;
    g_righe  = 25;
    g_totale = 80 * 25;

    vga_hw_modo3();

    for (n = 0; n < VGA_N_CONSOLE; n++) {
        Console *c = &g_console[n];

        for (i = 0; i < g_totale; i++)
            c->cella[i] = vga_make_entry(' ', c->colore);
        c->row = 0;
        c->col = 0;
        c->alt_on = 0;
        c->reg_alto = c->reg_basso = 0;
    }

    {
        Console *c = cons(g_visibile);
        riversa_tutto(c);
        cursore_hw(c->cursore_on);
        vga_update_cursor(c);
    }

    if (eflags & (1u << 9)) __asm__ volatile ("sti");

    /* ! IL LOG DOPO AVER RIAPERTO, non prima: klog scrive sulla console e
     * sulla seriale, e la seriale aspetta il registro di trasmissione. Non
     * e' un posto in cui restare a interrupt chiusi quando non serve piu'. */
    klog(LOG_INFO, "VGA: modo testo 80x25 ripristinato senza BIOS");
}

void vga_putchar(char c)
{
    /* Lo specchio seriale segue la console di SISTEMA e non quella
     * visibile: serve ad avere il log di boot completo, e il log di boot
     * è quello che passa di qui. */
    g_console_scrive++;         /* serial and screen in the same order */
    serial_putchar(c);
    putchar_su(SISTEMA, c);
    g_console_scrive--;
}

/* Solo sulla seriale, senza toccare nessuna console: vedi sys_log. */
void vga_solo_seriale(char c)
{
    serial_putchar(c);
}

void vga_putchar_su(uint32_t n, char c)
{
    Console *cs = cons(n);

    g_console_scrive++;
    if (cs == SISTEMA) serial_putchar(c);
    if ((int32_t)n == console_grafica_attuale()) reg_metti(c);
    putchar_su(cs, c);
    g_console_scrive--;
}

void vga_puts(const char *s)
{
    while (*s) vga_putchar(*s++);
}

/* Scrive una stringa a una posizione specifica della console di
 * sistema, senza spostarne il cursore. */
void vga_puts_at(const char *s, uint8_t row, uint8_t col)
{
    Console *c = SISTEMA;

    while (*s && col < g_cols && row < RIGHE_C) {
        uint32_t i = (uint32_t)row * g_cols + col;
        c->cella[i] = vga_make_entry(*s, c->colore);
        riversa_cella(c, i);
        col++;
        s++;
    }
}

void vga_clear(void)          { vga_clear_su(0); }
void vga_setcolor(uint8_t fg, uint8_t bg) { vga_setcolor_su(0, fg, bg); }

void vga_clear_su(uint32_t n)
{
    Console *c = cons(n);
    uint16_t blank = vga_make_entry(' ', c->colore);
    uint32_t i;

    for (i = 0; i < TOTALE_C; i++) c->cella[i] = blank;

    c->row = 0;
    c->col = 0;
    riversa_tutto(c);
    vga_update_cursor(c);
}

void vga_setcolor_su(uint32_t n, uint8_t fg, uint8_t bg)
{
    cons(n)->colore = vga_make_color(fg, bg);
}

void vga_gotoxy(uint8_t row, uint8_t col)
{
    Console *c = SISTEMA;

    if (row >= RIGHE_C) row = (uint8_t)(RIGHE_C - 1);
    if (col >= g_cols) col = g_cols - 1;

    c->row = row;
    c->col = col;
    vga_update_cursor(c);
}

void vga_show_cursor(int on)
{
    SISTEMA->cursore_on = on ? 1 : 0;
    if (g_visibile == 0) cursore_hw(on);
}

uint8_t vga_get_row(void) { return SISTEMA->row; }
uint8_t vga_get_col(void) { return SISTEMA->col; }

/* =============================================================================
 * vga_set_serial_mirror — Accende/spegne la copia su COM1 dell'output
 *
 * Lo specchio seriale esiste per avere il log di boot completo anche
 * dopo lo scroll. Per un programma a schermo intero è invece un danno
 * doppio: il log si riempie di sequenze di controllo illeggibili, e
 * soprattutto ogni carattere costa l'attesa del THR — a 38400 baud sono
 * ~260 µs, che moltiplicati per le 2000 celle di una schermata fanno
 * mezzo secondo di ridisegno. In QEMU non si nota (senza una seriale
 * collegata port_inb torna 0xFF e il THR sembra sempre libero); su
 * hardware reale l'editor sarebbe inusabile.
 *
 * Lo spegne drv_ioctl(TTY_IOCTL_SETRAW) e lo riaccende SETCOOKED.
 * ============================================================================= */
void vga_set_serial_mirror(int on)
{
    serial_mirror = on ? 1 : 0;
}

/* =============================================================================
 * vga_switch_console — Porta in primo piano la console n
 *
 * Il buffer della console che entra viene riversato per intero sulla
 * memoria video, e il cursore hardware prende la posizione e la
 * visibilità che quella console si era tenuta da parte. Chi esce non
 * viene toccato: continua a scrivere nel proprio buffer come se niente
 * fosse, ed è esattamente questo che permette a un programma di
 * restare in vita mentre si lavora altrove.
 *
 * Ritorna 0, o -1 se il numero non esiste.
 * ============================================================================= */
int vga_switch_console(uint32_t n)
{
    Console *c;

    if (n >= VGA_N_CONSOLE) return -1;
    /* Alt+F1..F4 during the logo: the person wants the text. To the
     * desktop's console: the server draws. */
    vga_logo_fine(console_grafica_attuale() != (int32_t)n);
    if (n == g_visibile)    return 0;

    g_visibile = n;
    c = &g_console[n];

    riversa_tutto(c);
    cursore_hw(c->cursore_on);
    vga_update_cursor(c);
    return 0;
}

uint32_t vga_visible_console(void)
{
    return g_visibile;
}

/* =============================================================================
 * Dire a chi sta in ring 3 dov'e' il framebuffer e che forma ha
 *
 * ! SENZA QUESTO, SYS_MMIO_MAP NON BASTA. Quella syscall sa mappare una
 * finestra fisica qualunque, ma l'indirizzo del framebuffer lo conosce solo
 * il kernel — gliel'ha dato Stage 2, che e' l'unico che poteva chiederlo al
 * BIOS. Un server grafico in ring 3 senza questa informazione dovrebbe
 * indovinare un indirizzo fisico, che e' esattamente cio' che il varco dei
 * driver serve a impedire.
 *
 * ! NON DA' ACCESSO A NIENTE: dice dei numeri. Mapparlo resta un privilegio
 * da .drv, e chi non lo e' con questi numeri non ci fa niente.
 * ========================================================================== */
void vga_geometria(uint32_t *colonne, uint32_t *righe, uint32_t *px_w,
                   uint32_t *px_h)
{
    if (colonne) *colonne = g_cols;
    if (righe)   *righe   = RIGHE_C;          /* the bar's line is not the terminal's */

    /* ! I PIXEL SONO QUELLI VERI SOLO IN GRAFICA. In modo testo il framebuffer
     * non c'e' e la misura in pixel di un carattere non e' una cosa che questo
     * file conosca: si rende quella del modo 3 (720x400), che e' cio' che la
     * scheda sta davvero mostrando. */
    if (px_w) *px_w = g_fb ? g_fb_w : (uint32_t)(g_cols * CELLA_W);
    if (px_h) *px_h = g_fb ? g_fb_h : (uint32_t)(g_righe * CELLA_H);
}

/* The modes Stage 2 listed (@RISOLUZIONI): copied at boot, before the low
 * memory they sit in (0xD400) can be handed out. */
static uint8_t  g_modi[VGA_MODI_MAX * 8];
static uint32_t g_modi_n = 0;
static uint8_t  g_scheda[sizeof(VidInfoBoot)];
static int      g_scheda_ok = 0;

void vga_modi_prendi(const BootInfo *info)
{
    const uint8_t *src;
    uint32_t       n, i;

    if (info == NULL || info->modi_addr == 0) return;
    n = info->modi_n;
    if (n > VGA_MODI_MAX) n = VGA_MODI_MAX;
    src = (const uint8_t *)DA_FISICO(info->modi_addr);
    for (i = 0; i < n * 8u; i++) g_modi[i] = src[i];
    g_modi_n = n;

    /* ! THE ADDRESS IS CHECKED BEFORE IT IS FOLLOWED: a Stage 2 older than
     * 22 October 2026 never wrote vid_addr, and the field holds whatever
     * was at 0xC036. Only the one place Stage 2 uses, then the magic. */
    if (info->vid_addr == 0xD600u) {
        const VidInfoBoot *v = (const VidInfoBoot *)DA_FISICO(info->vid_addr);

        if (v->magic == VIDINFO_MAGIC) {
            const uint8_t *s = (const uint8_t *)v;

            for (i = 0; i < sizeof(VidInfoBoot); i++) g_scheda[i] = s[i];
            g_scheda_ok = 1;
        }
    }
}

int vga_scheda_copia(void *dst)
{
    uint8_t *d = (uint8_t *)dst;
    uint32_t i;

    if (!g_scheda_ok) return 0;
    for (i = 0; i < sizeof(VidInfoBoot); i++) d[i] = g_scheda[i];
    return 1;
}

uint32_t vga_modi_n(void) { return g_modi_n; }

void vga_modi_copia(void *dst, uint32_t n)
{
    uint8_t *d = (uint8_t *)dst;
    uint32_t i;

    if (n > g_modi_n) n = g_modi_n;
    for (i = 0; i < n * 8u; i++) d[i] = g_modi[i];
}

/* =============================================================================
 * The boot mode (0.393, voce 184 step A): what Stage 2 left, kept before any
 * driver moves the screen - a driver that stops puts it back on the card and
 * gives the screen back with video_cambia(fisico 0).
 * ============================================================================= */
static uint32_t g_av_fb, g_av_pitch, g_av_w, g_av_h, g_av_bpp;
static paddr_t  g_av_fis;       /* the whole address: g_av_fb is what programs see */
static int      g_av_piani;     /* it was mode 12h: all the rest is zero */

void vga_avvio_ricorda(void)
{
    g_av_piani = g_piani;
    if (g_fb_w == 0 || g_piani) return;     /* text: all zero */
    vga_info_fb(&g_av_fb, &g_av_pitch, &g_av_w, &g_av_h, &g_av_bpp);
    g_av_fis = vga_fb_fisico();
}

void vga_info_avvio(uint32_t *addr, uint32_t *pitch, uint32_t *w, uint32_t *h,
                    uint32_t *bpp)
{
    if (addr)  *addr  = g_av_fb;
    if (pitch) *pitch = g_av_pitch;
    if (w)     *w     = g_av_w;
    if (h)     *h     = g_av_h;
    if (bpp)   *bpp   = g_av_bpp;
}

/* ! A TEXT BOOT GOES BACK TO MODE 3 BY REGISTERS: the driver turned its own
 * mode off first, so the VGA registers reach the screen again */
int vga_rendi_avvio(void)
{
    int r;

    if (g_av_fb == 0) {
        g_fb_del_driver = 0;
        if (g_av_piani && vga_init_piani() == 0) return 0;
        vga_ripristina_testo();
        return 0;
    }
    r = vga_cambia_fb(g_av_fis, g_av_w, g_av_h, g_av_pitch, g_av_bpp);
    g_fb_del_driver = 0;                    /* the boot's own mode again */
    return r;
}

/* the framebuffer's physical address, 0 = text */
paddr_t vga_fb_fisico(void)
{
    if (g_fb == NULL || g_piani) return 0;
    return (paddr_t)((uintptr_t)g_fb - (uintptr_t)paging_framebuffer_virt(0));
}

/* ! THE ADDRESS IS 32 BITS IN THE STRUCT PROGRAMS KNOW. A screen at
 * 0x4000000000 would read 0, "text mode", and the desktop would refuse to
 * start on a perfectly good one: above 4 GB it says VGA_FB_ALTO. Whoever
 * maps the screen uses fb_map, the kernel knows where it is. */
void vga_info_fb(uint32_t *addr, uint32_t *pitch, uint32_t *w, uint32_t *h,
                 uint32_t *bpp)
{
    paddr_t f = vga_fb_fisico();

    if (addr)  *addr  = f == (paddr_t)(uint32_t)f ? (uint32_t)f : VGA_FB_ALTO;
    if (pitch) *pitch = g_piani ? 0 : g_fb_pitch;
    if (w)     *w     = g_piani ? 0 : g_fb_w;
    if (h)     *h     = g_piani ? 0 : g_fb_h;
    if (bpp)   *bpp   = g_piani ? 0 : g_fb_bpp;
}

/* =============================================================================
 * vga_barra — the status bar's line (@EXTASKBAR)
 *
 * n > 0: the bar shows these cells (character | attribute << 8, the first
 * 80 at most; fewer are padded with blanks in the colour of the last one).
 * n == 0: the bar goes and its line is given back to the consoles, blank.
 * A console whose cursor is on the last line when the bar appears is
 * scrolled up once, so that what is being typed is not covered.
 * ============================================================================= */
void vga_barra(const uint16_t *celle, uint32_t n)
{
    uint32_t k, i;
    uint16_t riempi;

    if (n == 0) {
        if (!g_barra_on) return;
        g_barra_on = 0;
        for (k = 0; k < VGA_N_CONSOLE; k++) {
            Console *c = &g_console[k];
            uint16_t blank = vga_make_entry(' ', c->colore);

            for (i = (g_righe - 1) * g_cols; i < g_totale; i++) c->cella[i] = blank;
        }
        riversa_tutto(cons(g_visibile));
        return;
    }
    if (n > BARRA_COL) n = BARRA_COL;
    riempi = (uint16_t)((celle[n - 1] & 0xFF00) | ' ');
    for (k = 0; k < BARRA_COL; k++) g_barra[k] = k < n ? celle[k] : riempi;
    if (!g_barra_on) {
        g_barra_on = 1;
        for (k = 0; k < VGA_N_CONSOLE; k++) {
            Console *c = &g_console[k];

            if (c->row >= RIGHE_C) vga_scroll(c);
            if (c->alt_on && c->alt_row >= RIGHE_C) c->alt_row = (uint8_t)(RIGHE_C - 1);
        }
        riversa_tutto(cons(g_visibile));
        vga_update_cursor(cons(g_visibile));
        return;
    }
    if (e_visibile(cons(g_visibile))) barra_disegna();
}

int vga_barra_accesa(void) { return g_barra_on; }
int vga_a_piani(void)      { return g_piani; }
