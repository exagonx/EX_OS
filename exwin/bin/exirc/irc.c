/* =============================================================================
 * exwin/bin/exirc/irc.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * The protocol (RFC 1459, RFC 2812 and what the networks speak today):
 * registration with CAP (server-time, multi-prefix, away-notify,
 * account-notify, sasl), SASL PLAIN, ISUPPORT (PREFIX, CHANTYPES, CHANMODES,
 * NETWORK), the numerics, CTCP (ACTION, VERSION, PING, TIME, CLIENTINFO,
 * DCC), the notify list with ISON.
 *
 * ! NICKS COMPARE WITH RFC 1459's CASE: [ ] \ ~ are the capitals of { } | ^
 * (casemapping=rfc1459, the default of every network that says nothing).
 * ============================================================================= */
#include "exirc.h"

/* --- small things ---------------------------------------------------------------------- */
static int minuscola(int c)
{
    c = tolower(c);
    if (c == '[') return '{';
    if (c == ']') return '}';
    if (c == '\\') return '|';
    if (c == '~') return '^';
    return c;
}

int irc_ugualenick(const char *a, const char *b)
{
    while (*a && *b) {
        if (minuscola((unsigned char)*a) != minuscola((unsigned char)*b)) return 0;
        a++; b++;
    }
    return *a == *b;
}

int irc_maschera(const char *m, const char *t)
{
    while (*m) {
        if (*m == '*') {
            while (*m == '*') m++;
            if (!*m) return 1;
            for (; *t; t++) if (irc_maschera(m, t)) return 1;
            return 0;
        }
        if (!*t) return 0;
        if (*m != '?' && minuscola((unsigned char)*m) != minuscola((unsigned char)*t)) return 0;
        m++; t++;
    }
    return !*t;
}

void irc_nick_da(const char *pre, char *nick, unsigned int max)
{
    unsigned int k = 0;

    while (pre && pre[k] && pre[k] != '!' && pre[k] != '@' && k + 1 < max) { nick[k] = pre[k]; k++; }
    nick[k] = 0;
}

int irc_e_canale(const Server *s, const char *nome)
{
    return nome && nome[0] && strchr(s ? s->tipi_canale : "#&", nome[0]) != 0;
}

int irc_ignorato(const char *pre)
{
    int k;

    if (!pre) return 0;
    for (k = 0; k < g_op.n_ignora; k++) {
        const char *m = g_op.ignora[k];
        char        full[300];

        if (!strchr(m, '!') && !strchr(m, '@')) { snprintf(full, sizeof(full), "%s!*@*", m); m = full; }
        if (irc_maschera(m, pre)) return 1;
    }
    return 0;
}

/* is it about me: my nick as a word, or a keyword */
static int parola_in(const char *testo, const char *p)
{
    size_t l = strlen(p);
    const char *t;

    if (!l) return 0;
    for (t = testo; *t; t++) {
        size_t k;

        for (k = 0; k < l && t[k] && minuscola((unsigned char)t[k]) == minuscola((unsigned char)p[k]); k++) { }
        if (k == l && (t == testo || !isalnum((unsigned char)t[-1])) && !isalnum((unsigned char)t[l])) return 1;
    }
    return 0;
}

static int evidenzia(Server *s, const char *testo)
{
    char *piana = vista_riga_piana(testo), *p, *q, *buf;
    int   si = 0;

    if (!piana) return 0;
    if (s->nick[0] && parola_in(piana, s->nick)) si = 1;
    if (!si && g_op.parole && g_op.parole[0] && (buf = cfg_dup(g_op.parole)) != 0) {
        for (p = buf; p && *p && !si; p = q) {
            q = strchr(p, ',');
            if (q) *q++ = 0;
            while (*p == ' ') p++;
            if (*p && parola_in(piana, p)) si = 1;
        }
        free(buf);
    }
    free(piana);
    return si;
}

