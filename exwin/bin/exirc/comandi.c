/* =============================================================================
 * exwin/bin/exirc/comandi.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * What is typed: text goes to the window's channel or nick, a line with / is
 * a command - mIRC's names, the Italian ones beside some. Aliases and the
 * automatic actions (the user's answer 4A: simple aliases and actions, no
 * scripting language) end here too.
 *
 *   alias:   j = /join #$1          $1..$9, $1- (from 1 on), $chan, $me,
 *                                   $server; " | " separates commands
 *   azioni:  join #exos * /notice $nick Benvenuto in $chan
 *            testo * "*ciao exirc*" /msg $chan Ciao $nick
 *            (event, where, who or what, command; $nick is who did it)
 * ============================================================================= */
#include "exirc.h"

#define PROFONDITA 8                /* alias inside aliases: a loop stops here */

/* --- the words of a line -------------------------------------------------------------- */
static const char *parola(const char *s, int i, char *out, unsigned int max)
{
    int k;

    out[0] = 0;
    for (k = 0; ; k++) {
        const char *e;

        while (*s == ' ') s++;
        if (!*s) return 0;
        e = s;
        while (*e && *e != ' ') e++;
        if (k == i) {
            unsigned int l = (unsigned int)(e - s) < max - 1 ? (unsigned int)(e - s) : max - 1;

            memcpy(out, s, l);
            out[l] = 0;
            return s;
        }
        s = e;
    }
}

static const char *dal(const char *s, int i)
{
    char b[4];
    const char *p = parola(s, i, b, sizeof(b));

    return p ? p : "";
}

static Server *srv_di(Vista *v)
{
    if (v && v->srv) return v->srv;
    return g_n_srv ? g_srv[0] : 0;
}

static void nessun_server(Vista *v)
{
    vista_scrivi(v ? v : g_att, R_ERRORE, "* Non sei collegato (Server > Elenco dei server)");
}

/* --- PRIVMSG cut to fit 512 bytes, on a word and never inside a UTF-8 letter ------------ */
static void manda_testo(Server *s, const char *cmd, const char *dove, const char *testo)
{
    int max = 400 - (int)strlen(dove);

    if (max < 64) max = 64;
    while (*testo) {
        int l = (int)strlen(testo), taglio = l;

        if (l > max) {
            int k = max;

            while (k > max / 2 && testo[k] != ' ') k--;
            if (k <= max / 2) { k = max; while (k > 0 && (testo[k] & 0xC0) == 0x80) k--; }
            taglio = k;
        }
        srv_manda(s, "%s %s :%.*s", cmd, dove, taglio, testo);
        testo += taglio;
        while (*testo == ' ') testo++;
    }
}

static void eco(Vista *v, Server *s, int tipo, const char *fmt, const char *a, const char *b)
{
    char *t = (char *)malloc(strlen(fmt) + strlen(a) + strlen(b) + 16);

    (void)s;
    if (!t) return;
    sprintf(t, fmt, a, b);
    vista_scrivi_t(v, tipo, 0, t);
    free(t);
}

static void dici(Vista *v, const char *testo)
{
    Server *s = v->srv;

    if (v->tipo == V_DCC) { dcc_chat_scrivi(v, testo); return; }
    if (v->tipo == V_STATO || !s) {
        vista_scrivi(v, R_ERRORE, "* Questa finestra non e' un canale: scrivi /join #canale o /msg nick testo");
        return;
    }
    if (s->stato < 3) { nessun_server(v); return; }
    manda_testo(s, "PRIVMSG", v->nome, testo);
    {
        char    pf[4] = "";
        Utente *u = v->tipo == V_CANALE ? vista_utente(v, s->nick) : 0;

        if (u && u->pref[0]) { pf[0] = u->pref[0]; pf[1] = 0; }
        {
            char me[80];

            snprintf(me, sizeof(me), "%s%s", pf, s->nick);
            eco(v, s, R_MIO, "<%s> %s", me, testo);
        }
    }
}

static Vista *canale_di(Vista *v, const char **resto)
{
    char b[200];
    Server *s = v->srv;

    if (s && parola(*resto, 0, b, sizeof(b)) && irc_e_canale(s, b)) {
        Vista *c = vista_trova(s, b);

        *resto = dal(*resto, 1);
        if (c) return c;
        return 0;
    }
    return v->tipo == V_CANALE ? v : 0;
}

