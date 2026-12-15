/* =============================================================================
 * exwin/bin/exirc/exirc.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * exirc, the IRC client of ExWin (voce 166, the user, 7 December 2026: "mi
 * serve un client IRC per canali gia' esistenti allo stile di MIRC ma per
 * exwin, completo di tutte quelle funzionalita' per operare tranquillamente
 * con le varie opzioni").
 *
 *   +-----------+--------------------------------------+-----------+
 *   | Libera    | argomento del canale                 |           |
 *   |  #exos    |--------------------------------------| @gestore  |
 *   |  #debian  | [10:21] <nick> testo con i colori    | +voce     |
 *   |  amico    |                                      | utente    |
 *   +-----------+--------------------------------------+-----------+
 *   | /comandi e testo                                              |
 *   +---------------------------------------------------------------+
 *
 *     exirc                      the window; servers with "automatico" connect
 *     exirc irc://host[:porta]/canale   (ircs:// with TLS): the address
 *                                types of tipi.txt open here
 *
 * The window: a tree of servers, channels and private windows on the left,
 * the text in the middle (drawn here: vista.c), the nick list on the right,
 * the input line at the bottom. What it says to the network is in rete.c and
 * irc.c, the commands in comandi.c.
 * ============================================================================= */
#include "exirc.h"

EX_VERSIONE("exirc", EXIRC_VERSIONE);

#define MENU_H     20
#define ALB_W      170
#define UT_W       150
#define ARG_H      20
#define INPUT_H    22
#define STATO_H    18
#define SB_W       16
#define M          4

#define ID_ALBERO   10
#define ID_UTENTI   11
#define ID_INPUT    12
#define ID_SCORRI   13

enum {
    MN_SERVER = 100, MN_COLLEGA, MN_SCOLLEGA, MN_OPZIONI, MN_ESCI,
    MN_ENTRA, MN_LISTA, MN_MODI, MN_ESCI_CANALE, MN_CHIUDI, MN_PULISCI, MN_ARGOMENTO,
    MN_NICK, MN_VIA, MN_PRESENTE, MN_IGNORATI, MN_NOTIFICA, MN_DCC_MANDA, MN_DCC_ELENCO, MN_REGISTRO,
    MN_AIUTO, MN_INFO
};

Vista   **g_v;
int       g_n_v;
Vista    *g_att;
ExWindow  g_f;

static ExWindow g_albero, g_utenti, g_input, g_arg, g_stato, g_scorri, g_menu;
static int      g_w = 900, g_h = 600;
static int      g_vx, g_vy, g_vw, g_vh;            /* the text's rectangle */
static int      g_sel_a = -1, g_sel_b = -1, g_trascina;
static int      g_sporco, g_sporco_tutto, g_titolo_sporco, g_utenti_sporchi;
static char   **g_storia;
static int      g_n_storia, g_cap_storia, g_storia_i = -1;
static char     g_tab_pre[128], g_tab_testa[1024];
static int      g_tab_giro = -1;
static int      g_dentro_proc;

/* =============================================================================
 * Small things
 * ============================================================================= */
unsigned int ui_ora_ms(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned int)(t.tv_sec * 1000u + (unsigned int)(t.tv_nsec / 1000000));
}

void ui_stato(const char *fmt, ...)
{
    char    b[300];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    if (g_stato) { ex_set_text(g_stato, b); if (!g_dentro_proc) ex_redraw(g_stato); }
}

/* the taskbar entry blinks until the window gets the keyboard (wserver) */
void ui_lampeggia(void)
{
    if (g_f) ex_window_attention(g_f, 1);
}

/* =============================================================================
 * The tree
 * ============================================================================= */
static void testo_voce(Vista *v, char *b, unsigned int max)
{
    const char *segno = v->nuove == 3 ? "  !" : v->nuove == 2 ? "  *" : v->nuove == 1 ? "  +" : "";

    if (v->tipo == V_STATO) {
        Server     *s = v->srv;
        const char *st = !s ? "" : s->stato == 3 ? "" : s->stato ? " (collego...)" : " (scollegato)";

        snprintf(b, max, "%s%s%s", s && s->rete[0] ? s->rete : v->nome, st, segno);
    } else if (v->tipo == V_CANALE && !v->dentro) snprintf(b, max, "(%s)%s", v->nome, segno);
    else snprintf(b, max, "%s%s", v->nome, segno);
}

void ui_vista_nuova(Vista *v)
{
    char       b[200];
    ExTreeItem padre = 0;

    if (!g_albero) return;
    testo_voce(v, b, sizeof(b));
    if (v->tipo != V_STATO && v->srv && v->srv->v) padre = v->srv->v->voce;
    v->voce = ex_tree_add(g_albero, padre, b);
    ex_tree_set_data(g_albero, v->voce, (unsigned long)v);
    if (padre) ex_tree_expand(g_albero, padre, 1);
    if (!g_att) ui_mostra(v);
    else g_sporco_tutto = 1;
}

