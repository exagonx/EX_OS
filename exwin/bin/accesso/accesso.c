/* =============================================================================
 * exwin/bin/accesso/accesso.c - the graphical login (voce 150)
 * EX-OS - Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * The user, 3 December 2026: with logo = 1 "in automatico il login avverra'
 * in ambito grafico exwin con una finestra dove chiede username e password".
 *
 * login (console 0, root) runs /boot/avvio.sh and then this program, when
 * kernel.cfg says logo = 1 and the screen is in graphics. One round:
 *
 *   1  a wserver of root on the last console, with -resta: when it ends the
 *      screen stays in graphics (from text it could not come back);
 *   2  the login screen on it: the logo of /boot/logo.exl (the same file the
 *      kernel drew), Utente, Password, Accedi; Riga di comando, Riavvia,
 *      Spegni;
 *   3  the password checked as login does (exuser_verifica, /boot/ombra);
 *   4  root's server is closed, and the SESSION starts AS THE USER: its own
 *      wserver (each user has a server of its own, <uid>:wserver, see
 *      win_proto.h) and pm, exactly the desktop that `exwin` gives; the
 *      home is made as login makes it;
 *   5  when that server ends (Esci) the round starts again: this program
 *      execs itself, so the toolkit starts clean.
 *
 * ! IT STAYS ROOT, THE SESSION DOES NOT: spawn_utente, as login (from root
 * one cannot come back up, and the next login needs /boot/ombra).
 *
 * Exit codes for login: 1 = the person chose the command line; 2 = it
 * cannot (no server, no graphics...): login brings the text back.
 * ============================================================================= */
#include "libc.h"
#include "exwin.h"
#include "exuser.h"

/* +0.001 a ogni modifica: `accesso -version` la stampa. */
#define VERSIONE_APP "0.002"   /* 0.002: no white flash at a repaint (the .253) */
EX_VERSIONE("accesso", VERSIONE_APP);

#define FONDO        0x00060A18     /* the night blue of the logo */
#define TESTO_DEBOLE 0x0090A8D0

#define ID_NOME     1
#define ID_PASS     2
#define ID_ACCEDI   3
#define ID_TESTO    4
#define ID_RIAVVIA  5
#define ID_SPEGNI   6

#define FATTO_NIENTE  0
#define FATTO_DENTRO  1
#define FATTO_RIAVVIA 2
#define FATTO_SPEGNI  3
#define FATTO_TESTO   4

static ExWindow      g_f, g_nome, g_pass;
static ExWindow      g_ctl[6];      /* the controls, redrawn by the paint */
static int           g_n_ctl;
static unsigned int  g_sw, g_sh;
static unsigned int *g_logo = 0;        /* scaled, g_lw x g_lh */
static int           g_lw, g_lh;
static int           g_fatto = FATTO_NIENTE;
static char          g_stato[96] = "";
static char          g_utente[64];
static unsigned int  g_uid, g_gid;

static const char *trova(const char *a, const char *b)
{
    if (access(a, X_OK) == 0) return a;
    if (b && access(b, X_OK) == 0) return b;
    return 0;
}

/* -----------------------------------------------------------------------------
 * The logo: /boot/logo.exl (tools/logo-exl.py, the kernel's vga.c reads the
 * same). Palette + one EXLZ block of indices; here reduced with a box filter
 * to about 40% of the screen's height.
 * --------------------------------------------------------------------------- */
static unsigned int le32(const unsigned char *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) |
           ((unsigned int)p[3] << 24);
}

/* One LZ4 block (the documented block format). Bytes written, -1 if broken. */
static int lz4_blocco(const unsigned char *s, unsigned int n, unsigned char *d, unsigned int cap)
{
    const unsigned char *ip = s, *ie = s + n;
    unsigned char       *op = d, *oe = d + cap;

    for (;;) {
        unsigned int tok, lit, len, off, b;

        if (ip >= ie) return -1;
        tok = *ip++;
        lit = tok >> 4;
        if (lit == 15) do { if (ip >= ie) return -1; b = *ip++; lit += b; } while (b == 255);
        if ((unsigned int)(ie - ip) < lit || (unsigned int)(oe - op) < lit) return -1;
        memcpy(op, ip, lit); op += lit; ip += lit;
        if (ip == ie) return (int)(op - d);          /* the last sequence */
        if (ie - ip < 2) return -1;
        off = (unsigned int)ip[0] | ((unsigned int)ip[1] << 8); ip += 2;
        if (off == 0 || off > (unsigned int)(op - d)) return -1;
        len = tok & 15;
        if (len == 15) do { if (ip >= ie) return -1; b = *ip++; len += b; } while (b == 255);
        len += 4;
        if ((unsigned int)(oe - op) < len) return -1;
        while (len--) { *op = *(op - off); op++; }
    }
}

