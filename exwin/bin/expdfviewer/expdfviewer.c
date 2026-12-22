/* =============================================================================
 * exwin/bin/expdfviewer/expdfviewer.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * ExPdfViewer, the PDF reader of ExWin (voce 188, 21 December 2026: "serve il
 * porting per la lettura dei documenti pdf e expdfviewer un app exwin che
 * permette la lettura dei pdf autonomamente")
 *
 *     expdfviewer [file.pdf [pagina]]
 *
 * THE DRAWING IS POPPLER'S, THE WINDOW IS OURS. Poppler (the [poppler]
 * package, /exos/bin) draws a page with pdftoppm into a PNG under /tmp, and
 * this program shows it with eximg.so, as Immagini shows a picture. pdfinfo
 * gives the pages and their size, pdftotext the words to search. The same
 * split as vlcapri and VLC: a native ExWin program in front of a ported one,
 * so a PDF reads with the fonts, the transparency and the encryption Poppler
 * knows, and nothing of it is written twice.
 *
 *   - Pag giu' / Spazio scroll a screen, and at the bottom go to the next page;
 *     Pag su' / Backspace the other way; Home and Fine the first and the last.
 *   - W fits the width (the default), P the whole page, + and - zoom from 25%
 *     to 400% (100% = 96 points of the screen per inch, the real size).
 *   - Ctrl+G goes to a page, Ctrl+F finds a word (Ctrl+F again / F3: the next
 *     page that has it), Ctrl+O opens, Ctrl+Q closes.
 *   - A PDF with a password asks for it.
 *
 * ! THE NEXT PAGE IS DRAWN WHILE YOU READ THIS ONE: after a page is shown a
 * pdftoppm for the next is started and not waited for. Going on, the PNG is
 * usually already there. One at a time: a new request waits for the old.
 *
 * ! ONLY WHAT IS VISIBLE IS COPIED TO THE SCREEN; the page itself is drawn by
 * Poppler at the size it is shown, never larger: a 400% A4 page is 3300 x
 * 4700 pixels, 62 MB, and that is the ceiling (ZOOM_MAX).
 *
 * ! IT IS PART OF THE poppler PACKAGE, like vlcapri is of vlc: built here
 * (build/expdfviewer, build-64/exwin/bin), put in /exos/bin with its icons
 * by tools/librerie-exos/su-cd.sh, never on the system CD.
 * ============================================================================= */

#include "libc.h"
#include "exwin.h"
#include "exdlg.h"
#include "exinfo.h"
#include "exlib.h"
#include "eximg.h"
#include "kbd_proto.h"

/* +0.001 a ogni modifica: `expdfviewer -version` la stampa. */
#define VERSIONE_APP "0.001"
EX_VERSIONE("expdfviewer", VERSIONE_APP);

#define MENU_H      20
#define BARRA       16
#define STATO_H     20
#define FIN_W       760
#define FIN_H       600
#define SFONDO      0x00505050      /* around the page */
#define MARGINE     8               /* grey around the page */
#define PERC_MAX    512
#define PAGINE_MAX  20000
#define USCITA_MAX  (256 * 1024)    /* what pdfinfo may print */
#define ZOOM_MIN    25
#define ZOOM_MAX    400

enum {
    ID_APRI = 1, ID_ESCI,
    ID_LARGHEZZA, ID_PAGINA, ID_VERA, ID_PIU, ID_MENO,
    ID_SUCC, ID_PREC, ID_PRIMA, ID_ULTIMA, ID_VAI,
    ID_CERCA, ID_ANCORA, ID_PROPRIETA,
    ID_INFO, ID_ISTR,
    ID_BARRA_V = 30, ID_BARRA_O
};

enum { MODO_LARGHEZZA, MODO_PAGINA, MODO_PERC };

static ExWindow g_f, g_menu, g_barra_v, g_barra_o, g_stato;
static int      g_w = FIN_W, g_h = FIN_H;

/* The document. */
static char   g_file[PERC_MAX];
static char   g_password[128];
static int    g_n;                          /* pages, 0 = nothing open */
static unsigned short *g_pw, *g_ph;         /* page sizes in points */
static char   g_titolo[200];
static char   g_info[2048];                 /* pdfinfo, for Proprieta' */

/* The page shown. */
static int    g_cur;                        /* 0-based */
static EximgBitmap g_bm;
static int    g_bm_pagina = -1, g_bm_w;     /* which page and width g_bm holds */
static char   g_errore[300];

static int    g_modo = MODO_LARGHEZZA, g_perc = 100;
static int    g_ox, g_oy;

static unsigned int *g_vista;
static unsigned int  g_vista_cap;

/* The page drawn in advance. */
static int    g_pre_pid = -1, g_pre_pagina = -1, g_pre_w = 0;

/* The search. */
static char  *g_testo;                      /* pdftotext of the whole file */
static unsigned int g_testo_n;
static char   g_cerca[128];

static int    g_tira = 0, g_tx, g_ty, g_tox, g_toy;

static const int ZOOM[] = { 25, 50, 75, 100, 125, 150, 200, 300, 400 };
#define N_ZOOM ((int)(sizeof(ZOOM) / sizeof(ZOOM[0])))

/* =============================================================================
 * POPPLER'S PROGRAMS
 * ============================================================================= */

/* Where a tool of the poppler package is: on the disk, or on the tools CD
 * when the system runs from it. 0 if it is not installed. */
static const char *strumento(const char *nome)
{
    static char p[96];
    static const char *const dove[] = { "/exos/bin/", "/cdrom/exos/bin/" };
    struct stat st;
    int i;

    for (i = 0; i < 2; i++) {
        snprintf(p, sizeof(p), "%s%s", dove[i], nome);
        if (stat(p, &st) == 0) return p;
    }
    return 0;
}

