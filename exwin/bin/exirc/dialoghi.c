/* =============================================================================
 * exwin/bin/exirc/dialoghi.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * The windows besides the main one: the server list and its form, the
 * options, the channel list (/LIST with a filter), a channel's modes, About.
 *
 * ! THE MODAL ONES RUN THEIR OWN MESSAGE LOOP, as exdlg's: the connections
 * go on being read (ex_watch_fd) while a form is open.
 * ============================================================================= */
#include "exirc.h"

#define RIGA_H   24
#define ETI_W    150

/* =============================================================================
 * A form: labels, boxes and checkboxes in a column, OK and Annulla
 * ============================================================================= */
enum { C_TESTO, C_PASSWORD, C_SPUNTA };

typedef struct {
    const char *etichetta;
    int         tipo;
    char      **str;        /* C_TESTO, C_PASSWORD */
    int        *num;        /* C_SPUNTA, or a number in a C_TESTO */
    unsigned int *unum;
    ExWindow    c;
} Campo;

static int g_modulo_fatto;

#define ID_OK      1
#define ID_ANNULLA 2

static long modulo_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    if (msg == EXM_CLOSE) { g_modulo_fatto = 2; return 0; }
    if (msg == EXM_COMMAND && wp == ID_OK) { g_modulo_fatto = 1; return 0; }
    if (msg == EXM_COMMAND && wp == ID_ANNULLA) { g_modulo_fatto = 2; return 0; }
    if (msg == EXM_KEY) {
        unsigned int k = wp & KBD_KEY_MASK;

        if (k == 27) { g_modulo_fatto = 2; return 0; }
        if (k == '\n' || k == '\r') { g_modulo_fatto = 1; return 0; }
    }
    return ex_default_proc(f, msg, wp, lp);
}

static int modulo(const char *titolo, Campo *c, int n)
{
    unsigned int sw, sh;
    int          w = 560, h = 60 + n * RIGA_H + 40, x, y, i;
    ExWindow     f;
    ExMsg        m;
    char         num[32];

    ex_screen_size(&sw, &sh);
    if ((int)sh < h + 40) h = (int)sh - 40;
    x = (int)sw > w ? ((int)sw - w) / 2 : 0;
    y = (int)sh > h ? ((int)sh - h) / 2 : 0;
    f = ex_create("window", titolo, EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_TOPMOST | EX_MODAL,
                  x, y, w, h, 0, 0, modulo_proc);
    if (!f) return 0;
    for (i = 0; i < n; i++) {
        int yy = 30 + i * RIGA_H;

        if (c[i].tipo == C_SPUNTA) {
            c[i].c = ex_create("checkbox", c[i].etichetta, EX_CHILD, 12, yy, w - 24, 20, f, 0, 0);
            ex_set_checked(c[i].c, c[i].num && *c[i].num);
            continue;
        }
        ex_create("label", c[i].etichetta, EX_CHILD, 12, yy + 2, ETI_W, 18, f, 0, 0);
        c[i].c = ex_create("textbox", "", EX_CHILD | (c[i].tipo == C_PASSWORD ? EX_PASSWORD : 0),
                           12 + ETI_W, yy, w - 24 - ETI_W, 20, f, 0, 0);
        if (c[i].str) ex_set_text(c[i].c, *c[i].str ? *c[i].str : "");
        else if (c[i].num) { snprintf(num, sizeof(num), "%d", *c[i].num); ex_set_text(c[i].c, num); }
        else if (c[i].unum) { snprintf(num, sizeof(num), "%u", *c[i].unum); ex_set_text(c[i].c, num); }
    }
    ex_create("button", "Va bene", EX_CHILD, w - 220, h - 36, 100, 26, f, ID_OK, 0);
    ex_create("button", "Annulla", EX_CHILD, w - 112, h - 36, 100, 26, f, ID_ANNULLA, 0);
    for (i = 0; i < n; i++) if (c[i].tipo != C_SPUNTA) { ex_set_focus(c[i].c); break; }
    ex_default_proc(f, EXM_PAINT, 0, 0);
    ex_update(f);
    g_modulo_fatto = 0;
    while (!g_modulo_fatto && ex_get_message(&m)) ex_dispatch(&m);
    if (g_modulo_fatto == 1)
        for (i = 0; i < n; i++) {
            if (c[i].tipo == C_SPUNTA) { if (c[i].num) *c[i].num = ex_is_checked(c[i].c); continue; }
            if (c[i].str) { free(*c[i].str); *c[i].str = cfg_dup(ex_get_text(c[i].c)); }
            else if (c[i].num) *c[i].num = atoi(ex_get_text(c[i].c));
            else if (c[i].unum) *c[i].unum = (unsigned int)atoi(ex_get_text(c[i].c));
        }
    ex_destroy(f);
    return g_modulo_fatto == 1;
}