/* +o / -o and friends on several nicks, four modes a line */
static void modi_nick(Vista *v, char segno, char modo, const char *nick)
{
    char m[16], b[64];
    char elenco[400] = "";
    int  n = 0, i;

    if (!v || v->tipo != V_CANALE) { vista_scrivi(g_att, R_ERRORE, "* Serve un canale"); return; }
    for (i = 0; parola(nick, i, b, sizeof(b)); i++) {
        if (elenco[0]) strncat(elenco, " ", sizeof(elenco) - strlen(elenco) - 1);
        strncat(elenco, b, sizeof(elenco) - strlen(elenco) - 1);
        if (++n == 4) {
            memset(m, modo, 4); m[4] = 0;
            srv_manda(v->srv, "MODE %s %c%s %s", v->nome, segno, m, elenco);
            elenco[0] = 0;
            n = 0;
        }
    }
    if (n) {
        memset(m, modo, (size_t)n); m[n] = 0;
        srv_manda(v->srv, "MODE %s %c%s %s", v->nome, segno, m, elenco);
    }
}

/* a nick's ban mask: *!*@host when we know it (from WHOIS we do not), else nick!*@* */
static void maschera_ban(const char *chi, char *out, unsigned int max)
{
    if (strchr(chi, '!') || strchr(chi, '@')) copia(out, max, chi);
    else snprintf(out, max, "%s!*@*", chi);
}

static void aiuto(Vista *v)
{
    static const char *righe[] = {
        "Comandi di exirc (come mIRC):",
        "  /join #canale [chiave]   /part [#canale] [motivo]   /cycle   /list [filtro]",
        "  /msg nick testo   /query nick [testo]   /me azione   /notice nick testo",
        "  /nick nuovo   /topic [testo]   /mode [modi]   /names   /invite nick [#canale]",
        "  /op /deop /voice /devoice nick...   /kick nick [motivo]   /ban /unban maschera   /kb nick [motivo]",
        "  /whois nick   /whowas nick   /away [motivo]   /back   /ctcp nick COMANDO   /ping /version nick",
        "  /server nome|host[:porta] [+tls]   /disconnect   /quit [motivo]   /raw testo (/quote)",
        "  /ignore maschera   /unignore maschera   /notify nick   /unnotify nick",
        "  /dcc send nick [file]   /dcc chat nick   /dcc list   /dcc close N",
        "  /amsg testo   /ame azione (a ogni canale)   /echo testo   /clear   /close   /alias nome testo",
        "  /ns /cs /ms testo (NickServ, ChanServ, MemoServ)   /help",
        "Tasti: Tab completa i nick, Su/Giu la storia dei comandi, PgSu/PgGiu scorrono,",
        "  Ctrl+B grassetto, Ctrl+K colore, Ctrl+U sottolineato, Ctrl+O normale, Ctrl+I corsivo,",
        "  Alt+1..9 le finestre, Ctrl+Tab la prossima, Ctrl+W chiude.",
        0
    };
    int k;

    for (k = 0; righe[k]; k++) vista_scrivi(v, R_INFO, "%s", righe[k]);
}

/* --- aliases and $variables ----------------------------------------------------------------- */
static char *espandi(const char *t, const char *argomenti, const char *nick, const char *canale, Server *s)
{
    size_t cap = strlen(t) + strlen(argomenti) * 4 + 256, n = 0;
    char  *o = (char *)malloc(cap);

    if (!o) return 0;
    while (*t) {
        const char *val = 0;
        char        b[512];
        int         salta = 0;

        if (*t == '$') {
            if (isdigit((unsigned char)t[1])) {
                int i = t[1] - '1';

                if (t[1] == '0') i = -1;
                if (t[2] == '-') { val = i >= 0 ? dal(argomenti, i) : argomenti; salta = 3; }
                else { val = i >= 0 && parola(argomenti, i, b, sizeof(b)) ? b : ""; salta = 2; }
            } else if (strncmp(t, "$chan", 5) == 0) { val = canale ? canale : ""; salta = 5; }
            else if (strncmp(t, "$nick", 5) == 0) { val = nick ? nick : ""; salta = 5; }
            else if (strncmp(t, "$me", 3) == 0) { val = s ? s->nick : g_op.nick; salta = 3; }
            else if (strncmp(t, "$server", 7) == 0) { val = s ? s->cfg->host : ""; salta = 7; }
            else if (strncmp(t, "$testo", 6) == 0) { val = argomenti; salta = 6; }
        }
        if (salta) {
            size_t l = strlen(val);

            if (n + l + 1 >= cap) {
                char *q = (char *)realloc(o, cap = cap * 2 + l);

                if (!q) { free(o); return 0; }
                o = q;
            }
            memcpy(o + n, val, l);
            n += l;
            t += salta;
            continue;
        }
        if (n + 2 >= cap) {
            char *q = (char *)realloc(o, cap *= 2);

            if (!q) { free(o); return 0; }
            o = q;
        }
        o[n++] = *t++;
    }
    o[n] = 0;
    return o;
}