static void manca_poppler(void)
{
    snprintf(g_errore, sizeof(g_errore),
             "Manca Poppler, che disegna le pagine: netupdate -install:poppler");
}

/* Runs argv[0] and collects what it prints (stdout and stderr) in `out`,
 * NUL-terminated. Returns the exit code, or -1 if it did not start. */
static int esegui_leggi(char *const argv[], char *out, unsigned int max)
{
    int p[2], pid, st = 0;
    unsigned int n = 0;
    long r;
    SpawnRedir rd[2];

    out[0] = 0;
    if (pipe(p) < 0) return -1;
    rd[0].fd = 1; rd[0].flags = 0; rd[0].percorso = 0; rd[0].fd_padre = p[1];
    rd[1].fd = 2; rd[1].flags = 0; rd[1].percorso = 0; rd[1].fd_padre = p[1];
    pid = spawn_ex(argv[0], argv, environ, rd, 2);
    close(p[1]);                    /* ! or the read below never sees the end */
    if (pid < 0) { close(p[0]); return -1; }
    for (;;) {
        char scarto[512];
        if (n + 1 < max) r = read(p[0], out + n, max - 1 - n);
        else             r = read(p[0], scarto, sizeof(scarto));   /* drain, or it blocks on a full pipe */
        if (r <= 0) break;
        if (n + 1 < max) n += (unsigned int)r;
    }
    out[n] = 0;
    close(p[0]);
    if (waitpid(pid, &st, 0) < 0) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* The PNG a page is drawn to: one per page and width, so the page drawn in
 * advance and the one shown never collide. */
static void png_di(int pagina, int w, char *out, unsigned int max, int con_estensione)
{
    snprintf(out, max, "/tmp/expdf-%d-%d-%d%s", getpid(), pagina + 1, w, con_estensione ? ".png" : "");
}

/* Starts pdftoppm for `pagina` at `w` pixels of width. Returns its pid. */
static int disegna_avvia(int pagina, int w)
{
    static char a_f[16], a_l[16], a_w[16], a_out[96], a_file[PERC_MAX], a_pw[140];
    char *argv[20];
    const char *pp = strumento("pdftoppm");
    int k = 0;

    if (!pp) return -1;
    snprintf(a_f, sizeof(a_f), "%d", pagina + 1);
    snprintf(a_l, sizeof(a_l), "%d", pagina + 1);
    snprintf(a_w, sizeof(a_w), "%d", w);
    png_di(pagina, w, a_out, sizeof(a_out), 0);
    snprintf(a_file, sizeof(a_file), "%s", g_file);
    argv[k++] = (char *)pp;
    argv[k++] = "-png";
    argv[k++] = "-singlefile";
    argv[k++] = "-f"; argv[k++] = a_f;
    argv[k++] = "-l"; argv[k++] = a_l;
    argv[k++] = "-scale-to-x"; argv[k++] = a_w;
    argv[k++] = "-scale-to-y"; argv[k++] = "-1";
    if (g_password[0]) {
        snprintf(a_pw, sizeof(a_pw), "%s", g_password);
        argv[k++] = "-upw"; argv[k++] = a_pw;
    }
    argv[k++] = a_file;
    argv[k++] = a_out;
    argv[k] = 0;
    {
        SpawnRedir rd[2] = { { 1, O_WRONLY, "/dev/null", 0 }, { 2, O_WRONLY, "/dev/null", 0 } };
        return spawn_ex(pp, argv, environ, rd, 2);
    }
}

static void anticipo_aspetta(void)
{
    int st;
    if (g_pre_pid > 0) waitpid(g_pre_pid, &st, 0);
    g_pre_pid = -1;
}

/* Every PNG of this run, at the end and when another file is opened. */
static void temporanei_via(void)
{
    DirEntry v[LISTDIR_MAX_BATCH];
    char pref[40], p[PERC_MAX];
    int n, i, start = 0;

    anticipo_aspetta();
    g_pre_pagina = -1;
    snprintf(pref, sizeof(pref), "expdf-%d-", getpid());
    while ((n = listdir_from("/tmp", v, LISTDIR_MAX_BATCH, start)) > 0) {
        int tolti = 0;
        for (i = 0; i < n; i++)
            if (!strncmp(v[i].name, pref, strlen(pref))) {
                snprintf(p, sizeof(p), "/tmp/%s", v[i].name);
                if (unlink(p) == 0) tolti++;
            }
        start += n - tolti;
        if (n < LISTDIR_MAX_BATCH) break;
    }
}

/* =============================================================================
 * GEOMETRY
 * ============================================================================= */
static int tela_x(void) { return 0; }
static int tela_y(void) { return MENU_H + 2; }
static int tela_w(void) { int v = g_w - BARRA; return v > 8 ? v : 8; }
static int tela_h(void) { int v = g_h - tela_y() - BARRA - STATO_H; return v > 8 ? v : 8; }

/* The width in pixels the page is drawn at, from the mode. */
static int larghezza_voluta(int pagina)
{
    unsigned int pw = g_pw[pagina] ? g_pw[pagina] : 612, ph = g_ph[pagina] ? g_ph[pagina] : 792;
    unsigned int cw = (unsigned)(tela_w() - 2 * MARGINE), ch = (unsigned)(tela_h() - 2 * MARGINE);
    unsigned int w;

    if (g_modo == MODO_LARGHEZZA) w = cw;
    else if (g_modo == MODO_PAGINA) {
        w = cw;
        if (pw * ch < ph * cw) w = pw * ch / ph;    /* the height decides */
    } else w = pw * 96u * (unsigned)g_perc / (72u * 100u);
    /* ! THE CEILING: ZOOM_MAX of a page of 14 inches, never more. */
    if (w > pw * 96u * ZOOM_MAX / (72u * 100u)) w = pw * 96u * ZOOM_MAX / (72u * 100u);
    if (w > 6000) w = 6000;
    if (w < 64) w = 64;
    return (int)w;
}

/* The zoom in percent of what is shown. */
static int perc_attuale(void)
{
    unsigned int pw;
    if (!g_bm.px || g_bm_pagina < 0) return 100;
    pw = g_pw[g_bm_pagina] ? g_pw[g_bm_pagina] : 612;
    return (int)(g_bm.larghezza * 72u * 100u / (pw * 96u));
}

static int vista_w(void) { return g_bm.px ? (int)g_bm.larghezza + 2 * MARGINE : 0; }
static int vista_h(void) { return g_bm.px ? (int)g_bm.altezza + 2 * MARGINE : 0; }

static void vista_limita(void)
{
    int mx = vista_w() - tela_w(), my = vista_h() - tela_h();
    if (mx < 0) mx = 0;
    if (my < 0) my = 0;
    if (g_ox > mx) g_ox = mx;
    if (g_oy > my) g_oy = my;
    if (g_ox < 0) g_ox = 0;
    if (g_oy < 0) g_oy = 0;
}

static int in_fondo(void) { return g_oy >= vista_h() - tela_h(); }

static void barre_aggiorna(void)
{
    int mx = vista_w() - tela_w(), my = vista_h() - tela_h();
    ex_scroll_set_range(g_barra_o, (unsigned int)(mx > 0 ? mx : 0), (unsigned int)tela_w());
    ex_scroll_set_pos(g_barra_o, (unsigned int)g_ox);
    ex_scroll_set_range(g_barra_v, (unsigned int)(my > 0 ? my : 0), (unsigned int)tela_h());
    ex_scroll_set_pos(g_barra_v, (unsigned int)g_oy);
}

/* =============================================================================
 * DRAWING
 * ============================================================================= */
static void tela_disegna(void)
{
    int cw = tela_w(), ch = tela_h(), X = tela_x(), Y = tela_y();
    int pw, ph, px, py, sx, sy, vw, vh, r;

    if (!g_bm.px) {
        ex_fill_rect(g_f, X, Y, cw, ch, SFONDO);
        ex_draw_text(g_f, X + 16, Y + 16,
                     g_errore[0] ? g_errore : "Nessun documento. Ctrl+O per aprire un PDF.", EX_WHITE);
        return;
    }
    pw = (int)g_bm.larghezza; ph = (int)g_bm.altezza;
    /* The page on the canvas: centred when narrower, else from g_ox. */
    px = vista_w() < cw ? (cw - vista_w()) / 2 + MARGINE : MARGINE - g_ox;
    py = vista_h() < ch ? (ch - vista_h()) / 2 + MARGINE : MARGINE - g_oy;
    sx = px < 0 ? -px : 0;
    sy = py < 0 ? -py : 0;
    if (px < 0) px = 0;
    if (py < 0) py = 0;
    vw = pw - sx; if (vw > cw - px) vw = cw - px;
    vh = ph - sy; if (vh > ch - py) vh = ch - py;
    if (vw <= 0 || vh <= 0) { ex_fill_rect(g_f, X, Y, cw, ch, SFONDO); return; }
    if ((unsigned int)(vw * vh) > g_vista_cap) vh = (int)(g_vista_cap / (unsigned)vw);

    /* the grey around, in four bands: no flash under the page */
    if (py > 0)        ex_fill_rect(g_f, X, Y, cw, py, SFONDO);
    if (py + vh < ch)  ex_fill_rect(g_f, X, Y + py + vh, cw, ch - py - vh, SFONDO);
    if (px > 0)        ex_fill_rect(g_f, X, Y + py, px, vh, SFONDO);
    if (px + vw < cw)  ex_fill_rect(g_f, X + px + vw, Y + py, cw - px - vw, vh, SFONDO);

    for (r = 0; r < vh; r++)
        memcpy(g_vista + (unsigned)r * (unsigned)vw,
               g_bm.px + (unsigned)(sy + r) * (unsigned)pw + (unsigned)sx, (unsigned)vw * 4u);
    ex_pixmap(g_f, X + px, Y + py, vw, vh, g_vista, (unsigned int)vw);
}

static void stato_aggiorna(void)
{
    char t[300];
    const char *n = strrchr(g_file, '/');

    n = n ? n + 1 : g_file;
    if (!g_n) snprintf(t, sizeof(t), "%s", g_file[0] ? n : "");
    else snprintf(t, sizeof(t), "Pagina %d di %d   %d%%%s   %s", g_cur + 1, g_n, perc_attuale(),
                  g_modo == MODO_LARGHEZZA ? " (larghezza)" : g_modo == MODO_PAGINA ? " (pagina intera)" : "",
                  g_titolo[0] ? g_titolo : n);
    ex_set_text(g_stato, t);
}

static void titolo_aggiorna(void)
{
    char t[300];
    const char *n = strrchr(g_file, '/');
    n = n ? n + 1 : g_file;
    if (g_file[0]) snprintf(t, sizeof(t), "ExPdfViewer - %s", g_titolo[0] ? g_titolo : n);
    else snprintf(t, sizeof(t), "ExPdfViewer");
    ex_set_title(g_f, t);
}

static void tutto(void)
{
    vista_limita();
    barre_aggiorna();
    stato_aggiorna();
    ex_default_proc(g_f, EXM_PAINT, 0, 0);
    tela_disegna();
    ex_update(g_f);
}

/* =============================================================================
 * EXIMG
 * ============================================================================= */
static int (*g_carica)(const unsigned char *, unsigned int, EximgBitmap *);
static void (*g_libera)(EximgBitmap *);

static int eximg_pronta(void)
{
    static const char *const dove[] = { "/exwin/lib/eximg.so", "/cdrom/exwin/lib/eximg.so" };
    static int provato = 0;

    if (!provato) {
        const ExLibTesta *t = exlib_apri_fra(dove, (int)(sizeof dove / sizeof dove[0]));
        provato = 1;
        if (t) {
            g_carica = (int (*)(const unsigned char *, unsigned int, EximgBitmap *))exlib_simbolo(t, "eximg_carica");
            g_libera = (void (*)(EximgBitmap *))exlib_simbolo(t, "eximg_libera");
        }
        if (!g_carica || !g_libera) g_carica = 0;
    }
    return g_carica != 0;
}

static int png_carica(const char *p)
{
    int fd, ok;
    long n;
    unsigned char *d;

    fd = open(p, O_RDONLY, 0);
    if (fd < 0) return 0;
    n = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);
    if (n <= 0 || n > 256L * 1024 * 1024) { close(fd); return 0; }
    d = (unsigned char *)malloc((unsigned int)n);
    if (!d) { close(fd); return 0; }
    ok = read(fd, d, (unsigned int)n) == n;
    close(fd);
    if (ok) ok = g_carica(d, (unsigned int)n, &g_bm);
    free(d);
    if (!ok) g_bm.px = 0;
    return ok;
}