void ui_vista_via(Vista *v)
{
    int k;

    if (g_albero && v->voce) ex_tree_remove(g_albero, v->voce);
    v->voce = 0;
    if (g_att == v) {
        Vista *altra = 0;

        for (k = 0; k < g_n_v; k++) if (g_v[k] != v) { altra = g_v[k]; if (v->srv && g_v[k] == v->srv->v) break; }
        g_att = 0;
        if (altra) ui_mostra(altra);
    }
    g_sporco_tutto = 1;
}

void ui_aggiorna_voce(Vista *v)
{
    char b[200];

    if (!g_albero || !v || !v->voce) return;
    testo_voce(v, b, sizeof(b));
    ex_tree_set_text(g_albero, v->voce, b);
    g_sporco_tutto = 1;
}

/* =============================================================================
 * What the window shows
 * ============================================================================= */
static void riempi_utenti(void)
{
    int k;

    ex_list_clear(g_utenti);
    if (!g_att || g_att->tipo != V_CANALE) return;
    for (k = 0; k < g_att->n_ut; k++) {
        char r[100];

        snprintf(r, sizeof(r), "%c%s%s", g_att->ut[k].pref[0] ? g_att->ut[k].pref[0] : ' ', g_att->ut[k].nick,
                 g_att->ut[k].via ? " (via)" : "");
        ex_list_add(g_utenti, r);
    }
}

void ui_aggiorna_utenti(Vista *v)
{
    if (v == g_att) g_utenti_sporchi = 1;
}

void ui_aggiorna_titolo(void)
{
    g_titolo_sporco = 1;
}

static void titolo(void)
{
    char        t[300], a[600];
    Vista      *v = g_att;
    Server     *s = v ? v->srv : 0;

    if (!v) { ex_set_title(g_f, "exirc"); ex_set_text(g_arg, ""); return; }
    if (v->tipo == V_CANALE)
        snprintf(t, sizeof(t), "exirc - %s %s(%d) - %s%s", v->nome, v->modi, v->n_ut, s ? s->nick : "",
                 s && s->via ? " (assente)" : "");
    else if (v->tipo == V_STATO)
        snprintf(t, sizeof(t), "exirc - %s - %s%s", s && s->rete[0] ? s->rete : v->nome, s ? s->nick : "",
                 s && s->stato == 3 ? "" : " (scollegato)");
    else snprintf(t, sizeof(t), "exirc - %s - %s", v->nome, s ? s->nick : "");
    ex_set_title(g_f, t);
    if (v->tipo == V_CANALE) {
        char *p = vista_riga_piana(v->argomento ? v->argomento : "");

        snprintf(a, sizeof(a), "%s", p ? p : "");
        free(p);
    } else if (v->tipo == V_STATO && s) snprintf(a, sizeof(a), "%s:%u%s", s->cfg->host, s->cfg->porta, s->tls ? " (TLS)" : "");
    else if (v->tipo == V_DCC) snprintf(a, sizeof(a), "DCC CHAT diretta");
    else snprintf(a, sizeof(a), "Conversazione privata con %s", v->nome);
    ex_set_text(g_arg, a);
}

static void scorri_limiti(void)
{
    int pagina = g_vh / vista_alto_riga(), n = g_att ? g_att->n : 0, max = n > 0 ? n - 1 : 0;

    if (!g_scorri) return;
    ex_scroll_set_range(g_scorri, (unsigned int)max, (unsigned int)(pagina > 0 ? pagina : 1));
    ex_scroll_set_pos(g_scorri, (unsigned int)(g_att && g_att->scorri < n ? max - g_att->scorri : 0));
}

static void disegna_testo(void)
{
    vista_disegna(g_att, g_vx, g_vy, g_vw, g_vh, g_sel_a, g_sel_b);
    ex_draw_sunken(g_f, g_vx - 1, g_vy - 1, g_vw + 2, g_vh + 2);
}

static void disegna(void)
{
    if (g_titolo_sporco) { titolo(); g_titolo_sporco = 0; }
    if (g_utenti_sporchi) { riempi_utenti(); g_utenti_sporchi = 0; }
    scorri_limiti();
    ex_fill_rect(g_f, 0, 0, g_w, g_h, ex_tema_colore(EX_TC_FONDO));
    ex_draw_children(g_f);
    disegna_testo();
    ex_update(g_f);
    g_sporco = g_sporco_tutto = 0;
}

/* what changed since the last time, drawn at once. Called between
 * messages and after a connection was read: never half way through the
 * window procedure (the proc wrapper calls it at its end) */
void ui_flush(void)
{
    if (g_sporco_tutto || g_titolo_sporco || g_utenti_sporchi) { disegna(); return; }
    if (g_sporco) {
        scorri_limiti();
        /* (14/12) ex_redraw does no scroll bar (it answers 0): the thumb
         * stayed where it was while lines came; the controls into the
         * buffer, then the text over them, the bar sent with the text */
        ex_draw_children(g_f);
        disegna_testo();
        ex_update_rect(g_f, g_vx - 1, g_vy - 1, g_vw + 2 + SB_W, g_vh + 2);
        g_sporco = 0;
    }
}