/* =============================================================================
 * One server's form
 * ============================================================================= */
int dlg_server_modifica(ServerCfg *s, int nuovo)
{
    Campo c[] = {
        { "Nome (la rete)",       C_TESTO,    &s->nome, 0, 0, 0 },
        { "Indirizzo",            C_TESTO,    &s->host, 0, 0, 0 },
        { "Porta",                C_TESTO,    0, 0, &s->porta, 0 },
        { "Connessione cifrata (TLS, di solito porta 6697)", C_SPUNTA, 0, &s->tls, 0, 0 },
        { "Nick (vuoto: opzioni)", C_TESTO,   &s->nick, 0, 0, 0 },
        { "Nick di riserva",      C_TESTO,    &s->alt, 0, 0, 0 },
        { "Password del server",  C_PASSWORD, &s->password, 0, 0, 0 },
        { "SASL: account",        C_TESTO,    &s->sasl_utente, 0, 0, 0 },
        { "SASL: password",       C_PASSWORD, &s->sasl_password, 0, 0, 0 },
        { "NickServ: password",   C_PASSWORD, &s->nickserv, 0, 0, 0 },
        { "Canali (#a,#b)",       C_TESTO,    &s->canali, 0, 0, 0 },
        { "Comandi (/x | /y)",    C_TESTO,    &s->comandi, 0, 0, 0 },
        { "Collegati all'avvio di exirc", C_SPUNTA, 0, &s->automatico, 0, 0 },
    };

    if (!modulo(nuovo ? "Nuovo server" : "Modifica server", c, (int)(sizeof(c) / sizeof(c[0])))) return 0;
    if (!s->porta) s->porta = s->tls ? 6697 : 6667;
    if (!s->nome || !s->nome[0]) { free(s->nome); s->nome = cfg_dup(s->host); }
    return s->host && s->host[0];
}

/* =============================================================================
 * The server list
 * ============================================================================= */
#define ID_ELENCO   10
#define ID_COLLEGA  11
#define ID_NUOVO    12
#define ID_MODIFICA 13
#define ID_TOGLI    14
#define ID_CHIUDI   15

static ExWindow g_el_f, g_el_l;
static int      g_el_fatto;

static void elenco_riempi(void)
{
    int k;

    ex_list_clear(g_el_l);
    for (k = 0; k < g_op.n_server; k++) {
        char r[300];
        const ServerCfg *c = &g_op.server[k];

        snprintf(r, sizeof(r), "%-16.16s %s:%u%s%s", c->nome, c->host, c->porta, c->tls ? "  TLS" : "",
                 c->automatico ? "  (all'avvio)" : "");
        ex_list_add(g_el_l, r);
    }
}

static void collega_cfg(int k)
{
    Server *s;
    int     j;

    if (k < 0 || k >= g_op.n_server) return;
    for (j = 0; j < g_n_srv; j++)
        if (strcmp(g_srv[j]->cfg->nome, g_op.server[k].nome) == 0) break;
    if (j < g_n_srv) {
        s = g_srv[j];
        cfg_server_libera(s->cfg);
        cfg_server_copia(s->cfg, &g_op.server[k]);
    } else s = srv_nuovo(&g_op.server[k]);
    if (!s) return;
    ui_mostra(s->v);
    srv_collega(s);
}