/* =============================================================================
 * THE PAGE
 * ============================================================================= */

/* Shows page `i`: the PNG drawn in advance if it is the right one, else drawn
 * now. On failure the canvas says why. */
static int pagina_carica(int i)
{
    char png[96];
    int w = larghezza_voluta(i), pid, st = 0;
    struct stat s;

    if (g_bm.px && g_bm_pagina == i && g_bm_w == w) return 1;
    if (!eximg_pronta()) { snprintf(g_errore, sizeof(g_errore), "Manca /exwin/lib/eximg.so."); return 0; }
    if (g_bm.px) g_libera(&g_bm);
    g_bm.px = 0;
    g_bm_pagina = -1;
    g_errore[0] = 0;
    png_di(i, w, png, sizeof(png), 1);

    if (g_pre_pagina == i && g_pre_w == w) anticipo_aspetta();
    if (stat(png, &s) != 0) {
        anticipo_aspetta();
        ex_set_text(g_stato, "Disegno la pagina...");
        ex_update(g_f);
        pid = disegna_avvia(i, w);
        if (pid < 0) { manca_poppler(); return 0; }
        waitpid(pid, &st, 0);
    }
    if (!png_carica(png)) {
        snprintf(g_errore, sizeof(g_errore), "Poppler non ha disegnato la pagina %d (file guasto, o manca la memoria).", i + 1);
        return 0;
    }
    g_bm_pagina = i;
    g_bm_w = w;
    return 1;
}

