/* =============================================================================
 * exwin/bin/exirc/dcc.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * DCC (the user's answer 3A: SEND and GET in the first version), CHAT too:
 * a direct TCP connection between two clients, offered through a CTCP.
 *
 *   DCC SEND name ip port size [token]    a file; port 0 = "passive": the
 *                                          receiver listens and answers with
 *                                          the same line and its port
 *   DCC CHAT chat ip port                 lines both ways
 *
 * The ip is a 32-bit number in decimal. The receiver acknowledges with the
 * total so far, 4 bytes in network order; the sender here does not wait for
 * each one (as mIRC's "send-ahead"), the transfer ends when the last one
 * says everything arrived.
 * ! A RECEIVED FILE NEVER CHOOSES ITS PLACE: only the last part of its name,
 * no hidden files, into cartella_dcc; an existing name becomes NAME.1...
 * ! THE ADDRESS WE OFFER IS THE ONE THE SERVER CONNECTION GOES OUT FROM:
 * behind a router the other side cannot reach it, and then a passive
 * offer from them (port 0) is the way, which is answered here.
 * ============================================================================= */
#include "exirc.h"

enum { D_GET = 1, D_SEND, D_CHAT };
enum { DS_ASPETTA, DS_VA, DS_FATTO, DS_ERRORE };

typedef struct {
    int                tipo, stato;
    int                fd, fd_ascolto, fdf;
    Server            *s;
    char               nick[64];
    char              *nome;        /* the name offered */
    char              *percorso;    /* on our disk */
    unsigned long long dim, fatti, ack;
    time_t             inizio, ultimo;
    Vista             *v;           /* the chat's window */
    char              *rx;
    int                rx_n, rx_cap;
    unsigned int       token;
    unsigned char      ackb[4];     /* an acknowledgement cut by recv */
    int                ackn;
} Dcc;

static Dcc **g_d;
static int   g_n_d, g_cap_d;

static Dcc *nuovo(int tipo, Server *s, const char *nick)
{
    Dcc *d = (Dcc *)calloc(1, sizeof(Dcc)), **t;

    if (!d) return 0;
    t = (Dcc **)mem_cresci(g_d, &g_cap_d, g_n_d + 1, sizeof(Dcc *));
    if (!t) { free(d); return 0; }
    g_d = t;
    g_d[g_n_d++] = d;
    d->tipo = tipo;
    d->s = s;
    copia(d->nick, sizeof(d->nick), nick);
    d->fd = d->fd_ascolto = d->fdf = -1;
    d->inizio = d->ultimo = time(0);
    return d;
}

static int indice(const Dcc *d)
{
    int k;

    for (k = 0; k < g_n_d; k++) if (g_d[k] == d) return k + 1;
    return 0;
}

static Vista *dove(const Dcc *d)
{
    if (d->v) return d->v;
    if (d->s) return d->s->v;
    return g_att;
}

static void chiudi(Dcc *d, int stato, const char *perche)
{
    if (d->fd >= 0) { ex_watch_fd(d->fd, 0, 0); close(d->fd); d->fd = -1; }
    if (d->fd_ascolto >= 0) { ex_watch_fd(d->fd_ascolto, 0, 0); close(d->fd_ascolto); d->fd_ascolto = -1; }
    if (d->fdf >= 0) { close(d->fdf); d->fdf = -1; }
    if (d->stato == DS_FATTO || d->stato == DS_ERRORE) return;
    d->stato = stato;
    if (d->tipo == D_CHAT) {
        if (d->v) vista_scrivi(d->v, R_ESCE, "* DCC CHAT chiusa%s%s", perche ? ": " : "", perche ? perche : "");
        return;
    }
    if (stato == DS_FATTO) {
        long s = (long)(time(0) - d->inizio);

        vista_scrivi(dove(d), R_INFO, "* DCC %s %s: %s, %llu KB in %ld s", d->tipo == D_GET ? "ricevuto" : "mandato",
                     d->tipo == D_GET ? "da" : "a", d->percorso ? d->percorso : d->nome,
                     d->fatti >> 10, s);
        ui_stato("DCC: %s completato", d->nome);
    } else {
        vista_scrivi(dove(d), R_ERRORE, "* DCC %s di %s interrotto%s%s (%llu di %llu byte)",
                     d->tipo == D_GET ? "ricezione" : "invio", d->nome, perche ? ": " : "", perche ? perche : "",
                     d->tipo == D_GET ? d->fatti : d->ack, d->dim);
    }
}

