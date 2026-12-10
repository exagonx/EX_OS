/* =============================================================================
 * exwin/bin/exirc/config.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * ~/.exwin/config/exirc.cfg: the options, the servers, aliases, actions,
 * ignore and notify lists, in sections:
 *
 *   [opzioni]          nick=, alt=, nome=, utente=, quit=, parole=, orario=,
 *                      secondi=, log=, cartella_log=, righe=, cartella_dcc=,
 *                      dcc_auto=, dcc_porta=, ricollega=, corpo=, nascondi_entrate=
 *   [server]           one per server: nome=, host=, porta=, tls=, nick=,
 *                      alt=, password=, sasl_utente=, sasl_password=,
 *                      nickserv=, canali=, comandi=, automatico=, impronta=
 *   [alias]            nome=/comando $1 | /altro
 *   [azioni]           evento dove chi-o-"testo" /comando
 *   [ignora]           a mask per line
 *   [notifica]         a nick per line
 *
 * ! THE FILE IS 0600: it holds passwords (PASS, SASL, NickServ).
 * ============================================================================= */
#include "exirc.h"
#include "pwd.h"

Opzioni g_op;

char *cfg_dup(const char *s)
{
    char *d;

    if (!s) s = "";
    d = (char *)malloc(strlen(s) + 1);
    if (d) strcpy(d, s);
    return d;
}

const char *cfg_casa(void)
{
    const char *h = getenv("HOME");

    return h && h[0] ? h : "/";
}

char *cfg_espandi(const char *p)
{
    char *o;

    if (p[0] != '~' || (p[1] && p[1] != '/')) return cfg_dup(p);
    o = (char *)malloc(strlen(cfg_casa()) + strlen(p) + 1);
    if (o) sprintf(o, "%s%s", cfg_casa(), p + 1);
    return o;
}

void cfg_server_copia(ServerCfg *d, const ServerCfg *o)
{
    d->nome = cfg_dup(o->nome);
    d->host = cfg_dup(o->host);
    d->porta = o->porta ? o->porta : 6667;
    d->tls = o->tls;
    d->nick = cfg_dup(o->nick);
    d->alt = cfg_dup(o->alt);
    d->password = cfg_dup(o->password);
    d->sasl_utente = cfg_dup(o->sasl_utente);
    d->sasl_password = cfg_dup(o->sasl_password);
    d->nickserv = cfg_dup(o->nickserv);
    d->canali = cfg_dup(o->canali);
    d->comandi = cfg_dup(o->comandi);
    d->automatico = o->automatico;
    d->impronta = cfg_dup(o->impronta);
}

void cfg_server_libera(ServerCfg *c)
{
    if (c->password) memset(c->password, 0, strlen(c->password));
    if (c->sasl_password) memset(c->sasl_password, 0, strlen(c->sasl_password));
    if (c->nickserv) memset(c->nickserv, 0, strlen(c->nickserv));
    free(c->nome); free(c->host); free(c->nick); free(c->alt); free(c->password);
    free(c->sasl_utente); free(c->sasl_password); free(c->nickserv); free(c->canali);
    free(c->comandi); free(c->impronta);
    memset(c, 0, sizeof(*c));
}

static char *file_cfg(void)
{
    static char p[512];

    snprintf(p, sizeof(p), "%s/.exwin/config/exirc.cfg", cfg_casa());
    return p;
}

static void metti_str(char **d, const char *v)
{
    free(*d);
    *d = cfg_dup(v);
}

