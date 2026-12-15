/* =============================================================================
 * exwin/bin/finestreprova/finestreprova.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Many windows at once: the test of wserver 0.013 and exwin.so 0.020 (voce 42,
 * point 1: no fixed number of windows).
 *
 *     finestreprova [N] [secondi]     (default 40 finestre, 5 secondi)
 *
 * Opens N windows with a title longer than the 48 bytes of old, follows the
 * list of windows (ex_track_windows) and, when the list is whole, counts its
 * own. Up to wserver 0.012 the 17th window was refused, and the list said
 * sixteen at most. It writes on the serial line:
 *
 *     FINESTRE aperte A di N          the windows the server gave
 *     FINESTRE elenco T mie M         the list, whole (T in all, M ours)
 *     FINESTRE fine 0                 all N created and all N in the list
 *     FINESTRE fine 1                 something is missing (or 60 s passed)
 *     FINESTRE chiudo A / chiuse A    around closing them all in a row
 *
 * then keeps them open the given seconds (for a photograph), closes them all
 * and exits.
 *
 *     finestreprova -c [secondi]
 *
 * The controls past their old ceilings (exwin.so 0.020), in one window: a
 * combo of 100 entries (were 32), a menu of 10 titles of 40 entries with 8
 * side drop-downs (were 6, 16, 4), a text area of 5000 lines of 600
 * characters (were 512 x 200), a code area of 4000 x 300 (were 3000 x 240),
 * a text box of 5000 characters (were 1023), a list of 70000 rows of 150
 * characters (were 65536 x 63). One line each, then:
 *
 *     CONTROLLI fine 0                every one holds all it was given
 *
 *     finestreprova -s [secondi]
 *
 * The frame of voce 121 (wserver 0.020, exwin.so 0.028): a window painted
 * C83296 goes, one step every [secondi] (default 3), through
 *
 *     TELAIO 1 normale       as created, with its frame
 *     TELAIO 2 schermo WxH   full screen (EXM_SIZE says the size)
 *     TELAIO 3 sopra         a small EX_TOPMOST window, green, opened now
 *     TELAIO 4 normale WxH   the green one closed, the frame back
 *     TELAIO 5 nudo          no frame, where it is
 *     TELAIO fine
 *
 * tools/prova_telaio.sh takes a photograph at each step.
 *
 *     finestreprova -t [secondi]
 *
 * The keys of voce 42 point 2 (kbd.drv 0.007, wserver 0.014, exwin.so
 * 0.021): a window that asked for presses and releases (ex_track_keys), with
 * a text box that has the focus and a text area under it (Tab goes there).
 * Every key message is written as it comes:
 *
 *     TASTI giu  c=<code> u=<unicode> f=<physical> m=<mods> r=<repeat>
 *     TASTI mod  ...                  a key without a code (EXM_KEY_DOWN)
 *     TASTI su   ...                  any release (EXM_KEY_UP)
 *
 * and at the end what the two controls hold, in hex, to see the UTF-8:
 *
 *     TASTI casella <hex>  /  TASTI area <hex>  /  TASTI fine
 *
 *     finestreprova -f [secondi]
 *
 * Child windows (wserver 0.016, WIN_MSG_CREA_FIGLIA), straight on the
 * protocol: a grey window 300x200 at 100,100 with a red child 120x80 at
 * 20,30, a blue child of the child 40x30 at 10,10, and a green child 100x100
 * at 250,150 that only half fits. A child of a window that does not exist
 * must be refused. Then, `secondi` apart (3 if not said):
 *
 *     FIGLIE passo 1      as made
 *     FIGLIE passo 2      the window moved to 300,150: the children follow
 *     FIGLIE passo 3      the red one 200x60 at 50,100 (MISURA, SPOSTA)
 *     FIGLIE passo 4      the window closed: the children go with it
 *     FIGLIE fine 0       every answer as expected (1 otherwise)
 *
 * The colours on the screen are tools/prova_figlie.sh's to check.
 *
 *     finestreprova -a [secondi]
 *
 * The tree (exwin.so 0.035, voce 140): groups and items like the Start menu,
 * an empty folder, drag allowed; "ALBERO ..." lines for tools/prova_albero.sh.
 *
 *     finestreprova -d [secondi] [server]
 *
 * exdb.so (voce 141 step 3, 0.005): MariaDB on server (127.0.0.1) through a
 * profile in $HOME/.config/exdb, three grids bound to a table, a SELECT
 * without key and a CSV file; lines "EXDB ok|NO ..." on the serial line,
 * then "EXDB fine <n> NO". tools/prova_exdb.sh runs it.
 *
 *     finestreprova -g [secondi]
 *
 * The grid (exwin.so 0.034, voce 141): "Frutta", five typed columns and a
 * sixth with the letters, three rows; a check that refuses Pezzi below zero;
 * the clipboard holds two rows of two cells for Ctrl+V. It writes
 *
 *     GRIGLIA pronta / scelta R C / cambiata R C TEXT / rifiuto R C TEXT /
 *     intestazione C
 *
 * and at F9, at the end or on closing every cell, the column widths and the
 * typed getters ("GRIGLIA cella R C [text]", "GRIGLIA larghezza C W",
 * "GRIGLIA tipi ...", "GRIGLIA fine"). tools/prova_griglia.sh drives it.
 *
 * -b [sec] (voce 142, wserver 0.023 / exwin.so 0.036): resizing by the sides.
 * Window A, resizable, client painted magenta at 60,80 300x180 (the test
 * measures it on the photos); window B at 440,80 with an MDI container and a
 * resizable child at 20,30 200x140, and a grid below. It writes
 * "BORDI finestra WxH" and "BORDI figlia WxH" at every EXM_SIZE, and at F9,
 * the timer or closing "BORDI colonna W" and "BORDI fine".
 * tools/prova_lati.sh drives it.
 *
 * -e [sec] (voce 175, exwin.so 0.046): a combo of 300 entries longer than
 * the control, "Roma (RM)" and "Romano (BG)" at 250 and 251, a 69-letter one
 * last, a text box under the list. It writes "ELENCO pronto", "ELENCO scelta N TEXT" at every choice,
 * and at F9, the timer or closing "ELENCO fine sel N lunga L" (L: the
 * length of the last entry as the library gives it back).
 * tools/prova_elenco.sh drives it.
 * ============================================================================= */

#include "libc.h"
#include "exwin.h"
#include "win_proto.h"     /* -f: the protocol itself */

#define VERSIONE_APP "0.008"
EX_VERSIONE("finestreprova", VERSIONE_APP);

static ExWindow    *g_fin = 0;
static int          g_n = 0, g_aperte = 0, g_esito = -1, g_tieni_ms = 5000;
static unsigned int g_t0 = 0;

static void riga(const char *fmt, int a, int b)
{
    char r[96];

    snprintf(r, sizeof(r), fmt, a, b);
    log_seriale(r);
    printf("%s\n", r);
}

static void chiudi_tutte(int codice)
{
    int i;

    riga("FINESTRE chiudo %d (dopo %d ms)", g_aperte, (int)(uptime_ms() - g_t0));
    for (i = 0; i < g_n; i++) if (g_fin[i]) ex_destroy(g_fin[i]);
    riga("FINESTRE chiuse %d", g_aperte, 0);
    ex_quit(codice);
}

static void conta(void)
{
    ExWindowEntry *v;
    int n = ex_list_windows(0, 0), i, mie = 0;
    unsigned int io = (unsigned int)getpid();

    v = (ExWindowEntry *)malloc((unsigned int)(n ? n : 1) * sizeof(ExWindowEntry));
    if (!v) return;
    n = ex_list_windows(v, n);
    for (i = 0; i < n; i++) if (v[i].pid == io) mie++;
    free(v);

    riga("FINESTRE elenco %d mie %d", n, mie);
    if (g_esito < 0 && mie == g_n && g_aperte == g_n) {
        g_esito = 0;
        riga("FINESTRE fine %d (in %d ms)", 0, (int)(uptime_ms() - g_t0));
        ex_set_timer(g_fin[0], (unsigned int)g_tieni_ms);
    }
}