/* server-time: "2026-12-09T10:20:30.123Z" */
static long giorni_da_civile(int y, int m, int d)
{
    long era;
    int  yoe, doy, doe;

    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = (int)(y - era * 400);
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static time_t tempo_tag(const char *tags)
{
    const char *p = tags;
    int y, mo, d, h, mi, se;

    while (p && *p) {
        if (strncmp(p, "time=", 5) == 0 &&
            sscanf(p + 5, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &se) == 6)
            return (time_t)(giorni_da_civile(y, mo, d) * 86400L + h * 3600L + mi * 60L + se);
        p = strchr(p, ';');
        if (p) p++;
    }
    return 0;
}

/* --- where a reply goes: the window on show if it is this server's ------------------------ */
static Vista *qui(Server *s)
{
    return g_att && g_att->srv == s ? g_att : s->v;
}

/* --- prefixes of a nick in a channel ---------------------------------------------------------- */
static void pref_metti(Server *s, Utente *u, char c)
{
    char nuovo[8];
    int  k, n = 0;

    if (strchr(u->pref, c)) return;
    for (k = 0; s->pref_seg[k] && n < 7; k++)
        if (s->pref_seg[k] == c || strchr(u->pref, s->pref_seg[k])) nuovo[n++] = s->pref_seg[k];
    nuovo[n] = 0;
    copia(u->pref, sizeof(u->pref), nuovo);
}

static void pref_togli(Utente *u, char c)
{
    char *p = strchr(u->pref, c);

    if (p) memmove(p, p + 1, strlen(p));
}

static void pref_mostra(const Utente *u, char *out)
{
    out[0] = u->pref[0];
    out[1] = 0;
}

/* --- the parts of a line ------------------------------------------------------------------------ */
typedef struct {
    char  *tags, *pre, *cmd;
    char **par;
    int    n;
} Msg;

static char **g_par;
static int    g_cap_par;

static int dividi(char *r, Msg *m)
{
    memset(m, 0, sizeof(*m));
    if (*r == '@') {
        m->tags = r + 1;
        r = strchr(r, ' ');
        if (!r) return 0;
        *r++ = 0;
        while (*r == ' ') r++;
    }
    if (*r == ':') {
        m->pre = r + 1;
        r = strchr(r, ' ');
        if (!r) return 0;
        *r++ = 0;
        while (*r == ' ') r++;
    }
    m->cmd = r;
    r = strchr(r, ' ');
    if (r) *r++ = 0;
    while (r && *r) {
        char **t;

        while (*r == ' ') r++;
        if (!*r) break;
        t = (char **)mem_cresci(g_par, &g_cap_par, m->n + 2, sizeof(char *));
        if (!t) return 0;
        g_par = t;
        if (*r == ':') { g_par[m->n++] = r + 1; break; }
        g_par[m->n++] = r;
        r = strchr(r, ' ');
        if (r) *r++ = 0;
    }
    m->par = g_par;
    return *m->cmd != 0;
}

static const char *par(const Msg *m, int i) { return i < m->n ? m->par[i] : ""; }

/* everything from parameter i on, joined with spaces */
static void unisci(const Msg *m, int i, char *out, unsigned int max)
{
    out[0] = 0;
    for (; i < m->n; i++) {
        if (out[0]) strncat(out, " ", max - strlen(out) - 1);
        strncat(out, m->par[i], max - strlen(out) - 1);
    }
}

/* =============================================================================
 * Registration
 * ============================================================================= */
static const char *mio_nick(const Server *s)
{
    return s->cfg->nick && s->cfg->nick[0] ? s->cfg->nick : g_op.nick;
}

void irc_registra(Server *s)
{
    const char *utente = g_op.utente && g_op.utente[0] ? g_op.utente : mio_nick(s);

    s->nick_prova = 0;
    copia(s->nick, sizeof(s->nick), mio_nick(s));
    s->cap_tempo = s->cap_multi = s->cap_via = s->cap_conto = s->cap_sasl = 0;
    srv_manda_subito(s, "CAP LS 302");
    if (s->cfg->password && s->cfg->password[0]) srv_manda_subito(s, "PASS %s", s->cfg->password);
    srv_manda_subito(s, "NICK %s", s->nick);
    srv_manda_subito(s, "USER %s 0 * :%s", utente, g_op.nome && g_op.nome[0] ? g_op.nome : "exirc");
}

static void base64(const unsigned char *d, int n, char *out)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int i, k = 0;

    for (i = 0; i + 2 < n; i += 3) {
        out[k++] = t[d[i] >> 2];
        out[k++] = t[((d[i] & 3) << 4) | (d[i + 1] >> 4)];
        out[k++] = t[((d[i + 1] & 15) << 2) | (d[i + 2] >> 6)];
        out[k++] = t[d[i + 2] & 63];
    }
    if (i < n) {
        out[k++] = t[d[i] >> 2];
        if (i + 1 < n) {
            out[k++] = t[((d[i] & 3) << 4) | (d[i + 1] >> 4)];
            out[k++] = t[(d[i + 1] & 15) << 2];
        } else {
            out[k++] = t[(d[i] & 3) << 4];
            out[k++] = '=';
        }
        out[k++] = '=';
    }
    out[k] = 0;
}

static void cap_fine(Server *s)
{
    if (s->cap_finito) return;
    s->cap_finito = 1;
    srv_manda_subito(s, "CAP END");
}

static int sasl_voluto(const Server *s)
{
    return s->cfg->sasl_utente && s->cfg->sasl_utente[0] && s->cfg->sasl_password;
}

static void cap(Server *s, const Msg *m)
{
    const char *sub = par(m, 1);

    if (strcasecmp(sub, "LS") == 0) {
        const char *elenco = m->n > 3 ? par(m, 3) : par(m, 2);
        char        chiedi[200] = "";
        static const char *vogliamo[] = { "server-time", "multi-prefix", "away-notify", "account-notify", "sasl", 0 };
        int k;

        for (k = 0; vogliamo[k]; k++) {
            const char *p = elenco;
            size_t      l = strlen(vogliamo[k]);

            if (strcmp(vogliamo[k], "sasl") == 0 && !sasl_voluto(s)) continue;
            while ((p = strstr(p, vogliamo[k])) != 0) {
                if ((p == elenco || p[-1] == ' ') && (p[l] == 0 || p[l] == ' ' || p[l] == '=')) break;
                p += l;
            }
            if (!p) continue;
            if (chiedi[0]) strncat(chiedi, " ", sizeof(chiedi) - strlen(chiedi) - 1);
            strncat(chiedi, vogliamo[k], sizeof(chiedi) - strlen(chiedi) - 1);
        }
        if (m->n > 3 && strcmp(par(m, 2), "*") == 0) {
            /* more LS lines follow: what is asked now is asked again at the end */
            if (chiedi[0]) srv_manda_subito(s, "CAP REQ :%s", chiedi);
            return;
        }
        if (chiedi[0]) srv_manda_subito(s, "CAP REQ :%s", chiedi);
        else cap_fine(s);
        return;
    }
    if (strcasecmp(sub, "ACK") == 0) {
        const char *e = par(m, m->n - 1);

        if (strstr(e, "server-time")) s->cap_tempo = 1;
        if (strstr(e, "multi-prefix")) s->cap_multi = 1;
        if (strstr(e, "away-notify")) s->cap_via = 1;
        if (strstr(e, "account-notify")) s->cap_conto = 1;
        if (strstr(e, "sasl") && sasl_voluto(s) && !s->sasl) {
            s->cap_sasl = 1;
            s->sasl = 1;
            srv_manda_subito(s, "AUTHENTICATE PLAIN");
            return;
        }
        if (!s->sasl) cap_fine(s);
        return;
    }
    if (strcasecmp(sub, "NAK") == 0) { if (!s->sasl) cap_fine(s); return; }
}