void ui_aggiorna_testo(Vista *v)
{
    if (v == g_att) g_sporco = 1;
}

void ui_mostra(Vista *v)
{
    if (!v) return;
    g_att = v;
    v->nuove = 0;
    g_sel_a = g_sel_b = -1;
    if (v->voce && ex_tree_get_selected(g_albero) != v->voce) ex_tree_select(g_albero, v->voce);
    ui_aggiorna_voce(v);
    g_titolo_sporco = g_utenti_sporchi = g_sporco_tutto = 1;
}

static void disponi(void)
{
    int top = MENU_H + M, basso = g_h - STATO_H - INPUT_H - 2 * M;
    int cx = M + ALB_W + M, cw = g_w - cx - UT_W - 2 * M;

    if (cw < 100) cw = 100;
    ex_move(g_albero, M, top);           ex_resize(g_albero, ALB_W, basso - top);
    ex_move(g_arg, cx, top);             ex_resize(g_arg, cw, ARG_H);
    g_vx = cx + 1; g_vy = top + ARG_H + M + 1;
    g_vw = cw - SB_W - 2; g_vh = basso - g_vy - 1;
    if (g_vh < 20) g_vh = 20;
    ex_move(g_scorri, cx + cw - SB_W, g_vy - 1); ex_resize(g_scorri, SB_W, g_vh + 2);
    ex_move(g_utenti, cx + cw + M, top); ex_resize(g_utenti, UT_W, basso - top);
    ex_move(g_input, M, basso + M);      ex_resize(g_input, g_w - 2 * M, INPUT_H);
    ex_move(g_stato, M, g_h - STATO_H);  ex_resize(g_stato, g_w - 2 * M, STATO_H - 2);
}

/* =============================================================================
 * The input line
 * ============================================================================= */
static void storia_metti(const char *t)
{
    char **n;

    if (g_n_storia && strcmp(g_storia[g_n_storia - 1], t) == 0) return;
    if (g_n_storia >= 500) {                    /* the oldest go */
        free(g_storia[0]);
        memmove(g_storia, g_storia + 1, sizeof(char *) * (size_t)(g_n_storia - 1));
        g_n_storia--;
    }
    n = (char **)mem_cresci(g_storia, &g_cap_storia, g_n_storia + 1, sizeof(char *));
    if (!n) return;
    g_storia = n;
    g_storia[g_n_storia] = cfg_dup(t);
    if (g_storia[g_n_storia]) g_n_storia++;
}

static void invio(void)
{
    char *t = cfg_dup(ex_get_text(g_input));

    if (!t) return;
    ex_set_text(g_input, "");
    g_storia_i = -1;
    g_tab_giro = -1;
    if (t[0]) {
        storia_metti(t);
        if (g_att) g_att->scorri = 0;
        cmd_esegui(g_att, t);
    }
    free(t);
}

static void storia(int su)
{
    if (!g_n_storia) return;
    if (su) g_storia_i = g_storia_i < 0 ? g_n_storia - 1 : (g_storia_i > 0 ? g_storia_i - 1 : 0);
    else {
        if (g_storia_i < 0) return;
        g_storia_i++;
        if (g_storia_i >= g_n_storia) { g_storia_i = -1; ex_set_text(g_input, ""); return; }
    }
    ex_set_text(g_input, g_storia[g_storia_i]);
}

/* Tab: the word before the end completes, again and again goes round */
static void completa(void)
{
    const char *t = ex_get_text(g_input), *p, *c;
    char        nuovo[1200];

    if (g_tab_giro < 0) {
        size_t l = strlen(t);

        p = t + l;
        while (p > t && p[-1] != ' ') p--;
        copia(g_tab_pre, sizeof(g_tab_pre), p);
        copia(g_tab_testa, sizeof(g_tab_testa), t);
        g_tab_testa[p - t < (long)sizeof(g_tab_testa) ? p - t : (long)sizeof(g_tab_testa) - 1] = 0;
        g_tab_giro = 0;
    } else g_tab_giro++;
    c = cmd_completa(g_att, g_tab_pre, g_tab_giro);
    if (!c && g_tab_giro > 0) { g_tab_giro = 0; c = cmd_completa(g_att, g_tab_pre, 0); }
    if (!c) { g_tab_giro = -1; return; }
    /* a nick at the start of the line gets ": " as in mIRC */
    snprintf(nuovo, sizeof(nuovo), "%s%s%s", g_tab_testa, c,
             (!g_tab_testa[0] && c[0] != '/' && g_att && g_att->tipo == V_CANALE && !irc_e_canale(g_att->srv, c)) ? ": " : " ");
    ex_set_text(g_input, nuovo);
}

