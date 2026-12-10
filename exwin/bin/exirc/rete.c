/* =============================================================================
 * exwin/bin/exirc/rete.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * The connections: a socket of the libc, TLS with lib/extls (port 6697 is
 * the usual one), lines in and out.
 *
 * ! THE LINES GO OUT THROUGH A QUEUE (flood control): five at once, then one
 * every 1.5 s, as the servers expect - a paste of twenty lines sent in one
 * go gets the client thrown out with "Excess Flood". PONG and the
 * registration skip the queue.
 * ! THE CERTIFICATE IS CHECKED, ALWAYS (as in telnet and the browser): a
 * server with its own certificate shows the fingerprint, and the decision
 * goes into the browser's ~/.app/exhttp/fidati.txt - the person trusts that
 * certificate, not one program.
 * ! WHAT IS RECEIVED IS READ WHEN THE MESSAGE LOOP SAYS SO (ex_watch_fd): the
 * window stays alive with any number of servers. Connecting and the TLS
 * handshake wait (a second or two): the status line says so first.
 * ============================================================================= */
#include "exirc.h"

Server **g_srv;
int      g_n_srv;
static int g_cap_srv;

#define FLOOD_RIGA_MS   1500u
#define FLOOD_MAX_MS    7500u

unsigned int ui_ora_ms(void);

/* --- the CA store, once --------------------------------------------------------------- */
static ExMagazzino   *g_mag;
static unsigned char *g_der;

static long leggi_tutto(const char *nome, char **buf, long *n, long max)
{
    int  fd = open(nome, O_RDONLY);
    long dim, fatti = 0;
    char *b;

    if (fd < 0) return -1;
    dim = fsize(fd);
    if (dim <= 0 || dim > max) { close(fd); return -1; }
    b = (char *)realloc(*buf, (size_t)(*n + dim + 2));
    if (!b) { close(fd); return -1; }
    *buf = b;
    b[(*n)++] = '\n';
    while (fatti < dim) {
        int r = (int)read(fd, b + *n + fatti, (unsigned int)(dim - fatti));

        if (r <= 0) break;
        fatti += r;
    }
    close(fd);
    *n += fatti;
    return fatti;
}

static void magazzino(void)
{
    static const char *dove[] = { "/exos/ssl/certi.pem", "/cdrom/exos/ssl/certi.pem", 0 };
    char *pem = 0, p[256];
    long  n = 0;
    int   i;

    if (g_mag) return;
    g_mag = (ExMagazzino *)calloc(1, sizeof(ExMagazzino));
    if (!g_mag) return;
    for (i = 0; dove[i]; i++)
        if (leggi_tutto(dove[i], &pem, &n, 4L * 1024 * 1024) > 0) break;
    snprintf(p, sizeof(p), "%s/.app/exhttp/certi.pem", cfg_casa());
    leggi_tutto(p, &pem, &n, 256L * 1024);
    if (!pem) return;
    g_der = (unsigned char *)malloc((size_t)n + 1);
    if (g_der) extls_magazzino_pem(g_mag, pem, (unsigned int)n, g_der, (unsigned int)n, 0);
    free(pem);
}

static void casuale(unsigned char *b, unsigned int n)
{
    if (getrandom(b, n, 0) != (ssize_t)n) memset(b, 0, n);
}

static void adesso(char *out, unsigned int max)
{
    time_t     ora = time(0);
    struct tm *g = ora == (time_t)-1 ? 0 : gmtime(&ora);

    if (!g) { copia(out, max, "20260101000000Z"); return; }
    snprintf(out, max, "%04d%02d%02d%02d%02d%02dZ", g->tm_year + 1900, g->tm_mon + 1,
             g->tm_mday, g->tm_hour, g->tm_min, g->tm_sec);
}