static long proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_WINDOW_LIST:
        conta();
        return 0;

    case EXM_TIMER:
        if (g_esito < 0) {
            g_esito = 1;
            riga("FINESTRE fine %d (dopo %d ms)", 1, (int)(uptime_ms() - g_t0));
        }
        chiudi_tutte(g_esito);
        return 0;

    case EXM_CLOSE:
        chiudi_tutte(g_esito < 0 ? 1 : g_esito);
        return 0;

    case EXM_PAINT:
        ex_fill_rect(f, 0, 0, 2000, 2000, 0x00C0C0C0);
        ex_draw_text(f, 6, 6, "molte finestre", 0x00000000);
        ex_update(f);
        return 0;

    default:
        return ex_default_proc(f, msg, wp, lp);
    }
}

static int g_errori = 0;

static void esito(const char *cosa, unsigned int avuti, unsigned int voluti, int ok)
{
    char r[120];

    if (!ok || avuti != voluti) { ok = 0; g_errori++; }
    snprintf(r, sizeof(r), "CONTROLLI %s %u/%u %s", cosa, avuti, voluti, ok ? "ok" : "NO");
    log_seriale(r);
    printf("%s\n", r);
}

/* A line of `n` characters, all `c` but the last, which says which line. */
static char *riga_lunga(unsigned int n, unsigned int quale)
{
    static char *b = 0;
    static unsigned int posti = 0;

    if (n + 1 > posti) {
        char *nb = (char *)realloc(b, n + 1);
        if (!nb) return 0;
        b = nb;
        posti = n + 1;
    }
    memset(b, 'a' + (int)(quale % 26), n);
    b[n] = '\0';
    return b;
}

/* The window of the controls draws nothing of its own: the toolkit draws the
 * controls. Only the timer and the close box matter. */
static long proc_controlli(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    if (msg == EXM_TIMER || msg == EXM_CLOSE) { chiudi_tutte(g_esito); return 0; }
    return ex_default_proc(f, msg, wp, lp);
}

static int controlli(int tieni_ms)
{
    ExWindow     f, c, m, a, k, s, l;
    unsigned int i, j, n;
    int          ok;
    char         t[64];
    char        *r;

    f = ex_create("window", "Controlli oltre i vecchi tetti",
                  EX_CAPTION | EX_BORDER | EX_CLOSEBOX, EX_AUTO, EX_AUTO,
                  640, 440, 0, 0, proc_controlli);
    if (!f) { riga("CONTROLLI fine %d (nessuna finestra)", 1, 0); return 1; }

    /* the combo: 100 entries */
    c = ex_create("combo", "", EX_CHILD, 8, 30, 200, 20, f, 0, 0);
    ok = c != 0;
    for (i = 0; ok && i < 100; i++) {
        snprintf(t, sizeof(t), "voce %u", i);
        ok = ex_item_add(c, t);
    }
    snprintf(t, sizeof(t), "voce %u", 99u);
    esito("combo", c ? ex_items_count(c) : 0, 100, ok && strcmp(ex_item_text(c, 99), t) == 0);

    /* the menu: 10 titles of 40 entries, 8 side drop-downs of 3 */
    m = ex_menu_bar(f);
    ok = m != 0;
    n = 0;
    for (i = 0; ok && i < 10; i++)
        for (j = 0; ok && j < 40; j++) {
            char tit[16];

            snprintf(tit, sizeof(tit), "M%u", i);
            snprintf(t, sizeof(t), "voce %u.%u", i, j);
            ok = ex_menu_add_item(m, tit, t, 1000 + i * 100 + j);
            if (ok) n++;
        }
    for (i = 0; ok && i < 8; i++)
        for (j = 0; ok && j < 3; j++) {
            char tit[24];

            snprintf(tit, sizeof(tit), "M0/laterale %u", i);
            snprintf(t, sizeof(t), "sotto %u.%u", i, j);
            ok = ex_menu_add_item(m, tit, t, 5000 + i * 10 + j);
            if (ok) n++;
        }
    esito("menu", n, 10 * 40 + 8 * 3, ok);

    /* the text area: 5000 lines of 600 */
    a = ex_create("textarea", "", EX_CHILD, 8, 60, 300, 160, f, 0, 0);
    ok = a != 0;
    for (i = 0; ok && i < 5000; i++) {
        r = riga_lunga(600, i);
        ok = r && ex_textarea_add_line(a, r);
    }
    esito("areatesto", a ? ex_textarea_line_count(a) : 0, 5000,
          ok && strlen(ex_textarea_line(a, 4999)) == 600 &&
          ex_textarea_line(a, 4999)[599] == 'a' + (4999 % 26));

    /* the code area: 4000 lines of 300 */
    k = ex_create("codearea", "", EX_CHILD, 316, 60, 300, 160, f, 0, 0);
    ok = k != 0;
    for (i = 0; ok && i < 4000; i++) {
        r = riga_lunga(300, i);
        ok = r && ex_textarea_add_line(k, r);
    }
    esito("areacodice", k ? ex_textarea_line_count(k) : 0, 4000,
          ok && strlen(ex_textarea_line(k, 3999)) == 300);

    /* the text box: 5000 characters */
    s = ex_create("textbox", "", EX_CHILD, 8, 230, 600, 22, f, 0, 0);
    r = riga_lunga(5000, 7);
    if (s && r) ex_set_title(s, r);
    esito("casella", s ? (unsigned int)strlen(ex_get_text(s)) : 0, 5000, s != 0);

    /* the list: 70000 rows of 150 */
    l = ex_create("list", "", EX_CHILD, 8, 260, 600, 160, f, 0, 0);
    ok = l != 0;
    for (i = 0; ok && i < 70000; i++) {
        r = riga_lunga(150, i);
        ok = r && ex_list_add(l, r);
    }
    esito("lista", l ? ex_list_count(l) : 0, 70000,
          ok && strlen(ex_list_text(l, 69999)) == 150 &&
          ex_list_text(l, 69999)[0] == 'a' + (69999 % 26));

    ex_default_proc(f, EXM_PAINT, 0, 0);    /* the background and the controls */
    riga("CONTROLLI fine %d (errori %d)", g_errori ? 1 : 0, g_errori);
    g_esito = g_errori ? 1 : 0;
    g_n = 1;
    g_fin = &f;
    ex_set_timer(f, (unsigned int)tieni_ms);
    {
        ExMsg msg;

        while (ex_get_message(&msg)) ex_dispatch(&msg);
    }
    return g_esito;
}

/* --- -t: the keys ---------------------------------------------------------- */
static ExWindow g_t_casella = 0, g_t_area = 0;

static void tasto_riga(const char *cosa, unsigned int wp)
{
    ExKeyInfo ki;
    char      r[128];

    if (ex_key_info(&ki))
        snprintf(r, sizeof(r), "TASTI %s c=%x u=%x f=%x m=%x r=%d", cosa,
                 ki.code, ki.unicode, ki.physical, ki.mods, ki.repeat);
    else
        snprintf(r, sizeof(r), "TASTI %s c=%x (senza dettagli)", cosa, wp);
    log_seriale(r);
}

static void esadecimale(const char *cosa, const char *t)
{
    char         r[256];
    unsigned int n;

    n = (unsigned int)snprintf(r, sizeof(r), "TASTI %s ", cosa);
    while (t && *t && n + 3 < sizeof(r)) {
        snprintf(r + n, sizeof(r) - n, "%02x", (unsigned char)*t++);
        n += 2;
    }
    log_seriale(r);
}