static void autentica(Server *s, const Msg *m)
{
    unsigned char *d;
    char          *b;
    int            lu, lp, n;

    if (strcmp(par(m, 0), "+") != 0 || s->sasl != 1) return;
    lu = (int)strlen(s->cfg->sasl_utente);
    lp = (int)strlen(s->cfg->sasl_password);
    n = 2 * lu + lp + 2;
    d = (unsigned char *)malloc((size_t)n);
    b = (char *)malloc((size_t)n * 4 / 3 + 8);
    if (d && b) {
        memcpy(d, s->cfg->sasl_utente, (size_t)lu);
        d[lu] = 0;
        memcpy(d + lu + 1, s->cfg->sasl_utente, (size_t)lu);
        d[2 * lu + 1] = 0;
        memcpy(d + 2 * lu + 2, s->cfg->sasl_password, (size_t)lp);
        base64(d, n, b);
        /* chunks of 400, and "+" after an exact multiple */
        {
            int l = (int)strlen(b), k;

            for (k = 0; k < l; k += 400) srv_manda_subito(s, "AUTHENTICATE %.400s", b + k);
            if (l % 400 == 0) srv_manda_subito(s, "AUTHENTICATE +");
        }
        memset(d, 0, (size_t)n);
        memset(b, 0, strlen(b));
    }
    free(d);
    free(b);
    s->sasl = 2;
}

/* =============================================================================
 * Modes
 * ============================================================================= */
static void modi_canale(Server *s, Vista *v, const char *chi, const Msg *m, int da)
{
    const char *mm = par(m, da);
    int         segno = 1, arg = da + 1;
    char        testo[600];

    if (chi) {
        unisci(m, da, testo, sizeof(testo));
        vista_scrivi(v, R_MODO, "* %s imposta il modo: %s", chi, testo);
    }
    for (; *mm; mm++) {
        char        c = *mm;
        const char *a = 0;
        char       *pp;

        if (c == '+') { segno = 1; continue; }
        if (c == '-') { segno = 0; continue; }
        if ((pp = strchr(s->pref_modi, c)) != 0) {
            Utente *u;

            a = par(m, arg++);
            u = vista_utente(v, a);
            if (u) {
                char seg = s->pref_seg[pp - s->pref_modi];

                if (segno) pref_metti(s, u, seg);
                else pref_togli(u, seg);
            }
            continue;
        }
        if (strchr(s->modi_a, c)) {
            a = par(m, arg++);
            if (c == 'b' && a[0]) {
                int k;

                if (segno) {
                    char **t = (char **)realloc(v->ban, sizeof(char *) * (size_t)(v->n_ban + 1));

                    if (t) { v->ban = t; v->ban[v->n_ban] = cfg_dup(a); if (v->ban[v->n_ban]) v->n_ban++; }
                } else {
                    for (k = 0; k < v->n_ban; k++)
                        if (strcasecmp(v->ban[k], a) == 0) {
                            free(v->ban[k]);
                            memmove(v->ban + k, v->ban + k + 1, sizeof(char *) * (size_t)(v->n_ban - k - 1));
                            v->n_ban--;
                            break;
                        }
                }
            }
            continue;
        }
        if (strchr(s->modi_b, c) || (segno && strchr(s->modi_c, c))) a = par(m, arg++);
        if (c == 'k') { free(v->chiave); v->chiave = segno ? cfg_dup(a) : 0; }
        if (c == 'l') v->limite = segno ? atoi(a) : 0;
        {
            char *q = strchr(v->modi, c);

            if (segno && !q && strlen(v->modi) + 2 < sizeof(v->modi)) {
                size_t l = strlen(v->modi);

                if (!l) v->modi[l++] = '+';
                v->modi[l] = c;
                v->modi[l + 1] = 0;
            } else if (!segno && q) memmove(q, q + 1, strlen(q));
            if (strcmp(v->modi, "+") == 0) v->modi[0] = 0;
        }
    }
    vista_utenti_ordina(v);
    if (v == g_att) { ui_aggiorna_utenti(v); ui_aggiorna_titolo(); }
}

/* =============================================================================
 * CTCP
 * ============================================================================= */