static void logo_carica(void)
{
    FILE          *fp = fopen("/boot/logo.exl", "rb");
    unsigned char *d = 0, *ix = 0;
    long           n;
    unsigned int   w, h, nc, orig, comp, tav[256], i, x, y;
    const unsigned char *z;

    if (!fp) return;
    fseek(fp, 0, SEEK_END); n = ftell(fp); fseek(fp, 0, SEEK_SET);
    if (n < 40 || n > (4L << 20) || (d = malloc((size_t)n)) == 0 ||
        fread(d, 1, (size_t)n, fp) != (size_t)n) goto fine;
    if (memcmp(d, "EXLOGO1", 8) != 0) goto fine;
    w = d[8] | (d[9] << 8); h = d[10] | (d[11] << 8); nc = d[16] | (d[17] << 8);
    if (!w || !h || !nc || nc > 256 || (long)(24 + nc * 3 + 16) > n) goto fine;
    z = d + 24 + nc * 3;
    if (memcmp(z, "EXLZ", 4) != 0) goto fine;
    orig = le32(z + 4); comp = le32(z + 8);
    if (orig != w * h || (long)comp > n - (long)(z + 16 - d) || (ix = malloc(orig)) == 0) goto fine;
    if (lz4_blocco(z + 16, comp, ix, orig) != (int)orig) goto fine;
    for (i = 0; i < nc; i++) tav[i] = ((unsigned int)d[24 + i * 3] << 16) | (d[25 + i * 3] << 8) | d[26 + i * 3];

    g_lh = (int)(g_sh * 40 / 100);
    if (g_lh > (int)h) g_lh = (int)h;
    g_lw = (int)(w * (unsigned int)g_lh / h);
    if (g_lw < 1 || g_lh < 1 || (g_logo = malloc((size_t)g_lw * (size_t)g_lh * 4)) == 0) goto fine;
    for (y = 0; y < (unsigned int)g_lh; y++) {
        unsigned int sy0 = y * h / (unsigned int)g_lh, sy1 = (y + 1) * h / (unsigned int)g_lh;

        if (sy1 <= sy0) sy1 = sy0 + 1;
        for (x = 0; x < (unsigned int)g_lw; x++) {
            unsigned int sx0 = x * w / (unsigned int)g_lw, sx1 = (x + 1) * w / (unsigned int)g_lw;
            unsigned int r = 0, g = 0, b = 0, k = 0, j, c;

            if (sx1 <= sx0) sx1 = sx0 + 1;
            for (j = sy0; j < sy1; j++)
                for (i = sx0; i < sx1; i++) {
                    c = tav[ix[j * w + i]];
                    r += c >> 16; g += (c >> 8) & 0xFF; b += c & 0xFF; k++;
                }
            g_logo[y * (unsigned int)g_lw + x] = ((r / k) << 16) | ((g / k) << 8) | (b / k);
        }
    }
fine:
    free(ix);
    free(d);
    fclose(fp);
}

/* -----------------------------------------------------------------------------
 * The screen: night blue, the logo, under it a card with everything.
 *
 * ! THE CONTROLS ARE IN A CARD, NOT ON THE BLUE: the window's own painting
 * covers it with the theme's panel colour and draws the controls on it; the
 * blue is laid around the card afterwards, never over a control.
 * --------------------------------------------------------------------------- */
#define CARTA_W 380
#define CARTA_H 176

static int g_cx, g_cy;      /* the card's corner */