static int esa_in(const char *h, unsigned char out[EXTLS_IMPRONTA])
{
    unsigned int k = 0;

    while (*h && k < EXTLS_IMPRONTA) {
        unsigned int v;

        if (*h == ':' || *h == ' ') { h++; continue; }
        if (!isxdigit((unsigned char)h[0]) || !isxdigit((unsigned char)h[1])) return 0;
        sscanf(h, "%2x", &v);
        out[k++] = (unsigned char)v;
        h += 2;
    }
    return k == EXTLS_IMPRONTA;
}

static int fidata_per(const Server *s, unsigned char out[EXTLS_IMPRONTA])
{
    char  p[256], riga[300];
    FILE *f;
    int   trovata = 0;

    if (s->cfg->impronta && s->cfg->impronta[0] && esa_in(s->cfg->impronta, out)) return 1;
    snprintf(p, sizeof(p), "%s/.app/exhttp/fidati.txt", cfg_casa());
    f = fopen(p, "r");
    if (!f) return 0;
    while (!trovata && fgets(riga, sizeof(riga), f)) {
        char *sp = strchr(riga, ' ');

        if (riga[0] == '#' || !sp) continue;
        *sp++ = 0;
        if (strcmp(riga, s->cfg->host) == 0 && esa_in(sp, out)) trovata = 1;
    }
    fclose(f);
    return trovata;
}

static void fidati_scrivi(const char *host, const char *hex)
{
    char p[256], riga[300];
    int  fd;

    snprintf(p, sizeof(p), "%s/.app", cfg_casa());
    mkdir(p, 0755);
    snprintf(p, sizeof(p), "%s/.app/exhttp", cfg_casa());
    mkdir(p, 0755);
    snprintf(p, sizeof(p), "%s/.app/exhttp/fidati.txt", cfg_casa());
    fd = open(p, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) return;
    snprintf(riga, sizeof(riga), "%s %s\n", host, hex);
    if (write(fd, riga, strlen(riga)) < 0) { }
    close(fd);
}

/* --- the transport under TLS ----------------------------------------------------------- */
static int sotto_leggi(void *st, unsigned char *d, unsigned int max, unsigned int ms)
{
    Server       *s = (Server *)st;
    struct pollfd p;
    int r;

    for (;;) {
        p.fd = s->fd; p.events = POLLIN; p.revents = 0;
        r = poll(&p, 1, (int)ms);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        r = (int)recv(s->fd, d, max, 0);
        if (r < 0 && errno == EINTR) continue;
        return r;
    }
}

static int manda_grezzo(int fd, const unsigned char *d, unsigned int n)
{
    unsigned int fatti = 0;

    while (fatti < n) {
        int r = (int)send(fd, d + fatti, n - fatti, 0);

        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        fatti += (unsigned int)r;
    }
    return (int)n;
}

static int sotto_scrivi(void *st, const unsigned char *d, unsigned int n)
{
    return manda_grezzo(((Server *)st)->fd, d, n);
}

/* --- TCP ------------------------------------------------------------------------------------ */
int rete_connetti(const char *host, unsigned int porta, char *err, unsigned int max)
{
    struct addrinfo    h, *ris = 0, *a;
    struct sockaddr_in sin;
    int                fd = -1, rc;

    err[0] = 0;
    memset(&h, 0, sizeof(h));
    h.ai_family = AF_INET;
    h.ai_socktype = SOCK_STREAM;
    rc = getaddrinfo(host, 0, &h, &ris);
    if (rc != 0 || !ris) {
        snprintf(err, max, "non trovo %s (%s)", host, gai_strerror(rc));
        return -1;
    }
    for (a = ris; a; a = a->ai_next) {
        if (a->ai_family != AF_INET) continue;
        memcpy(&sin, a->ai_addr, sizeof(sin));
        sin.sin_port = htons((unsigned short)porta);
        fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) { snprintf(err, max, "socket: %s", strerror(errno)); break; }
        if (connect(fd, (struct sockaddr *)&sin, sizeof(sin)) == 0) break;
        snprintf(err, max, "%s porta %u: %s", inet_ntoa(sin.sin_addr), porta, strerror(errno));
        close(fd);
        fd = -1;
    }
    freeaddrinfo(ris);
    return fd;
}