static void predefiniti(void)
{
    struct passwd *pw = getpwuid(getuid());
    const char    *u = getenv("USER");
    char           n[64];
    int            k;

    if (!u || !u[0]) u = pw && pw->pw_name ? pw->pw_name : "exos";
    /* a nick starts with a letter and has no spaces */
    for (k = 0; u[k] && k < 15; k++) n[k] = isalnum((unsigned char)u[k]) || strchr("-_[]{}\\|^", u[k]) ? u[k] : '_';
    n[k] = 0;
    if (!isalpha((unsigned char)n[0])) { memmove(n + 1, n, strlen(n) + 1); n[0] = 'x'; }
    metti_str(&g_op.nick, n);
    snprintf(n + strlen(n), sizeof(n) - strlen(n), "_");
    metti_str(&g_op.alt, n);
    metti_str(&g_op.nome, "Utente di EX-OS");
    metti_str(&g_op.utente, "");
    metti_str(&g_op.quit, "exirc - EX-OS");
    metti_str(&g_op.parole, "");
    metti_str(&g_op.cartella_log, "~/.exwin/irc/log");
    metti_str(&g_op.cartella_dcc, "~/scaricati");
    g_op.orario = 1;
    g_op.secondi = 0;
    g_op.log = 0;
    g_op.righe = 5000;
    g_op.dcc_auto = 0;
    g_op.dcc_porta = 0;
    g_op.ricollega = 15;
    g_op.corpo = 14;
    g_op.unisci_entra = 0;
}

static void server_predefiniti(void)
{
    static const struct { const char *nome, *host; } v[] = {
        { "Libera", "irc.libera.chat" },
        { "OFTC",   "irc.oftc.net" },
    };
    unsigned int k;

    g_op.server = (ServerCfg *)calloc(2, sizeof(ServerCfg));
    if (!g_op.server) return;
    for (k = 0; k < 2; k++) {
        ServerCfg c;

        memset(&c, 0, sizeof(c));
        c.nome = (char *)v[k].nome;
        c.host = (char *)v[k].host;
        c.porta = 6697;
        c.tls = 1;
        cfg_server_copia(&g_op.server[k], &c);
    }
    g_op.n_server = 2;
}

static void aggiungi_lista(char ***l, int *n, const char *v)
{
    char **t = (char **)realloc(*l, sizeof(char *) * (size_t)(*n + 1));

    if (!t) return;
    *l = t;
    (*l)[*n] = cfg_dup(v);
    if ((*l)[*n]) (*n)++;
}

/* "evento dove chi /comando", chi may be "in quotes with spaces" */
static void aggiungi_azione(const char *r)
{
    char    ev[32], dove[200], chi[300];
    const char *p = r;
    Azione *t;
    int     k;

    for (k = 0; *p && *p != ' ' && k < 31; ) ev[k++] = *p++;
    ev[k] = 0;
    while (*p == ' ') p++;
    for (k = 0; *p && *p != ' ' && k < 199; ) dove[k++] = *p++;
    dove[k] = 0;
    while (*p == ' ') p++;
    k = 0;
    if (*p == '"') {
        p++;
        while (*p && *p != '"' && k < 299) chi[k++] = *p++;
        if (*p == '"') p++;
    } else while (*p && *p != ' ' && k < 299) chi[k++] = *p++;
    chi[k] = 0;
    while (*p == ' ') p++;
    if (!ev[0] || !dove[0] || !chi[0] || !*p) return;
    t = (Azione *)realloc(g_op.azioni, sizeof(Azione) * (size_t)(g_op.n_azioni + 1));
    if (!t) return;
    g_op.azioni = t;
    t = &g_op.azioni[g_op.n_azioni++];
    t->evento = cfg_dup(ev);
    t->dove = cfg_dup(dove);
    t->chi = cfg_dup(chi);
    t->comando = cfg_dup(p);
}

static int intero(const char *v) { return atoi(v); }

static void opzione(const char *k, const char *v)
{
    if (!strcmp(k, "nick")) metti_str(&g_op.nick, v);
    else if (!strcmp(k, "alt")) metti_str(&g_op.alt, v);
    else if (!strcmp(k, "nome")) metti_str(&g_op.nome, v);
    else if (!strcmp(k, "utente")) metti_str(&g_op.utente, v);
    else if (!strcmp(k, "quit")) metti_str(&g_op.quit, v);
    else if (!strcmp(k, "parole")) metti_str(&g_op.parole, v);
    else if (!strcmp(k, "orario")) g_op.orario = intero(v);
    else if (!strcmp(k, "secondi")) g_op.secondi = intero(v);
    else if (!strcmp(k, "log")) g_op.log = intero(v);
    else if (!strcmp(k, "cartella_log")) metti_str(&g_op.cartella_log, v);
    else if (!strcmp(k, "righe")) g_op.righe = intero(v);
    else if (!strcmp(k, "cartella_dcc")) metti_str(&g_op.cartella_dcc, v);
    else if (!strcmp(k, "dcc_auto")) g_op.dcc_auto = intero(v);
    else if (!strcmp(k, "dcc_porta")) g_op.dcc_porta = intero(v);
    else if (!strcmp(k, "ricollega")) g_op.ricollega = intero(v);
    else if (!strcmp(k, "corpo")) g_op.corpo = intero(v);
    else if (!strcmp(k, "nascondi_entrate")) g_op.unisci_entra = intero(v);
}