static long elenco_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    int sel;

    if (msg == EXM_CLOSE) { g_el_fatto = 1; return 0; }
    if (msg == EXM_KEY && (wp & KBD_KEY_MASK) == 27) { g_el_fatto = 1; return 0; }
    if (msg != EXM_COMMAND) return ex_default_proc(f, msg, wp, lp);
    sel = (int)ex_list_get_selected(g_el_l);
    if (sel >= g_op.n_server) sel = -1;
    switch (wp) {
    case ID_ELENCO:
        if (!EX_IS_OPEN(lp)) return 0;
        /* Enter or a double click connects */
        /* fall through */
    case ID_COLLEGA:
        if (sel >= 0) { g_el_fatto = 1; collega_cfg(sel); }
        return 0;
    case ID_NUOVO: {
        ServerCfg n, *t;

        memset(&n, 0, sizeof(n));
        n.nome = cfg_dup(""); n.host = cfg_dup(""); n.nick = cfg_dup(""); n.alt = cfg_dup("");
        n.password = cfg_dup(""); n.sasl_utente = cfg_dup(""); n.sasl_password = cfg_dup("");
        n.nickserv = cfg_dup(""); n.canali = cfg_dup(""); n.comandi = cfg_dup(""); n.impronta = cfg_dup("");
        n.porta = 6697;
        n.tls = 1;
        if (dlg_server_modifica(&n, 1) &&
            (t = (ServerCfg *)realloc(g_op.server, sizeof(ServerCfg) * (size_t)(g_op.n_server + 1))) != 0) {
            g_op.server = t;
            g_op.server[g_op.n_server++] = n;
            cfg_salva();
            elenco_riempi();
            ex_list_select(g_el_l, (unsigned int)g_op.n_server - 1);
        } else cfg_server_libera(&n);
        return 0;
    }
    case ID_MODIFICA:
        if (sel >= 0 && dlg_server_modifica(&g_op.server[sel], 0)) { cfg_salva(); elenco_riempi(); ex_list_select(g_el_l, (unsigned int)sel); }
        return 0;
    case ID_TOGLI:
        if (sel >= 0 && ex_dlg_conferma("Togli server", "Togliere il server dall'elenco?", "Togli", "Annulla")) {
            cfg_server_libera(&g_op.server[sel]);
            memmove(g_op.server + sel, g_op.server + sel + 1, sizeof(ServerCfg) * (size_t)(g_op.n_server - sel - 1));
            g_op.n_server--;
            cfg_salva();
            elenco_riempi();
        }
        return 0;
    case ID_CHIUDI:
        g_el_fatto = 1;
        return 0;
    }
    return 0;
}

void dlg_server(void)
{
    unsigned int sw, sh;
    int          w = 520, h = 340;
    ExMsg        m;

    if (g_el_f) return;
    ex_screen_size(&sw, &sh);
    g_el_f = ex_create("window", "Elenco dei server", EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_TOPMOST | EX_MODAL,
                       (int)sw > w ? ((int)sw - w) / 2 : 0, (int)sh > h ? ((int)sh - h) / 2 : 0, w, h, 0, 0, elenco_proc);
    if (!g_el_f) return;
    g_el_l = ex_create("list", "", EX_CHILD, 10, 30, w - 140, h - 40, g_el_f, ID_ELENCO, 0);
    ex_create("button", "Collegati", EX_CHILD, w - 120, 30, 110, 26, g_el_f, ID_COLLEGA, 0);
    ex_create("button", "Aggiungi...", EX_CHILD, w - 120, 64, 110, 26, g_el_f, ID_NUOVO, 0);
    ex_create("button", "Modifica...", EX_CHILD, w - 120, 98, 110, 26, g_el_f, ID_MODIFICA, 0);
    ex_create("button", "Togli", EX_CHILD, w - 120, 132, 110, 26, g_el_f, ID_TOGLI, 0);
    ex_create("button", "Chiudi", EX_CHILD, w - 120, h - 36, 110, 26, g_el_f, ID_CHIUDI, 0);
    elenco_riempi();
    if (g_op.n_server) ex_list_select(g_el_l, 0);
    ex_set_focus(g_el_l);
    ex_default_proc(g_el_f, EXM_PAINT, 0, 0);
    ex_update(g_el_f);
    g_el_fatto = 0;
    while (!g_el_fatto && ex_get_message(&m)) ex_dispatch(&m);
    ex_destroy(g_el_f);
    g_el_f = 0;
}