static long proc_tasti(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_KEY:      tasto_riga("giu", wp); break;
    case EXM_KEY_DOWN: tasto_riga("mod", wp); return EX_NO_REDRAW;
    case EXM_KEY_UP:   tasto_riga("su", wp);  return EX_NO_REDRAW;
    case EXM_TIMER:
    case EXM_CLOSE:
        esadecimale("casella", ex_get_text(g_t_casella));
        esadecimale("area", ex_textarea_line(g_t_area, 0));
        log_seriale("TASTI fine");
        chiudi_tutte(0);
        return 0;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static int tasti(int tieni_ms)
{
    static ExWindow f;
    ExMsg           msg;

    f = ex_create("window", "Tasti: pressioni e rilasci",
                  EX_CAPTION | EX_BORDER | EX_CLOSEBOX, EX_AUTO, EX_AUTO,
                  420, 220, 0, 0, proc_tasti);
    if (!f) { log_seriale("TASTI fine (nessuna finestra)"); return 1; }
    g_t_casella = ex_create("textbox", "", EX_CHILD, 8, 10, 380, 22, f, 0, 0);
    g_t_area    = ex_create("textarea", "", EX_CHILD, 8, 40, 380, 120, f, 0, 0);
    ex_track_keys(f, 1);
    ex_set_focus(g_t_casella);
    ex_default_proc(f, EXM_PAINT, 0, 0);
    log_seriale("TASTI pronto");
    g_n = 1;
    g_fin = &f;
    ex_set_timer(f, (unsigned int)tieni_ms);
    while (ex_get_message(&msg)) ex_dispatch(&msg);
    return 0;
}

/* --- -s: the frame (voce 121) ---------------------------------------------- */
#define TELAIO_COLORE 0x00C83296u
static ExWindow g_s_fin, g_s_verde;
static int      g_s_passo, g_s_w = 360, g_s_h = 240;

static long proc_verde(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    if (msg == EXM_PAINT) { ex_fill_rect(f, 0, 0, 160, 100, 0x0000C000u); ex_update(f); return 0; }
    return ex_default_proc(f, msg, wp, lp);
}

static long proc_telaio(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_PAINT:
        ex_fill_rect(f, 0, 0, g_s_w, g_s_h, TELAIO_COLORE);
        ex_update(f);
        return 0;
    case EXM_SIZE:
        g_s_w = EX_X(lp); g_s_h = EX_Y(lp);
        ex_fill_rect(f, 0, 0, g_s_w, g_s_h, TELAIO_COLORE);
        ex_update(f);
        riga("TELAIO misura %dx%d", g_s_w, g_s_h);
        return 0;
    case EXM_TIMER:
        g_s_passo++;
        if (g_s_passo == 1) {
            ex_window_frame(f, EX_FRAME_FULLSCREEN);
            log_seriale("TELAIO 2 schermo");
        } else if (g_s_passo == 2) {
            g_s_verde = ex_create("window", "", EX_TOPMOST, 300, 200, 160, 100, 0, 0, proc_verde);
            if (g_s_verde) proc_verde(g_s_verde, EXM_PAINT, 0, 0);
            log_seriale(g_s_verde ? "TELAIO 3 sopra" : "TELAIO 3 sopra non creata");
        } else if (g_s_passo == 3) {
            if (g_s_verde) ex_destroy(g_s_verde);
            g_s_verde = 0;
            ex_window_frame(f, EX_FRAME_NORMAL);
            log_seriale("TELAIO 4 normale");
        } else if (g_s_passo == 4) {
            ex_window_frame(f, EX_FRAME_NONE);
            log_seriale("TELAIO 5 nudo");
        } else {
            log_seriale("TELAIO fine");
            ex_destroy(f);
            exit(0);
        }
        return 0;
    case EXM_CLOSE:
        log_seriale("TELAIO fine (chiusa)");
        exit(0);
    }
    return ex_default_proc(f, msg, wp, lp);
}

static int telaio_prova(int passo_ms)
{
    ExMsg msg;

    g_s_fin = ex_create("window", "Telaio", EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_RESIZABLE,
                        120, 100, g_s_w, g_s_h, 0, 0, proc_telaio);
    if (!g_s_fin) { log_seriale("TELAIO fine (nessuna finestra)"); return 1; }
    proc_telaio(g_s_fin, EXM_PAINT, 0, 0);
    log_seriale("TELAIO 1 normale");
    ex_set_timer(g_s_fin, (unsigned int)passo_ms);
    while (ex_get_message(&msg)) ex_dispatch(&msg);
    return 0;
}

/* --- -f: child windows, on the protocol ------------------------------------ */
static unsigned int g_f_server = 0;

static int f_dal_server(const IpcMessage *m, void *dato)
{
    (void)dato;
    if (m->sender_pid != g_f_server) return IPC_ALTRUI;
    return m->tipo == WIN_MSG_CREATA ? IPC_MIO : IPC_ALTRUI;
}

/* the answer to a CREA or a CREA_FIGLIA, its zone painted one colour */
static unsigned int f_risposta(unsigned int colore, unsigned int *w, unsigned int *h)
{
    IpcMessage    meta;
    unsigned char buf[IPC_MSG_MAX_DATA];
    WinCreata     c;
    ShmZona       z;
    unsigned int  k;

    if (ipc_scegli(f_dal_server, 0, &meta, buf, sizeof(buf), 10000) < 0 ||
        meta.len < sizeof(WinCreata))
        return 0;
    memcpy(&c, buf, sizeof(c));
    if (c.id == 0) return 0;
    memset(&z, 0, sizeof(z));
    win_nome_zona(z.nome, c.id, c.giro);
    z.byte = c.byte;
    if (shm_apri(&z) != 0 || !z.virt) return 0;
    for (k = 0; k < c.larghezza * c.altezza; k++)
        ((unsigned int *)z.virt)[k] = colore;
    if (w) *w = c.larghezza;
    if (h) *h = c.altezza;
    {
        WinRegione u = { c.id, 0, 0, c.larghezza, c.altezza };
        ipc_send(g_f_server, WIN_MSG_AGGIORNA, &u, sizeof(u));
    }
    return c.id;
}

static unsigned int f_figlia(unsigned int padre, unsigned int x, unsigned int y,
                             unsigned int w, unsigned int h, unsigned int colore)
{
    WinCreaFiglia c;

    c.padre = padre; c.x = x; c.y = y; c.larghezza = w; c.altezza = h;
    if (ipc_send(g_f_server, WIN_MSG_CREA_FIGLIA, &c, sizeof(c)) < 0) return 0;
    return f_risposta(colore, 0, 0);
}

static int f_solo_misurata(const IpcMessage *m, void *dato)
{
    (void)dato;
    if (m->sender_pid != g_f_server) return IPC_ALTRUI;
    return m->tipo == WIN_MSG_MISURATA ? IPC_MIO : IPC_ALTRUI;
}

/* the zone of a window after MISURA: WIN_MSG_MISURATA, painted again */
static int f_misurata(unsigned int id, unsigned int colore)
{
    IpcMessage    meta;
    unsigned char buf[IPC_MSG_MAX_DATA];
    unsigned int  t0 = uptime_ms();

    while (uptime_ms() - t0 < 10000) {
        if (ipc_scegli(f_solo_misurata, 0, &meta, buf, sizeof(buf), 500) < 0) continue;
        if (meta.len >= sizeof(WinCreata)) {
            WinCreata c;
            ShmZona   z;
            unsigned int k;

            memcpy(&c, buf, sizeof(c));
            if (c.id != id) continue;
            memset(&z, 0, sizeof(z));
            win_nome_zona(z.nome, c.id, c.giro);
            z.byte = c.byte;
            if (shm_apri(&z) != 0 || !z.virt) return -1;
            for (k = 0; k < c.larghezza * c.altezza; k++)
                ((unsigned int *)z.virt)[k] = colore;
            {
                WinRegione u = { c.id, 0, 0, c.larghezza, c.altezza };
                ipc_send(g_f_server, WIN_MSG_AGGIORNA, &u, sizeof(u));
            }
            return 0;
        }
    }
    return -1;
}