static void aggiungi_codice(char c)
{
    const char *t = ex_get_text(g_input);
    size_t      l = strlen(t);
    char       *n = (char *)malloc(l + 2);

    if (!n) return;
    memcpy(n, t, l);
    n[l] = c;
    n[l + 1] = 0;
    ex_set_text(g_input, n);
    free(n);
}

/* =============================================================================
 * Menus on the right button
 * ============================================================================= */
static void menu_nick(int x, int y)
{
    static const char *voci[] = {
        "Privato (query)", "Whois", "-", "Op", "DeOp", "Voice", "DeVoice", "-", "Kick", "Ban", "Kick + Ban",
        "-", "Ignora", "CTCP Ping", "CTCP Version", "CTCP Time", "-", "DCC: manda un file...", "DCC: chat"
    };
    static const char *cmd[] = {
        "/query %s", "/whois %s", 0, "/op %s", "/deop %s", "/voice %s", "/devoice %s", 0, "/kick %s",
        "/ban %s", "/kb %s", 0, "/ignore %s", "/ping %s", "/version %s", "/time %s", 0, "/dcc send %s", "/dcc chat %s"
    };
    unsigned int sel = ex_list_get_selected(g_utenti);
    int          r;
    char         nick[80], b[200];

    if (!g_att || g_att->tipo != V_CANALE || (int)sel >= g_att->n_ut) return;
    copia(nick, sizeof(nick), g_att->ut[sel].nick);
    r = ex_popup_menu(g_f, x, y, voci, (int)(sizeof(voci) / sizeof(voci[0])));
    if (r < 0 || !cmd[r]) return;
    snprintf(b, sizeof(b), cmd[r], nick);
    cmd_esegui(g_att, b);
}

static void menu_albero(int x, int y)
{
    ExTreeItem it = ex_tree_get_selected(g_albero);
    Vista     *v = it ? (Vista *)ex_tree_get_data(g_albero, it) : 0;
    int        r;

    if (!v) return;
    if (v->tipo == V_STATO) {
        static const char *voci[] = { "Collegati", "Scollega", "Elenco dei canali...", "-", "Chiudi" };

        r = ex_popup_menu(g_f, x, y, voci, 5);
        if (r == 0) srv_collega(v->srv);
        else if (r == 1) cmd_esegui(v, "/disconnect");
        else if (r == 2) cmd_esegui(v, "/list");
        else if (r == 4) srv_via(v->srv);
    } else if (v->tipo == V_CANALE) {
        static const char *voci[] = { "Rientra", "Esci dal canale", "Modi del canale...", "-", "Chiudi" };

        r = ex_popup_menu(g_f, x, y, voci, 5);
        if (r == 0) { char b[200]; snprintf(b, sizeof(b), "/join %s", v->nome); cmd_esegui(v, b); }
        else if (r == 1) cmd_esegui(v, "/part");
        else if (r == 2) dlg_modi_canale(v);
        else if (r == 4) cmd_esegui(v, "/close");
    } else {
        static const char *voci[] = { "Whois", "-", "Chiudi" };

        r = ex_popup_menu(g_f, x, y, voci, 3);
        if (r == 0) cmd_esegui(v, "/whois");
        else if (r == 2) cmd_esegui(v, "/close");
    }
    g_sporco_tutto = 1;
}

static void copia_selezione(void)
{
    int    a = g_sel_a < g_sel_b ? g_sel_a : g_sel_b, b = g_sel_a < g_sel_b ? g_sel_b : g_sel_a, k;
    size_t l = 0;
    char  *t;

    if (!g_att || a < 0 || b >= g_att->n) return;
    for (k = a; k <= b; k++) l += strlen(g_att->righe[k].testo) + 1;
    t = (char *)malloc(l + 1);
    if (!t) return;
    t[0] = 0;
    for (k = a; k <= b; k++) {
        char *p = vista_riga_piana(g_att->righe[k].testo);

        if (p) { strcat(t, p); free(p); }
        if (k < b) strcat(t, "\n");
    }
    ex_clipboard_set(t, (unsigned int)strlen(t));
    ui_stato("Copiate %d righe", b - a + 1);
    free(t);
}

static void menu_testo(int x, int y)
{
    static const char *voci[] = { "Copia", "Pulisci", "-", "Apri il registro" };
    int r = ex_popup_menu(g_f, x, y, voci, 4);

    if (r == 0) copia_selezione();
    else if (r == 1 && g_att) vista_svuota(g_att);
    else if (r == 3 && g_att) {
        if (!g_op.log) { ui_stato("Il registro e' spento: File > Opzioni"); return; }
        vista_log_apri(g_att);
        {
            char *b = cfg_espandi(g_op.cartella_log);

            if (b) { ex_open_file(b, 0, 0); free(b); }
        }
    }
}