/* The next page into /tmp while this one is read. */
static void anticipo_avvia(void)
{
    char png[96];
    struct stat s;
    int n = g_cur + 1, w;

    if (n >= g_n || g_pre_pid > 0) return;
    w = larghezza_voluta(n);
    png_di(n, w, png, sizeof(png), 1);
    if (stat(png, &s) == 0) return;
    g_pre_pid = disegna_avvia(n, w);
    if (g_pre_pid > 0) { g_pre_pagina = n; g_pre_w = w; }
}

/* Goes to page `i`, at its top (or its bottom, from the page after). */
static void vai(int i, int dal_fondo)
{
    if (!g_n) return;
    if (i < 0) i = 0;
    if (i >= g_n) i = g_n - 1;
    g_cur = i;
    pagina_carica(i);
    g_ox = 0;
    g_oy = dal_fondo ? vista_h() : 0;
    tutto();
    anticipo_avvia();
}

/* =============================================================================
 * THE DOCUMENT
 * ============================================================================= */

/* The number after `chiave` at a line start in pdfinfo's output, or -1. */
static long numero_dopo(const char *t, const char *chiave)
{
    const char *p = t;
    size_t l = strlen(chiave);

    while (p && *p) {
        if (!strncmp(p, chiave, l)) {
            long v = 0;
            p += l;
            while (*p == ' ' || *p == '\t') p++;
            if (*p < '0' || *p > '9') return -1;
            while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
            return v;
        }
        p = strchr(p, '\n');
        if (p) p++;
    }
    return -1;
}

/* "Page    3 size: 595.276 x 841.89 pts (A4)": the two sizes, rounded. */
static void misure_leggi(const char *t)
{
    const char *p = t;

    while (p && *p) {
        if (!strncmp(p, "Page ", 5)) {
            const char *q = p + 5;
            long n = 0, w = 0, h = 0;
            while (*q == ' ') q++;
            while (*q >= '0' && *q <= '9') n = n * 10 + (*q++ - '0');
            if (!strncmp(q, " size:", 6)) {
                q += 6;
                while (*q == ' ') q++;
                while (*q >= '0' && *q <= '9') w = w * 10 + (*q++ - '0');
                if (*q == '.') { q++; if (*q >= '5' && *q <= '9') w++; while (*q >= '0' && *q <= '9') q++; }
                while (*q == ' ' || *q == 'x') q++;
                while (*q >= '0' && *q <= '9') h = h * 10 + (*q++ - '0');
                if (*q == '.') { q++; if (*q >= '5' && *q <= '9') h++; }
                if (n >= 1 && n <= g_n && w > 0 && h > 0 && w < 65536 && h < 65536) {
                    g_pw[n - 1] = (unsigned short)w;
                    g_ph[n - 1] = (unsigned short)h;
                }
            } else if (!strncmp(q, " rot:", 5) && n >= 1 && n <= g_n) {
                /* "Page 3 rot: 90": the size above is the unturned one,
                 * pdftoppm draws it turned */
                long r = 0;
                q += 5;
                while (*q == ' ') q++;
                while (*q >= '0' && *q <= '9') r = r * 10 + (*q++ - '0');
                if (r % 180 == 90) {
                    unsigned short t = g_pw[n - 1];
                    g_pw[n - 1] = g_ph[n - 1];
                    g_ph[n - 1] = t;
                }
            }
        }
        p = strchr(p, '\n');
        if (p) p++;
    }
}

