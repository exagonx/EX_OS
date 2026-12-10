/* =============================================================================
 * exwin/bin/exirc/vista.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * The text of a window: its lines, drawn with mIRC's codes, wrapped on the
 * words, scrolled by lines, and written to its log.
 *
 *   ^B bold  ^C colour (fg[,bg], 0-98)  ^D hex colour  ^O plain
 *   ^R reverse  ^] italic  ^_ underline  ^^ strike  ^Q monospace (it is)
 *
 * ! THE FONT IS MONOSPACED, so a row's width is columns times one width:
 * no measuring per letter, and a nick list or ASCII art lines up as in
 * mIRC's Fixedsys.
 * ! SCROLLING COUNTS LOGICAL LINES, not wrapped rows: only what shows is laid
 * out, from the bottom up, so 5000 lines cost what 40 do.
 * ============================================================================= */
#include "exirc.h"

/* --- helpers -------------------------------------------------------------------- */
void *mem_cresci(void *p, int *cap, int voglio, size_t elem)
{
    int   c = *cap ? *cap : 8;
    void *q;

    if (voglio <= *cap) return p;
    while (c < voglio) c *= 2;
    q = realloc(p, (size_t)c * elem);
    if (!q) return 0;
    *cap = c;
    return q;
}

void copia(char *d, unsigned int max, const char *s)
{
    if (!max) return;
    if (!s) s = "";
    strncpy(d, s, max - 1);
    d[max - 1] = 0;
}

static int utf8_valido(const unsigned char *s, int n)
{
    int i = 0;

    while (i < n) {
        unsigned char c = s[i];
        int k, j;

        if (c < 0x80) { i++; continue; }
        if ((c & 0xE0) == 0xC0 && c >= 0xC2) k = 1;
        else if ((c & 0xF0) == 0xE0) k = 2;
        else if ((c & 0xF8) == 0xF0 && c <= 0xF4) k = 3;
        else return 0;
        if (i + k >= n) return 0;
        for (j = 1; j <= k; j++)
            if (i + j >= n || (s[i + j] & 0xC0) != 0x80) return 0;
        i += k + 1;
    }
    return 1;
}

/* IRC has no charset: UTF-8 today, latin-1 on old channels */
char *a_utf8(const char *s, int n)
{
    char *o;
    int   i, k = 0;

    if (n < 0) n = (int)strlen(s);
    if (utf8_valido((const unsigned char *)s, n)) {
        o = (char *)malloc((size_t)n + 1);
        if (!o) return 0;
        memcpy(o, s, (size_t)n);
        o[n] = 0;
        return o;
    }
    o = (char *)malloc((size_t)n * 2 + 1);
    if (!o) return 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];

        if (c < 0x80) o[k++] = (char)c;
        else { o[k++] = (char)(0xC0 | (c >> 6)); o[k++] = (char)(0x80 | (c & 0x3F)); }
    }
    o[k] = 0;
    return o;
}

/* --- the fonts ------------------------------------------------------------------------ */
static ExFont g_font[4];
static int    g_font_ok, g_cw = 8, g_lh = 16;

ExFont vista_font(int stile)
{
    if (!g_font_ok) {
        int k;

        for (k = 0; k < 4; k++) g_font[k] = ex_font_find(EX_FAMILY_MONO, g_op.corpo, k & 1, (k >> 1) & 1);
        g_cw = ex_text_width(g_font[0], "M");
        if (g_cw <= 0) g_cw = 8;
        g_lh = ex_font_height(g_font[0]);
        if (g_lh <= 0) g_lh = 16;
        g_font_ok = 1;
    }
    return g_font[stile & 3];
}

int vista_alto_riga(void) { vista_font(0); return g_lh; }