static void campo_server(ServerCfg *c, const char *k, const char *v)
{
    if (!strcmp(k, "nome")) metti_str(&c->nome, v);
    else if (!strcmp(k, "host")) metti_str(&c->host, v);
    else if (!strcmp(k, "porta")) c->porta = (unsigned int)atoi(v);
    else if (!strcmp(k, "tls")) c->tls = atoi(v);
    else if (!strcmp(k, "nick")) metti_str(&c->nick, v);
    else if (!strcmp(k, "alt")) metti_str(&c->alt, v);
    else if (!strcmp(k, "password")) metti_str(&c->password, v);
    else if (!strcmp(k, "sasl_utente")) metti_str(&c->sasl_utente, v);
    else if (!strcmp(k, "sasl_password")) metti_str(&c->sasl_password, v);
    else if (!strcmp(k, "nickserv")) metti_str(&c->nickserv, v);
    else if (!strcmp(k, "canali")) metti_str(&c->canali, v);
    else if (!strcmp(k, "comandi")) metti_str(&c->comandi, v);
    else if (!strcmp(k, "automatico")) c->automatico = atoi(v);
    else if (!strcmp(k, "impronta")) metti_str(&c->impronta, v);
}

static ServerCfg *server_nuovo(void)
{
    ServerCfg *t = (ServerCfg *)realloc(g_op.server, sizeof(ServerCfg) * (size_t)(g_op.n_server + 1));

    if (!t) return 0;
    g_op.server = t;
    t = &g_op.server[g_op.n_server++];
    memset(t, 0, sizeof(*t));
    t->nome = cfg_dup(""); t->host = cfg_dup(""); t->nick = cfg_dup(""); t->alt = cfg_dup("");
    t->password = cfg_dup(""); t->sasl_utente = cfg_dup(""); t->sasl_password = cfg_dup("");
    t->nickserv = cfg_dup(""); t->canali = cfg_dup(""); t->comandi = cfg_dup(""); t->impronta = cfg_dup("");
    t->porta = 6667;
    return t;
}