void dcc_ferma(int i)
{
    if (i < 1 || i > g_n_d) { vista_scrivi(g_att, R_ERRORE, "* /dcc close N (il numero di /dcc list)"); return; }
    chiudi(g_d[i - 1], DS_ERRORE, "fermato");
}

void dcc_elenco(Vista *v)
{
    int k, n = 0;
    static const char *tipo[] = { "", "GET ", "SEND", "CHAT" };
    static const char *stato[] = { "in attesa", "in corso", "finito", "interrotto" };

    for (k = 0; k < g_n_d; k++) {
        const Dcc *d = g_d[k];
        unsigned long long p = d->tipo == D_SEND ? d->ack : d->fatti;

        if (d->tipo == D_CHAT) vista_scrivi(v, R_INFO, "%3d CHAT %s, %s", k + 1, d->nick, stato[d->stato]);
        else vista_scrivi(v, R_INFO, "%3d %s %s %s: %s, %llu/%llu KB (%d%%)", k + 1, tipo[d->tipo],
                          d->tipo == D_GET ? "da" : "a", d->nick, d->nome, p >> 10, d->dim >> 10,
                          /* no 64-bit division at 32 bit: libgcc is not linked */
                          d->dim ? (int)((double)p * 100.0 / (double)d->dim) : 100);
        n++;
    }
    if (!n) vista_scrivi(v, R_INFO, "* Nessun DCC");
}

/* --- addresses ------------------------------------------------------------------------- */
static int collega_ip(unsigned int ip, unsigned int porta)
{
    struct sockaddr_in sin;
    int fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd < 0) return -1;
    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_port = htons((unsigned short)porta);
    sin.sin_addr.s_addr = htonl(ip);
    if (connect(fd, (struct sockaddr *)&sin, sizeof(sin)) != 0) { close(fd); return -1; }
    return fd;
}

static unsigned int mio_ip(Server *s)
{
    return s ? rete_mio_ip(s->fd) : 0;
}

/* --- receiving a file ------------------------------------------------------------------------ */
static void get_cb(void *dato, int fd)
{
    Dcc          *d = (Dcc *)dato;
    unsigned char b[16384];
    int           n = (int)recv(fd, b, sizeof(b), 0);

    if (n < 0 && errno == EINTR) return;
    if (n <= 0) {
        if (d->dim && d->fatti >= d->dim) chiudi(d, DS_FATTO, 0);
        else if (!d->dim && n == 0) chiudi(d, DS_FATTO, 0);
        else chiudi(d, DS_ERRORE, "l'altro ha chiuso");
        return;
    }
    if (write(d->fdf, b, (size_t)n) != n) { chiudi(d, DS_ERRORE, "non riesco a scrivere il file"); return; }
    d->fatti += (unsigned long long)n;
    d->ultimo = time(0);
    {
        unsigned int a = htonl((unsigned int)(d->fatti & 0xFFFFFFFFu));

        send(fd, &a, 4, 0);
    }
    if (d->dim && d->fatti >= d->dim) chiudi(d, DS_FATTO, 0);
}

static void get_ascolto_cb(void *dato, int fd)
{
    Dcc *d = (Dcc *)dato;
    int  c = accept(fd, 0, 0);

    if (c < 0) return;
    ex_watch_fd(fd, 0, 0);
    close(fd);
    d->fd_ascolto = -1;
    d->fd = c;
    d->stato = DS_VA;
    if (ex_watch_fd(c, get_cb, d) != 0) chiudi(d, DS_ERRORE, "troppe connessioni");
}