/* =============================================================================
 * The options
 * ============================================================================= */
void dlg_opzioni(void)
{
    int corpo = g_op.corpo;
    Campo c[] = {
        { "Nick",                 C_TESTO, &g_op.nick, 0, 0, 0 },
        { "Nick di riserva",      C_TESTO, &g_op.alt, 0, 0, 0 },
        { "Nome (realname)",      C_TESTO, &g_op.nome, 0, 0, 0 },
        { "Utente (ident)",       C_TESTO, &g_op.utente, 0, 0, 0 },
        { "Messaggio di uscita",  C_TESTO, &g_op.quit, 0, 0, 0 },
        { "Parole da evidenziare", C_TESTO, &g_op.parole, 0, 0, 0 },
        { "Orario davanti alle righe", C_SPUNTA, 0, &g_op.orario, 0, 0 },
        { "Orario coi secondi",   C_SPUNTA, 0, &g_op.secondi, 0, 0 },
        { "Nascondi entrate e uscite dai canali", C_SPUNTA, 0, &g_op.unisci_entra, 0, 0 },
        { "Registro su disco di ogni finestra", C_SPUNTA, 0, &g_op.log, 0, 0 },
        { "Cartella del registro", C_TESTO, &g_op.cartella_log, 0, 0, 0 },
        { "Righe per finestra",   C_TESTO, 0, &g_op.righe, 0, 0 },
        { "Cartella dei DCC",     C_TESTO, &g_op.cartella_dcc, 0, 0, 0 },
        { "Accetta i file DCC senza chiedere", C_SPUNTA, 0, &g_op.dcc_auto, 0, 0 },
        { "Prima porta DCC (0 = qualsiasi)", C_TESTO, 0, &g_op.dcc_porta, 0, 0 },
        { "Ricollega dopo (secondi, 0 = mai)", C_TESTO, 0, &g_op.ricollega, 0, 0 },
        { "Corpo del carattere (pixel)", C_TESTO, 0, &g_op.corpo, 0, 0 },
    };

    if (!modulo("Opzioni", c, (int)(sizeof(c) / sizeof(c[0])))) return;
    if (g_op.righe < 100) g_op.righe = 100;
    if (g_op.corpo < 8) g_op.corpo = 8;
    cfg_salva();
    if (corpo != g_op.corpo) ui_stato("Il nuovo carattere vale dal prossimo avvio di exirc");
    if (g_att) ui_aggiorna_testo(g_att);
}

/* =============================================================================
 * The channel list (/LIST)
 * ============================================================================= */
#define ID_LC_LISTA  20
#define ID_LC_FILTRO 21
#define ID_LC_ENTRA  22
#define ID_LC_AGG    23
#define ID_LC_CERCA  24

static ExWindow g_lc_f, g_lc_l, g_lc_filtro, g_lc_stato, g_lc_filtra, g_lc_agg, g_lc_entra;
static Server  *g_lc_s;
static int     *g_lc_idx, g_lc_n, g_lc_cap;