/* --- the colours ------------------------------------------------------------------------ */
static const unsigned int g_mirc[99] = {
    0xFFFFFF, 0x000000, 0x00007F, 0x009300, 0xFF0000, 0x7F0000, 0x9C009C, 0xFC7F00,
    0xFFFF00, 0x00FC00, 0x009393, 0x00FFFF, 0x0000FC, 0xFF00FF, 0x7F7F7F, 0xD2D2D2,
    0x470000, 0x472100, 0x474700, 0x324700, 0x004700, 0x00472C, 0x004747, 0x002747,
    0x000047, 0x2E0047, 0x470047, 0x47002A, 0x740000, 0x743A00, 0x747400, 0x517400,
    0x007400, 0x007449, 0x007474, 0x004074, 0x000074, 0x4B0074, 0x740074, 0x740045,
    0xB50000, 0xB56300, 0xB5B500, 0x7DB500, 0x00B500, 0x00B571, 0x00B5B5, 0x0063B5,
    0x0000B5, 0x7500B5, 0xB500B5, 0xB5006B, 0xFF0000, 0xFF8C00, 0xFFFF00, 0xB2FF00,
    0x00FF00, 0x00FFA0, 0x00FFFF, 0x008CFF, 0x0000FF, 0xA500FF, 0xFF00FF, 0xFF0098,
    0xFF5959, 0xFFB459, 0xFFFF71, 0xCFFF60, 0x6FFF6F, 0x65FFC9, 0x6DFFFF, 0x59B4FF,
    0x5959FF, 0xC459FF, 0xFF66FF, 0xFF59BC, 0xFF9C9C, 0xFFD39C, 0xFFFF9C, 0xE2FF9C,
    0x9CFF9C, 0x9CFFDB, 0x9CFFFF, 0x9CD3FF, 0x9C9CFF, 0xDC9CFF, 0xFF9CFF, 0xFF94D3,
    0x000000, 0x131313, 0x282828, 0x363636, 0x4D4D4D, 0x656565, 0x818181, 0x9F9F9F,
    0xBCBCBC, 0xE2E2E2, 0xFFFFFF
};

static unsigned int colore_tipo(int tipo)
{
    switch (tipo) {
    case R_AZIONE:   return 0x9C009C;
    case R_AVVISO:   return 0x7F0000;
    case R_ENTRA:    return 0x009300;
    case R_ESCE:     return 0x00007F;
    case R_MODO:     return 0x009300;
    case R_INFO:     return 0x00007F;
    case R_ERRORE:   return 0xC00000;
    case R_EVIDENZA: return 0xFF0000;
    case R_CTCP:     return 0xFF0000;
    default:         return ex_tema_colore(EX_TC_CAMPO_TESTO);
    }
}

/* --- lines ------------------------------------------------------------------------------ */
static void log_riga(Vista *v, time_t t, const char *testo);

void vista_scrivi_t(Vista *v, int tipo, time_t t, const char *testo)
{
    Riga *r;
    int   max = g_op.righe > 100 ? g_op.righe : 100;

    if (!v) return;
    if (v->n >= max) {                      /* the oldest tenth goes */
        int via = max / 10, k;

        for (k = 0; k < via; k++) free(v->righe[k].testo);
        memmove(v->righe, v->righe + via, sizeof(Riga) * (size_t)(v->n - via));
        v->n -= via;
        if (v->scorri > v->n) v->scorri = v->n;
    }
    r = (Riga *)mem_cresci(v->righe, &v->cap, v->n + 1, sizeof(Riga));
    if (!r) return;
    v->righe = r;
    r = &v->righe[v->n];
    r->t = t ? t : time(0);
    r->tipo = (unsigned char)tipo;
    r->testo = cfg_dup(testo);
    if (!r->testo) return;
    v->n++;
    if (v->scorri) v->scorri++;             /* reading back: the view stays */
    if (g_op.log) log_riga(v, r->t, testo);
    {
        int liv = (tipo == R_EVIDENZA) ? 3 : (tipo == R_TESTO || tipo == R_AZIONE || tipo == R_MIO) ? 2 : 1;

        if (v != g_att && liv > v->nuove) { v->nuove = liv; ui_aggiorna_voce(v); }
        /* the window shown inside exirc may still be behind others: always
         * ask, wserver ignores it while exirc has the keyboard */
        if (tipo != R_MIO && (liv == 3 || (liv == 2 && v->tipo == V_PRIVATO))) ui_lampeggia();
    }
    ui_aggiorna_testo(v);
}