static void prova_accesso(void)
{
    const char *nome = ex_get_text(g_nome), *pass = ex_get_text(g_pass);

    if (!nome || !nome[0]) {
        snprintf(g_stato, sizeof(g_stato), "Scrivi il nome dell'utente.");
        ex_set_focus(g_nome);
        return;
    }
    if (exuser_verifica(0, nome, pass ? pass : "", &g_uid, &g_gid)) {
        snprintf(g_utente, sizeof(g_utente), "%s", nome);
        g_fatto = FATTO_DENTRO;
        return;
    }
    /* ! THE SAME ANSWER FOR BOTH CASES, and the same pause, as login: a
     * name that does not exist must not be told apart from a wrong password */
    snprintf(g_stato, sizeof(g_stato), "Accesso non riuscito.");
    ex_set_text(g_pass, "");
    sleep(2);
    ex_set_focus(g_pass);
}

static long proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_COMMAND:
        if (wp == ID_ACCEDI)  { prova_accesso(); proc(f, EXM_PAINT, 0, 0); return 0; }
        if (wp == ID_TESTO)   { g_fatto = FATTO_TESTO;   return 0; }
        if (wp == ID_RIAVVIA) { g_fatto = FATTO_RIAVVIA; return 0; }
        if (wp == ID_SPEGNI)  { g_fatto = FATTO_SPEGNI;  return 0; }
        return 0;

    case EXM_KEY:
        /* Invio in a box: in the name it goes to the password, in the
         * password it logs in (a text box leaves Invio to its window) */
        if ((wp & 0xFFFF) == '\r' || (wp & 0xFFFF) == '\n') {
            const char *pass = ex_get_text(g_pass), *nome = ex_get_text(g_nome);

            if (nome && nome[0] && !(pass && pass[0])) ex_set_focus(g_pass);
            else prova_accesso();
            proc(f, EXM_PAINT, 0, 0);
        }
        return 0;

    case EXM_CLOSE:
        return 0;           /* nobody closes the login screen */

    case EXM_PAINT: {
        int sw = (int)g_sw, sh = (int)g_sh;

        int i;

        /* ! NOT ex_default_proc (0.002, the user on the .253: "lampi bianchi
         * che appaiono sporadicamente"): it paints the whole window in the
         * theme's light background and SENDS it (ex_update) before the night
         * blue goes on - this window is the whole screen, so every repaint
         * the server asked for was a white flash. The night blue first, the
         * controls into the same buffer, one ex_update at the end. */
        ex_fill_rect(f, 0, 0, sw, sh, FONDO);
        if (g_logo) ex_pixmap(f, (sw - g_lw) / 2, g_cy - g_lh - 20, g_lw, g_lh, g_logo, (unsigned int)g_lw);
        ex_draw_raised(f, g_cx, g_cy, CARTA_W, CARTA_H);
        ex_draw_text(f, g_cx + 20, g_cy + 20, "Utente", ex_tema_colore(EX_TC_TESTO));
        ex_draw_text(f, g_cx + 20, g_cy + 56, "Password", ex_tema_colore(EX_TC_TESTO));
        if (g_stato[0]) ex_draw_text(f, g_cx + 20, g_cy + 96, g_stato, 0x00B02020);
        ex_draw_text(f, 16, sh - 24, "EX-OS - Extensible Operating System", TESTO_DEBOLE);
        for (i = 0; i < g_n_ctl; i++) ex_redraw(g_ctl[i]);
        ex_update(f);
        return 0;
    }

    default:
        return ex_default_proc(f, msg, wp, lp);
    }
}