/* every " | " separated command of an alias or an action */
static void esegui_lista(Vista *v, const char *t, const char *nick, const char *canale, int prof)
{
    char *b = cfg_dup(t), *p, *q;

    if (!b) return;
    for (p = b; p; p = q) {
        q = strstr(p, " | ");
        if (q) { *q = 0; q += 3; }
        while (*p == ' ') p++;
        if (*p) cmd_esegui_da(v, p, nick, canale, prof + 1);
    }
    free(b);
}

/* =============================================================================
 * The commands
 * ============================================================================= */
void cmd_esegui_da(Vista *v, const char *riga, const char *nick, const char *canale, int prof)
{
    char    c[64], a[256], a2[256];
    const char *resto;
    Server *s;
    int     k;

    if (!v) v = g_att;
    if (!v) return;
    if (prof > PROFONDITA) { vista_scrivi(v, R_ERRORE, "* Troppi alias uno dentro l'altro (un giro?)"); return; }
    if (riga[0] != '/' || riga[1] == '/') { dici(v, riga[0] == '/' ? riga + 1 : riga); return; }
    s = srv_di(v);
    parola(riga + 1, 0, c, sizeof(c));
    resto = dal(riga + 1, 1);
    for (k = 0; c[k]; k++) c[k] = (char)tolower((unsigned char)c[k]);

    /* aliases first: they may give a command a new meaning */
    for (k = 0; k < g_op.n_alias; k++)
        if (strcasecmp(g_op.alias[k].nome, c) == 0) {
            char *e = espandi(g_op.alias[k].testo, resto, nick, canale ? canale : (v->tipo == V_CANALE ? v->nome : ""), s);

            if (e) { esegui_lista(v, e, nick, canale, prof); free(e); }
            return;
        }

    if (!strcmp(c, "help") || !strcmp(c, "aiuto")) { aiuto(v); return; }
    if (!strcmp(c, "echo")) { vista_scrivi(v, R_INFO, "%s", resto); return; }
    if (!strcmp(c, "clear") || !strcmp(c, "pulisci")) { vista_svuota(v); return; }
    if (!strcmp(c, "server") || !strcmp(c, "connect")) {
        ServerCfg n;
        Server   *t;
        char     *dp;

        if (!parola(resto, 0, a, sizeof(a))) {
            if (s) srv_collega(s);
            else dlg_server();
            return;
        }
        t = srv_trova(a);
        if (!t) {
            for (k = 0; k < g_op.n_server; k++)
                if (strcasecmp(g_op.server[k].nome, a) == 0 || strcasecmp(g_op.server[k].host, a) == 0) break;
            memset(&n, 0, sizeof(n));
            if (k < g_op.n_server) cfg_server_copia(&n, &g_op.server[k]);
            else {
                n.host = cfg_dup(a);
                n.nome = cfg_dup(a);
                n.porta = 6667;
                if ((dp = strchr(n.host, ':')) != 0) { *dp = 0; n.porta = (unsigned int)atoi(dp + 1); n.nome[dp - n.host] = 0; }
                if (parola(resto, 1, a2, sizeof(a2)) && (strcmp(a2, "+tls") == 0 || strcmp(a2, "-tls") == 0 || strcmp(a2, "+ssl") == 0)) {
                    n.tls = 1;
                    if (!strchr(a, ':')) n.porta = 6697;
                }
                if (dp && n.porta == 0) n.porta = 6667;
            }
            t = srv_nuovo(&n);
            cfg_server_libera(&n);
            if (!t) return;
        }
        ui_mostra(t->v);
        srv_collega(t);
        return;
    }
    if (!s) { nessun_server(v); return; }

    if (!strcmp(c, "disconnect") || !strcmp(c, "scollega")) {
        s->voluto = 0;
        s->riprova = 0;
        if (s->fd >= 0) srv_manda_subito(s, "QUIT :%s", resto[0] ? resto : (g_op.quit ? g_op.quit : "exirc"));
        srv_scollega(s, 0);
        return;
    }
    if (!strcmp(c, "quit") || !strcmp(c, "exit") || !strcmp(c, "esci")) {
        for (k = 0; k < g_n_srv; k++)
            if (g_srv[k]->fd >= 0) {
                g_srv[k]->voluto = 0;
                srv_manda_subito(g_srv[k], "QUIT :%s", resto[0] ? resto : (g_op.quit ? g_op.quit : "exirc"));
            }
        if (!strcmp(c, "exit") || !strcmp(c, "esci")) ex_quit(0);
        else for (k = 0; k < g_n_srv; k++) srv_scollega(g_srv[k], 0);
        return;
    }
    if (!strcmp(c, "alias")) {
        Alias *t;

        if (!parola(resto, 0, a, sizeof(a))) {
            for (k = 0; k < g_op.n_alias; k++) vista_scrivi(v, R_INFO, "/%s = %s", g_op.alias[k].nome, g_op.alias[k].testo);
            if (!g_op.n_alias) vista_scrivi(v, R_INFO, "* Nessun alias");
            return;
        }
        if (a[0] == '/') memmove(a, a + 1, strlen(a));
        for (k = 0; k < g_op.n_alias; k++) if (strcasecmp(g_op.alias[k].nome, a) == 0) break;
        if (!dal(resto, 1)[0]) {                     /* no text: away */
            if (k < g_op.n_alias) {
                free(g_op.alias[k].nome); free(g_op.alias[k].testo);
                memmove(g_op.alias + k, g_op.alias + k + 1, sizeof(Alias) * (size_t)(g_op.n_alias - k - 1));
                g_op.n_alias--;
                vista_scrivi(v, R_INFO, "* Alias /%s tolto", a);
                cfg_salva();
            }
            return;
        }
        if (k == g_op.n_alias) {
            t = (Alias *)realloc(g_op.alias, sizeof(Alias) * (size_t)(g_op.n_alias + 1));
            if (!t) return;
            g_op.alias = t;
            g_op.alias[k].nome = cfg_dup(a);
            g_op.alias[k].testo = 0;
            g_op.n_alias++;
        }
        free(g_op.alias[k].testo);
        g_op.alias[k].testo = cfg_dup(dal(resto, 1));
        vista_scrivi(v, R_INFO, "* /%s = %s", a, g_op.alias[k].testo);
        cfg_salva();
        return;
    }
    if (!strcmp(c, "ignore") || !strcmp(c, "unignore") || !strcmp(c, "notify") || !strcmp(c, "unnotify")) {
        int     ign = c[0] == 'i' || c[2] == 'i', via = c[0] == 'u';
        char ***l = ign ? &g_op.ignora : &g_op.notifica;
        int    *n = ign ? &g_op.n_ignora : &g_op.n_notifica;

        if (!parola(resto, 0, a, sizeof(a))) {
            vista_scrivi(v, R_INFO, "* %s:", ign ? "Ignorati" : "Notifica");
            for (k = 0; k < *n; k++) vista_scrivi(v, R_INFO, "  %s", (*l)[k]);
            if (!*n) vista_scrivi(v, R_INFO, "  (nessuno)");
            return;
        }
        for (k = 0; k < *n; k++) if (strcasecmp((*l)[k], a) == 0) break;
        if (via && k < *n) {
            free((*l)[k]);
            memmove(*l + k, *l + k + 1, sizeof(char *) * (size_t)(*n - k - 1));
            (*n)--;
            vista_scrivi(v, R_INFO, "* %s tolto", a);
        } else if (!via && k == *n) {
            char **t = (char **)realloc(*l, sizeof(char *) * (size_t)(*n + 1));

            if (!t) return;
            *l = t;
            (*l)[*n] = cfg_dup(a);
            if ((*l)[*n]) (*n)++;
            vista_scrivi(v, R_INFO, "* %s aggiunto%s", a, ign ? " agli ignorati" : " alla notifica");
            if (!ign) s->ison_quando = 0;
        }
        cfg_salva();
        return;
    }
    if (!strcmp(c, "dcc")) {
        parola(resto, 0, a, sizeof(a));
        parola(resto, 1, a2, sizeof(a2));
        if (!strcasecmp(a, "send") || !strcasecmp(a, "manda")) {
            char per[1024];

            if (!a2[0]) { vista_scrivi(v, R_ERRORE, "* /dcc send nick [file]"); return; }
            copia(per, sizeof(per), dal(resto, 2));
            if (!per[0] && !ex_dlg_apri(per, sizeof(per))) return;
            dcc_manda_file(s, a2, per);
        } else if (!strcasecmp(a, "chat")) {
            if (!a2[0]) { vista_scrivi(v, R_ERRORE, "* /dcc chat nick"); return; }
            dcc_chat_chiedi(s, a2);
        } else if (!strcasecmp(a, "close") || !strcasecmp(a, "chiudi")) dcc_ferma(atoi(a2));
        else dcc_elenco(v);
        return;
    }
    if (!strcmp(c, "close") || !strcmp(c, "chiudi")) {
        if (v->tipo == V_STATO) return;
        if (v->tipo == V_CANALE && v->dentro && s->fd >= 0) {
            v->chiusa = 1;
            srv_manda(s, "PART %s", v->nome);
            vista_chiudi(v);
            return;
        }
        vista_chiudi(v);
        return;
    }

    if (s->fd < 0 || s->stato < 2) { nessun_server(v); return; }
    if (!strcmp(c, "raw") || !strcmp(c, "quote")) { srv_manda(s, "%s", resto); return; }
    if (!strcmp(c, "join") || !strcmp(c, "j") || !strcmp(c, "entra")) {
        if (!parola(resto, 0, a, sizeof(a))) { vista_scrivi(v, R_ERRORE, "* /join #canale"); return; }
        if (!irc_e_canale(s, a)) { memmove(a + 1, a, sizeof(a) - 1); a[0] = '#'; a[sizeof(a) - 1] = 0; }
        if (parola(resto, 1, a2, sizeof(a2))) srv_manda(s, "JOIN %s %s", a, a2);
        else srv_manda(s, "JOIN %s", a);
        return;
    }
    if (!strcmp(c, "part") || !strcmp(c, "leave") || !strcmp(c, "esci_canale")) {
        Vista *ch = canale_di(v, &resto);
        const char *nome = ch ? ch->nome : 0;

        if (!nome) { if (parola(resto, 0, a, sizeof(a)) && irc_e_canale(s, a)) { nome = a; resto = dal(resto, 1); } }
        if (!nome) { vista_scrivi(v, R_ERRORE, "* /part #canale"); return; }
        if (resto[0]) srv_manda(s, "PART %s :%s", nome, resto);
        else srv_manda(s, "PART %s", nome);
        return;
    }
    if (!strcmp(c, "cycle") || !strcmp(c, "hop")) {
        if (v->tipo != V_CANALE) return;
        srv_manda(s, "PART %s", v->nome);
        if (v->chiave) srv_manda(s, "JOIN %s %s", v->nome, v->chiave);
        else srv_manda(s, "JOIN %s", v->nome);
        return;
    }
    if (!strcmp(c, "msg") || !strcmp(c, "privmsg") || !strcmp(c, "notice") || !strcmp(c, "query") || !strcmp(c, "q")) {
        int avviso = c[0] == 'n', query = c[0] == 'q';
        const char *t;

        if (!parola(resto, 0, a, sizeof(a))) { vista_scrivi(v, R_ERRORE, "* /%s nick testo", c); return; }
        t = dal(resto, 1);
        if (query) {
            Vista *q = vista_di(s, a, irc_e_canale(s, a) ? V_CANALE : V_PRIVATO);

            ui_mostra(q);
            if (t[0]) dici(q, t);
            return;
        }
        if (!t[0]) return;
        manda_testo(s, avviso ? "NOTICE" : "PRIVMSG", a, t);
        {
            Vista *d = vista_trova(s, a);

            if (avviso) eco(d ? d : v, s, R_AVVISO, "-> -%s- %s", a, t);
            else if (d) {
                char me[80];

                snprintf(me, sizeof(me), "%s", s->nick);
                eco(d, s, R_MIO, "<%s> %s", me, t);
            } else eco(v, s, R_MIO, "-> *%s* %s", a, t);
        }
        return;
    }
    if (!strcmp(c, "me") || !strcmp(c, "action")) {
        if (v->tipo != V_CANALE && v->tipo != V_PRIVATO) { vista_scrivi(v, R_ERRORE, "* /me va in un canale o un privato"); return; }
        srv_manda(s, "PRIVMSG %s :\001ACTION %s\001", v->nome, resto);
        eco(v, s, R_AZIONE, "* %s %s", s->nick, resto);
        return;
    }
    if (!strcmp(c, "amsg") || !strcmp(c, "ame")) {
        for (k = 0; k < g_n_v; k++)
            if (g_v[k]->srv == s && g_v[k]->tipo == V_CANALE && g_v[k]->dentro) {
                if (c[1] == 'm') dici(g_v[k], resto);
                else {
                    srv_manda(s, "PRIVMSG %s :\001ACTION %s\001", g_v[k]->nome, resto);
                    eco(g_v[k], s, R_AZIONE, "* %s %s", s->nick, resto);
                }
            }
        return;
    }
    if (!strcmp(c, "ns") || !strcmp(c, "cs") || !strcmp(c, "ms") || !strcmp(c, "nickserv") ||
        !strcmp(c, "chanserv") || !strcmp(c, "memoserv")) {
        const char *chi = c[0] == 'n' ? "NickServ" : c[0] == 'c' ? "ChanServ" : "MemoServ";

        srv_manda(s, "PRIVMSG %s :%s", chi, resto);
        vista_scrivi(v, R_AVVISO, "-> *%s* %s", chi, strncasecmp(resto, "identify", 8) == 0 ? "IDENTIFY ********" : resto);
        return;
    }
    if (!strcmp(c, "nick")) {
        if (!parola(resto, 0, a, sizeof(a))) return;
        srv_manda(s, "NICK %s", a);
        return;
    }
    if (!strcmp(c, "topic") || !strcmp(c, "argomento")) {
        Vista *ch = canale_di(v, &resto);

        if (!ch) { vista_scrivi(v, R_ERRORE, "* /topic [#canale] testo"); return; }
        if (resto[0]) srv_manda(s, "TOPIC %s :%s", ch->nome, resto);
        else srv_manda(s, "TOPIC %s", ch->nome);
        return;
    }
    if (!strcmp(c, "mode")) {
        if (!resto[0] || resto[0] == '+' || resto[0] == '-') {
            if (v->tipo == V_CANALE) srv_manda(s, "MODE %s %s", v->nome, resto);
            else srv_manda(s, "MODE %s %s", s->nick, resto);
        } else srv_manda(s, "MODE %s", resto);
        return;
    }
    if (!strcmp(c, "names")) {
        Vista *ch = canale_di(v, &resto);

        if (ch) { ch->names_nuovo = 1; srv_manda(s, "NAMES %s", ch->nome); }
        else srv_manda(s, "NAMES %s", resto);
        return;
    }
    if (!strcmp(c, "op") || !strcmp(c, "deop") || !strcmp(c, "voice") || !strcmp(c, "devoice") ||
        !strcmp(c, "halfop") || !strcmp(c, "dehalfop")) {
        char segno = c[0] == 'd' ? '-' : '+';
        const char *m = c[0] == 'd' ? c + 2 : c;
        char modo = m[0] == 'o' ? 'o' : m[0] == 'v' ? 'v' : 'h';

        modi_nick(v, segno, modo, resto);
        return;
    }
    if (!strcmp(c, "kick") || !strcmp(c, "k")) {
        Vista *ch = canale_di(v, &resto);

        if (!ch || !parola(resto, 0, a, sizeof(a))) { vista_scrivi(v, R_ERRORE, "* /kick nick [motivo]"); return; }
        srv_manda(s, "KICK %s %s :%s", ch->nome, a, dal(resto, 1)[0] ? dal(resto, 1) : a);
        return;
    }
    if (!strcmp(c, "ban") || !strcmp(c, "unban") || !strcmp(c, "kb")) {
        Vista *ch = canale_di(v, &resto);
        char   m[300];

        if (!ch) { vista_scrivi(v, R_ERRORE, "* Serve un canale"); return; }
        if (!parola(resto, 0, a, sizeof(a))) { srv_manda(s, "MODE %s +b", ch->nome); return; }
        maschera_ban(a, m, sizeof(m));
        srv_manda(s, "MODE %s %cb %s", ch->nome, c[0] == 'u' ? '-' : '+', m);
        if (c[0] == 'k') srv_manda(s, "KICK %s %s :%s", ch->nome, a, dal(resto, 1)[0] ? dal(resto, 1) : "Bandito");
        return;
    }
    if (!strcmp(c, "invite")) {
        Vista *ch;

        if (!parola(resto, 0, a, sizeof(a))) return;
        if (parola(resto, 1, a2, sizeof(a2))) srv_manda(s, "INVITE %s %s", a, a2);
        else if ((ch = canale_di(v, &resto)) != 0 || v->tipo == V_CANALE) srv_manda(s, "INVITE %s %s", a, v->nome);
        return;
    }
    if (!strcmp(c, "whois") || !strcmp(c, "whowas") || !strcmp(c, "who")) {
        if (!parola(resto, 0, a, sizeof(a))) {
            if (v->tipo == V_PRIVATO) copia(a, sizeof(a), v->nome);
            else return;
        }
        if (!strcmp(c, "whois")) srv_manda(s, "WHOIS %s %s", a, a);
        else srv_manda(s, "%s %s", c[3] == 'w' ? "WHOWAS" : "WHO", a);
        return;
    }
    if (!strcmp(c, "away") || !strcmp(c, "assente")) {
        if (resto[0]) srv_manda(s, "AWAY :%s", resto);
        else srv_manda(s, "AWAY");
        return;
    }
    if (!strcmp(c, "back") || !strcmp(c, "presente")) { srv_manda(s, "AWAY"); return; }
    if (!strcmp(c, "ctcp") || !strcmp(c, "ping") || !strcmp(c, "version") || !strcmp(c, "time")) {
        char cm[32];

        if (!parola(resto, 0, a, sizeof(a))) {
            if (v->tipo == V_PRIVATO) copia(a, sizeof(a), v->nome);
            else { vista_scrivi(v, R_ERRORE, "* /%s nick", c); return; }
        }
        if (!strcmp(c, "ctcp")) {
            if (!parola(resto, 1, cm, sizeof(cm))) return;
            for (k = 0; cm[k]; k++) cm[k] = (char)toupper((unsigned char)cm[k]);
            if (!strcmp(cm, "PING")) srv_manda(s, "PRIVMSG %s :\001PING %lu\001", a, (unsigned long)time(0));
            else if (dal(resto, 2)[0]) srv_manda(s, "PRIVMSG %s :\001%s %s\001", a, cm, dal(resto, 2));
            else srv_manda(s, "PRIVMSG %s :\001%s\001", a, cm);
        } else {
            copia(cm, sizeof(cm), c);
            for (k = 0; cm[k]; k++) cm[k] = (char)toupper((unsigned char)cm[k]);
            if (!strcmp(cm, "PING")) srv_manda(s, "PRIVMSG %s :\001PING %lu\001", a, (unsigned long)time(0));
            else srv_manda(s, "PRIVMSG %s :\001%s\001", a, cm);
        }
        vista_scrivi(v, R_CTCP, "-> [%s] %s", a, c[0] == 'c' ? dal(resto, 1) : cm);
        return;
    }
    if (!strcmp(c, "list") || !strcmp(c, "elenco")) {
        dlg_lista_canali(s);
        if (resto[0]) srv_manda(s, "LIST %s", resto);
        else srv_manda(s, "LIST");
        return;
    }
    /* anything else goes to the server as it is: /stats, /motd, /oper... */
    srv_manda(s, "%s %s", c, resto);
}