static void dlg_ridisegna(ExWindow f);
static void lc_riempi(void)
{
    const char *fil = g_lc_filtro ? ex_get_text(g_lc_filtro) : "";
    int         k, minimo = 0;
    char        st[120];

    if (!g_lc_f || !g_lc_s) return;
    if (fil[0] == '>' ) minimo = atoi(fil + 1);
    ex_list_clear(g_lc_l);
    g_lc_n = 0;
    for (k = 0; k < g_lc_s->n_lista; k++) {
        char r[400], c[200], *t1, *t2, *top, *u;
        const char *e = g_lc_s->lista[k];
        int  *ti;

        copia(r, sizeof(r), e);
        t1 = strchr(r, '\t');
        if (!t1) continue;
        *t1++ = 0;
        t2 = strchr(t1, '\t');
        if (t2) *t2++ = 0;
        if (minimo && atoi(t1) < minimo) continue;
        if (fil[0] && fil[0] != '>') {
            char m[200];

            snprintf(m, sizeof(m), "*%s*", fil);
            if (!irc_maschera(m, r) && !(t2 && irc_maschera(m, t2))) continue;
        }
        top = t2 ? vista_riga_piana(t2) : 0;
        u = top ? a_utf8(top, -1) : 0;
        snprintf(c, sizeof(c), "%-24.24s %6s  %.150s", r, t1, u ? u : "");
        free(top); free(u);
        ex_list_add(g_lc_l, c);
        ti = (int *)mem_cresci(g_lc_idx, &g_lc_cap, g_lc_n + 1, sizeof(int));
        if (!ti) break;
        g_lc_idx = ti;
        g_lc_idx[g_lc_n++] = k;
    }
    snprintf(st, sizeof(st), "%d canali%s, %d mostrati. Filtro: parte del nome o dell'argomento, oppure >N utenti",
             g_lc_s->n_lista, g_lc_s->lista_finita ? "" : " (arrivano...)", g_lc_n);
    ex_set_text(g_lc_stato, st);
    dlg_ridisegna(g_lc_f);
}

/* (14/12) a whole window drawn again: ex_redraw does one control (a list,
 * an area, a label) and answers 0 for a window - the channel list opened
 * empty and grey, the modes dialog kept the old ban list on screen */
static void dlg_ridisegna(ExWindow f)
{
    ex_default_proc(f, EXM_PAINT, 0, 0);
    ex_update(f);
}

void dlg_lista_aggiorna(Server *s)
{
    if (g_lc_f && s == g_lc_s) lc_riempi();
}

static void lc_entra(void)
{
    unsigned int sel = ex_list_get_selected(g_lc_l);
    char         r[256], *t;

    if ((int)sel >= g_lc_n || !g_lc_s) return;
    copia(r, sizeof(r), g_lc_s->lista[g_lc_idx[sel]]);
    t = strchr(r, '\t');
    if (t) *t = 0;
    srv_manda(g_lc_s, "JOIN %s", r);
}

static long lc_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_CLOSE:
        ex_destroy(f);
        g_lc_f = 0;
        return EX_NO_REDRAW;
    case EXM_KEY:
        if ((wp & KBD_KEY_MASK) == 27) { ex_destroy(f); g_lc_f = 0; return EX_NO_REDRAW; }
        if ((wp & KBD_KEY_MASK) == '\n' || (wp & KBD_KEY_MASK) == '\r') {
            if (ex_get_focus(f) == g_lc_filtro) lc_riempi();
            else lc_entra();
            return 0;
        }
        break;
    case EXM_SIZE: {
        int w = EX_X(lp), h = EX_Y(lp);

        /* (14/12, the user: the buttons stayed put over the other controls
         * when the window grew) every control follows the right edge */
        ex_resize(g_lc_filtro, w - 256, 20);
        ex_move(g_lc_filtra, w - 180, 4);
        ex_move(g_lc_agg, w - 92, 4);
        ex_move(g_lc_entra, w - 100, h - 30);
        ex_move(g_lc_l, 10, 34);
        ex_resize(g_lc_l, w - 20, h - 34 - 60);
        ex_move(g_lc_stato, 10, h - 52);
        ex_resize(g_lc_stato, w - 120, 18);
        return ex_default_proc(f, msg, wp, lp);
    }
    case EXM_COMMAND:
        if (wp == ID_LC_LISTA && EX_IS_OPEN(lp)) { lc_entra(); return 0; }
        if (wp == ID_LC_ENTRA) { lc_entra(); return 0; }
        if (wp == ID_LC_CERCA) { lc_riempi(); return 0; }
        if (wp == ID_LC_AGG && g_lc_s && g_lc_s->fd >= 0) { srv_manda(g_lc_s, "LIST"); return 0; }
        return 0;
    }
    return ex_default_proc(f, msg, wp, lp);
}