void cfg_carica(void)
{
    FILE      *f;
    char      *riga = 0;
    size_t     cap = 0;
    ssize_t    n;
    int        sez = 0;              /* 1 opzioni 2 server 3 alias 4 azioni 5 ignora 6 notifica */
    ServerCfg *srv = 0;

    predefiniti();
    f = fopen(file_cfg(), "r");
    if (!f) { server_predefiniti(); return; }
    while ((n = getline(&riga, &cap, f)) >= 0) {
        char *p = riga, *u;

        while (n > 0 && (riga[n - 1] == '\n' || riga[n - 1] == '\r')) riga[--n] = 0;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == '#') continue;
        if (*p == '[') {
            sez = !strncmp(p, "[opzioni]", 9) ? 1 : !strncmp(p, "[server]", 8) ? 2 : !strncmp(p, "[alias]", 7) ? 3 :
                  !strncmp(p, "[azioni]", 8) ? 4 : !strncmp(p, "[ignora]", 8) ? 5 : !strncmp(p, "[notifica]", 10) ? 6 : 0;
            srv = sez == 2 ? server_nuovo() : 0;
            continue;
        }
        if (sez == 4) { aggiungi_azione(p); continue; }
        if (sez == 5) { aggiungi_lista(&g_op.ignora, &g_op.n_ignora, p); continue; }
        if (sez == 6) { aggiungi_lista(&g_op.notifica, &g_op.n_notifica, p); continue; }
        u = strchr(p, '=');
        if (!u) continue;
        *u++ = 0;
        {
            char *e = p + strlen(p);

            while (e > p && (e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
        }
        while (*u == ' ') u++;
        if (sez == 1) opzione(p, u);
        else if (sez == 2 && srv) campo_server(srv, p, u);
        else if (sez == 3) {
            Alias *t = (Alias *)realloc(g_op.alias, sizeof(Alias) * (size_t)(g_op.n_alias + 1));

            if (!t) continue;
            g_op.alias = t;
            g_op.alias[g_op.n_alias].nome = cfg_dup(p[0] == '/' ? p + 1 : p);
            g_op.alias[g_op.n_alias].testo = cfg_dup(u);
            g_op.n_alias++;
        }
    }
    free(riga);
    fclose(f);
    if (g_op.corpo < 8) g_op.corpo = 14;
}

void cfg_salva(void)
{
    char  d[512];
    FILE *f;
    int   k, fd;

    snprintf(d, sizeof(d), "%s/.exwin", cfg_casa());
    mkdir(d, 0755);
    snprintf(d, sizeof(d), "%s/.exwin/config", cfg_casa());
    mkdir(d, 0755);
    fd = open(file_cfg(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) { ui_stato("Non riesco a scrivere %s", file_cfg()); return; }
    chmod(file_cfg(), 0600);
    f = fdopen(fd, "w");
    if (!f) { close(fd); return; }
    fprintf(f, "# exirc %s: le opzioni (scritte da exirc; si possono cambiare a mano)\n", EXIRC_VERSIONE);
    fprintf(f, "[opzioni]\nnick=%s\nalt=%s\nnome=%s\nutente=%s\nquit=%s\nparole=%s\n",
            g_op.nick, g_op.alt, g_op.nome, g_op.utente, g_op.quit, g_op.parole);
    fprintf(f, "orario=%d\nsecondi=%d\nlog=%d\ncartella_log=%s\nrighe=%d\ncartella_dcc=%s\n",
            g_op.orario, g_op.secondi, g_op.log, g_op.cartella_log, g_op.righe, g_op.cartella_dcc);
    fprintf(f, "dcc_auto=%d\ndcc_porta=%d\nricollega=%d\ncorpo=%d\nnascondi_entrate=%d\n",
            g_op.dcc_auto, g_op.dcc_porta, g_op.ricollega, g_op.corpo, g_op.unisci_entra);
    for (k = 0; k < g_op.n_server; k++) {
        const ServerCfg *c = &g_op.server[k];

        fprintf(f, "\n[server]\nnome=%s\nhost=%s\nporta=%u\ntls=%d\nnick=%s\nalt=%s\npassword=%s\n",
                c->nome, c->host, c->porta, c->tls, c->nick, c->alt, c->password);
        fprintf(f, "sasl_utente=%s\nsasl_password=%s\nnickserv=%s\ncanali=%s\ncomandi=%s\nautomatico=%d\n",
                c->sasl_utente, c->sasl_password, c->nickserv, c->canali, c->comandi, c->automatico);
        if (c->impronta && c->impronta[0]) fprintf(f, "impronta=%s\n", c->impronta);
    }
    fprintf(f, "\n[alias]\n");
    for (k = 0; k < g_op.n_alias; k++) fprintf(f, "%s=%s\n", g_op.alias[k].nome, g_op.alias[k].testo);
    fprintf(f, "\n[azioni]\n# evento (join part testo privato azione invito connesso) dove chi-o-\"testo\" /comando\n");
    for (k = 0; k < g_op.n_azioni; k++) {
        const Azione *a = &g_op.azioni[k];

        fprintf(f, strchr(a->chi, ' ') ? "%s %s \"%s\" %s\n" : "%s %s %s %s\n", a->evento, a->dove, a->chi, a->comando);
    }
    fprintf(f, "\n[ignora]\n");
    for (k = 0; k < g_op.n_ignora; k++) fprintf(f, "%s\n", g_op.ignora[k]);
    fprintf(f, "\n[notifica]\n");
    for (k = 0; k < g_op.n_notifica; k++) fprintf(f, "%s\n", g_op.notifica[k]);
    fclose(f);
}