/* a listening socket for DCC: the port chosen (from the option) in *porta */
int rete_ascolta(unsigned int *porta)
{
    struct sockaddr_in sin;
    socklen_t          l = sizeof(sin);
    int                fd = socket(AF_INET, SOCK_STREAM, 0), k;

    if (fd < 0) return -1;
    for (k = 0; k < 100; k++) {
        memset(&sin, 0, sizeof(sin));
        sin.sin_family = AF_INET;
        sin.sin_port = htons((unsigned short)(g_op.dcc_porta ? g_op.dcc_porta + k : 0));
        if (bind(fd, (struct sockaddr *)&sin, sizeof(sin)) == 0) break;
        if (!g_op.dcc_porta) { close(fd); return -1; }
    }
    if (k == 100 || listen(fd, 1) != 0 || getsockname(fd, (struct sockaddr *)&sin, &l) != 0) {
        close(fd);
        return -1;
    }
    *porta = ntohs(sin.sin_port);
    return fd;
}

/* our address as the other side sees it is unknown; the one this
 * connection goes out from (host byte order) */
unsigned int rete_mio_ip(int fd)
{
    struct sockaddr_in sin;
    socklen_t          l = sizeof(sin);

    if (fd < 0 || getsockname(fd, (struct sockaddr *)&sin, &l) != 0) return 0;
    return ntohl(sin.sin_addr.s_addr);
}

/* --- a server --------------------------------------------------------------------------------- */
Server *srv_nuovo(const ServerCfg *c)
{
    Server *s = (Server *)calloc(1, sizeof(Server)), **t;

    if (!s) return 0;
    s->cfg = (ServerCfg *)calloc(1, sizeof(ServerCfg));
    if (!s->cfg) { free(s); return 0; }
    cfg_server_copia(s->cfg, c);
    s->fd = -1;
    strcpy(s->pref_modi, "ov");
    strcpy(s->pref_seg, "@+");
    strcpy(s->tipi_canale, "#&");
    strcpy(s->modi_a, "beI");
    strcpy(s->modi_b, "k");
    strcpy(s->modi_c, "l");
    strcpy(s->modi_d, "imnpst");
    t = (Server **)mem_cresci(g_srv, &g_cap_srv, g_n_srv + 1, sizeof(Server *));
    if (!t) { cfg_server_libera(s->cfg); free(s->cfg); free(s); return 0; }
    g_srv = t;
    g_srv[g_n_srv++] = s;
    s->v = vista_nuova(s, V_STATO, c->nome && c->nome[0] ? c->nome : c->host);
    return s;
}

Server *srv_trova(const char *nome)
{
    int k;

    for (k = 0; k < g_n_srv; k++)
        if (strcasecmp(g_srv[k]->cfg->nome, nome) == 0 || strcasecmp(g_srv[k]->cfg->host, nome) == 0 ||
            strcasecmp(g_srv[k]->rete, nome) == 0)
            return g_srv[k];
    return 0;
}

static void coda_svuota(Server *s)
{
    int k;

    for (k = s->testa_coda; k < s->n_coda; k++) free(s->coda[k]);
    s->n_coda = s->testa_coda = 0;
}

void srv_scollega(Server *s, const char *perche)
{
    int k;

    if (s->fd >= 0) {
        ex_watch_fd(s->fd, 0, 0);
        if (s->tls) extls_chiudi(s->tls);
        close(s->fd);
    }
    free(s->tls);
    s->tls = 0;
    s->fd = -1;
    if (s->stato) vista_scrivi(s->v, R_ERRORE, "* Scollegato%s%s", perche ? ": " : "", perche ? perche : "");
    s->stato = 0;
    s->rx_n = 0;
    s->sasl = 0;
    s->cap_finito = 0;
    coda_svuota(s);
    for (k = 0; k < g_n_v; k++) {
        Vista *v = g_v[k];

        if (v->srv != s || v->tipo != V_CANALE || !v->dentro) continue;
        v->dentro = 0;
        vista_scrivi(v, R_ESCE, "* Scollegato dal server");
        ui_aggiorna_voce(v);
    }
    for (k = 0; k < s->n_notifica_su; k++) free(s->notifica_su[k]);
    s->n_notifica_su = 0;
    if (s->voluto && g_op.ricollega > 0) {
        int attesa = g_op.ricollega * (s->tentativi < 6 ? s->tentativi + 1 : 6);

        s->riprova = time(0) + attesa;
        vista_scrivi(s->v, R_INFO, "* Ricollego fra %d secondi (Server > Scollega per fermarlo)", attesa);
    }
    ui_aggiorna_voce(s->v);
    ui_aggiorna_titolo();
}