static void doppio_clic_testo(int mx, int my)
{
    char w[512];

    vista_parola_a(g_att, g_vx, g_vy, g_vw, g_vh, mx, my, w, sizeof(w));
    if (!w[0] || !g_att) return;
    if (strncmp(w, "http://", 7) == 0 || strncmp(w, "https://", 8) == 0 || strncmp(w, "www.", 4) == 0) {
        char  prog[200], url[520];
        char *argv[3];

        snprintf(url, sizeof(url), "%s%s", strncmp(w, "www.", 4) == 0 ? "http://" : "", w);
        if (ex_type_program("http:", prog, sizeof(prog))) {
            argv[0] = prog; argv[1] = url; argv[2] = 0;
            ex_spawn_program(prog, argv, "browser");
            ui_stato("Apro %s", url);
        } else {
            ex_clipboard_set(url, (unsigned int)strlen(url));
            ui_stato("Nessun programma per http: indirizzo copiato");
        }
        return;
    }
    if (g_att->srv && irc_e_canale(g_att->srv, w)) {
        char b[600];

        snprintf(b, sizeof(b), "/join %s", w);
        cmd_esegui(g_att, b);
        return;
    }
    {
        char n[200];
        size_t l;

        copia(n, sizeof(n), w);
        if (n[0] == '<') memmove(n, n + 1, strlen(n));
        l = strlen(n);
        while (l && (n[l - 1] == '>' || n[l - 1] == ':' || n[l - 1] == ',')) n[--l] = 0;
        if (n[0] && strchr("@%+~&", n[0])) memmove(n, n + 1, strlen(n));
        if (g_att->tipo == V_CANALE && vista_utente(g_att, n)) {
            char b[300];

            snprintf(b, sizeof(b), "/query %s", n);
            cmd_esegui(g_att, b);
        }
    }
}

static int nel_testo(int x, int y)
{
    return x >= g_vx && x < g_vx + g_vw && y >= g_vy && y < g_vy + g_vh;
}

/* Alt+N: the N-th window in the tree's order */
static void vai_a(int n)
{
    int k, c = 0;

    for (k = 0; k < g_n_srv; k++) {
        int j;

        if (++c == n) { ui_mostra(g_srv[k]->v); return; }
        for (j = 0; j < g_n_v; j++)
            if (g_v[j]->srv == g_srv[k] && g_v[j]->tipo != V_STATO && ++c == n) { ui_mostra(g_v[j]); return; }
    }
}

static void prossima(int verso)
{
    int k;

    for (k = 0; k < g_n_v; k++) if (g_v[k] == g_att) break;
    if (!g_n_v) return;
    k = (k + verso + g_n_v) % g_n_v;
    ui_mostra(g_v[k]);
}

/* =============================================================================
 * The window procedure
 * ============================================================================= */