static int figlie(int tieni_ms)
{
    char         nome[32];
    WinCrea      c;
    unsigned int madre, rossa, blu, verde, falsa;
    int          errori = 0;

    win_nome_servizio(nome, sizeof(nome));
    g_f_server = (unsigned int)ipc_lookup(nome);
    if ((int)g_f_server <= 0) {
        printf("finestreprova: il server a finestre non risponde (exwin).\n");
        return 1;
    }
    memset(&c, 0, sizeof(c));
    c.x = 100; c.y = 100; c.larghezza = 300; c.altezza = 200;
    c.stile = WIN_ST_VISIBILE | WIN_ST_TITOLO | WIN_ST_BORDO | WIN_ST_CHIUDI;
    strcpy(c.titolo, "Finestre figlie");
    if (ipc_send(g_f_server, WIN_MSG_CREA, &c, sizeof(c)) < 0) return 1;
    madre = f_risposta(0xFF808080u, 0, 0);
    rossa = madre ? f_figlia(madre, 20, 30, 120, 80, 0xFFFF0000u) : 0;
    blu   = rossa ? f_figlia(rossa, 10, 10, 40, 30, 0xFF0000FFu) : 0;
    verde = madre ? f_figlia(madre, 250, 150, 100, 100, 0xFF00FF00u) : 0;
    falsa = f_figlia(0x7FFFFFF0u, 0, 0, 10, 10, 0xFFFFFFFFu);
    riga("FIGLIE madre %d rossa %d", (int)madre, (int)rossa);
    riga("FIGLIE blu %d verde %d", (int)blu, (int)verde);
    riga("FIGLIE di nessuno %d (0 = rifiutata)", (int)falsa, 0);
    if (!madre || !rossa || !blu || !verde || falsa) errori++;
    riga("FIGLIE passo %d", 1, 0);
    usleep((unsigned int)tieni_ms * 1000u);

    {
        WinRegione p = { madre, 300, 150, 0, 0 };
        ipc_send(g_f_server, WIN_MSG_SPOSTA, &p, sizeof(p));
    }
    riga("FIGLIE passo %d", 2, 0);
    usleep((unsigned int)tieni_ms * 1000u);

    {
        WinRegione m = { rossa, 0, 0, 200, 60 };
        WinRegione p = { rossa, 50, 100, 0, 0 };
        ipc_send(g_f_server, WIN_MSG_MISURA, &m, sizeof(m));
        if (f_misurata(rossa, 0xFFFF0000u) != 0) errori++;
        ipc_send(g_f_server, WIN_MSG_SPOSTA, &p, sizeof(p));
    }
    riga("FIGLIE passo %d", 3, 0);
    usleep((unsigned int)tieni_ms * 1000u);

    {
        WinRegione d = { madre, 0, 0, 0, 0 };
        ipc_send(g_f_server, WIN_MSG_DISTRUGGI, &d, sizeof(d));
    }
    riga("FIGLIE passo %d", 4, 0);
    usleep((unsigned int)tieni_ms * 1000u);
    riga("FIGLIE fine %d", errori ? 1 : 0, 0);
    return errori ? 1 : 0;
}

/* --- -g: the grid (voce 141, exwin.so 0.034) ------------------------------- */
static ExWindow g_g_fin, g_g_gr;

static void g_riga(const char *fmt, unsigned int a, unsigned int b, const char *s)
{
    char r[200];

    snprintf(r, sizeof(r), fmt, a, b, s ? s : "");
    log_seriale(r);
    printf("%s\n", r);
}

/* The check: Pezzi below zero is refused. */
static int g_controllo(ExWindow g, unsigned int r, unsigned int c, const char *t)
{
    (void)g;
    if (c == 1 && t[0] == '-') { g_riga("GRIGLIA rifiuto %u %u %s", r, c, t); return 1; }
    return 0;
}

static void g_scarica(void)
{
    unsigned int r, c;
    char         t[128];

    for (r = 0; r < ex_grid_rows(g_g_gr); r++)
        for (c = 0; c < ex_grid_cols(g_g_gr); c++) {
            char riga[160];

            ex_grid_get_text(g_g_gr, r, c, t, sizeof(t));
            snprintf(riga, sizeof(riga), "GRIGLIA cella %u %u [%s]", r, c, t);
            log_seriale(riga);
        }
    for (c = 0; c < ex_grid_cols(g_g_gr); c++)
        g_riga("GRIGLIA larghezza %u %u%s", c, (unsigned int)ex_grid_get_col_width(g_g_gr, c), "");
    {
        long   pezzi = 0;
        double prezzo = 0;
        char   r2[96];

        ex_grid_get_int(g_g_gr, 0, 1, &pezzi);
        ex_grid_get_double(g_g_gr, 0, 2, &prezzo);
        snprintf(r2, sizeof(r2), "GRIGLIA tipi pezzi=%ld prezzo*100=%ld", pezzi, (long)(prezzo * 100 + 0.5));
        log_seriale(r2);
    }
}