void cmd_esegui(Vista *v, const char *riga)
{
    if (!riga[0]) return;
    cmd_esegui_da(v, riga, 0, 0, 0);
}

/* =============================================================================
 * Automatic actions
 * ============================================================================= */
void cmd_azioni(Server *s, const char *evento, const char *dove, const char *chi, const char *testo)
{
    char nick[128];
    int  k;

    irc_nick_da(chi, nick, sizeof(nick));
    if (irc_ugualenick(nick, s->nick)) return;     /* never on what I do */
    for (k = 0; k < g_op.n_azioni; k++) {
        const Azione *a = &g_op.azioni[k];
        int  su_testo = !strcmp(evento, "testo") || !strcmp(evento, "privato") || !strcmp(evento, "azione");
        char *e, *piana;

        if (strcasecmp(a->evento, evento) != 0) continue;
        if (strcmp(a->dove, "*") && !irc_maschera(a->dove, dove ? dove : "")) continue;
        if (su_testo) {
            piana = vista_riga_piana(testo ? testo : "");
            if (!piana) continue;
            if (strcmp(a->chi, "*") && !irc_maschera(a->chi, piana)) { free(piana); continue; }
            free(piana);
        } else if (strcmp(a->chi, "*") && !irc_maschera(a->chi, chi ? chi : "") && !irc_maschera(a->chi, nick)) continue;
        e = espandi(a->comando, testo ? testo : "", nick, dove, s);
        if (e) {
            Vista *v = irc_e_canale(s, dove) ? vista_trova(s, dove) : 0;

            esegui_lista(v ? v : s->v, e, nick, dove, 1);
            free(e);
        }
    }
}