static void ctcp(Server *s, const char *pre, const char *nick, const char *dove, char *t, int avviso, time_t quando)
{
    char *fine = strchr(t, 1), *arg;
    Vista *v;

    if (fine) *fine = 0;
    arg = strchr(t, ' ');
    if (arg) *arg++ = 0;
    else arg = "";

    if (strcasecmp(t, "ACTION") == 0) {
        int priv = !irc_e_canale(s, dove), ev;

        v = vista_di(s, priv ? nick : dove, priv ? V_PRIVATO : V_CANALE);
        ev = evidenzia(s, arg);
        {
            char *b = (char *)malloc(strlen(nick) + strlen(arg) + 8);

            if (b) {
                sprintf(b, "* %s %s", nick, arg);
                vista_scrivi_t(v, ev ? R_EVIDENZA : R_AZIONE, quando, b);
                free(b);
            }
        }
        cmd_azioni(s, "azione", dove, pre, arg);
        return;
    }
    if (avviso) {
        vista_scrivi(qui(s), R_CTCP, "[%s %s risponde] %s", nick, t, arg);
        return;
    }
    if (strcasecmp(t, "DCC") == 0) { dcc_ctcp(s, nick, arg); return; }
    vista_scrivi(qui(s), R_CTCP, "[%s chiede CTCP %s%s%s]", nick, t, arg[0] ? " " : "", arg);
    if (strcasecmp(t, "VERSION") == 0)
        srv_manda(s, "NOTICE %s :\001VERSION exirc %s - EX-OS - GNU GPL 2 o successiva - %s\001",
                  nick, EXIRC_VERSIONE, EXIRC_AUTORE);
    else if (strcasecmp(t, "PING") == 0)
        srv_manda(s, "NOTICE %s :\001PING %s\001", nick, arg);
    else if (strcasecmp(t, "TIME") == 0) {
        time_t ora = time(0);
        char   b[64];
        struct tm *g = localtime(&ora);

        if (g) strftime(b, sizeof(b), "%a %b %d %H:%M:%S %Y", g);
        else copia(b, sizeof(b), "?");
        srv_manda(s, "NOTICE %s :\001TIME %s\001", nick, b);
    } else if (strcasecmp(t, "CLIENTINFO") == 0)
        srv_manda(s, "NOTICE %s :\001CLIENTINFO ACTION CLIENTINFO DCC PING TIME VERSION\001", nick);
}

/* =============================================================================
 * The notify list (ISON every minute)
 * ============================================================================= */
void irc_notifica_giro(Server *s)
{
    char b[512];
    int  k;
    time_t ora = time(0);

    if (!g_op.n_notifica || ora - s->ison_quando < 60) return;
    s->ison_quando = ora;
    strcpy(b, "ISON");
    for (k = 0; k < g_op.n_notifica; k++) {
        if (strlen(b) + strlen(g_op.notifica[k]) + 2 > 400) { srv_manda(s, "%s", b); strcpy(b, "ISON"); }
        strcat(b, " ");
        strcat(b, g_op.notifica[k]);
    }
    srv_manda(s, "%s", b);
}

static int notifica_c_e(Server *s, const char *nick)
{
    int k;

    for (k = 0; k < s->n_notifica_su; k++)
        if (irc_ugualenick(s->notifica_su[k], nick)) return k;
    return -1;
}

static void ison(Server *s, const char *elenco)
{
    char *b = cfg_dup(elenco), *p, *q;
    int   k;
    char **t;

    if (!b) return;
    /* who came */
    for (p = b; p && *p; p = q) {
        q = strchr(p, ' ');
        if (q) *q++ = 0;
        if (!*p || notifica_c_e(s, p) >= 0) continue;
        t = (char **)realloc(s->notifica_su, sizeof(char *) * (size_t)(s->n_notifica_su + 1));
        if (!t) break;
        s->notifica_su = t;
        s->notifica_su[s->n_notifica_su] = cfg_dup(p);
        if (!s->notifica_su[s->n_notifica_su]) break;
        s->n_notifica_su++;
        vista_scrivi(s->v, R_EVIDENZA, "* Notifica: %s e' in linea", p);
        ui_stato("%s e' in linea su %s", p, s->cfg->nome);
    }
    free(b);
    /* who went */
    for (k = s->n_notifica_su - 1; k >= 0; k--) {
        const char *n = s->notifica_su[k], *x = elenco;
        int         c_e = 0;
        size_t      l = strlen(n);

        while (*x) {
            while (*x == ' ') x++;
            if (strncasecmp(x, n, l) == 0 && (x[l] == ' ' || !x[l])) { c_e = 1; break; }
            while (*x && *x != ' ') x++;
        }
        if (c_e) continue;
        vista_scrivi(s->v, R_INFO, "* Notifica: %s non e' piu' in linea", n);
        free(s->notifica_su[k]);
        memmove(s->notifica_su + k, s->notifica_su + k + 1, sizeof(char *) * (size_t)(s->n_notifica_su - k - 1));
        s->n_notifica_su--;
    }
}

/* =============================================================================
 * ISUPPORT
 * ============================================================================= */