/* The value of a "Title:" line, without the padding. */
static void campo_leggi(const char *t, const char *chiave, char *out, unsigned int max)
{
    const char *p = t;
    size_t l = strlen(chiave);

    out[0] = 0;
    while (p && *p) {
        if (!strncmp(p, chiave, l)) {
            unsigned int k = 0;
            p += l;
            while (*p == ' ') p++;
            while (*p && *p != '\n' && k + 1 < max) out[k++] = *p++;
            while (k && (out[k - 1] == ' ' || out[k - 1] == '\r')) k--;
            out[k] = 0;
            return;
        }
        p = strchr(p, '\n');
        if (p) p++;
    }
}

static void documento_chiudi(void)
{
    temporanei_via();
    if (g_bm.px && g_libera) g_libera(&g_bm);
    g_bm.px = 0;
    g_bm_pagina = -1;
    free(g_pw); free(g_ph);
    g_pw = g_ph = 0;
    free(g_testo);
    g_testo = 0;
    g_testo_n = 0;
    g_n = 0;
    g_cur = 0;
    g_titolo[0] = 0;
    g_info[0] = 0;
    g_password[0] = 0;
}

/* Opens `p`. 1 if it is a PDF Poppler reads. */
static int documento_apri(const char *p, int pagina)
{
    static char a_l[16], a_file[PERC_MAX], a_pw[140];
    char *argv[12];
    char *out;
    const char *pi = strumento("pdfinfo");
    long n;
    int k, rc, tentativi = 0;

    documento_chiudi();
    snprintf(g_file, sizeof(g_file), "%s", p);
    g_errore[0] = 0;
    if (!pi) { manca_poppler(); return 0; }
    out = (char *)malloc(USCITA_MAX);
    if (!out) { snprintf(g_errore, sizeof(g_errore), "Non c'e' memoria."); return 0; }
    snprintf(a_file, sizeof(a_file), "%s", p);

    for (;;) {
        k = 0;
        argv[k++] = (char *)pi;
        if (g_password[0]) { snprintf(a_pw, sizeof(a_pw), "%s", g_password); argv[k++] = "-upw"; argv[k++] = a_pw; }
        argv[k++] = a_file;
        argv[k] = 0;
        rc = esegui_leggi(argv, out, USCITA_MAX);
        if (rc != 0 && (strstr(out, "Incorrect password") || strstr(out, "password")) && tentativi < 3) {
            char d[80];
            snprintf(d, sizeof(d), tentativi ? "Password sbagliata. Riprova:" : "Il documento chiede una password:");
            tentativi++;
            g_password[0] = 0;
            if (!ex_dlg_password("ExPdfViewer", d, "Apri", g_password, sizeof(g_password))) {
                snprintf(g_errore, sizeof(g_errore), "Il documento e' protetto da una password.");
                free(out);
                return 0;
            }
            continue;
        }
        break;
    }
    if (rc != 0) {
        char *nl = strchr(out, '\n');
        if (nl) *nl = 0;
        snprintf(g_errore, sizeof(g_errore), "Non si apre: %s", out[0] ? out : "non e' un PDF");
        free(out);
        return 0;
    }
    n = numero_dopo(out, "Pages:");
    if (n <= 0) { snprintf(g_errore, sizeof(g_errore), "Il documento non ha pagine."); free(out); return 0; }
    if (n > PAGINE_MAX) n = PAGINE_MAX;
    g_n = (int)n;
    snprintf(g_info, sizeof(g_info), "%s", out);
    campo_leggi(out, "Title:", g_titolo, sizeof(g_titolo));
    g_pw = (unsigned short *)calloc((unsigned)g_n, sizeof(unsigned short));
    g_ph = (unsigned short *)calloc((unsigned)g_n, sizeof(unsigned short));
    if (!g_pw || !g_ph) { documento_chiudi(); snprintf(g_errore, sizeof(g_errore), "Non c'e' memoria."); free(out); return 0; }

    /* every page's size: pdfinfo -f 1 -l N prints one line per page */
    snprintf(a_l, sizeof(a_l), "%d", g_n);
    k = 0;
    argv[k++] = (char *)pi;
    argv[k++] = "-f"; argv[k++] = "1";
    argv[k++] = "-l"; argv[k++] = a_l;
    if (g_password[0]) { argv[k++] = "-upw"; argv[k++] = a_pw; }
    argv[k++] = a_file;
    argv[k] = 0;
    if (esegui_leggi(argv, out, USCITA_MAX) == 0) misure_leggi(out);
    free(out);

    g_cur = pagina > 0 ? pagina - 1 : 0;
    if (g_cur >= g_n) g_cur = g_n - 1;
    return 1;
}

static void apri_percorso(const char *p, int pagina)
{
    documento_apri(p, pagina);
    g_ox = g_oy = 0;
    titolo_aggiorna();
    if (g_n) vai(g_cur, 0);
    else tutto();
}

/* =============================================================================
 * SEARCH
 * ============================================================================= */