static int schermata(void)
{
    ExMsg m;
    int   alto;

    logo_carica();
    alto = (g_logo ? g_lh + 20 : 0) + CARTA_H;
    g_cx = ((int)g_sw - CARTA_W) / 2;
    g_cy = ((int)g_sh - alto) / 2 + (g_logo ? g_lh + 20 : 0);

    /* ! NOT EX_BACKGROUND: the server never gives the keys to the
     * background (it is the desktop's), and here the name is typed. A plain
     * window with no frame, as big as the screen, alone on it. */
    g_f = ex_create("window", "", 0, 0, 0, (int)g_sw, (int)g_sh, 0, 0, proc);
    if (!g_f) return FATTO_NIENTE;
    g_nome = ex_create("textbox", "", EX_CHILD, g_cx + 110, g_cy + 16, 250, 24, g_f, ID_NOME, 0);
    g_pass = ex_create("textbox", "", EX_CHILD | EX_PASSWORD, g_cx + 110, g_cy + 52, 250, 24,
                       g_f, ID_PASS, 0);
    g_n_ctl = 0;
    g_ctl[g_n_ctl++] = g_nome;
    g_ctl[g_n_ctl++] = g_pass;
    g_ctl[g_n_ctl++] = ex_create("button", "Accedi", EX_CHILD, g_cx + CARTA_W - 120, g_cy + 90, 100, 26, g_f, ID_ACCEDI, 0);
    g_ctl[g_n_ctl++] = ex_create("button", "Riga di comando", EX_CHILD, g_cx + 20, g_cy + 136, 136, 26, g_f, ID_TESTO, 0);
    g_ctl[g_n_ctl++] = ex_create("button", "Riavvia", EX_CHILD, g_cx + 166, g_cy + 136, 92, 26, g_f, ID_RIAVVIA, 0);
    g_ctl[g_n_ctl++] = ex_create("button", "Spegni", EX_CHILD, g_cx + 268, g_cy + 136, 92, 26, g_f, ID_SPEGNI, 0);
    ex_set_focus(g_nome);
    proc(g_f, EXM_PAINT, 0, 0);

    while (g_fatto == FATTO_NIENTE && ex_get_message(&m)) ex_dispatch(&m);
    return g_fatto;
}

/* -----------------------------------------------------------------------------
 * The servers and the session
 * --------------------------------------------------------------------------- */
static int avvia_server(const char *server, const char *c_arg, unsigned int uid, unsigned int gid)
{
    char *sv[7];

    sv[0] = (char *)server; sv[1] = "-c"; sv[2] = (char *)c_arg;
    sv[3] = "-t"; sv[4] = "-resta"; sv[5] = 0;
    return uid == 0 ? spawn_ex(sv[0], sv, environ, 0, 0)
                    : spawn_utente(sv[0], sv, environ, uid, gid);
}

/* ! THE SERVER IS FOLLOWED BY ITS NAME, NOT BY THE PID spawn GAVE: with
 * -c N wserver is born again on console N and the first process ends at
 * once (wserver.c, "riparto sulla console"). Waiting for that pid, the
 * session ended as it began and the login screen's server was still alive
 * while the user's started. ipc_lookup gives the pid that holds the name. */
static void nome_server(unsigned int uid, char *nome, size_t max)
{
    if (uid == 0) snprintf(nome, max, "wserver");
    else          snprintf(nome, max, "%u:wserver", uid);
}

/* The server of uid, registered: up to ten seconds. Its real pid, or 0. */
static int aspetta_server(unsigned int uid, int pid)
{
    char nome[32];
    int  giri, st, vero, morto = 0;

    nome_server(uid, nome, sizeof(nome));
    for (giri = 0; giri < 100; giri++) {
        if ((vero = ipc_lookup(nome)) > 0) {
            if (!morto) waitpid(pid, &st, WNOHANG);     /* the one that moved */
            return vero;
        }
        if (!morto && waitpid(pid, &st, WNOHANG) == pid) morto = 1;   /* moved, or died */
        usleep(100000);
    }
    return 0;
}

/* Until the name is gone (Esci, or WIN_MSG_SPEGNI). limite_ds > 0: that many
 * tenths of a second, then it is ended. */
static void aspetta_fine(unsigned int uid, int vero, int limite_ds)
{
    char nome[32];
    int  giri;

    nome_server(uid, nome, sizeof(nome));
    for (giri = 0; limite_ds <= 0 || giri < limite_ds; giri++) {
        if (ipc_lookup(nome) != vero) return;
        usleep(limite_ds > 0 ? 100000 : 250000);
    }
    if (vero > 0) kill(vero, 9);
    for (giri = 0; giri < 20 && ipc_lookup(nome) == vero; giri++) usleep(100000);
}