void srv_via(Server *s)
{
    int k;

    s->voluto = 0;
    srv_scollega(s, 0);
    for (k = g_n_v - 1; k >= 0; k--)
        if (g_v[k]->srv == s) vista_chiudi(g_v[k]);
    for (k = 0; k < g_n_srv; k++)
        if (g_srv[k] == s) { memmove(g_srv + k, g_srv + k + 1, sizeof(Server *) * (size_t)(g_n_srv - k - 1)); g_n_srv--; break; }
    for (k = 0; k < s->n_lista; k++) free(s->lista[k]);
    free(s->lista);
    free(s->notifica_su);
    free(s->coda);
    free(s->rx);
    cfg_server_libera(s->cfg);
    free(s->cfg);
    free(s);
}

/* --- reading ----------------------------------------------------------------------------------- */
static void dentro(Server *s, const char *d, int n)
{
    int k, inizio = 0;
    char *t;

    t = (char *)mem_cresci(s->rx, &s->rx_cap, s->rx_n + n + 1, 1);
    if (!t) return;
    s->rx = t;
    memcpy(s->rx + s->rx_n, d, (size_t)n);
    s->rx_n += n;
    s->ultimo_rx = time(0);
    s->ping_mandato = 0;
    for (k = 0; k < s->rx_n; k++) {
        if (s->rx[k] != '\n') continue;
        s->rx[k] = 0;
        if (k > inizio && s->rx[k - 1] == '\r') s->rx[k - 1] = 0;
        if (s->rx[inizio]) irc_riga(s, s->rx + inizio);
        if (s->fd < 0) return;               /* the line closed us (ERROR) */
        inizio = k + 1;
    }
    if (inizio) {
        memmove(s->rx, s->rx + inizio, (size_t)(s->rx_n - inizio));
        s->rx_n -= inizio;
    }
}

static void leggi_cb(void *dato, int fd)
{
    Server       *s = (Server *)dato;
    unsigned char b[4096];
    int           n;

    (void)fd;
    if (s->tls) {
        do {
            n = extls_leggi(s->tls, b, sizeof(b), 5000);
            if (n <= 0) { srv_scollega(s, "la connessione e' chiusa"); return; }
            dentro(s, (const char *)b, n);
        } while (s->tls && extls_pronto(s->tls) > 0);
        ui_flush();
        return;
    }
    n = (int)recv(s->fd, b, sizeof(b), 0);
    if (n < 0 && errno == EINTR) return;
    if (n <= 0) { srv_scollega(s, n == 0 ? "il server ha chiuso" : strerror(errno)); ui_flush(); return; }
    dentro(s, (const char *)b, n);
    ui_flush();
}

/* --- writing ------------------------------------------------------------------------------------ */
static void scrivi(Server *s, const char *riga)
{
    size_t l = strlen(riga);
    char  *b;
    int    r;

    if (s->fd < 0) return;
    b = (char *)malloc(l + 3);
    if (!b) return;
    memcpy(b, riga, l);
    if (l > 510) l = 510;                    /* RFC 1459: 512 with CR LF */
    b[l] = '\r'; b[l + 1] = '\n';
    if (s->tls) r = extls_scrivi(s->tls, (const unsigned char *)b, (unsigned int)l + 2) == (int)l + 2 ? 0 : -1;
    else r = manda_grezzo(s->fd, (const unsigned char *)b, (unsigned int)l + 2) < 0 ? -1 : 0;
    free(b);
    if (r < 0) srv_scollega(s, "scrittura fallita");
}