static int testo_pronto(void)
{
    static char a_file[PERC_MAX], a_out[64], a_pw[140];
    char *argv[10];
    const char *pt = strumento("pdftotext");
    int k = 0, pid, st, fd;
    long n;

    if (g_testo) return 1;
    if (!pt) { ex_dlg_avviso("ExPdfViewer", "Manca pdftotext (pacchetto poppler)."); return 0; }
    snprintf(a_file, sizeof(a_file), "%s", g_file);
    snprintf(a_out, sizeof(a_out), "/tmp/expdf-%d-testo.txt", getpid());
    argv[k++] = (char *)pt;
    argv[k++] = "-enc"; argv[k++] = "UTF-8";
    if (g_password[0]) { snprintf(a_pw, sizeof(a_pw), "%s", g_password); argv[k++] = "-upw"; argv[k++] = a_pw; }
    argv[k++] = a_file;
    argv[k++] = a_out;
    argv[k] = 0;
    ex_set_text(g_stato, "Leggo il testo del documento...");
    ex_update(g_f);
    pid = spawn_ex(pt, argv, environ, 0, 0);
    if (pid < 0 || waitpid(pid, &st, 0) < 0) return 0;
    fd = open(a_out, O_RDONLY, 0);
    if (fd < 0) return 0;
    n = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);
    if (n < 0 || n > 512L * 1024 * 1024) { close(fd); return 0; }
    g_testo = (char *)malloc((unsigned int)n + 1);
    if (!g_testo) { close(fd); return 0; }
    g_testo_n = read(fd, g_testo, (unsigned int)n) == n ? (unsigned int)n : 0;
    g_testo[g_testo_n] = 0;
    close(fd);
    unlink(a_out);
    return 1;
}