static long proc_vera(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    unsigned int k;

    switch (msg) {
    case EXM_CLOSE:
        cmd_esegui(g_att, "/exit");
        ex_quit(0);
        return 0;

    case EXM_TIMER:
        srv_giro();
        return EX_NO_REDRAW;

    case EXM_PAINT:
        disegna();
        return EX_NO_REDRAW;

    case EXM_SIZE:
        g_w = EX_X(lp); g_h = EX_Y(lp);
        disponi();
        disegna();
        return EX_NO_REDRAW;

    case EXM_KEY:
        k = wp & KBD_KEY_MASK;
        if (k != '\t') g_tab_giro = -1;
        if ((wp & KBD_MOD_ALT) && k >= '1' && k <= '9') { vai_a((int)(k - '0')); return 0; }
        if (wp & KBD_MOD_CTRL) {
            switch (k | 0x20) {
            case 'b': aggiungi_codice(2); return 0;
            case 'k': aggiungi_codice(3); return 0;
            case 'u': aggiungi_codice(0x1F); return 0;
            case 'o': aggiungi_codice(0x0F); return 0;
            case 'i': aggiungi_codice(0x1D); return 0;
            case 'r': aggiungi_codice(0x16); return 0;
            case 'w': cmd_esegui(g_att, "/close"); return 0;
            case 'c': if (g_sel_a >= 0) copia_selezione(); return EX_NO_REDRAW;
            case 'l': if (g_att) vista_svuota(g_att); return 0;
            }
            if (k == '\t' || k == KBD_K_PGDN) { prossima(1); return 0; }
            if (k == KBD_K_PGUP) { prossima(-1); return 0; }
        }
        if (k == '\n' || k == '\r') { invio(); return 0; }
        if (k == '\t') { completa(); return 0; }
        if (k == KBD_K_UP) { storia(1); return 0; }
        if (k == KBD_K_DOWN) { storia(0); return 0; }
        if ((k == KBD_K_PGUP || k == KBD_K_PGDN) && g_att) {
            int pag = g_vh / vista_alto_riga() / 2;

            if (pag < 1) pag = 1;
            g_att->scorri += k == KBD_K_PGUP ? pag : -pag;
            if (g_att->scorri > g_att->n - 1) g_att->scorri = g_att->n > 0 ? g_att->n - 1 : 0;
            if (g_att->scorri < 0) g_att->scorri = 0;
            return 0;
        }
        return ex_default_proc(f, msg, wp, lp);

    case EXM_WHEEL:
        if (nel_testo(EX_X(lp), EX_Y(lp)) && g_att) {
            g_att->scorri -= (int)wp * EX_WHEEL_LINES;
            if (g_att->scorri > g_att->n - 1) g_att->scorri = g_att->n > 0 ? g_att->n - 1 : 0;
            if (g_att->scorri < 0) g_att->scorri = 0;
            return 0;
        }
        return ex_default_proc(f, msg, wp, lp);

    case EXM_MOUSE_DOWN:
        if (nel_testo(EX_X(lp), EX_Y(lp))) {
            g_sel_a = g_sel_b = vista_riga_a(g_att, g_vy, g_vw, g_vh, EX_Y(lp));
            g_trascina = 1;
            ex_set_focus(g_input);
            return 0;
        }
        return ex_default_proc(f, msg, wp, lp);

    case EXM_MOUSE_MOVE:
        if (g_trascina) {
            int r = vista_riga_a(g_att, g_vy, g_vw, g_vh, EX_Y(lp));

            if (r >= 0 && r != g_sel_b) { g_sel_b = r; g_sporco = 1; }
            return EX_NO_REDRAW;
        }
        return ex_default_proc(f, msg, wp, lp);

    case EXM_MOUSE_UP:
        if (g_trascina) {
            g_trascina = 0;
            if (g_sel_a >= 0 && g_sel_a != g_sel_b) copia_selezione();   /* as mIRC: chosen = copied */
            else g_sel_a = g_sel_b = -1;
            return 0;
        }
        return ex_default_proc(f, msg, wp, lp);

    case EXM_DOUBLE_CLICK:
        if (nel_testo(EX_X(lp), EX_Y(lp))) { g_sel_a = g_sel_b = -1; doppio_clic_testo(EX_X(lp), EX_Y(lp)); return 0; }
        return ex_default_proc(f, msg, wp, lp);

    case EXM_RIGHT_CLICK:
        if ((ExWindow)wp == g_utenti || wp == ID_UTENTI) { menu_nick(EX_X(lp), EX_Y(lp)); return 0; }
        if ((ExWindow)wp == g_albero || wp == ID_ALBERO) { menu_albero(EX_X(lp), EX_Y(lp)); return 0; }
        if (nel_testo(EX_X(lp), EX_Y(lp))) { menu_testo(EX_X(lp), EX_Y(lp)); return 0; }
        return ex_default_proc(f, msg, wp, lp);

    case EXM_COMMAND:
        if (wp == ID_ALBERO) {
            ExTreeItem it = ex_tree_get_selected(g_albero);
            Vista     *v = it ? (Vista *)ex_tree_get_data(g_albero, it) : 0;

            if (EX_TREE_EVENT(lp) == EX_TREE_SELECT && v && v != g_att) ui_mostra(v);
            if (EX_TREE_EVENT(lp) == EX_TREE_ACTIVATE) ex_set_focus(g_input);
            return 0;
        }
        if (wp == ID_UTENTI) {
            if (EX_IS_OPEN(lp)) {
                unsigned int sel = ex_list_get_selected(g_utenti);

                if (g_att && g_att->tipo == V_CANALE && (int)sel < g_att->n_ut) {
                    char b[200];

                    snprintf(b, sizeof(b), "/query %s", g_att->ut[sel].nick);
                    cmd_esegui(g_att, b);
                }
            }
            return 0;
        }
        if (wp == ID_SCORRI && g_att) {
            int max = g_att->n > 0 ? g_att->n - 1 : 0;

            g_att->scorri = max - (int)lp;
            if (g_att->scorri < 0) g_att->scorri = 0;
            g_sporco = 1;
            return EX_NO_REDRAW;
        }
        switch (wp) {
        case MN_SERVER:   dlg_server(); return 0;
        case MN_COLLEGA:  if (g_att && g_att->srv) srv_collega(g_att->srv); else dlg_server(); return 0;
        case MN_SCOLLEGA: cmd_esegui(g_att, "/disconnect"); return 0;
        case MN_OPZIONI:  dlg_opzioni(); return 0;
        case MN_ESCI:     cmd_esegui(g_att, "/exit"); ex_quit(0); return 0;
        case MN_ENTRA: {
            char c[200] = "#";

            if (ex_dlg_chiedi("Entra in un canale", "Canale (con la chiave dopo uno spazio):", "Entra", c, sizeof(c)) && c[0]) {
                char b[260];

                snprintf(b, sizeof(b), "/join %s", c);
                cmd_esegui(g_att, b);
            }
            return 0;
        }
        case MN_LISTA:    cmd_esegui(g_att, "/list"); return 0;
        case MN_MODI:     if (g_att && g_att->tipo == V_CANALE) dlg_modi_canale(g_att); else ui_stato("Scegli un canale"); return 0;
        case MN_ESCI_CANALE: cmd_esegui(g_att, "/part"); return 0;
        case MN_CHIUDI:   cmd_esegui(g_att, "/close"); return 0;
        case MN_PULISCI:  if (g_att) vista_svuota(g_att); return 0;
        case MN_ARGOMENTO: {
            char t[400];

            if (!g_att || g_att->tipo != V_CANALE) { ui_stato("Scegli un canale"); return 0; }
            {
                char *p = vista_riga_piana(g_att->argomento ? g_att->argomento : "");

                copia(t, sizeof(t), p ? p : "");
                free(p);
            }
            if (ex_dlg_chiedi("Argomento del canale", g_att->nome, "Cambia", t, sizeof(t))) {
                char b[460];

                snprintf(b, sizeof(b), "/topic %s", t);
                cmd_esegui(g_att, b);
            }
            return 0;
        }
        case MN_NICK: {
            char n[64];

            copia(n, sizeof(n), g_att && g_att->srv ? g_att->srv->nick : g_op.nick);
            if (ex_dlg_chiedi("Cambia nick", "Il nuovo nick:", "Cambia", n, sizeof(n)) && n[0]) {
                char b[100];

                snprintf(b, sizeof(b), "/nick %s", n);
                cmd_esegui(g_att, b);
            }
            return 0;
        }
        case MN_VIA: {
            char m[200] = "";

            if (ex_dlg_chiedi("Assente", "Il motivo:", "Assente", m, sizeof(m))) {
                char b[240];

                snprintf(b, sizeof(b), "/away %s", m[0] ? m : "Assente");
                cmd_esegui(g_att, b);
            }
            return 0;
        }
        case MN_PRESENTE:  cmd_esegui(g_att, "/back"); return 0;
        case MN_IGNORATI:  cmd_esegui(g_att, "/ignore"); return 0;
        case MN_NOTIFICA:  cmd_esegui(g_att, "/notify"); return 0;
        case MN_DCC_MANDA: {
            char n[64] = "";

            if (g_att && g_att->tipo == V_PRIVATO) copia(n, sizeof(n), g_att->nome);
            if (ex_dlg_chiedi("DCC: manda un file", "A chi:", "Avanti", n, sizeof(n)) && n[0]) {
                char b[100];

                snprintf(b, sizeof(b), "/dcc send %s", n);
                cmd_esegui(g_att, b);
            }
            return 0;
        }
        case MN_DCC_ELENCO: cmd_esegui(g_att, "/dcc list"); return 0;
        case MN_REGISTRO:   menu_testo(g_vx + 10, g_vy + 10); return 0;
        case MN_AIUTO:      cmd_esegui(g_att, "/help"); return 0;
        case MN_INFO:       dlg_info(); return 0;
        }
        return 0;

    default:
        return ex_default_proc(f, msg, wp, lp);
    }
}