static void sessione(const char *server, const char *pm, const char *c_arg, unsigned int con)
{
    char  casa[160], *pv[2];
    int   srv, p, st, vero;

    /* the home, as login makes it: from root, then handed over, 0700 */
    if (g_uid == 0) snprintf(casa, sizeof(casa), "/root");
    else            snprintf(casa, sizeof(casa), "/home/%s", g_utente);
    if (mkdir(casa, 0700) == 0) {
        chmod(casa, 0700);
        if (g_uid != 0) chown(casa, g_uid, g_gid);
    }
    setenv("USER", g_utente, 1);
    setenv("LOGNAME", g_utente, 1);
    setenv("HOME", casa, 1);
    setenv("EXOS_LOGIN", "1", 1);       /* the shell does not redo avvio.sh */
    setenv("EXOS_ACCESSO", "1", 1);
    if (chdir(casa) != 0) chdir("/");

    /* ! NOT THE LOGIN SCREEN'S SERVER: this process's toolkit wrote its name
     * in EXWIN_SERVER (exwin.so 0.040), and pm inherited it - "PID 30 (uid
     * 1000) non puo' scrivere a PID 27", pm without a server */
    unsetenv("EXWIN_SERVER");

    console_utente(1, g_uid);           /* keyboard, mouse, audio: the user's */
    srv = avvia_server(server, c_arg, g_uid, g_gid);
    vero = srv >= 0 ? aspetta_server(g_uid, srv) : 0;
    if (!vero) {
        printf("accesso: il server grafico di %s non parte\n", g_utente);
        console_utente(2, 0);
        return;
    }
    console_switch(con);
    pv[0] = (char *)pm; pv[1] = 0;
    p = spawn_utente(pv[0], pv, environ, g_uid, g_gid);
    aspetta_fine(g_uid, vero, 0);       /* Esci: the session's server ends */
    if (p >= 0 && waitpid(p, &st, WNOHANG) != p) {
        usleep(500000);
        if (waitpid(p, &st, WNOHANG) != p) { kill(p, 9); waitpid(p, &st, 0); }
    }
    console_utente(2, 0);
    if (chdir("/") != 0) { }
}

int main(int argc, char **argv)
{
    const char *server, *pm;
    ConsoleInfo ci;
    VideoInfo   v;
    char        c_arg[8];
    int         srv, esito, vero;

    (void)argc;
    if (getuid() != 0) {
        printf("accesso: lo avvia login, da root\n");
        return 2;
    }
    server = trova("/exwin/bin/wserver", "/cdrom/exwin/bin/wserver");
    pm     = trova("/exwin/bin/pm", "/cdrom/exwin/bin/pm");
    if (!server || !pm) { printf("accesso: manca wserver o pm\n"); return 2; }
    if (video_info(&v) != 0 || v.larghezza == 0) { printf("accesso: lo schermo e' in testo\n"); return 2; }
    if (console_info(&ci) != 0 || ci.totale < 2) return 2;
    snprintf(c_arg, sizeof(c_arg), "%u", ci.totale - 1);
    setenv("LANG", "C.UTF-8", 0);

    srv = avvia_server(server, c_arg, 0, 0);
    vero = srv >= 0 ? aspetta_server(0, srv) : 0;
    if (!vero) {
        printf("accesso: il server grafico non parte\n");
        return 2;
    }
    console_switch(ci.totale - 1);
    avvio_logo(LOGO_AVANZA, 1000);

    ex_screen_size(&g_sw, &g_sh);
    printf("accesso: la finestra dell'accesso (%ux%u)\n", g_sw, g_sh);
    esito = g_sw ? schermata() : FATTO_NIENTE;
    ex_shutdown_desktop();
    aspetta_fine(0, vero, 50);          /* gone before the user's starts */
    unsetenv("EXWIN_SERVER");

    switch (esito) {
    case FATTO_DENTRO:
        printf("accesso: entra %s\n", g_utente);
        sessione(server, pm, c_arg, ci.totale - 1);
        printf("accesso: %s e' uscito\n", g_utente);
        execv(argv[0], argv);           /* the next round, with a clean toolkit */
        return 2;
    case FATTO_RIAVVIA: reboot(EXOS_RB_RESTART);  return 2;
    case FATTO_SPEGNI:  reboot(EXOS_RB_POWEROFF); return 2;
    case FATTO_TESTO:   printf("accesso: riga di comando\n"); return 1;
    default:            return 2;
    }
}