static void isupport(Server *s, const Msg *m)
{
    int k;

    for (k = 1; k < m->n - 1; k++) {
        const char *p = m->par[k];

        if (strncmp(p, "PREFIX=(", 8) == 0) {
            const char *c = strchr(p, ')');

            if (c) {
                size_t l = (size_t)(c - p - 8);

                if (l < sizeof(s->pref_modi) && strlen(c + 1) == l) {
                    memcpy(s->pref_modi, p + 8, l); s->pref_modi[l] = 0;
                    copia(s->pref_seg, sizeof(s->pref_seg), c + 1);
                }
            }
        } else if (strncmp(p, "CHANTYPES=", 10) == 0) copia(s->tipi_canale, sizeof(s->tipi_canale), p + 10);
        else if (strncmp(p, "NETWORK=", 8) == 0) {
            copia(s->rete, sizeof(s->rete), p + 8);
            ui_aggiorna_voce(s->v);
        } else if (strncmp(p, "CHANMODES=", 10) == 0) {
            char b[160], *q[4] = { 0, 0, 0, 0 }, *x;
            int  j = 0;

            copia(b, sizeof(b), p + 10);
            q[0] = b;
            for (x = b; *x && j < 3; x++) if (*x == ',') { *x = 0; q[++j] = x + 1; }
            if (j >= 3) {
                copia(s->modi_a, sizeof(s->modi_a), q[0]);
                copia(s->modi_b, sizeof(s->modi_b), q[1]);
                copia(s->modi_c, sizeof(s->modi_c), q[2]);
                copia(s->modi_d, sizeof(s->modi_d), q[3]);
            }
        }
    }
}

/* =============================================================================
 * One line from the server
 * ============================================================================= */
static void testo_numerico(Server *s, const Msg *m, int da, Vista *v, int tipo)
{
    char b[1024];

    unisci(m, da, b, sizeof(b));
    vista_scrivi(v ? v : s->v, tipo, "%s", b);
}