static long proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    long r;

    g_dentro_proc++;
    r = proc_vera(f, msg, wp, lp);
    g_dentro_proc--;
    /* a dirty part without a full redraw coming: draw it now */
    if (!g_dentro_proc && r == EX_NO_REDRAW) ui_flush();
    if (!g_dentro_proc && r != EX_NO_REDRAW && msg != EXM_PAINT) {
        if (g_titolo_sporco) { titolo(); g_titolo_sporco = 0; }
        if (g_utenti_sporchi) { riempi_utenti(); g_utenti_sporchi = 0; }
    }
    return r;
}

/* =============================================================================
 * irc://host[:porta]/canale, ircs://...
 * ============================================================================= */
static void indirizzo(const char *u)
{
    char        h[200], b[300], *c, *p;
    int         tls = strncmp(u, "ircs://", 7) == 0;
    const char *r = strstr(u, "://");

    if (!r) return;
    copia(h, sizeof(h), r + 3);
    c = strchr(h, '/');
    if (c) *c++ = 0;
    p = strchr(h, ':');
    snprintf(b, sizeof(b), "/server %s%s%s", h, !p ? (tls ? ":6697" : ":6667") : "", tls ? " +tls" : "");
    cmd_esegui(g_att, b);
    if (c && *c && g_n_srv) {
        Server *s = g_srv[g_n_srv - 1];
        char   *n = (char *)malloc(strlen(c) + 2);

        if (n) {
            sprintf(n, "%s%s", (c[0] == '#' || c[0] == '&') ? "" : "#", c);
            if ((p = strchr(n, '?')) != 0) *p = 0;
            free(s->cfg->canali);
            s->cfg->canali = n;
        }
    }
}