static char *formatta(const char *fmt, va_list ap)
{
    va_list c;
    int     n;
    char   *b;

    va_copy(c, ap);
    n = vsnprintf(0, 0, fmt, c);
    va_end(c);
    if (n < 0) return 0;
    b = (char *)malloc((size_t)n + 1);
    if (b) vsnprintf(b, (size_t)n + 1, fmt, ap);
    return b;
}

void srv_manda_subito(Server *s, const char *fmt, ...)
{
    va_list ap;
    char   *b;

    va_start(ap, fmt);
    b = formatta(fmt, ap);
    va_end(ap);
    if (b) { scrivi(s, b); free(b); }
}

void srv_manda(Server *s, const char *fmt, ...)
{
    va_list ap;
    char   *b, **t;

    if (s->fd < 0) return;
    va_start(ap, fmt);
    b = formatta(fmt, ap);
    va_end(ap);
    if (!b) return;
    if (s->testa_coda == s->n_coda && s->credito_ms >= FLOOD_RIGA_MS) {
        s->credito_ms -= FLOOD_RIGA_MS;
        scrivi(s, b);
        free(b);
        return;
    }
    if (s->testa_coda > 0 && s->testa_coda == s->n_coda) s->testa_coda = s->n_coda = 0;
    t = (char **)mem_cresci(s->coda, &s->cap_coda, s->n_coda + 1, sizeof(char *));
    if (!t) { free(b); return; }
    s->coda = t;
    s->coda[s->n_coda++] = b;
}

/* --- connecting --------------------------------------------------------------------------------- */
static int stretta(Server *s)
{
    ExTlsOpzioni  o;
    unsigned char fidata[EXTLS_IMPRONTA], imp[EXTLS_IMPRONTA];
    char          ora[24], err[200];
    int           r, k;

    magazzino();
    if (!g_mag) { vista_scrivi(s->v, R_ERRORE, "* Manca il magazzino delle CA (/exos/ssl/certi.pem)"); return -1; }
    s->tls = malloc(extls_misura());
    if (!s->tls) return -1;
    s->sotto.stato = s;
    s->sotto.leggi = sotto_leggi;
    s->sotto.scrivi = sotto_scrivi;
    memset(&o, 0, sizeof(o));
    o.alpn = "";
    if (fidata_per(s, fidata)) o.fidata = fidata;
    adesso(ora, sizeof(ora));
    r = extls_stretta_con(s->tls, &s->sotto, s->cfg->host, g_mag, ora, casuale, &o);
    if (r == EXTLS_OK) return 0;

    if (r == EXTLS_ERR_CERTIFICATO)
        snprintf(err, sizeof(err), "%s: %s", extls_perche(r), excert_perche(extls_motivo(s->tls)));
    else snprintf(err, sizeof(err), "%s", extls_perche(r));
    vista_scrivi(s->v, R_ERRORE, "* TLS: %s", err);
    if ((r == EXTLS_ERR_CERTIFICATO || r == EXTLS_ERR_NOME) && extls_impronta_sito(s->tls, imp) == 0) {
        char hex[2 * EXTLS_IMPRONTA + 1], pr[3 * EXTLS_IMPRONTA + 1], dom[600];

        for (k = 0; k < EXTLS_IMPRONTA; k++) {
            snprintf(hex + 2 * k, 3, "%02x", imp[k]);
            snprintf(pr + 3 * k, 4, "%02X%s", imp[k], k + 1 < EXTLS_IMPRONTA ? ":" : "");
        }
        vista_scrivi(s->v, R_INFO, "* Impronta SHA-256: %s", pr);
        snprintf(dom, sizeof(dom),
                 "Il certificato di %s non si puo' verificare:\n%s\n\nImpronta SHA-256:\n%s\n\n"
                 "Accettalo solo se l'impronta e' quella che pubblica chi gestisce il server: "
                 "chi sta in mezzo presenterebbe un certificato suo.",
                 s->cfg->host, err, pr);
        if (ex_dlg_conferma("Certificato non verificato", dom, "Fidati e ricorda", "Annulla")) {
            fidati_scrivi(s->cfg->host, hex);
            free(s->cfg->impronta);
            s->cfg->impronta = cfg_dup(hex);
            return 1;                       /* trusted now: again, at once */
        }
    }
    return -1;
}