void dlg_lista_canali(Server *s)
{
    int w = 640, h = 420;

    g_lc_s = s;
    if (g_lc_f) { ex_activate(g_lc_f); lc_riempi(); return; }
    g_lc_f = ex_create("window", "Elenco dei canali", EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_RESIZABLE,
                       EX_AUTO, EX_AUTO, w, h, 0, 0, lc_proc);
    if (!g_lc_f) return;
    ex_create("label", "Filtro:", EX_CHILD, 10, 8, 58, 18, g_lc_f, 0, 0);
    g_lc_filtro = ex_create("textbox", "", EX_CHILD, 70, 6, w - 256, 20, g_lc_f, ID_LC_FILTRO, 0);
    g_lc_filtra = ex_create("button", "Filtra", EX_CHILD, w - 180, 4, 80, 24, g_lc_f, ID_LC_CERCA, 0);
    g_lc_agg = ex_create("button", "Aggiorna", EX_CHILD, w - 92, 4, 82, 24, g_lc_f, ID_LC_AGG, 0);
    g_lc_l = ex_create("list", "", EX_CHILD, 10, 34, w - 20, h - 34 - 60, g_lc_f, ID_LC_LISTA, 0);
    g_lc_stato = ex_create("label", "", EX_CHILD, 10, h - 52, w - 120, 18, g_lc_f, 0, 0);
    g_lc_entra = ex_create("button", "Entra", EX_CHILD, w - 100, h - 30, 90, 24, g_lc_f, ID_LC_ENTRA, 0);
    ex_set_focus(g_lc_filtro);
    lc_riempi();
}

/* =============================================================================
 * A channel's modes
 * ============================================================================= */
#define ID_MC_BAN    30
#define ID_MC_TOGLI  31

static int      g_mc_fatto;
static ExWindow g_mc_ban;

static long mc_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    if (msg == EXM_CLOSE) { g_mc_fatto = 2; return 0; }
    if (msg == EXM_COMMAND) {
        if (wp == ID_OK) { g_mc_fatto = 1; return 0; }
        if (wp == ID_ANNULLA) { g_mc_fatto = 2; return 0; }
        if (wp == ID_MC_TOGLI) { g_mc_fatto = 3; return 0; }
        return 0;
    }
    if (msg == EXM_KEY && (wp & KBD_KEY_MASK) == 27) { g_mc_fatto = 2; return 0; }
    return ex_default_proc(f, msg, wp, lp);
}