static char *dove_salvare(const char *nome)
{
    char  *cart = cfg_espandi(g_op.cartella_dcc && g_op.cartella_dcc[0] ? g_op.cartella_dcc : "~/scaricati");
    char   pulito[256], *p, *o;
    const char *b = nome;
    int    k = 0, i;
    size_t l;
    struct stat st;

    if (!cart) return 0;
    for (p = (char *)nome; *p; p++) if (*p == '/' || *p == '\\') b = p + 1;
    while (*b == '.') b++;                          /* no hidden files, no ".." */
    for (; *b && k < 200; b++) pulito[k++] = ((unsigned char)*b < 32) ? '_' : *b;
    pulito[k] = 0;
    if (!pulito[0]) copia(pulito, sizeof(pulito), "file");
    mkdir(cart, 0755);
    l = strlen(cart) + strlen(pulito) + 16;
    o = (char *)malloc(l);
    if (!o) { free(cart); return 0; }
    snprintf(o, l, "%s/%s", cart, pulito);
    for (i = 1; stat(o, &st) == 0; i++) snprintf(o, l, "%s/%s.%d", cart, pulito, i);
    free(cart);
    return o;
}

static void ricevi(Server *s, const char *nick, const char *nome, unsigned int ip, unsigned int porta,
                   unsigned long long dim, unsigned int token, int passivo)
{
    Dcc  *d;
    char  dom[600];

    if (!g_op.dcc_auto) {
        snprintf(dom, sizeof(dom), "%s ti manda un file:\n\n%s (%llu KB)\n\nRiceverlo in %s?", nick, nome,
                 dim >> 10, g_op.cartella_dcc);
        if (!ex_dlg_conferma("DCC SEND", dom, "Ricevi", "Rifiuta")) {
            vista_scrivi(s->v, R_INFO, "* DCC: rifiutato %s da %s", nome, nick);
            return;
        }
    }
    d = nuovo(D_GET, s, nick);
    if (!d) return;
    d->nome = cfg_dup(nome);
    d->dim = dim;
    d->token = token;
    d->percorso = dove_salvare(nome);
    if (!d->percorso || (d->fdf = open(d->percorso, O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0) {
        chiudi(d, DS_ERRORE, "non riesco a creare il file");
        return;
    }
    if (passivo) {
        unsigned int p = 0, mio = mio_ip(s);

        d->fd_ascolto = rete_ascolta(&p);
        if (d->fd_ascolto < 0 || !mio) { chiudi(d, DS_ERRORE, "non riesco ad ascoltare"); return; }
        ex_watch_fd(d->fd_ascolto, get_ascolto_cb, d);
        srv_manda(s, "PRIVMSG %s :\001DCC SEND \"%s\" %u %u %llu %u\001", nick, nome, mio, p, dim, token);
        vista_scrivi(s->v, R_INFO, "* DCC: aspetto %s da %s (porta %u)", nome, nick, p);
        return;
    }
    vista_scrivi(s->v, R_INFO, "* DCC: ricevo %s da %s in %s", nome, nick, d->percorso);
    ui_stato("DCC: collegamento a %s ...", nick);
    d->fd = collega_ip(ip, porta);
    if (d->fd < 0) { chiudi(d, DS_ERRORE, "non riesco a collegarmi"); return; }
    d->stato = DS_VA;
    if (ex_watch_fd(d->fd, get_cb, d) != 0) chiudi(d, DS_ERRORE, "troppe connessioni");
}

/* --- sending a file ------------------------------------------------------------------------------ */
static void send_pompa(Dcc *d)
{
    unsigned char b[16384];
    int           giri;

    /* a few chunks per call: the window stays alive */
    for (giri = 0; giri < 16 && d->fd >= 0 && d->fatti < d->dim; giri++) {
        int n = (int)read(d->fdf, b, sizeof(b));

        if (n <= 0) { chiudi(d, DS_ERRORE, "non riesco a leggere il file"); return; }
        if (send(d->fd, b, (size_t)n, 0) != n) { chiudi(d, DS_ERRORE, "connessione caduta"); return; }
        d->fatti += (unsigned long long)n;
    }
}

static void send_cb(void *dato, int fd)
{
    Dcc          *d = (Dcc *)dato;
    unsigned char b[64];
    int           n = (int)recv(fd, b, sizeof(b), 0), k;

    if (n <= 0) {
        if (d->ack >= d->dim || (d->fatti >= d->dim && n == 0)) { d->ack = d->dim; chiudi(d, DS_FATTO, 0); }
        else chiudi(d, DS_ERRORE, "l'altro ha chiuso");
        return;
    }
    for (k = 0; k < n; k++) {
        unsigned int       a;
        unsigned long long tot;

        d->ackb[d->ackn++] = b[k];
        if (d->ackn < 4) continue;
        d->ackn = 0;
        memcpy(&a, d->ackb, 4);
        a = ntohl(a);
        /* a 32-bit total: over 4 GB it wraps, the sent count says where */
        tot = (d->fatti & ~0xFFFFFFFFull) | a;
        if (tot > d->fatti) tot -= 0x100000000ull;
        d->ack = tot;
    }
    d->ultimo = time(0);
    if (d->ack >= d->dim) { chiudi(d, DS_FATTO, 0); return; }
    send_pompa(d);
}

static void send_ascolto_cb(void *dato, int fd)
{
    Dcc *d = (Dcc *)dato;
    int  c = accept(fd, 0, 0);

    if (c < 0) return;
    ex_watch_fd(fd, 0, 0);
    close(fd);
    d->fd_ascolto = -1;
    d->fd = c;
    d->stato = DS_VA;
    d->inizio = time(0);
    vista_scrivi(dove(d), R_INFO, "* DCC: %s riceve %s", d->nick, d->nome);
    if (ex_watch_fd(c, send_cb, d) != 0) { chiudi(d, DS_ERRORE, "troppe connessioni"); return; }
    send_pompa(d);
}

void dcc_manda_file(Server *s, const char *nick, const char *percorso)
{
    Dcc        *d;
    struct stat st;
    unsigned int p = 0, ip = mio_ip(s);
    const char *b = strrchr(percorso, '/');
    char        nome[256];
    int         k;

    if (stat(percorso, &st) != 0 || !S_ISREG(st.st_mode)) {
        vista_scrivi(g_att, R_ERRORE, "* DCC: %s non e' un file", percorso);
        return;
    }
    copia(nome, sizeof(nome), b ? b + 1 : percorso);
    for (k = 0; nome[k]; k++) if (nome[k] == ' ') nome[k] = '_';   /* old clients cut at spaces */
    d = nuovo(D_SEND, s, nick);
    if (!d) return;
    d->nome = cfg_dup(nome);
    d->percorso = cfg_dup(percorso);
    d->dim = (unsigned long long)st.st_size;
    d->fdf = open(percorso, O_RDONLY);
    if (d->fdf < 0) { chiudi(d, DS_ERRORE, "non riesco ad aprire il file"); return; }
    d->fd_ascolto = rete_ascolta(&p);
    if (d->fd_ascolto < 0 || !ip) { chiudi(d, DS_ERRORE, "non riesco ad ascoltare"); return; }
    ex_watch_fd(d->fd_ascolto, send_ascolto_cb, d);
    srv_manda(s, "PRIVMSG %s :\001DCC SEND %s %u %u %llu\001", nick, nome, ip, p, d->dim);
    vista_scrivi(g_att, R_INFO, "* DCC: offro %s (%llu KB) a %s sulla porta %u (numero %d)", nome, d->dim >> 10,
                 nick, p, indice(d));
}

/* --- chat ------------------------------------------------------------------------------------- */
static void chat_cb(void *dato, int fd)
{
    Dcc  *d = (Dcc *)dato;
    char  b[4096];
    int   n = (int)recv(fd, b, sizeof(b), 0), k, inizio = 0;
    char *t;

    if (n <= 0) { chiudi(d, DS_FATTO, n == 0 ? "l'altro ha chiuso" : 0); return; }
    t = (char *)mem_cresci(d->rx, &d->rx_cap, d->rx_n + n + 1, 1);
    if (!t) return;
    d->rx = t;
    memcpy(d->rx + d->rx_n, b, (size_t)n);
    d->rx_n += n;
    for (k = 0; k < d->rx_n; k++) {
        char *u;

        if (d->rx[k] != '\n') continue;
        d->rx[k] = 0;
        if (k > inizio && d->rx[k - 1] == '\r') d->rx[k - 1] = 0;
        u = a_utf8(d->rx + inizio, -1);
        if (u) {
            if (strncmp(u, "\001ACTION ", 8) == 0) {
                char *e = strchr(u + 8, 1);

                if (e) *e = 0;
                vista_scrivi(d->v, R_AZIONE, "* %s %s", d->nick, u + 8);
            } else vista_scrivi(d->v, R_TESTO, "<%s> %s", d->nick, u);
            free(u);
        }
        inizio = k + 1;
    }
    memmove(d->rx, d->rx + inizio, (size_t)(d->rx_n - inizio));
    d->rx_n -= inizio;
    ui_flush();
}

static Vista *vista_chat(Dcc *d)
{
    char n[80];

    snprintf(n, sizeof(n), "=%s", d->nick);
    d->v = vista_nuova(d->s, V_DCC, n);
    if (d->v) d->v->dcc = indice(d) - 1;
    return d->v;
}

static void chat_ascolto_cb(void *dato, int fd)
{
    Dcc *d = (Dcc *)dato;
    int  c = accept(fd, 0, 0);

    if (c < 0) return;
    ex_watch_fd(fd, 0, 0);
    close(fd);
    d->fd_ascolto = -1;
    d->fd = c;
    d->stato = DS_VA;
    vista_scrivi(d->v, R_ENTRA, "* DCC CHAT con %s aperta", d->nick);
    if (ex_watch_fd(c, chat_cb, d) != 0) chiudi(d, DS_ERRORE, "troppe connessioni");
}

void dcc_chat_chiedi(Server *s, const char *nick)
{
    Dcc         *d = nuovo(D_CHAT, s, nick);
    unsigned int p = 0, ip = mio_ip(s);

    if (!d) return;
    d->nome = cfg_dup("chat");
    if (!vista_chat(d)) return;
    ui_mostra(d->v);
    d->fd_ascolto = rete_ascolta(&p);
    if (d->fd_ascolto < 0 || !ip) { chiudi(d, DS_ERRORE, "non riesco ad ascoltare"); return; }
    ex_watch_fd(d->fd_ascolto, chat_ascolto_cb, d);
    srv_manda(s, "PRIVMSG %s :\001DCC CHAT chat %u %u\001", nick, ip, p);
    vista_scrivi(d->v, R_INFO, "* DCC CHAT: aspetto %s (porta %u)", nick, p);
}

void dcc_chat_scrivi(Vista *v, const char *testo)
{
    Dcc  *d = v->dcc >= 0 && v->dcc < g_n_d ? g_d[v->dcc] : 0;
    char *b;
    size_t l = strlen(testo);

    if (!d || d->fd < 0 || d->stato != DS_VA) { vista_scrivi(v, R_ERRORE, "* La DCC CHAT non e' aperta"); return; }
    b = (char *)malloc(l + 2);
    if (!b) return;
    memcpy(b, testo, l);
    b[l] = '\n';
    if (send(d->fd, b, l + 1, 0) != (ssize_t)(l + 1)) chiudi(d, DS_ERRORE, "connessione caduta");
    else vista_scrivi(v, R_MIO, "<%s> %s", d->s ? d->s->nick : g_op.nick, testo);
    free(b);
}

void dcc_chiudi_vista(Vista *v)
{
    if (v->dcc >= 0 && v->dcc < g_n_d) {
        Dcc *d = g_d[v->dcc];

        d->v = 0;
        chiudi(d, DS_FATTO, 0);
    }
}

/* --- an offer from someone --------------------------------------------------------------------- */
static const char *campo(const char *p, char *out, unsigned int max)
{
    unsigned int k = 0;

    while (*p == ' ') p++;
    if (*p == '"') {
        p++;
        while (*p && *p != '"') { if (k + 1 < max) out[k++] = *p; p++; }
        if (*p == '"') p++;
    } else while (*p && *p != ' ') { if (k + 1 < max) out[k++] = *p; p++; }
    out[k] = 0;
    return p;
}

void dcc_ctcp(Server *s, const char *nick, const char *testo)
{
    char tipo[16], nome[256], ip[32], porta[16], dim[32], token[16];
    const char *p = testo;
    unsigned int nip, np;

    p = campo(p, tipo, sizeof(tipo));
    p = campo(p, nome, sizeof(nome));
    p = campo(p, ip, sizeof(ip));
    p = campo(p, porta, sizeof(porta));
    p = campo(p, dim, sizeof(dim));
    campo(p, token, sizeof(token));
    nip = (unsigned int)strtoul(ip, 0, 10);
    np = (unsigned int)atoi(porta);
    if (strchr(ip, '.')) {                          /* some send the dotted form */
        struct in_addr a;

        if (inet_aton(ip, &a)) nip = ntohl(a.s_addr);
    }
    if (strcasecmp(tipo, "SEND") == 0) {
        if (np == 0 && token[0]) { ricevi(s, nick, nome, nip, np, strtoull(dim, 0, 10), (unsigned int)atoi(token), 1); return; }
        ricevi(s, nick, nome, nip, np, strtoull(dim, 0, 10), 0, 0);
        return;
    }
    if (strcasecmp(tipo, "CHAT") == 0) {
        Dcc *d;
        char dom[300];

        snprintf(dom, sizeof(dom), "%s chiede una DCC CHAT (una conversazione diretta).\n\nAccettare?", nick);
        if (!ex_dlg_conferma("DCC CHAT", dom, "Accetta", "Rifiuta")) return;
        d = nuovo(D_CHAT, s, nick);
        if (!d) return;
        d->nome = cfg_dup("chat");
        if (!vista_chat(d)) return;
        ui_mostra(d->v);
        d->fd = collega_ip(nip, np);
        if (d->fd < 0) { chiudi(d, DS_ERRORE, "non riesco a collegarmi"); return; }
        d->stato = DS_VA;
        vista_scrivi(d->v, R_ENTRA, "* DCC CHAT con %s aperta", nick);
        if (ex_watch_fd(d->fd, chat_cb, d) != 0) chiudi(d, DS_ERRORE, "troppe connessioni");
        return;
    }
    vista_scrivi(s->v, R_CTCP, "[%s chiede DCC %s, che exirc non conosce]", nick, tipo);
}

/* every 200 ms: offers nobody took, stalled transfers, sending */
void dcc_giro(void)
{
    time_t ora = time(0);
    int    k;

    for (k = 0; k < g_n_d; k++) {
        Dcc *d = g_d[k];

        if (d->stato == DS_ASPETTA && ora - d->inizio > 300) chiudi(d, DS_ERRORE, "nessuno ha risposto in 5 minuti");
        else if (d->stato == DS_VA && d->tipo != D_CHAT && ora - d->ultimo > 120) chiudi(d, DS_ERRORE, "fermo da 2 minuti");
        else if (d->stato == DS_VA && d->tipo == D_SEND && d->fatti < d->dim) send_pompa(d);
    }
}