/* after 001: identify, the server's commands, the channels again */
void cmd_dopo_001(Server *s)
{
    int k;

    if (s->cfg->nickserv && s->cfg->nickserv[0] && !s->cap_sasl)
        srv_manda(s, "PRIVMSG NickServ :IDENTIFY %s", s->cfg->nickserv);
    if (s->cfg->comandi && s->cfg->comandi[0]) esegui_lista(s->v, s->cfg->comandi, 0, 0, 0);
    if (s->cfg->canali && s->cfg->canali[0]) {
        char *b = cfg_dup(s->cfg->canali), *p, *q;

        for (p = b; p && *p; p = q) {
            q = strchr(p, ',');
            if (q) *q++ = 0;
            while (*p == ' ') p++;
            if (*p) {
                Vista *v = vista_trova(s, p);

                if (!v || !v->dentro) srv_manda(s, "JOIN %s", p);
            }
        }
        free(b);
    }
    /* the windows of channels still open come back (reconnecting) */
    for (k = 0; k < g_n_v; k++) {
        Vista *v = g_v[k];

        if (v->srv != s || v->tipo != V_CANALE || v->dentro || v->chiusa) continue;
        if (s->cfg->canali && strstr(s->cfg->canali, v->nome)) continue;
        if (v->chiave) srv_manda(s, "JOIN %s %s", v->nome, v->chiave);
        else srv_manda(s, "JOIN %s", v->nome);
    }
    cmd_azioni(s, "connesso", s->cfg->nome, "", "");
}