int main(int argc, char **argv)
{
    ExMsg        m;
    unsigned int sw = 0, sh = 0;
    int          i;

    ex_screen_size(&sw, &sh);
    if (sw == 0) {
        printf("exirc: il server a finestre non risponde.\n");
        return 1;
    }
    cfg_carica();
    if ((int)sw < g_w + 20) g_w = (int)sw - 20;
    if ((int)sh < g_h + 60) g_h = (int)sh - 60;
    g_f = ex_create("window", "exirc", EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_RESIZABLE,
                    EX_AUTO, EX_AUTO, g_w, g_h, 0, 0, proc);
    if (!g_f) { printf("exirc: non riesco a creare la finestra\n"); return 1; }

    g_menu = ex_menu_bar(g_f);
    ex_menu_add_item(g_menu, "File", "Elenco dei server...", MN_SERVER);
    ex_menu_add_item(g_menu, "File", "Collegati", MN_COLLEGA);
    ex_menu_add_item(g_menu, "File", "Scollega", MN_SCOLLEGA);
    ex_menu_add_item(g_menu, "File", "Opzioni...", MN_OPZIONI);
    ex_menu_add_item(g_menu, "File", "Esci", MN_ESCI);
    ex_menu_add_item(g_menu, "Canale", "Entra in un canale...", MN_ENTRA);
    ex_menu_add_item(g_menu, "Canale", "Elenco dei canali...", MN_LISTA);
    ex_menu_add_item(g_menu, "Canale", "Argomento...", MN_ARGOMENTO);
    ex_menu_add_item(g_menu, "Canale", "Modi del canale...", MN_MODI);
    ex_menu_add_item(g_menu, "Canale", "Esci dal canale", MN_ESCI_CANALE);
    ex_menu_add_item(g_menu, "Canale", "Chiudi la finestra\tCtrl+W", MN_CHIUDI);
    ex_menu_add_item(g_menu, "Canale", "Pulisci\tCtrl+L", MN_PULISCI);
    ex_menu_add_item(g_menu, "Canale", "Registro", MN_REGISTRO);
    ex_menu_add_item(g_menu, "Strumenti", "Cambia nick...", MN_NICK);
    ex_menu_add_item(g_menu, "Strumenti", "Assente...", MN_VIA);
    ex_menu_add_item(g_menu, "Strumenti", "Presente", MN_PRESENTE);
    ex_menu_add_item(g_menu, "Strumenti", "Ignorati", MN_IGNORATI);
    ex_menu_add_item(g_menu, "Strumenti", "Notifica", MN_NOTIFICA);
    ex_menu_add_item(g_menu, "Strumenti", "DCC: manda un file...", MN_DCC_MANDA);
    ex_menu_add_item(g_menu, "Strumenti", "DCC: trasferimenti", MN_DCC_ELENCO);
    ex_menu_add_item(g_menu, "?", "Comandi", MN_AIUTO);
    ex_menu_add_item(g_menu, "?", "Informazioni su exirc", MN_INFO);

    g_albero = ex_create("tree", "", EX_CHILD, 0, 0, ALB_W, 200, g_f, ID_ALBERO, 0);
    g_arg    = ex_create("label", "", EX_CHILD | EX_NOWRAP, 0, 0, 10, 10, g_f, 0, 0);
    g_scorri = ex_create("scrollbar", "", EX_CHILD, 0, 0, SB_W, 100, g_f, ID_SCORRI, 0);
    g_utenti = ex_create("list", "", EX_CHILD, 0, 0, UT_W, 200, g_f, ID_UTENTI, 0);
    g_stato  = ex_create("label", "", EX_CHILD | EX_NOWRAP, 0, 0, 10, 10, g_f, 0, 0);
    g_input  = ex_create("textbox", "", EX_CHILD, 0, 0, 10, 10, g_f, ID_INPUT, 0);
    if (!g_albero || !g_arg || !g_utenti || !g_stato || !g_input || !g_scorri) {
        printf("exirc: non riesco a creare i controlli (albero %u, argomento %u, utenti %u, stato %u, riga %u, barra %u)\n",
               (unsigned int)g_albero, (unsigned int)g_arg, (unsigned int)g_utenti, (unsigned int)g_stato,
               (unsigned int)g_input, (unsigned int)g_scorri);
        return 1;
    }
    ex_tab_content(g_f, 1);                 /* Tab in the input line completes */
    disponi();
    ex_set_focus(g_input);

    /* the servers to connect at once, or the list */
    {
        int fatti = 0;

        for (i = 1; i < argc; i++)
            if (strncmp(argv[i], "irc://", 6) == 0 || strncmp(argv[i], "ircs://", 7) == 0) { indirizzo(argv[i]); fatti++; }
        for (i = 0; !fatti && i < g_op.n_server; i++)
            if (g_op.server[i].automatico) {
                Server *s = srv_nuovo(&g_op.server[i]);

                if (s) { disegna(); srv_collega(s); fatti++; }
            }
        if (!g_n_v) {
            Vista *v = vista_nuova(0, V_STATO, "exirc");

            if (v) {
                vista_scrivi(v, R_INFO, "exirc %s - il client IRC di EX-OS", EXIRC_VERSIONE);
                vista_scrivi(v, R_INFO, "File > Elenco dei server per collegarti, oppure scrivi /server indirizzo[:porta] [+tls]");
                vista_scrivi(v, R_INFO, "? > Comandi per l'elenco dei comandi.");
            }
        }
    }
    ex_set_timer(g_f, 200);
    disegna();

    while (ex_get_message(&m)) {
        ex_dispatch(&m);
        ui_flush();
    }
    return 0;
}