void dlg_modi_canale(Vista *v)
{
    static const struct { char m; const char *nome; } mm[] = {
        { 't', "+t  solo gli operatori cambiano l'argomento" },
        { 'n', "+n  niente messaggi da fuori del canale" },
        { 'i', "+i  solo su invito" },
        { 'm', "+m  moderato: parla solo chi ha la voce" },
        { 's', "+s  segreto" },
        { 'p', "+p  privato" },
    };
    ExWindow c[6], chiave, limite, f;
    int      k, w = 480, h = 420, prima[6];
    ExMsg    m;
    char     num[16];

    if (!v || v->tipo != V_CANALE || !v->srv) return;
    if (v->srv->fd >= 0) srv_manda(v->srv, "MODE %s +b", v->nome);   /* the ban list comes in */
    f = ex_create("window", v->nome, EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_TOPMOST | EX_MODAL,
                  EX_AUTO, EX_AUTO, w, h, 0, 0, mc_proc);
    if (!f) return;
    for (k = 0; k < 6; k++) {
        prima[k] = strchr(v->modi, mm[k].m) != 0;
        c[k] = ex_create("checkbox", mm[k].nome, EX_CHILD, 12, 30 + k * 22, w - 24, 20, f, 0, 0);
        ex_set_checked(c[k], prima[k]);
    }
    ex_create("label", "+k chiave:", EX_CHILD, 12, 168, 100, 18, f, 0, 0);
    chiave = ex_create("textbox", v->chiave ? v->chiave : "", EX_CHILD, 120, 166, 200, 20, f, 0, 0);
    ex_create("label", "+l utenti al massimo:", EX_CHILD, 12, 194, 170, 18, f, 0, 0);
    snprintf(num, sizeof(num), "%d", v->limite);
    limite = ex_create("textbox", v->limite ? num : "", EX_CHILD, 190, 192, 80, 20, f, 0, 0);
    ex_create("label", "Ban:", EX_CHILD, 12, 222, 100, 18, f, 0, 0);
    g_mc_ban = ex_create("list", "", EX_CHILD, 12, 242, w - 140, h - 290, f, ID_MC_BAN, 0);
    for (k = 0; k < v->n_ban; k++) ex_list_add(g_mc_ban, v->ban[k]);
    ex_create("button", "Togli il ban", EX_CHILD, w - 120, 242, 108, 26, f, ID_MC_TOGLI, 0);
    ex_create("button", "Applica", EX_CHILD, w - 220, h - 36, 100, 26, f, ID_OK, 0);
    ex_create("button", "Annulla", EX_CHILD, w - 112, h - 36, 100, 26, f, ID_ANNULLA, 0);
    ex_default_proc(f, EXM_PAINT, 0, 0);
    ex_update(f);
    for (;;) {
        g_mc_fatto = 0;
        while (!g_mc_fatto && ex_get_message(&m)) ex_dispatch(&m);
        if (g_mc_fatto != 3) break;
        k = (int)ex_list_get_selected(g_mc_ban);
        if (k >= 0 && k < (int)ex_list_count(g_mc_ban)) {
            srv_manda(v->srv, "MODE %s -b %s", v->nome, ex_list_text(g_mc_ban, (unsigned int)k));
            ex_list_clear(g_mc_ban);
            {
                int j;

                for (j = 0; j < v->n_ban; j++) if (j != k) ex_list_add(g_mc_ban, v->ban[j]);
            }
            dlg_ridisegna(f);
        }
    }
    if (g_mc_fatto == 1 && v->srv->fd >= 0) {
        char piu[16] = "+", meno[16] = "-", argp[300] = "";
        const char *ch = ex_get_text(chiave), *li = ex_get_text(limite);

        for (k = 0; k < 6; k++) {
            int ora = ex_is_checked(c[k]);

            if (ora && !prima[k]) strncat(piu, &mm[k].m, 1);
            if (!ora && prima[k]) strncat(meno, &mm[k].m, 1);
        }
        if (ch[0] && (!v->chiave || strcmp(ch, v->chiave))) { strcat(piu, "k"); strncat(argp, ch, 120); }
        if (!ch[0] && v->chiave) { strcat(meno, "k"); }
        if (atoi(li) > 0 && atoi(li) != v->limite) {
            strcat(piu, "l");
            if (argp[0]) strcat(argp, " ");
            strncat(argp, li, 12);
        }
        if (!atoi(li) && v->limite) strcat(meno, "l");
        if (strlen(piu) > 1 || strlen(meno) > 1)
            srv_manda(v->srv, "MODE %s %s%s %s%s", v->nome, strlen(piu) > 1 ? piu : "", strlen(meno) > 1 ? meno : "",
                      argp, (!ch[0] && v->chiave) ? (argp[0] ? " *" : "*") : "");
    }
    ex_destroy(f);
}

/* =============================================================================
 * About
 * ============================================================================= */
void dlg_info(void)
{
    char t[800];

    snprintf(t, sizeof(t),
             "exirc %s - il client IRC di ExWin per EX-OS\n\n"
             "Copyright (C) 2026 %s\n\n"
             "Questo programma e' software libero: lo si puo' ridistribuire e modificare "
             "secondo i termini della GNU General Public License, versione 2 o (a scelta) "
             "successiva, come pubblicata dalla Free Software Foundation. E' distribuito "
             "SENZA ALCUNA GARANZIA. Il testo della licenza e' in /doc/gpl-2.0.txt.\n\n"
             "ExWin %s",
             EXIRC_VERSIONE, EXIRC_AUTORE, ex_version());
    ex_dlg_testo("Informazioni su exirc", t);
}