int srv_collega(Server *s)
{
    char err[200];

    if (s->fd >= 0) srv_scollega(s, 0);
    s->voluto = 1;
    s->riprova = 0;
    s->stato = 1;
    ui_aggiorna_voce(s->v);
    vista_scrivi(s->v, R_INFO, "* Connessione a %s porta %u%s ...", s->cfg->host, s->cfg->porta,
                 s->cfg->tls ? " (TLS)" : "");
    ui_stato("Connessione a %s ...", s->cfg->host);
    ex_redraw(g_f);
    s->fd = rete_connetti(s->cfg->host, s->cfg->porta, err, sizeof(err));
    if (s->fd < 0) {
        vista_scrivi(s->v, R_ERRORE, "* %s", err);
        s->tentativi++;
        srv_scollega(s, 0);
        return -1;
    }
    if (s->cfg->tls) {
        int r = stretta(s);

        /* the certificate just trusted: a new connection at once. Through
         * srv_scollega it waited for the reconnect delay (15-90 s) */
        if (r > 0) {
            s->voluto = 0;
            srv_scollega(s, 0);
            return srv_collega(s);
        }
        if (r != 0) {
            s->tentativi++;
            srv_scollega(s, "stretta TLS fallita");
            return -1;
        }
    }
    if (s->tls) vista_scrivi(s->v, R_INFO, "* Connessione cifrata (TLS)");
    if (ex_watch_fd(s->fd, leggi_cb, s) != 0) {
        vista_scrivi(s->v, R_ERRORE, "* Troppe connessioni da guardare insieme");
        srv_scollega(s, 0);
        return -1;
    }
    s->stato = 2;
    s->credito_ms = FLOOD_MAX_MS;
    s->ultimo_ms = ui_ora_ms();
    s->ultimo_rx = time(0);
    ui_stato("Collegato a %s", s->cfg->host);
    irc_registra(s);
    return 0;
}

/* every 200 ms: the queue, reconnecting, PING */
void srv_giro(void)
{
    unsigned int ora_ms = ui_ora_ms();
    time_t       ora = time(0);
    int          k;

    for (k = 0; k < g_n_srv; k++) {
        Server *s = g_srv[k];

        if (s->fd < 0) {
            if (s->voluto && s->riprova && ora >= s->riprova) srv_collega(s);
            continue;
        }
        s->credito_ms += ora_ms - s->ultimo_ms;
        if (s->credito_ms > FLOOD_MAX_MS) s->credito_ms = FLOOD_MAX_MS;
        s->ultimo_ms = ora_ms;
        while (s->fd >= 0 && s->testa_coda < s->n_coda && s->credito_ms >= FLOOD_RIGA_MS) {
            char *b = s->coda[s->testa_coda++];

            s->credito_ms -= FLOOD_RIGA_MS;
            scrivi(s, b);
            free(b);
        }
        if (s->fd < 0) continue;
        if (s->testa_coda == s->n_coda) s->testa_coda = s->n_coda = 0;
        if (s->stato >= 2 && ora - s->ultimo_rx > 240) { srv_scollega(s, "nessuna risposta da 4 minuti"); continue; }
        if (s->stato >= 2 && ora - s->ultimo_rx > 120 && !s->ping_mandato) {
            srv_manda_subito(s, "PING :exirc%ld", (long)ora);
            s->ping_mandato = ora;
        }
        if (s->stato == 3) irc_notifica_giro(s);
    }
    dcc_giro();
}