static int minuscola(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

/* Does page `i` (pdftotext ends every page with \f) contain g_cerca? */
static int pagina_contiene(int i)
{
    unsigned int a = 0, b, k, l = (unsigned int)strlen(g_cerca);
    int p = 0;

    while (p < i && a < g_testo_n) { if (g_testo[a] == '\f') p++; a++; }
    if (p < i) return 0;
    for (b = a; b < g_testo_n && g_testo[b] != '\f'; b++) {}
    for (; a + l <= b; a++) {
        for (k = 0; k < l && minuscola((unsigned char)g_testo[a + k]) == minuscola((unsigned char)g_cerca[k]); k++) {}
        if (k == l) return 1;
    }
    return 0;
}

static void cerca_ancora(void)
{
    int i, j;
    char t[200];

    if (!g_n || !g_cerca[0] || !testo_pronto()) { tutto(); return; }
    for (j = 1; j <= g_n; j++) {
        i = (g_cur + j) % g_n;
        if (pagina_contiene(i)) {
            vai(i, 0);
            snprintf(t, sizeof(t), "\"%s\" a pagina %d di %d (F3: la prossima)", g_cerca, i + 1, g_n);
            ex_set_text(g_stato, t);
            return;
        }
    }
    snprintf(t, sizeof(t), "\"%s\" non c'e' nel documento.", g_cerca);
    ex_dlg_avviso("Cerca", t);
    tutto();
}

static void cerca(void)
{
    if (!g_n) return;
    if (!ex_dlg_chiedi("Cerca", "Parola o frase da cercare:", "Cerca", g_cerca, sizeof(g_cerca))) { tutto(); return; }
    cerca_ancora();
}

/* =============================================================================
 * COMMANDS
 * ============================================================================= */
static void apri(void)
{
    char p[PERC_MAX];
    const char *u = strrchr(g_file, '/');

    if (u) { unsigned int n = (unsigned int)(u - g_file) + 1; if (n >= sizeof(p)) n = sizeof(p) - 1; memcpy(p, g_file, n); p[n] = 0; }
    else { const char *casa = getenv("HOME"); snprintf(p, sizeof(p), "%s/", casa && casa[0] ? casa : ""); }
    if (!ex_dlg_apri(p, sizeof(p))) { tutto(); return; }
    apri_percorso(p, 1);
}

static void vai_a(void)
{
    char v[16], d[64];
    long n = 0;
    const char *q;

    if (!g_n) return;
    snprintf(v, sizeof(v), "%d", g_cur + 1);
    snprintf(d, sizeof(d), "Pagina (da 1 a %d):", g_n);
    if (!ex_dlg_chiedi("Vai alla pagina", d, "Vai", v, sizeof(v))) { tutto(); return; }
    for (q = v; *q == ' '; q++) {}
    while (*q >= '0' && *q <= '9') n = n * 10 + (*q++ - '0');
    if (n < 1 || n > g_n) { ex_dlg_avviso("Vai alla pagina", "Non c'e' una pagina con quel numero."); tutto(); return; }
    vai((int)n - 1, 0);
}

static void modo(int m)
{
    g_modo = m;
    if (!g_n) return;
    temporanei_via();       /* the PNGs at the old width are no use now */
    vai(g_cur, 0);
}

static void zoom_passo(int su)
{
    int ora = perc_attuale(), i, nuovo = ora;

    if (!g_n) return;
    if (su) { nuovo = ZOOM[N_ZOOM - 1]; for (i = 0; i < N_ZOOM; i++) if (ZOOM[i] > ora) { nuovo = ZOOM[i]; break; } }
    else    { nuovo = ZOOM[0];          for (i = N_ZOOM - 1; i >= 0; i--) if (ZOOM[i] < ora) { nuovo = ZOOM[i]; break; } }
    g_perc = nuovo;
    modo(MODO_PERC);
}

static void scorri(int dx, int dy)
{
    g_ox += dx;
    g_oy += dy;
    vista_limita();
    barre_aggiorna();
    tela_disegna();
    ex_update(g_f);
}

/* Pag giu': a screen down, and from the bottom to the next page. */
static void avanti(void)
{
    if (!g_n) return;
    if (in_fondo()) { if (g_cur + 1 < g_n) vai(g_cur + 1, 0); return; }
    scorri(0, tela_h() - 32);
}

static void indietro(void)
{
    if (!g_n) return;
    if (g_oy <= 0) { if (g_cur > 0) vai(g_cur - 1, 1); return; }
    scorri(0, -(tela_h() - 32));
}

static void proprieta(void)
{
    if (!g_n) return;
    ex_dlg_testo("Proprieta' del documento", g_info);
    tutto();
}

static void informazioni(void)
{
    char t[640];
    exinfo_testo(t, sizeof(t), "ExPdfViewer", VERSIONE_APP,
                 "Il lettore di PDF di ExWin. Le pagine le disegna Poppler "
                 "(pdftoppm, pdfinfo, pdftotext del pacchetto poppler).");
    ex_dlg_avviso("Informazioni su", t);
}

static void istruzioni(void)
{
    ex_dlg_testo("Istruzioni di ExPdfViewer",
        "LEGGERE\n"
        "  Pag giu' o Spazio: una schermata avanti; in fondo alla pagina, la\n"
        "  successiva. Pag su' o Backspace: indietro. Home e Fine: la prima e\n"
        "  l'ultima pagina. Le frecce, la rotella e il mouse (tirando) spostano\n"
        "  la vista; a sinistra e a destra, senza niente da spostare, cambiano\n"
        "  pagina. Ctrl+G: vai a una pagina.\n"
        "\n"
        "LA GRANDEZZA\n"
        "  W: la pagina larga quanto la finestra (di solito). P: la pagina\n"
        "  intera. 1: grandezza vera (100%). + e -: dal 25% al 400%.\n"
        "\n"
        "CERCARE\n"
        "  Ctrl+F: una parola o una frase, senza badare alle maiuscole; F3: la\n"
        "  prossima pagina che la contiene.\n"
        "\n"
        "Ctrl+O apre un PDF, Ctrl+I le proprieta' del documento, Ctrl+Q esce.\n"
        "Dal file manager ci si arriva col doppio clic su un .pdf.\n"
        "Le pagine le disegna Poppler: senza il pacchetto poppler\n"
        "(netupdate -install:poppler) non si legge niente.\n");
}

/* =============================================================================
 * THE WINDOW
 * ============================================================================= */
static void disponi(void)
{
    ex_move(g_barra_v, tela_x() + tela_w(), tela_y());
    ex_resize(g_barra_v, BARRA, tela_h());
    ex_move(g_barra_o, tela_x(), tela_y() + tela_h());
    ex_resize(g_barra_o, tela_w(), BARRA);
    ex_move(g_stato, 6, g_h - STATO_H + 2);
    ex_resize(g_stato, g_w - 12, 16);
}

static int tasto(unsigned int wp)
{
    unsigned int c = wp & KBD_KEY_MASK;

    if (wp & KBD_MOD_CTRL) {
        switch (c | 32) {
        case 'o': apri(); return 1;
        case 'g': vai_a(); return 1;
        case 'f': if (g_cerca[0] && g_testo) cerca_ancora(); else cerca(); return 1;
        case 'i': proprieta(); return 1;
        case 'q': ex_quit(0); return 1;
        }
        if (c == KBD_K_HOME) { vai(0, 0); return 1; }
        if (c == KBD_K_END)  { vai(g_n - 1, 0); return 1; }
        return 0;
    }
    if (wp & KBD_MOD_ALT) return 0;
    switch (c) {
    case KBD_K_PGDN: case ' ':  avanti(); return 1;
    case KBD_K_PGUP: case '\b': indietro(); return 1;
    case KBD_K_HOME: vai(0, 0); return 1;
    case KBD_K_END:  vai(g_n - 1, 0); return 1;
    case KBD_K_F(3): cerca_ancora(); return 1;
    case 'w': case 'W': modo(MODO_LARGHEZZA); return 1;
    case 'p': case 'P': modo(MODO_PAGINA); return 1;
    case '1':        g_perc = 100; modo(MODO_PERC); return 1;
    case '+': case '=': zoom_passo(1); return 1;
    case '-':        zoom_passo(0); return 1;
    case KBD_K_UP:   if (g_oy <= 0 && g_cur > 0) vai(g_cur - 1, 1); else scorri(0, -48); return 1;
    case KBD_K_DOWN: if (in_fondo() && g_cur + 1 < g_n) vai(g_cur + 1, 0); else scorri(0, 48); return 1;
    case KBD_K_LEFT:
        if (vista_w() <= tela_w()) vai(g_cur - 1, 0); else scorri(-48, 0);
        return 1;
    case KBD_K_RIGHT:
        if (vista_w() <= tela_w()) { if (g_cur + 1 < g_n) vai(g_cur + 1, 0); } else scorri(48, 0);
        return 1;
    }
    return 0;
}

static long proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_CLOSE:
        ex_quit(0);
        return 0;

    case EXM_PAINT:
        ex_default_proc(f, msg, wp, lp);
        tela_disegna();
        ex_update(f);
        return 0;

    case EXM_SIZE: {
        int prima = g_n ? larghezza_voluta(g_cur) : 0;
        g_w = EX_X(lp);
        g_h = EX_Y(lp);
        ex_default_proc(f, msg, wp, lp);
        disponi();
        /* the window changed: a fitted page is drawn again at the new size */
        if (g_n && g_modo != MODO_PERC && larghezza_voluta(g_cur) != prima) { temporanei_via(); pagina_carica(g_cur); anticipo_avvia(); }
        tutto();
        return 0;
    }

    case EXM_WHEEL: {
        int tacche = (int)wp;
        if (tacche > 0 && in_fondo() && g_cur + 1 < g_n) { vai(g_cur + 1, 0); return 0; }
        if (tacche < 0 && g_oy <= 0 && g_cur > 0) { vai(g_cur - 1, 1); return 0; }
        scorri(0, tacche * 60);
        return 0;
    }

    case EXM_MOUSE_DOWN:
        g_tira = 1;
        g_tx = EX_X(lp); g_ty = EX_Y(lp);
        g_tox = g_ox; g_toy = g_oy;
        return 0;

    case EXM_MOUSE_MOVE:
        if (g_tira) {
            g_ox = g_tox - (EX_X(lp) - g_tx);
            g_oy = g_toy - (EX_Y(lp) - g_ty);
            scorri(0, 0);
        }
        return 0;

    case EXM_MOUSE_UP:
        g_tira = 0;
        return 0;

    case EXM_DOUBLE_CLICK:
        modo(g_modo == MODO_LARGHEZZA ? MODO_PAGINA : MODO_LARGHEZZA);
        return 0;

    case EXM_COMMAND:
        switch (wp) {
        case ID_APRI:       apri(); break;
        case ID_ESCI:       ex_quit(0); break;
        case ID_LARGHEZZA:  modo(MODO_LARGHEZZA); break;
        case ID_PAGINA:     modo(MODO_PAGINA); break;
        case ID_VERA:       g_perc = 100; modo(MODO_PERC); break;
        case ID_PIU:        zoom_passo(1); break;
        case ID_MENO:       zoom_passo(0); break;
        case ID_SUCC:       vai(g_cur + 1, 0); break;
        case ID_PREC:       vai(g_cur - 1, 0); break;
        case ID_PRIMA:      vai(0, 0); break;
        case ID_ULTIMA:     vai(g_n - 1, 0); break;
        case ID_VAI:        vai_a(); break;
        case ID_CERCA:      cerca(); break;
        case ID_ANCORA:     cerca_ancora(); break;
        case ID_PROPRIETA:  proprieta(); break;
        case ID_INFO:       informazioni(); tutto(); break;
        case ID_ISTR:       istruzioni(); tutto(); break;
        case ID_BARRA_O:    g_ox = (int)lp; scorri(0, 0); break;
        case ID_BARRA_V:    g_oy = (int)lp; scorri(0, 0); break;
        }
        ex_clear_focus(g_f);
        return 0;

    case EXM_KEY:
        if (tasto(wp)) return 0;
        break;
    }
    return ex_default_proc(f, msg, wp, lp);
}