static void numerico(Server *s, int num, const Msg *m)
{
    Vista *v;
    char   b[1024];

    switch (num) {
    case 1:
        s->stato = 3;
        s->tentativi = 0;
        copia(s->nick, sizeof(s->nick), par(m, 0));
        testo_numerico(s, m, 1, 0, R_INFO);
        ui_aggiorna_voce(s->v);
        ui_aggiorna_titolo();
        cmd_dopo_001(s);
        s->ison_quando = 0;
        return;
    case 5:
        isupport(s, m);
        testo_numerico(s, m, 1, 0, R_INFO);
        return;
    case 301:                                       /* RPL_AWAY */
        v = vista_trova(s, par(m, 1));
        vista_scrivi(v ? v : qui(s), R_INFO, "* %s e' assente: %s", par(m, 1), par(m, 2));
        return;
    case 303: ison(s, par(m, 1)); return;
    case 305: s->via = 0; vista_scrivi(qui(s), R_INFO, "* Non sei piu' assente"); ui_aggiorna_titolo(); return;
    case 306: s->via = 1; vista_scrivi(qui(s), R_INFO, "* Sei segnato come assente"); ui_aggiorna_titolo(); return;
    case 311:
        vista_scrivi(qui(s), R_INFO, "%s (%s@%s): %s", par(m, 1), par(m, 2), par(m, 3), par(m, 5));
        return;
    case 312: vista_scrivi(qui(s), R_INFO, "%s server: %s (%s)", par(m, 1), par(m, 2), par(m, 3)); return;
    case 313: vista_scrivi(qui(s), R_INFO, "%s %s", par(m, 1), par(m, 2)); return;
    case 317: {
        long idle = atol(par(m, 2));
        time_t dal = (time_t)atol(par(m, 3));
        char   q[64] = "";

        if (dal) { struct tm *g = localtime(&dal); if (g) strftime(q, sizeof(q), "%d/%m/%Y %H:%M", g); }
        vista_scrivi(qui(s), R_INFO, "%s inattivo da %ldh %ldm %lds%s%s", par(m, 1), idle / 3600,
                     (idle / 60) % 60, idle % 60, q[0] ? ", collegato dal " : "", q);
        return;
    }
    case 318: vista_scrivi(qui(s), R_INFO, "%s: fine del WHOIS", par(m, 1)); return;
    case 319: vista_scrivi(qui(s), R_INFO, "%s canali: %s", par(m, 1), par(m, 2)); return;
    case 330: vista_scrivi(qui(s), R_INFO, "%s e' identificato come %s", par(m, 1), par(m, 2)); return;
    case 314: vista_scrivi(qui(s), R_INFO, "%s era (%s@%s): %s", par(m, 1), par(m, 2), par(m, 3), par(m, 5)); return;
    case 321:                                       /* LIST start */
        {
            int k;

            for (k = 0; k < s->n_lista; k++) free(s->lista[k]);
            s->n_lista = 0;
            s->lista_finita = 0;
        }
        return;
    case 322: {
        char **t;
        static int cap;

        (void)cap;
        snprintf(b, sizeof(b), "%s\t%s\t%s", par(m, 1), par(m, 2), par(m, 3));
        if (s->n_lista >= s->cap_lista) {
            int c = s->cap_lista ? s->cap_lista * 2 : 256;

            t = (char **)realloc(s->lista, sizeof(char *) * (size_t)c);
            if (!t) return;
            s->lista = t;
            s->cap_lista = c;
        }
        s->lista[s->n_lista] = cfg_dup(b);
        if (s->lista[s->n_lista]) s->n_lista++;
        if (s->n_lista % 200 == 0) dlg_lista_aggiorna(s);
        return;
    }
    case 323: s->lista_finita = 1; dlg_lista_aggiorna(s); vista_scrivi(qui(s), R_INFO, "* Elenco dei canali: %d", s->n_lista); return;
    case 324:
        v = vista_trova(s, par(m, 1));
        if (v) {
            Msg c = *m;

            v->modi[0] = 0;
            modi_canale(s, v, 0, &c, 2);
            vista_scrivi(v, R_MODO, "* Modi del canale: %s", v->modi[0] ? v->modi : "nessuno");
        }
        return;
    case 329: {
        time_t t = (time_t)atol(par(m, 2));
        struct tm *g = localtime(&t);

        v = vista_trova(s, par(m, 1));
        if (v && g) { strftime(b, sizeof(b), "%d/%m/%Y %H:%M", g); vista_scrivi(v, R_INFO, "* Canale creato il %s", b); }
        return;
    }
    case 331:
        v = vista_trova(s, par(m, 1));
        if (v) { free(v->argomento); v->argomento = 0; if (v == g_att) ui_aggiorna_titolo(); }
        return;
    case 332:
        v = vista_di(s, par(m, 1), V_CANALE);
        free(v->argomento);
        v->argomento = a_utf8(par(m, 2), -1);
        vista_scrivi(v, R_MODO, "* Argomento: %s", v->argomento ? v->argomento : "");
        if (v == g_att) ui_aggiorna_titolo();
        return;
    case 333: {
        time_t t = (time_t)atol(par(m, 3));
        struct tm *g = localtime(&t);
        char nick[64];

        v = vista_trova(s, par(m, 1));
        irc_nick_da(par(m, 2), nick, sizeof(nick));
        if (v) {
            if (g) strftime(b, sizeof(b), "%d/%m/%Y %H:%M", g); else b[0] = 0;
            vista_scrivi(v, R_MODO, "* Messo da %s il %s", nick, b);
        }
        return;
    }
    case 341: vista_scrivi(qui(s), R_INFO, "* Hai invitato %s in %s", par(m, 1), par(m, 2)); return;
    case 353: {                                     /* NAMES */
        char *l = cfg_dup(par(m, 3)), *p, *q;

        v = vista_trova(s, par(m, 2));
        if (!v || !l) { free(l); if (!v) testo_numerico(s, m, 2, qui(s), R_INFO); return; }
        if (v->names_nuovo) {
            int k;

            for (k = 0; k < v->n_ut; k++) { free(v->ut[k].nick); free(v->ut[k].conto); }
            v->n_ut = 0;
            v->names_nuovo = 0;
        }
        for (p = l; p && *p; p = q) {
            char pf[8];
            int  k = 0;

            q = strchr(p, ' ');
            if (q) *q++ = 0;
            while (*p && strchr(s->pref_seg, *p) && k < 7) pf[k++] = *p++;
            pf[k] = 0;
            if (*p) {
                char *bang = strchr(p, '!');

                if (bang) *bang = 0;            /* userhost-in-names */
                vista_utente_metti(v, p, pf);
            }
        }
        free(l);
        return;
    }
    case 366:
        v = vista_trova(s, par(m, 1));
        if (v) {
            v->names_nuovo = 1;
            vista_utenti_ordina(v);
            if (v == g_att) ui_aggiorna_utenti(v);
            ui_aggiorna_titolo();
        }
        return;
    case 367:                                       /* the ban list */
        v = vista_trova(s, par(m, 1));
        if (v) {
            char **t;
            int    k;

            for (k = 0; k < v->n_ban; k++) if (strcasecmp(v->ban[k], par(m, 2)) == 0) break;
            if (k == v->n_ban && (t = (char **)realloc(v->ban, sizeof(char *) * (size_t)(v->n_ban + 1))) != 0) {
                v->ban = t;
                v->ban[v->n_ban] = cfg_dup(par(m, 2));
                if (v->ban[v->n_ban]) v->n_ban++;
            }
            vista_scrivi(v, R_INFO, "* Ban: %s (da %s)", par(m, 2), par(m, 3));
        }
        return;
    case 368: return;
    case 372: case 375: case 376:
        testo_numerico(s, m, 1, 0, R_INFO);
        return;
    case 401: case 402: case 403: case 404: case 405: case 406: case 412: case 421:
    case 441: case 442: case 443: case 471: case 473: case 474: case 475: case 477: case 478:
    case 481: case 482:
        testo_numerico(s, m, 1, qui(s), R_ERRORE);
        return;
    case 432: case 433: case 436: case 437:
        testo_numerico(s, m, 1, qui(s), R_ERRORE);
        if (s->stato == 2) {                        /* still registering: another nick */
            const char *alt = s->cfg->alt && s->cfg->alt[0] ? s->cfg->alt : g_op.alt;

            s->nick_prova++;
            if (s->nick_prova == 1 && alt && alt[0]) copia(s->nick, sizeof(s->nick), alt);
            else {
                char n[64];

                snprintf(n, sizeof(n), "%.20s%d", mio_nick(s), s->nick_prova);
                copia(s->nick, sizeof(s->nick), n);
            }
            srv_manda_subito(s, "NICK %s", s->nick);
        }
        return;
    case 900: testo_numerico(s, m, 3, 0, R_INFO); return;
    case 903: testo_numerico(s, m, 1, 0, R_INFO); cap_fine(s); return;
    case 902: case 904: case 905: case 906: case 907: case 908:
        testo_numerico(s, m, 1, 0, R_ERRORE);
        cap_fine(s);
        return;
    default:
        testo_numerico(s, m, 1, (num >= 400 && num < 600) ? qui(s) : 0, (num >= 400 && num < 600) ? R_ERRORE : R_INFO);
        return;
    }
}