void vista_scrivi(Vista *v, int tipo, const char *fmt, ...)
{
    char   *b;
    int     n;
    va_list ap;

    va_start(ap, fmt);
    n = vsnprintf(0, 0, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    b = (char *)malloc((size_t)n + 1);
    if (!b) return;
    va_start(ap, fmt);
    vsnprintf(b, (size_t)n + 1, fmt, ap);
    va_end(ap);
    vista_scrivi_t(v, tipo, 0, b);
    free(b);
}

void vista_svuota(Vista *v)
{
    int k;

    for (k = 0; k < v->n; k++) free(v->righe[k].testo);
    v->n = 0;
    v->scorri = 0;
    ui_aggiorna_testo(v);
}

/* --- windows ------------------------------------------------------------------------------ */
Vista *vista_nuova(Server *s, int tipo, const char *nome)
{
    Vista *v = (Vista *)calloc(1, sizeof(Vista)), **t;
    static int cap;

    if (!v) return 0;
    v->tipo = tipo;
    v->srv = s;
    v->nome = cfg_dup(nome);
    v->fd_log = -1;
    v->dcc = -1;
    t = (Vista **)mem_cresci(g_v, &cap, g_n_v + 1, sizeof(Vista *));
    if (!t || !v->nome) { free(v->nome); free(v); return 0; }
    g_v = t;
    g_v[g_n_v++] = v;
    ui_vista_nuova(v);
    return v;
}

Vista *vista_trova(Server *s, const char *nome)
{
    int k;

    for (k = 0; k < g_n_v; k++)
        if (g_v[k]->srv == s && g_v[k]->tipo != V_STATO && g_v[k]->tipo != V_DCC &&
            irc_ugualenick(g_v[k]->nome, nome))
            return g_v[k];
    return 0;
}

Vista *vista_di(Server *s, const char *nome, int tipo)
{
    Vista *v = vista_trova(s, nome);

    return v ? v : vista_nuova(s, tipo, nome);
}

void vista_chiudi(Vista *v)
{
    int k;

    if (v->tipo == V_DCC) dcc_chiudi_vista(v);
    ui_vista_via(v);
    for (k = 0; k < g_n_v; k++)
        if (g_v[k] == v) { memmove(g_v + k, g_v + k + 1, sizeof(Vista *) * (size_t)(g_n_v - k - 1)); g_n_v--; break; }
    for (k = 0; k < v->n; k++) free(v->righe[k].testo);
    for (k = 0; k < v->n_ut; k++) { free(v->ut[k].nick); free(v->ut[k].conto); }
    for (k = 0; k < v->n_ban; k++) free(v->ban[k]);
    if (v->fd_log >= 0) close(v->fd_log);
    free(v->ban); free(v->ut); free(v->righe); free(v->nome); free(v->argomento); free(v->chiave);
    free(v);
}

/* --- the nick list --------------------------------------------------------------------------- */
Utente *vista_utente(Vista *v, const char *nick)
{
    int k;

    for (k = 0; k < v->n_ut; k++)
        if (irc_ugualenick(v->ut[k].nick, nick)) return &v->ut[k];
    return 0;
}

Utente *vista_utente_metti(Vista *v, const char *nick, const char *pref)
{
    Utente *u = vista_utente(v, nick), *t;

    if (!u) {
        t = (Utente *)mem_cresci(v->ut, &v->cap_ut, v->n_ut + 1, sizeof(Utente));
        if (!t) return 0;
        v->ut = t;
        u = &v->ut[v->n_ut];
        memset(u, 0, sizeof(*u));
        u->nick = cfg_dup(nick);
        if (!u->nick) return 0;
        v->n_ut++;
    }
    if (pref) copia(u->pref, sizeof(u->pref), pref);
    return u;
}

void vista_utente_via(Vista *v, const char *nick)
{
    int k;

    for (k = 0; k < v->n_ut; k++)
        if (irc_ugualenick(v->ut[k].nick, nick)) {
            free(v->ut[k].nick); free(v->ut[k].conto);
            memmove(v->ut + k, v->ut + k + 1, sizeof(Utente) * (size_t)(v->n_ut - k - 1));
            v->n_ut--;
            return;
        }
}

/* the higher prefix comes first: its place in PREFIX's list */
int vista_rango(const Server *s, const Utente *u)
{
    const char *p;

    if (!u->pref[0]) return 100;
    p = s ? strchr(s->pref_seg, u->pref[0]) : 0;
    return p ? (int)(p - s->pref_seg) : 50;
}

static Server *g_ordina_srv;

static int confronta_ut(const void *a, const void *b)
{
    const Utente *x = (const Utente *)a, *y = (const Utente *)b;
    int rx = vista_rango(g_ordina_srv, x), ry = vista_rango(g_ordina_srv, y);

    if (rx != ry) return rx - ry;
    return strcasecmp(x->nick, y->nick);
}

void vista_utenti_ordina(Vista *v)
{
    g_ordina_srv = v->srv;
    if (v->n_ut > 1) qsort(v->ut, (size_t)v->n_ut, sizeof(Utente), confronta_ut);
}

/* --- the log on disk -------------------------------------------------------------------------- */
static void nome_file(char *d, unsigned int max, const char *s)
{
    unsigned int k = 0;

    for (; *s && k + 1 < max; s++) {
        unsigned char c = (unsigned char)*s;

        d[k++] = (c == '/' || c == '\\' || c < 32 || c == ':' || c == '*' || c == '?') ? '_' : (char)tolower(c);
    }
    d[k] = 0;
    if (!k || strcmp(d, ".") == 0 || strcmp(d, "..") == 0) copia(d, max, "_");
}

void vista_log_apri(Vista *v)
{
    char *base, rete[80], nome[120], *per;
    size_t l;

    if (v->fd_log >= 0 || !g_op.log) return;
    base = cfg_espandi(g_op.cartella_log && g_op.cartella_log[0] ? g_op.cartella_log : "~/.exwin/irc/log");
    if (!base) return;
    nome_file(rete, sizeof(rete), v->srv ? (v->srv->rete[0] ? v->srv->rete : v->srv->cfg->nome) : "dcc");
    nome_file(nome, sizeof(nome), v->tipo == V_STATO ? "stato" : v->nome);
    l = strlen(base) + strlen(rete) + strlen(nome) + 16;
    per = (char *)malloc(l);
    if (per) {
        char *p;

        /* every folder of the path */
        snprintf(per, l, "%s/%s/", base, rete);
        for (p = per + 1; *p; p++)
            if (*p == '/') { *p = 0; mkdir(per, 0700); *p = '/'; }
        snprintf(per, l, "%s/%s/%s.log", base, rete, nome);
        v->fd_log = open(per, O_WRONLY | O_CREAT | O_APPEND, 0600);
        free(per);
    }
    free(base);
}

static void log_riga(Vista *v, time_t t, const char *testo)
{
    char       testa[32], *piana;
    struct tm *g;

    if (v->fd_log < 0) vista_log_apri(v);
    if (v->fd_log < 0) return;
    g = localtime(&t);
    if (g) snprintf(testa, sizeof(testa), "[%04d-%02d-%02d %02d:%02d:%02d] ", g->tm_year + 1900,
                    g->tm_mon + 1, g->tm_mday, g->tm_hour, g->tm_min, g->tm_sec);
    else testa[0] = 0;
    piana = vista_riga_piana(testo);
    if (!piana) return;
    if (write(v->fd_log, testa, strlen(testa)) < 0 || write(v->fd_log, piana, strlen(piana)) < 0 ||
        write(v->fd_log, "\n", 1) < 0) { close(v->fd_log); v->fd_log = -1; }
    free(piana);
}

/* the text without the codes: for the log, copying, matching */
char *vista_riga_piana(const char *s)
{
    char *o = (char *)malloc(strlen(s) + 1);
    int   k = 0;

    if (!o) return 0;
    while (*s) {
        unsigned char c = (unsigned char)*s;

        if (c == 3) {
            s++;
            if (isdigit((unsigned char)*s)) { s++; if (isdigit((unsigned char)*s)) s++; }
            if (*s == ',' && isdigit((unsigned char)s[1])) { s += 2; if (isdigit((unsigned char)*s)) s++; }
            continue;
        }
        if (c == 4) {
            int j;

            s++;
            for (j = 0; j < 6 && isxdigit((unsigned char)*s); j++) s++;
            if (*s == ',' && isxdigit((unsigned char)s[1])) { s++; for (j = 0; j < 6 && isxdigit((unsigned char)*s); j++) s++; }
            continue;
        }
        if (c == 2 || c == 0x0F || c == 0x16 || c == 0x1D || c == 0x1F || c == 0x1E || c == 0x11) { s++; continue; }
        o[k++] = *s++;
    }
    o[k] = 0;
    return o;
}

/* =============================================================================
 * Layout: a line becomes letters with their looks, then rows
 * ============================================================================= */
typedef struct {
    unsigned int fg, bg;
    unsigned char b, i, u, s, ha_bg;
} Aspetto;

typedef struct {
    const char *p;                  /* in the line's text (or the time stamp) */
    unsigned char len;
    Aspetto       a;
} Lettera;

static Lettera *g_let;
static int      g_n_let, g_cap_let;
static int     *g_righe_inizio;
static int      g_cap_ri;
static char     g_orario[16];

static int metti(const char *p, int len, const Aspetto *a)
{
    Lettera *t = (Lettera *)mem_cresci(g_let, &g_cap_let, g_n_let + 1, sizeof(Lettera));

    if (!t) return 0;
    g_let = t;
    g_let[g_n_let].p = p;
    g_let[g_n_let].len = (unsigned char)len;
    g_let[g_n_let].a = *a;
    g_n_let++;
    return 1;
}

static int esa(const char *s, int n, unsigned int *v)
{
    int k;

    *v = 0;
    for (k = 0; k < n; k++) {
        int c = (unsigned char)s[k];

        if (!isxdigit(c)) return 0;
        *v = (*v << 4) | (unsigned int)(isdigit(c) ? c - '0' : (tolower(c) - 'a' + 10));
    }
    return 1;
}

/* the line in g_let; returns how many letters the time stamp took */
static int analizza(const Riga *r)
{
    Aspetto     base, a;
    const char *s = r->testo;
    int         pre = 0;

    memset(&base, 0, sizeof(base));
    base.fg = colore_tipo(r->tipo);
    g_n_let = 0;
    if (g_op.orario) {
        struct tm *g = localtime(&r->t);
        Aspetto    o;
        int        k;

        memset(&o, 0, sizeof(o));
        o.fg = 0x7F7F7F;
        if (g) {
            if (g_op.secondi) snprintf(g_orario, sizeof(g_orario), "[%02d:%02d:%02d] ", g->tm_hour, g->tm_min, g->tm_sec);
            else snprintf(g_orario, sizeof(g_orario), "[%02d:%02d] ", g->tm_hour, g->tm_min);
        } else g_orario[0] = 0;
        for (k = 0; g_orario[k]; k++) metti(g_orario + k, 1, &o);
        pre = g_n_let;
    }
    a = base;
    while (*s) {
        unsigned char c = (unsigned char)*s;
        int           l;

        switch (c) {
        case 2:    a.b = !a.b; s++; continue;
        case 0x1D: a.i = !a.i; s++; continue;
        case 0x1F: a.u = !a.u; s++; continue;
        case 0x1E: a.s = !a.s; s++; continue;
        case 0x11: s++; continue;
        case 0x0F: a = base; s++; continue;
        case 0x16: {
            unsigned int t = a.fg;

            a.fg = a.ha_bg ? a.bg : ex_tema_colore(EX_TC_CAMPO);
            a.bg = t;
            a.ha_bg = 1;
            s++;
            continue;
        }
        case 3: {
            int f = -1, b = -1;

            s++;
            if (isdigit((unsigned char)*s)) {
                f = *s++ - '0';
                if (isdigit((unsigned char)*s)) f = f * 10 + (*s++ - '0');
                if (*s == ',' && isdigit((unsigned char)s[1])) {
                    s++;
                    b = *s++ - '0';
                    if (isdigit((unsigned char)*s)) b = b * 10 + (*s++ - '0');
                }
            }
            if (f < 0) { a.fg = base.fg; a.ha_bg = 0; continue; }
            if (f < 99) a.fg = g_mirc[f];
            else a.fg = base.fg;               /* 99: the default */
            if (b >= 0) {
                if (b < 99) { a.bg = g_mirc[b]; a.ha_bg = 1; }
                else a.ha_bg = 0;
            }
            continue;
        }
        case 4: {
            unsigned int v;

            s++;
            if (esa(s, 6, &v)) {
                a.fg = v;
                s += 6;
                if (*s == ',' && esa(s + 1, 6, &v)) { a.bg = v; a.ha_bg = 1; s += 7; }
            } else { a.fg = base.fg; a.ha_bg = 0; }
            continue;
        }
        default: break;
        }
        if (c < 32) { s++; continue; }      /* other controls: nothing */
        l = 1;
        if (c >= 0xC0) while ((s[l] & 0xC0) == 0x80 && l < 4) l++;
        metti(s, l, &a);
        s += l;
    }
    return pre;
}

/* rows of the line in g_let: their first letters in g_righe_inizio */
static int dividi(int colonne, int rientro)
{
    int pos = 0, n = 0;

    if (colonne < 4) colonne = 4;
    if (rientro > colonne / 2) rientro = 0;
    do {
        int posti = n == 0 ? colonne : colonne - rientro, fine, *t;

        t = (int *)mem_cresci(g_righe_inizio, &g_cap_ri, n + 2, sizeof(int));
        if (!t) break;
        g_righe_inizio = t;
        g_righe_inizio[n++] = pos;
        if (g_n_let - pos <= posti) { pos = g_n_let; break; }
        fine = pos + posti;
        {
            int k = fine;

            while (k > pos && g_let[k - 1].p[0] != ' ') k--;
            if (k > pos + posti / 4) fine = k;  /* on a word, unless it cuts too much */
        }
        pos = fine;
    } while (pos < g_n_let);
    g_righe_inizio[n] = g_n_let;
    return n;
}

static int colonne_di(int w)
{
    vista_font(0);
    return (w - 4) / g_cw;
}

int vista_righe_video(Vista *v, int w)
{
    int k, tot = 0, c = colonne_di(w);

    for (k = 0; k < v->n; k++) {
        int pre = analizza(&v->righe[k]);

        tot += dividi(c, pre);
    }
    return tot;
}

static void disegna_riga(Vista *v, int k, int x, int y, int ri, int lh, int sel, int alto, int bordo_y, int bordo_h)
{
    int r, pre = analizza(&v->righe[k]), nr = dividi(colonne_di(alto), pre);

    (void)v;
    for (r = 0; r < nr; r++) {
        int yy = y + r * lh, a = g_righe_inizio[r], b = g_righe_inizio[r + 1];
        int col = r == 0 ? 0 : pre;

        if (yy + lh <= bordo_y || yy >= bordo_y + bordo_h) continue;
        if (sel) ex_fill_rect(g_f, x, yy, alto, lh, ex_tema_colore(EX_TC_ACCENTO));
        while (a < b) {
            int     j = a, n = 0;
            char    buf[512];
            Aspetto as = g_let[a].a;
            unsigned int fg;

            /* a run of letters that look the same */
            while (j < b && memcmp(&g_let[j].a, &as, sizeof(Aspetto)) == 0 &&
                   n + g_let[j].len < (int)sizeof(buf) - 1) {
                memcpy(buf + n, g_let[j].p, g_let[j].len);
                n += g_let[j].len;
                j++;
            }
            buf[n] = 0;
            fg = sel ? ex_tema_colore(EX_TC_ACCENTO_TESTO) : as.fg;
            if (as.ha_bg && !sel)
                ex_fill_rect(g_f, x + 2 + col * g_cw, yy, (j - a) * g_cw, lh, as.bg);
            ex_draw_text_font(g_f, vista_font(as.b | (as.i << 1)), x + 2 + col * g_cw, yy, buf, fg);
            if (as.u) ex_fill_rect(g_f, x + 2 + col * g_cw, yy + lh - 2, (j - a) * g_cw, 1, fg);
            if (as.s) ex_fill_rect(g_f, x + 2 + col * g_cw, yy + lh / 2, (j - a) * g_cw, 1, fg);
            col += j - a;
            a = j;
        }
        (void)ri;
    }
}

/* the window's text in (x, y, w, h), bottom up; sel_a..sel_b lit */
void vista_disegna(Vista *v, int x, int y, int w, int h, int sel_a, int sel_b)
{
    int lh = vista_alto_riga(), fondo = y + h, k;

    ex_fill_rect(g_f, x, y, w, h, ex_tema_colore(EX_TC_CAMPO));
    if (!v) return;
    ex_set_clip(g_f, x, y, w, h);
    for (k = v->n - 1 - v->scorri; k >= 0 && fondo > y; k--) {
        int pre = analizza(&v->righe[k]), nr = dividi(colonne_di(w), pre);
        int sopra = fondo - nr * lh;
        int lo = sel_a < sel_b ? sel_a : sel_b, hi = sel_a < sel_b ? sel_b : sel_a;

        disegna_riga(v, k, x, sopra, 0, lh, sel_a >= 0 && k >= lo && k <= hi, w, y, h);
        fondo = sopra;
    }
    ex_set_clip(g_f, 0, 0, 0, 0);
}

/* which line is at my (-1 none) */
int vista_riga_a(Vista *v, int y, int w, int h, int my)
{
    int lh = vista_alto_riga(), fondo = y + h, k;

    if (!v) return -1;
    for (k = v->n - 1 - v->scorri; k >= 0 && fondo > y; k--) {
        int pre = analizza(&v->righe[k]), nr = dividi(colonne_di(w), pre);
        int sopra = fondo - nr * lh;

        if (my >= sopra && my < fondo) return k;
        fondo = sopra;
    }
    return -1;
}

/* the word under (mx, my): a nick, a #channel, an address */
const char *vista_parola_a(Vista *v, int x, int y, int w, int h, int mx, int my, char *out, unsigned int max)
{
    int lh = vista_alto_riga(), fondo = y + h, k;

    out[0] = 0;
    if (!v) return out;
    for (k = v->n - 1 - v->scorri; k >= 0 && fondo > y; k--) {
        int pre = analizza(&v->righe[k]), nr = dividi(colonne_di(w), pre);
        int sopra = fondo - nr * lh;

        if (my >= sopra && my < fondo) {
            int r = (my - sopra) / lh, col = (mx - x - 2) / g_cw, i, a, b;
            unsigned int n = 0;

            if (r >= nr) return out;
            if (r > 0) col -= pre;
            if (col < 0) return out;
            i = g_righe_inizio[r] + col;
            if (i >= g_righe_inizio[r + 1] || i < 0) return out;
            for (a = i; a > pre && g_let[a - 1].p[0] != ' '; a--) { }
            for (b = i; b < g_n_let && g_let[b].p[0] != ' '; b++) { }
            for (i = a; i < b && n + g_let[i].len + 1 < max; i++) {
                memcpy(out + n, g_let[i].p, g_let[i].len);
                n += g_let[i].len;
            }
            out[n] = 0;
            return out;
        }
        fondo = sopra;
    }
    return out;
}