static long proc_griglia(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_COMMAND:
        if (wp == 7) {
            unsigned int r = 0, c = 0;
            char         t[128];

            ex_grid_get_cursor(g_g_gr, &r, &c);
            if (EX_GRID_EVENT(lp) == EX_GRID_SELECT)  g_riga("GRIGLIA scelta %u %u%s", r, c, "");
            if (EX_GRID_EVENT(lp) == EX_GRID_HEADER)  { char h[48]; snprintf(h, sizeof(h), "GRIGLIA intestazione %u", c); log_seriale(h); }
            if (EX_GRID_EVENT(lp) == EX_GRID_CHANGED) {
                /* the changed cell is not always the cursor's (Ctrl+V): all
                 * of them come in the dump; the cursor's text here */
                ex_grid_get_text(g_g_gr, r, c, t, sizeof(t));
                g_riga("GRIGLIA cambiata %u %u %s", r, c, t);
            }
        }
        return 0;
    case EXM_KEY:
        if ((wp & 0xFFFF) == 0x0118u) {         /* F9: the dump */
            g_scarica();
            log_seriale("GRIGLIA fine");
            return EX_NO_REDRAW;
        }
        break;
    case EXM_TIMER:
    case EXM_CLOSE:
        g_scarica();
        log_seriale("GRIGLIA fine");
        ex_quit(0);
        return 0;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static int griglia_prova(int tieni_ms)
{
    static const char *dati[3][5] = {
        { "Mele",  "3",  "1.5",  "2026-11-30", "1" },
        { "Pere",  "10", "2.25", "",           "0" },
        { "Fichi", "",   "",     "2026-12-01", ""  },
    };
    ExMsg        msg;
    unsigned int r, c;

    g_g_fin = ex_create("window", "Griglia", EX_CAPTION | EX_BORDER | EX_CLOSEBOX,
                        60, 60, 620, 330, 0, 0, proc_griglia);
    if (!g_g_fin) { log_seriale("GRIGLIA fine (nessuna finestra)"); return 1; }
    g_g_gr = ex_create("grid", "Frutta", EX_CHILD, 10, 10, 590, 270, g_g_fin, 7, 0);
    if (!g_g_gr) { log_seriale("GRIGLIA fine (nessuna griglia)"); return 1; }
    ex_grid_set_col(g_g_gr, 0, "Nome",   EX_GRID_TEXT,   120);
    ex_grid_set_col(g_g_gr, 1, "Pezzi",  EX_GRID_INT,    70);
    ex_grid_set_col(g_g_gr, 2, "Prezzo", EX_GRID_DOUBLE, 80);
    ex_grid_set_col(g_g_gr, 3, "Data",   EX_GRID_DATE,   100);
    ex_grid_set_col(g_g_gr, 4, "Pagato", EX_GRID_BOOL,   64);
    ex_grid_set_col(g_g_gr, 5, 0,        EX_GRID_TEXT,   0);   /* "F": the letters */
    ex_grid_set_rows(g_g_gr, 3);
    for (r = 0; r < 3; r++)
        for (c = 0; c < 5; c++)
            if (ex_grid_set_text(g_g_gr, r, c, dati[r][c]) != 0)
                g_riga("GRIGLIA errore %u %u %s", r, c, dati[r][c]);
    /* the wrong ones must be refused */
    if (ex_grid_set_text(g_g_gr, 0, 1, "tre") == 0) log_seriale("GRIGLIA errore: tre in Pezzi");
    if (ex_grid_set_text(g_g_gr, 0, 3, "31/02/2026") == 0) log_seriale("GRIGLIA errore: 31 febbraio");
    ex_grid_show_name(g_g_gr, 1);
    ex_grid_on_change(g_g_gr, g_controllo);
    ex_set_focus(g_g_gr);
    /* what Ctrl+V will paste: two rows of two cells, tab between */
    ex_clipboard_set("Kiwi\t7\nUva\t9\n", 13);
    ex_default_proc(g_g_fin, EXM_PAINT, 0, 0);
    log_seriale("GRIGLIA pronta");
    ex_set_timer(g_g_fin, (unsigned int)tieni_ms);
    while (ex_get_message(&msg)) ex_dispatch(&msg);
    return 0;
}

/* --- -a: the tree (exwin.so 0.035, voce 140) ---------------------------------
 * A menu-like tree: Accessori (Calcolatrice, Editor), Internet (Exilla,
 * Posta (Exbird)), Giochi (empty folder), Prova. Every event is a line
 * "ALBERO ..." on the serial line; F9, the timer or closing writes the tree
 * as it is ("ALBERO struttura ..."). Drag is allowed. */
static ExWindow g_a_fin, g_a_al;

static void a_riga(const char *r) { log_seriale(r); printf("%s\n", r); }

static void a_ramo(ExTreeItem i, char *out, unsigned int max)
{
    for (; i; i = ex_tree_next(g_a_al, i)) {
        char t[64];
        size_t l = strlen(out);

        ex_tree_get_text(g_a_al, i, t, sizeof(t));
        snprintf(out + l, max - l, "%s%s", out[0] && out[l - 1] != '(' ? "," : "", t);
        if (ex_tree_first_child(g_a_al, i) || ex_tree_is_folder(g_a_al, i)) {
            l = strlen(out);
            snprintf(out + l, max - l, "%s(", ex_tree_is_expanded(g_a_al, i) ? "+" : "-");
            a_ramo(ex_tree_first_child(g_a_al, i), out, max);
            l = strlen(out);
            snprintf(out + l, max - l, ")");
        }
    }
}

static void a_scarica(void)
{
    char s[600] = "ALBERO struttura ";
    char t[64] = "";

    a_ramo(ex_tree_first_child(g_a_al, 0), s + strlen(s), sizeof(s) - strlen(s));
    a_riga(s);
    ex_tree_get_text(g_a_al, ex_tree_get_selected(g_a_al), t, sizeof(t));
    snprintf(s, sizeof(s), "ALBERO scelto %s (dato %lu) voci %u", t,
             ex_tree_get_data(g_a_al, ex_tree_get_selected(g_a_al)), ex_tree_count(g_a_al));
    a_riga(s);
}

static long proc_albero(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_COMMAND:
        if (wp == 9) {
            static const char *const nomi[5] = { "?", "scelta", "attivata", "aperta", "spostata" };
            char t[64] = "", r[120];
            int  e = EX_TREE_EVENT(lp);

            ExTreeItem   it = ex_tree_event_item(g_a_al);

            ex_tree_get_text(g_a_al, it, t, sizeof(t));
            snprintf(r, sizeof(r), "ALBERO %s %s",
                     e == EX_TREE_EXPAND && !ex_tree_is_expanded(g_a_al, it) ? "chiusa" :
                     nomi[e >= 1 && e <= 4 ? e : 0], t);
            a_riga(r);
        }
        return 0;
    case EXM_KEY:
        if ((wp & 0xFFFF) == 0x0118u) { a_scarica(); a_riga("ALBERO fine"); return EX_NO_REDRAW; }
        break;
    case EXM_TIMER:
    case EXM_CLOSE:
        a_scarica();
        a_riga("ALBERO fine");
        ex_quit(0);
        return 0;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static int albero_prova(int tieni_ms)
{
    ExMsg      msg;
    ExTreeItem acc, net, gio, x;

    g_a_fin = ex_create("window", "Albero", EX_CAPTION | EX_BORDER | EX_CLOSEBOX,
                        60, 60, 360, 330, 0, 0, proc_albero);
    g_a_al = ex_create("tree", "", EX_CHILD, 10, 10, 330, 270, g_a_fin, 9, 0);
    if (!g_a_fin || !g_a_al) { a_riga("ALBERO fine (niente albero)"); return 1; }
    acc = ex_tree_add(g_a_al, 0, "Accessori");
    ex_tree_add(g_a_al, acc, "Calcolatrice");
    ex_tree_add(g_a_al, acc, "Editor");
    net = ex_tree_add(g_a_al, 0, "Internet");
    x = ex_tree_add(g_a_al, net, "Exilla");
    ex_tree_set_data(g_a_al, x, 42);
    x = ex_tree_add(g_a_al, net, "Posta");
    ex_tree_add(g_a_al, x, "Exbird");
    gio = ex_tree_add(g_a_al, 0, "Giochi");
    ex_tree_set_folder(g_a_al, gio, 1);
    ex_tree_add(g_a_al, 0, "Prova");
    /* the API: insert first, move and back, a removed number given again */
    x = ex_tree_insert(g_a_al, 0, 0, "Primo");
    if (ex_tree_first_child(g_a_al, 0) != x) a_riga("ALBERO errore: insert in testa");
    if (ex_tree_move(g_a_al, acc, acc, EX_TREE_LAST) == 0) a_riga("ALBERO errore: spostato dentro se stesso");
    ex_tree_remove(g_a_al, x);
    if (ex_tree_count(g_a_al) != 9) a_riga("ALBERO errore: conta dopo remove");
    ex_tree_allow_drag(g_a_al, 1);
    ex_tree_select(g_a_al, acc);
    ex_set_focus(g_a_al);
    ex_default_proc(g_a_fin, EXM_PAINT, 0, 0);
    a_riga("ALBERO pronto");
    ex_set_timer(g_a_fin, (unsigned int)tieni_ms);
    while (ex_get_message(&msg)) ex_dispatch(&msg);
    return 0;
}

/* --- -e: a long combo (voce 175) ------------------------------------------- */
static ExWindow g_e_fin, g_e_cb;

static void e_fine(void)
{
    char r[96];

    snprintf(r, sizeof(r), "ELENCO fine sel %u lunga %u", ex_item_get_selected(g_e_cb),
             (unsigned int)strlen(ex_item_text(g_e_cb, 299)));
    a_riga(r);
}

static long proc_elenco(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    char r[160];

    switch (msg) {
    case EXM_COMMAND:
        if (wp == 7) {
            snprintf(r, sizeof(r), "ELENCO scelta %ld %s", lp, ex_item_text(g_e_cb, (unsigned int)lp));
            a_riga(r);
        }
        return 0;
    case EXM_KEY:
        if ((wp & 0xFFFF) == 0x0118u) { e_fine(); return EX_NO_REDRAW; }
        break;
    case EXM_TIMER:
    case EXM_CLOSE:
        e_fine();
        ex_quit(0);
        return 0;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static int elenco_prova(int tieni_ms)
{
    ExMsg        msg;
    unsigned int i;
    char         t[96];

    g_e_fin = ex_create("window", "Elenco", EX_CAPTION | EX_BORDER | EX_CLOSEBOX,
                        60, 60, 400, 330, 0, 0, proc_elenco);
    if (!g_e_fin) { a_riga("ELENCO fine (niente finestra)"); return 1; }
    ex_create("label", "COMBO", EX_CHILD, 10, 13, 56, 16, g_e_fin, 6, 0);
    g_e_cb = ex_create("combo", "", EX_CHILD, 70, 10, 180, 22, g_e_fin, 7, 0);
    ex_create("label", "ACCANTO", EX_CHILD, 260, 13, 80, 16, g_e_fin, 8, 0);
    /* a text box under the drop-down: its I-beam must not show through
     * the open list's scroll bar (14/12, the user on the .253) */
    ex_create("textbox", "", EX_CHILD, 70, 150, 250, 22, g_e_fin, 9, 0);
    if (!g_e_cb) { a_riga("ELENCO fine (niente combo)"); return 1; }
    for (i = 0; i < 300; i++) {
        if (i == 250)      snprintf(t, sizeof(t), "Roma (RM)");
        else if (i == 251) snprintf(t, sizeof(t), "Romano (BG)");
        else if (i == 299) snprintf(t, sizeof(t), "Ultima voce, settanta lettere: %s",
                                    "abcdefghijklmnopqrstuvwxyz0123456789ab");
        else               snprintf(t, sizeof(t), "Voce %03u con un nome molto lungo che non sta", i);
        ex_item_add(g_e_cb, t);
    }
    ex_item_select(g_e_cb, 0);
    ex_set_focus(g_e_cb);
    ex_default_proc(g_e_fin, EXM_PAINT, 0, 0);
    a_riga("ELENCO pronto");
    ex_set_timer(g_e_fin, (unsigned int)tieni_ms);
    while (ex_get_message(&msg)) ex_dispatch(&msg);
    return 0;
}

/* --- -b: resizing by the sides (voce 142) ----------------------------------- */
static ExWindow g_b_a, g_b_b, g_b_fig, g_b_gr;
static int      g_b_w = 300, g_b_h = 180;

static void b_fine(void)
{
    char r[80];

    snprintf(r, sizeof(r), "BORDI colonna %d", ex_grid_get_col_width(g_b_gr, 0));
    a_riga(r);
    a_riga("BORDI fine");
}

static long proc_bordi_a(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    char r[80];

    switch (msg) {
    case EXM_SIZE:
        g_b_w = (int)(lp & 0xFFFF);
        g_b_h = (int)((lp >> 16) & 0xFFFF);
        snprintf(r, sizeof(r), "BORDI finestra %dx%d", g_b_w, g_b_h);
        a_riga(r);
        /* fall through: paint the new size */
    case EXM_PAINT:
        ex_fill_rect(f, 0, 0, g_b_w, g_b_h, 0x00FF00FF);
        ex_update(f);
        return 0;
    case EXM_KEY:
        if ((wp & 0xFFFF) == 0x0118u) { b_fine(); return EX_NO_REDRAW; }
        break;
    case EXM_TIMER:
    case EXM_CLOSE:
        b_fine();
        ex_quit(0);
        return 0;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static long proc_bordi_b(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    if (msg == EXM_KEY && (wp & 0xFFFF) == 0x0118u) { b_fine(); return EX_NO_REDRAW; }
    return ex_default_proc(f, msg, wp, lp);
}

static long proc_bordi_fig(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    char r[80];

    if (msg == EXM_SIZE) {
        snprintf(r, sizeof(r), "BORDI figlia %ldx%ld", lp & 0xFFFF, (lp >> 16) & 0xFFFF);
        a_riga(r);
        return 0;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static int bordi_prova(int tieni_ms)
{
    ExMsg    msg;
    ExWindow cont;

    g_b_a = ex_create("window", "A", EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_RESIZABLE,
                      60, 80, 300, 180, 0, 0, proc_bordi_a);
    g_b_b = ex_create("window", "B", EX_CAPTION | EX_BORDER, 440, 80, 340, 440, 0, 0, proc_bordi_b);
    cont = ex_create("mdi", "", EX_CHILD, 0, 0, 340, 260, g_b_b, 0, 0);
    g_b_fig = ex_create("mdichild", "Figlia", EX_CAPTION | EX_RESIZABLE,
                        20, 30, 200, 140, cont, 0, proc_bordi_fig);
    g_b_gr = ex_create("grid", "", EX_CHILD, 0, 270, 340, 160, g_b_b, 7, 0);
    if (!g_b_a || !g_b_b || !cont || !g_b_fig || !g_b_gr) { a_riga("BORDI fine (niente finestre)"); return 1; }
    ex_grid_set_col(g_b_gr, 0, "Nome", EX_GRID_TEXT, 100);
    ex_grid_set_col(g_b_gr, 1, "Pezzi", EX_GRID_INT, 80);
    ex_grid_set_rows(g_b_gr, 3);
    ex_grid_show_headers(g_b_gr, 1, 1);
    ex_default_proc(g_b_b, EXM_PAINT, 0, 0);
    proc_bordi_a(g_b_a, EXM_PAINT, 0, 0);
    a_riga("BORDI pronto");
    ex_set_timer(g_b_a, (unsigned int)tieni_ms);
    while (ex_get_message(&msg)) ex_dispatch(&msg);
    return 0;
}

/* --- -d: exdb.so, the grid's sources (voce 141 step 3) ----------------------
 * finestreprova -d <seconds> [host]: MariaDB on host (127.0.0.1) as root
 * without password, through a profile; then a CSV file. exdb.so is opened
 * with dlopen: finestreprova does not need it for anything else. Every
 * judgment is a line "EXDB ok|NO what" on the serial line. */
#include "../../../lib/exdb/exdb.h"

static struct {
    ExDb       *(*open)(const char *, const char *, const char *);
    ExDb       *(*profile)(const char *);
    const char *(*error)(const ExDb *);
    const char *(*last)(void);
    int         (*exec)(ExDb *, const char *);
    int         (*query)(ExDb *, const char *, ExDbRows *);
    void        (*rows_free)(ExDbRows *);
    int         (*bind)(ExWindow, ExDb *, const char *);
    int         (*refresh)(ExWindow);
    int         (*save)(ExWindow);
    void        (*close)(ExDb *);
} D;

static int g_d_no = 0;

static void d_giudica(int vero, const char *cosa, const char *perche)
{
    char r[400];

    snprintf(r, sizeof(r), "EXDB %s %s%s%s", vero ? "ok" : "NO", cosa,
             (!vero && perche && perche[0]) ? " - " : "", (!vero && perche) ? perche : "");
    log_seriale(r);
    printf("%s\n", r);
    if (!vero) g_d_no++;
}

/* the text of one cell of a query, "NULL" for NULL */
static int d_vale(ExDb *db, const char *sql, const char *atteso)
{
    ExDbRows r;
    int      ok;

    if (D.query(db, sql, &r) != 0) return 0;
    ok = r.nrig == 1 && r.ncol >= 1 && strcmp(r.cella[0] ? r.cella[0] : "NULL", atteso) == 0;
    if (!ok) {
        char m[300];
        snprintf(m, sizeof(m), "EXDB    (%s -> %s, %u righe)", sql,
                 r.nrig && r.cella[0] ? r.cella[0] : "NULL", r.nrig);
        log_seriale(m);
    }
    D.rows_free(&r);
    return ok;
}

static int d_cella(ExWindow g, unsigned int r, unsigned int c, const char *atteso)
{
    char t[128];

    ex_grid_get_text(g, r, c, t, sizeof(t));
    return strcmp(t, atteso) == 0;
}

static int d_scrivi(const char *p, const char *t, int modo)
{
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, modo);

    if (fd < 0) return -1;
    write(fd, t, strlen(t));
    close(fd);
    return chmod(p, (unsigned int)modo);
}

static char *d_leggi(const char *p)
{
    static char b[2048];
    int fd = open(p, O_RDONLY, 0), n;

    b[0] = '\0';
    if (fd < 0) return b;
    n = (int)read(fd, b, sizeof(b) - 1);
    close(fd);
    b[n > 0 ? n : 0] = '\0';
    return b;
}

static long proc_db(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    return ex_default_proc(f, msg, wp, lp);
}

static int db_prova(int tieni_ms, const char *host)
{
    void        *so = dlopen("exdb.so", RTLD_NOW);
    ExWindow     fin, g1, g2, g3;
    ExDb        *db, *db2, *csv;
    ExMsg        msg;
    char         prof[300], cfg[300], csvp[300];
    const char  *home = getenv("HOME");
    int          r;

    if (!so) { d_giudica(0, "dlopen exdb.so", dlerror()); log_seriale("EXDB fine"); return 1; }
#define PRENDI(c, n) *(void **)&D.c = dlsym(so, n); if (!D.c) { d_giudica(0, "dlsym " n, ""); return 1; }
    PRENDI(open, "ex_db_open") PRENDI(profile, "ex_db_open_profile") PRENDI(error, "ex_db_error")
    PRENDI(last, "ex_db_last_error") PRENDI(exec, "ex_db_exec") PRENDI(query, "ex_db_query")
    PRENDI(rows_free, "ex_db_rows_free") PRENDI(bind, "ex_grid_bind") PRENDI(refresh, "ex_grid_refresh")
    PRENDI(save, "ex_grid_save") PRENDI(close, "ex_db_close")
#undef PRENDI
    fin = ex_create("window", "Griglie e database", EX_CAPTION | EX_BORDER | EX_CLOSEBOX,
                    20, 20, 740, 520, 0, 0, proc_db);
    g1 = ex_create("grid", "articoli (MariaDB)", EX_CHILD, 10, 10, 710, 180, fin, 1, 0);
    g2 = ex_create("grid", "SELECT senza chiave", EX_CHILD, 10, 200, 340, 140, fin, 2, 0);
    g3 = ex_create("grid", "prova.csv", EX_CHILD, 360, 200, 360, 140, fin, 3, 0);
    ex_grid_show_name(g1, 1); ex_grid_show_name(g2, 1); ex_grid_show_name(g3, 1);

    /* the profile: refused while others can read it */
    snprintf(prof, sizeof(prof), "%s/.config", home ? home : "");
    mkdir(prof, 0755);
    snprintf(prof, sizeof(prof), "%s/.config/exdb", home ? home : "");
    mkdir(prof, 0700);
    snprintf(prof, sizeof(prof), "%s/.config/exdb/prova.cfg", home ? home : "");
    snprintf(cfg, sizeof(cfg), "# prova\nurl = mariadb://%s/\nuser = root\npassword =\n", host);
    d_scrivi(prof, cfg, 0644);
    db = D.profile("prova");
    d_giudica(!db && strstr(D.last(), "chmod 600") != 0, "profilo leggibile da altri rifiutato", D.last());
    if (db) D.close(db);
    d_scrivi(prof, cfg, 0600);
    db = D.profile("prova");
    d_giudica(db != 0, "profilo 600: connesso", D.last());
    if (!db) goto csv;
    r = D.exec(db, "DROP DATABASE IF EXISTS negozio") | D.exec(db, "CREATE DATABASE negozio") |
        D.exec(db, "CREATE TABLE negozio.articoli (id INT AUTO_INCREMENT PRIMARY KEY, nome VARCHAR(40), "
                   "pezzi INT, prezzo DECIMAL(8,2), arrivo DATE, attivo TINYINT(1)) ENGINE=InnoDB") |
        D.exec(db, "INSERT INTO negozio.articoli (nome, pezzi, prezzo, arrivo, attivo) VALUES "
                   "('Mele', 3, 1.50, '2026-11-30', 1), ('Pere', 10, 2.25, '2026-12-01', 0), "
                   "('Fichi', 5, NULL, NULL, 1)") |
        D.exec(db, "USE negozio");
    d_giudica(r == 0, "ex_db_exec: database, tabella, tre righe", D.error(db));

    r = D.bind(g1, db, "articoli");
    d_giudica(r == 0 && ex_grid_cols(g1) == 6 && ex_grid_rows(g1) == 3, "ex_grid_bind: 6 colonne, 3 righe", D.error(db));
    {
        int tipi_ok = d_cella(g1, 0, 3, "1.50") && d_cella(g1, 0, 4, "2026-11-30") && d_cella(g1, 0, 5, "1") &&
                  d_cella(g1, 2, 3, "") && d_cella(g1, 1, 1, "Pere");
        if (!tipi_ok) {
            char a[5][48], m[300];
            ex_grid_get_text(g1, 0, 3, a[0], 48); ex_grid_get_text(g1, 0, 4, a[1], 48);
            ex_grid_get_text(g1, 0, 5, a[2], 48); ex_grid_get_text(g1, 2, 3, a[3], 48);
            ex_grid_get_text(g1, 1, 1, a[4], 48);
            snprintf(m, sizeof(m), "[%s] [%s] [%s] [%s] [%s]", a[0], a[1], a[2], a[3], a[4]);
            d_giudica(0, "valori e tipi: 1.50, data, si/no, NULL vuoto", m);
        } else d_giudica(1, "valori e tipi: 1.50, data, si/no, NULL vuoto", "");
        /* a text into the integer column must be refused by the grid */
        d_giudica(ex_grid_set_text(g1, 0, 2, "tre") != 0, "testo in pezzi (INT) rifiutato", "");
    }
    /* changes: Pere 42 pezzi, Mele deleted, Kiwi new */
    ex_grid_set_text(g1, 1, 2, "42");
    ex_grid_add_row(g1);
    ex_grid_set_text(g1, 3, 1, "Kiwi");
    ex_grid_set_text(g1, 3, 2, "7");
    ex_grid_set_text(g1, 3, 4, "3/12/2026");
    ex_grid_delete_row(g1, 0);
    r = D.save(g1);
    d_giudica(r == 0, "ex_grid_save: modifica, riga nuova, riga tolta", D.error(db));
    d_giudica(d_vale(db, "SELECT pezzi FROM articoli WHERE nome='Pere'", "42"), "Pere ha 42 pezzi nel database", "");
    d_giudica(d_vale(db, "SELECT COUNT(*) FROM articoli WHERE nome='Mele'", "0"), "Mele tolta dal database", "");
    d_giudica(d_vale(db, "SELECT CONCAT(id, ' ', pezzi, ' ', arrivo) FROM articoli WHERE nome='Kiwi'", "4 7 2026-12-03"),
              "Kiwi inserita (id 4 dall'AUTO_INCREMENT, 3/12/2026)", "");
    d_giudica(d_vale(db, "SELECT COUNT(*) FROM articoli WHERE nome='Fichi' AND prezzo IS NULL", "1"),
              "il NULL di Fichi non toccato resta NULL", "");
    d_giudica(ex_grid_rows(g1) == 3 && d_cella(g1, 2, 0, "4"), "dopo il salvataggio la griglia riletta (id di Kiwi)", "");

    /* someone else changes Pere meanwhile: the save is refused, nothing written */
    db2 = D.open("mariadb://127.0.0.1/negozio", "root", "");
    if (!db2) { char h2[300]; snprintf(h2, sizeof(h2), "mariadb://%s/negozio", host); db2 = D.open(h2, "root", ""); }
    d_giudica(db2 != 0, "seconda connessione con ex_db_open", D.last());
    {
        unsigned int k, rp = 0;

        for (k = 0; k < ex_grid_rows(g1); k++) if (d_cella(g1, k, 1, "Pere")) rp = k;
        ex_grid_set_text(g1, rp, 2, "1");
        for (k = 0; k < ex_grid_rows(g1); k++) if (d_cella(g1, k, 1, "Fichi")) ex_grid_set_text(g1, k, 1, "Fichi secchi");
        if (db2) D.exec(db2, "UPDATE articoli SET pezzi = 99 WHERE nome = 'Pere'");
        r = D.save(g1);
        d_giudica(r == 1, "riga cambiata da altri: ex_grid_save rende 1", D.error(db));
        d_giudica(d_vale(db, "SELECT pezzi FROM articoli WHERE nome='Pere'", "99") &&
                  d_vale(db, "SELECT COUNT(*) FROM articoli WHERE nome='Fichi secchi'", "0"),
                  "niente scritto (anche l'altra riga cambiata)", "");
        D.refresh(g1);
        for (k = 0; k < ex_grid_rows(g1); k++) if (d_cella(g1, k, 1, "Pere")) rp = k;
        d_giudica(d_cella(g1, rp, 2, "99"), "ex_grid_refresh mostra 99", "");
    }
    if (db2) D.close(db2);

    /* a SELECT without the key: read only */
    r = D.bind(g2, db, "SELECT nome, pezzi FROM articoli ORDER BY nome");
    d_giudica(r == 0 && ex_grid_rows(g2) == 3, "SELECT nome, pezzi: 3 righe", D.error(db));
    ex_grid_set_text(g2, 0, 1, "1000");
    r = D.save(g2);
    d_giudica(r == -1 && strstr(D.error(db), "sola lettura") != 0, "senza chiave: sola lettura", D.error(db));

csv:
    /* CSV */
    snprintf(csvp, sizeof(csvp), "%s/prova.csv", home ? home : "");
    d_scrivi(csvp, "nome,pezzi,data\n\"Rossi, Mario\",3,2026-12-01\nUva,9,\n", 0644);
    snprintf(cfg, sizeof(cfg), "csv:%s", csvp);
    csv = D.open(cfg, 0, 0);
    r = csv ? D.bind(g3, csv, "") : -1;
    d_giudica(r == 0 && ex_grid_cols(g3) == 3 && ex_grid_rows(g3) == 2 && d_cella(g3, 0, 0, "Rossi, Mario"),
              "CSV: 3 colonne, 2 righe, virgola fra virgolette", csv ? D.error(csv) : D.last());
    d_giudica(csv && ex_grid_set_text(g3, 1, 1, "nove") != 0 && ex_grid_set_text(g3, 1, 2, "31/2/2026") != 0,
              "CSV: tipi indovinati (intero, data)", "");
    if (csv) {
        ex_grid_set_text(g3, 1, 1, "10");
        ex_grid_add_row(g3);
        ex_grid_set_text(g3, 2, 0, "Fico \"nero\"");
        r = D.save(g3);
        d_giudica(r == 0 && strcmp(d_leggi(csvp), "nome,pezzi,data\n\"Rossi, Mario\",3,2026-12-01\nUva,10,\n\"Fico \"\"nero\"\"\",,\n") == 0,
                  "CSV salvato com'era atteso", r ? D.error(csv) : d_leggi(csvp));
        /* written by someone else meanwhile */
        d_scrivi(csvp, "nome,pezzi,data\nAltro,1,\n", 0644);
        ex_grid_set_text(g3, 0, 1, "4");
        r = D.save(g3);
        d_giudica(r == 1 && strstr(d_leggi(csvp), "Altro") != 0, "CSV cambiato da altri: non sovrascritto", D.error(csv));
        D.refresh(g3);
    }
    d_giudica(D.open("pippo:niente", 0, 0) == 0 && strstr(D.last(), "exdb_pippo.so") != 0,
              "fornitore sconosciuto: dice quale libreria manca", D.last());
    ex_default_proc(fin, EXM_PAINT, 0, 0);
    {
        char fine[64];
        snprintf(fine, sizeof(fine), "EXDB fine %d NO", g_d_no);
        log_seriale(fine);
    }
    ex_set_timer(fin, (unsigned int)tieni_ms);
    while (ex_get_message(&msg)) {
        if (msg.msg == EXM_TIMER || msg.msg == EXM_CLOSE) break;
        ex_dispatch(&msg);
    }
    if (db) D.close(db);
    if (csv) D.close(csv);
    return g_d_no ? 1 : 0;
}

int main(int argc, char **argv)
{
    ExMsg        m;
    unsigned int sw = 0, sh = 0;
    int          i;
    char         titolo[160];

    if (argc > 1 && strcmp(argv[1], "-f") == 0)
        return figlie((argc > 2 && atoi(argv[2]) > 0) ? atoi(argv[2]) * 1000 : 3000);

    if (argc > 1 && (strcmp(argv[1], "-c") == 0 || strcmp(argv[1], "-t") == 0 ||
                     strcmp(argv[1], "-s") == 0 || strcmp(argv[1], "-g") == 0 ||
                     strcmp(argv[1], "-d") == 0 || strcmp(argv[1], "-a") == 0 ||
                     strcmp(argv[1], "-b") == 0 || strcmp(argv[1], "-e") == 0)) {
        unsigned int w0 = 0, h0 = 0;
        int          ms = (argc > 2 && atoi(argv[2]) > 0) ? atoi(argv[2]) * 1000 : 5000;

        ex_screen_size(&w0, &h0);
        if (w0 == 0) {
            printf("finestreprova: il server a finestre non risponde (exwin).\n");
            return 1;
        }
        if (argv[1][1] == 's') return telaio_prova(argc > 2 && atoi(argv[2]) > 0 ? ms : 3000);
        if (argv[1][1] == 'g') return griglia_prova(ms);
        if (argv[1][1] == 'a') return albero_prova(ms);
        if (argv[1][1] == 'b') return bordi_prova(ms);
        if (argv[1][1] == 'e') return elenco_prova(ms);
        if (argv[1][1] == 'd') return db_prova(ms, argc > 3 ? argv[3] : "127.0.0.1");
        return argv[1][1] == 'c' ? controlli(ms) : tasti(ms);
    }

    g_n = (argc > 1) ? atoi(argv[1]) : 40;
    if (g_n <= 0) g_n = 40;
    if (argc > 2 && atoi(argv[2]) > 0) g_tieni_ms = atoi(argv[2]) * 1000;

    ex_screen_size(&sw, &sh);
    if (sw == 0) {
        printf("finestreprova: il server a finestre non risponde (exwin).\n");
        return 1;
    }

    g_fin = (ExWindow *)calloc((unsigned int)g_n, sizeof(ExWindow));
    if (!g_fin) return 1;
    g_t0 = uptime_ms();

    for (i = 0; i < g_n; i++) {
        snprintf(titolo, sizeof(titolo),
                 "Finestra %d di %d, con un titolo piu' lungo dei 48 byte di una volta",
                 i + 1, g_n);
        g_fin[i] = ex_create("window", titolo, EX_CAPTION | EX_BORDER | EX_CLOSEBOX,
                             EX_AUTO, EX_AUTO, 420, 60, 0, 0, proc);
        if (g_fin[i]) {
            g_aperte++;
            proc(g_fin[i], EXM_PAINT, 0, 0);
        }
    }
    riga("FINESTRE aperte %d di %d", g_aperte, g_n);
    if (g_aperte == 0) return 1;

    /* the list comes when it changes; and a timer as a safety net */
    ex_track_windows(g_fin[0]);
    ex_set_timer(g_fin[0], 60000);

    while (ex_get_message(&m)) ex_dispatch(&m);
    return g_esito < 0 ? 1 : g_esito;
}