static void privmsg(Server *s, const Msg *m, const char *nick, time_t quando, int avviso)
{
    const char *dove = par(m, 0);
    char       *t = a_utf8(par(m, 1), -1);
    int         priv, ev;
    Vista      *v;

    if (!t) return;
    if (t[0] == 1) { ctcp(s, m->pre, nick, dove, t + 1, avviso, quando); free(t); return; }
    priv = !irc_e_canale(s, dove) && dove[0] != '@' && dove[0] != '+';
    if (priv && strchr(dove, '.') == 0 && irc_e_canale(s, dove + 1)) priv = 0;   /* "@#canale" */
    if (avviso) {
        if (!m->pre || !strchr(m->pre, '!')) { v = s->v; }
        else if (!priv) v = vista_di(s, irc_e_canale(s, dove) ? dove : dove + 1, V_CANALE);
        else { v = vista_trova(s, nick); if (!v) v = qui(s); }
        ev = evidenzia(s, t);
        {
            char *b = (char *)malloc(strlen(nick) + strlen(t) + 8);

            if (b) {
                sprintf(b, "-%s- %s", nick[0] ? nick : (m->pre ? m->pre : "*"), t);
                vista_scrivi_t(v, ev ? R_EVIDENZA : R_AVVISO, quando, b);
                free(b);
            }
        }
        free(t);
        return;
    }
    v = vista_di(s, priv ? nick : (irc_e_canale(s, dove) ? dove : dove + 1), priv ? V_PRIVATO : V_CANALE);
    ev = priv || evidenzia(s, t);
    {
        char    pf[8] = "", *b;
        Utente *u = priv ? 0 : vista_utente(v, nick);

        if (u) pref_mostra(u, pf);
        b = (char *)malloc(strlen(nick) + strlen(t) + 16);
        if (b) {
            sprintf(b, "<%s%s> %s", pf, nick, t);
            vista_scrivi_t(v, (ev && !priv) ? R_EVIDENZA : R_TESTO, quando, b);
            free(b);
        }
    }
    cmd_azioni(s, priv ? "privato" : "testo", priv ? nick : dove, m->pre, t);
    free(t);
}