/* =============================================================================
 * Tab: nicks of the channel, channels, commands
 * ============================================================================= */
const char *cmd_completa(Vista *v, const char *pre, int giro)
{
    static const char *comandi[] = {
        "/join", "/part", "/msg", "/query", "/me", "/notice", "/nick", "/topic", "/mode", "/kick",
        "/ban", "/unban", "/kb", "/op", "/deop", "/voice", "/devoice", "/whois", "/whowas", "/away",
        "/back", "/quit", "/raw", "/ctcp", "/ping", "/version", "/invite", "/list", "/names", "/server",
        "/disconnect", "/ignore", "/unignore", "/notify", "/unnotify", "/dcc", "/clear", "/close",
        "/alias", "/help", "/echo", "/cycle", "/amsg", "/ame", "/ns", "/cs", "/exit", 0
    };
    size_t l = strlen(pre);
    int    k, trovati = 0;

    if (!l) return 0;
    if (pre[0] == '/') {
        for (k = 0; comandi[k]; k++)
            if (strncasecmp(comandi[k], pre, l) == 0 && trovati++ == giro) return comandi[k];
        for (k = 0; k < g_op.n_alias; k++) {
            static char b[80];

            snprintf(b, sizeof(b), "/%s", g_op.alias[k].nome);
            if (strncasecmp(b, pre, l) == 0 && trovati++ == giro) return b;
        }
        return 0;
    }
    if (v && v->srv && irc_e_canale(v->srv, pre)) {
        for (k = 0; k < g_n_v; k++)
            if (g_v[k]->srv == v->srv && g_v[k]->tipo == V_CANALE && strncasecmp(g_v[k]->nome, pre, l) == 0 &&
                trovati++ == giro) return g_v[k]->nome;
        return 0;
    }
    if (v && v->tipo == V_CANALE) {
        for (k = 0; k < v->n_ut; k++)
            if (strncasecmp(v->ut[k].nick, pre, l) == 0 && trovati++ == giro) return v->ut[k].nick;
    } else if (v && v->tipo == V_PRIVATO && strncasecmp(v->nome, pre, l) == 0 && giro == 0) return v->nome;
    return 0;
}