int main(int argc, char **argv)
{
    ExMsg m;
    unsigned int sw = 0, sh = 0;
    int pagina = 1;

    ex_screen_size(&sw, &sh);
    if (sw && (int)sw < g_w + 40) g_w = (int)sw - 40;
    if (sh && (int)sh < g_h + 60) g_h = (int)sh - 60;

    g_f = ex_create("window", "ExPdfViewer", EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_RESIZABLE,
                    EX_AUTO, EX_AUTO, g_w, g_h, 0, 0, proc);
    if (!g_f) {
        printf("expdfviewer: il server a finestre non risponde.\n");
        printf("             Avvialo con:  exwin\n");
        return 1;
    }
    g_vista_cap = (sw && sh) ? sw * sh : 1024u * 768u;
    g_vista = (unsigned int *)malloc(g_vista_cap * 4);
    if (!g_vista) g_vista_cap = 0;

    g_menu = ex_menu_bar(g_f);
    ex_menu_add_item(g_menu, "File", "Apri...\tCtrl+O", ID_APRI);
    ex_menu_add_item(g_menu, "File", "Proprieta'\tCtrl+I", ID_PROPRIETA);
    ex_menu_add_item(g_menu, "File", "-", 0);
    ex_menu_add_item(g_menu, "File", "Esci\tCtrl+Q", ID_ESCI);
    ex_menu_add_item(g_menu, "Vista", "Larghezza della finestra\tW", ID_LARGHEZZA);
    ex_menu_add_item(g_menu, "Vista", "Pagina intera\tP", ID_PAGINA);
    ex_menu_add_item(g_menu, "Vista", "Grandezza vera\t1", ID_VERA);
    ex_menu_add_item(g_menu, "Vista", "Ingrandisci\t+", ID_PIU);
    ex_menu_add_item(g_menu, "Vista", "Rimpicciolisci\t-", ID_MENO);
    ex_menu_add_item(g_menu, "Vai", "Pagina successiva", ID_SUCC);
    ex_menu_add_item(g_menu, "Vai", "Pagina precedente", ID_PREC);
    ex_menu_add_item(g_menu, "Vai", "Prima pagina\tHome", ID_PRIMA);
    ex_menu_add_item(g_menu, "Vai", "Ultima pagina\tFine", ID_ULTIMA);
    ex_menu_add_item(g_menu, "Vai", "Vai alla pagina...\tCtrl+G", ID_VAI);
    ex_menu_add_item(g_menu, "Cerca", "Cerca...\tCtrl+F", ID_CERCA);
    ex_menu_add_item(g_menu, "Cerca", "Trova ancora\tF3", ID_ANCORA);
    ex_menu_add_item(g_menu, "Info", "Informazioni su", ID_INFO);
    ex_menu_add_item(g_menu, "Info", "Istruzioni", ID_ISTR);

    g_barra_v = ex_create("scrollbar", "", EX_CHILD, tela_w(), tela_y(), BARRA, tela_h(), g_f, ID_BARRA_V, 0);
    g_barra_o = ex_create("scrollbar", "", EX_CHILD, 0, tela_y() + tela_h(), tela_w(), BARRA, g_f, ID_BARRA_O, 0);
    g_stato = ex_create("label", "", EX_CHILD, 6, g_h - STATO_H + 2, g_w - 12, 16, g_f, 0, 0);

    disponi();
    titolo_aggiorna();
    ex_clear_focus(g_f);
    tutto();

    if (argc > 2) { const char *q = argv[2]; pagina = 0; while (*q >= '0' && *q <= '9') pagina = pagina * 10 + (*q++ - '0'); }
    if (argc > 1 && argv[1][0] != '-') apri_percorso(argv[1], pagina);
    else if (!strumento("pdftoppm")) { manca_poppler(); tutto(); }

    while (ex_get_message(&m)) ex_dispatch(&m);
    documento_chiudi();
    return 0;
}