void irc_riga(Server *s, char *riga)
{
    Msg    m;
    char   nick[128];
    time_t quando;
    int    k, num;

    if (!dividi(riga, &m)) return;
    quando = s->cap_tempo ? tempo_tag(m.tags) : 0;
    irc_nick_da(m.pre, nick, sizeof(nick));

    if (strcmp(m.cmd, "PING") == 0) { srv_manda_subito(s, "PONG :%s", par(&m, 0)); return; }
    if (strcmp(m.cmd, "PONG") == 0) return;
    if (strcmp(m.cmd, "ERROR") == 0) {
        vista_scrivi(s->v, R_ERRORE, "* %s", par(&m, 0));
        srv_scollega(s, 0);
        return;
    }
    if (strcmp(m.cmd, "CAP") == 0) { cap(s, &m); return; }
    if (strcmp(m.cmd, "AUTHENTICATE") == 0) { autentica(s, &m); return; }

    num = (isdigit((unsigned char)m.cmd[0]) && isdigit((unsigned char)m.cmd[1]) &&
           isdigit((unsigned char)m.cmd[2]) && !m.cmd[3]) ? atoi(m.cmd) : -1;
    if (num >= 0) { numerico(s, num, &m); return; }

    if ((strcmp(m.cmd, "PRIVMSG") == 0 || strcmp(m.cmd, "NOTICE") == 0)) {
        if (irc_ignorato(m.pre) && strchr(m.pre ? m.pre : "", '!')) return;
        privmsg(s, &m, nick, quando, m.cmd[0] == 'N');
        return;
    }
    if (strcmp(m.cmd, "JOIN") == 0) {
        Vista *v = vista_di(s, par(&m, 0), V_CANALE);

        if (irc_ugualenick(nick, s->nick)) {
            v->dentro = 1;
            v->names_nuovo = 1;
            v->modi[0] = 0;
            vista_scrivi_t(v, R_ENTRA, quando, "* Sei entrato nel canale");
            ui_aggiorna_voce(v);
            ui_mostra(v);
            srv_manda(s, "MODE %s", v->nome);
        } else {
            vista_utente_metti(v, nick, "");
            vista_utenti_ordina(v);
            if (!g_op.unisci_entra) vista_scrivi(v, R_ENTRA, "* %s (%s) e' entrato", nick, strchr(m.pre, '!') ? strchr(m.pre, '!') + 1 : "");
            if (v == g_att) ui_aggiorna_utenti(v);
            cmd_azioni(s, "join", v->nome, m.pre, "");
        }
        return;
    }
    if (strcmp(m.cmd, "PART") == 0) {
        Vista *v = vista_trova(s, par(&m, 0));

        if (!v) return;
        if (irc_ugualenick(nick, s->nick)) {
            v->dentro = 0;
            vista_scrivi(v, R_ESCE, "* Sei uscito dal canale");
            ui_aggiorna_voce(v);
            if (v->chiusa) vista_chiudi(v);
            return;
        }
        vista_utente_via(v, nick);
        if (!g_op.unisci_entra) vista_scrivi(v, R_ESCE, "* %s e' uscito%s%s%s", nick, m.n > 1 ? " (" : "", m.n > 1 ? par(&m, 1) : "", m.n > 1 ? ")" : "");
        if (v == g_att) ui_aggiorna_utenti(v);
        cmd_azioni(s, "part", v->nome, m.pre, par(&m, 1));
        return;
    }
    if (strcmp(m.cmd, "QUIT") == 0) {
        for (k = 0; k < g_n_v; k++) {
            Vista *v = g_v[k];

            if (v->srv != s) continue;
            if (v->tipo == V_CANALE && vista_utente(v, nick)) {
                vista_utente_via(v, nick);
                if (!g_op.unisci_entra) vista_scrivi(v, R_ESCE, "* %s se n'e' andato (%s)", nick, par(&m, 0));
                if (v == g_att) ui_aggiorna_utenti(v);
            } else if (v->tipo == V_PRIVATO && irc_ugualenick(v->nome, nick))
                vista_scrivi(v, R_ESCE, "* %s se n'e' andato (%s)", nick, par(&m, 0));
        }
        return;
    }
    if (strcmp(m.cmd, "NICK") == 0) {
        const char *nuovo = par(&m, 0);
        int io = irc_ugualenick(nick, s->nick);

        if (io) {
            copia(s->nick, sizeof(s->nick), nuovo);
            vista_scrivi(qui(s), R_MODO, "* Ora ti chiami %s", nuovo);
            ui_aggiorna_titolo();
        }
        for (k = 0; k < g_n_v; k++) {
            Vista  *v = g_v[k];
            Utente *u;

            if (v->srv != s) continue;
            if (v->tipo == V_CANALE && (u = vista_utente(v, nick)) != 0) {
                char *n = cfg_dup(nuovo);

                if (n) { free(u->nick); u->nick = n; }
                vista_utenti_ordina(v);
                if (!io) vista_scrivi(v, R_MODO, "* %s ora si chiama %s", nick, nuovo);
                if (v == g_att) ui_aggiorna_utenti(v);
            } else if (v->tipo == V_PRIVATO && irc_ugualenick(v->nome, nick)) {
                char *n = cfg_dup(nuovo);

                if (n) { free(v->nome); v->nome = n; ui_aggiorna_voce(v); }
                vista_scrivi(v, R_MODO, "* %s ora si chiama %s", nick, nuovo);
            }
        }
        return;
    }
    if (strcmp(m.cmd, "KICK") == 0) {
        Vista *v = vista_trova(s, par(&m, 0));

        if (!v) return;
        if (irc_ugualenick(par(&m, 1), s->nick)) {
            v->dentro = 0;
            vista_scrivi(v, R_ESCE, "* %s ti ha buttato fuori (%s)", nick, par(&m, 2));
            ui_aggiorna_voce(v);
            ui_lampeggia();
        } else {
            vista_utente_via(v, par(&m, 1));
            vista_scrivi(v, R_ESCE, "* %s ha buttato fuori %s (%s)", nick, par(&m, 1), par(&m, 2));
            if (v == g_att) ui_aggiorna_utenti(v);
        }
        return;
    }
    if (strcmp(m.cmd, "MODE") == 0) {
        if (irc_e_canale(s, par(&m, 0))) {
            Vista *v = vista_trova(s, par(&m, 0));

            if (v) modi_canale(s, v, nick[0] ? nick : m.pre, &m, 1);
        } else {
            char b[300];

            unisci(&m, 1, b, sizeof(b));
            vista_scrivi(s->v, R_MODO, "* Modo utente di %s: %s", par(&m, 0), b);
        }
        return;
    }
    if (strcmp(m.cmd, "TOPIC") == 0) {
        Vista *v = vista_trova(s, par(&m, 0));

        if (!v) return;
        free(v->argomento);
        v->argomento = a_utf8(par(&m, 1), -1);
        vista_scrivi(v, R_MODO, "* %s cambia l'argomento: %s", nick, v->argomento ? v->argomento : "");
        if (v == g_att) ui_aggiorna_titolo();
        return;
    }
    if (strcmp(m.cmd, "INVITE") == 0) {
        vista_scrivi(qui(s), R_EVIDENZA, "* %s ti invita in %s (scrivi /join %s)", nick, par(&m, 1), par(&m, 1));
        ui_lampeggia();
        cmd_azioni(s, "invito", par(&m, 1), m.pre, "");
        return;
    }
    if (strcmp(m.cmd, "AWAY") == 0) {
        for (k = 0; k < g_n_v; k++) {
            Utente *u;

            if (g_v[k]->srv == s && g_v[k]->tipo == V_CANALE && (u = vista_utente(g_v[k], nick)) != 0) u->via = m.n > 0;
        }
        return;
    }
    if (strcmp(m.cmd, "ACCOUNT") == 0) {
        for (k = 0; k < g_n_v; k++) {
            Utente *u;

            if (g_v[k]->srv == s && g_v[k]->tipo == V_CANALE && (u = vista_utente(g_v[k], nick)) != 0) {
                free(u->conto);
                u->conto = strcmp(par(&m, 0), "*") ? cfg_dup(par(&m, 0)) : 0;
            }
        }
        return;
    }
    if (strcmp(m.cmd, "WALLOPS") == 0) { vista_scrivi(s->v, R_AVVISO, "!%s! %s", nick, par(&m, 0)); return; }
    {
        char b[1024];

        unisci(&m, 0, b, sizeof(b));
        vista_scrivi(s->v, R_INFO, "%s %s", m.cmd, b);
    }
}
