/* =============================================================================
 * bin/telnet/cifrato.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * telnet over TLS ("telnets", port 992; Synchronet and many BBSes have it),
 * with lib/extls: TLS 1.3 and 1.2, the same client as the browser, scarica,
 * netupdate.
 *
 * ! THE CERTIFICATE IS CHECKED, ALWAYS: a cipher with whoever answers is a
 * cipher with whoever is in the middle. A BBS's certificate is often its
 * own (self-signed): then the fingerprint is shown and the person decides,
 * as ssh does with a host key the first time. The decision goes into the
 * SAME file as the browser's ($HOME/.app/exhttp/fidati.txt): it is the
 * person trusting that certificate, not one program. The handshake's
 * signature is checked even then: whoever lacks the private key of that
 * certificate does not get in.
 *
 * ! THE SESSION TICKETS ARE KEPT ON DISK ($HOME/.app/telnet/sessioni.dat,
 * 0600): the next connection to the same BBS resumes the session - no
 * certificate chain to verify, which on a slow machine is most of the
 * handshake (lib/extls/extls.h, the timings). A ticket is used once and
 * removed; the server sends new ones in the session.
 * ============================================================================= */
#include "telnet.h"
#include "extls.h"

static void         *g_t = 0;
static int           g_fd = -1;
static ExTlsSotto    g_sotto;               /* extls keeps the pointer */
static ExMagazzino  *g_mag = 0;
static unsigned char *g_der = 0;
static char          g_host[128];
static unsigned int  g_porta;
static int           g_ricollega = 0;

static void casuale(unsigned char *b, unsigned int n)
{
    /* no randomness, no key: zeros make the handshake fail, as it must */
    if (getrandom(b, n, 0) != (ssize_t)n) memset(b, 0, n);
}

static void adesso(char *out, unsigned int max)
{
    time_t     ora = time(0);
    struct tm *g;

    if (ora == (time_t)-1 || (g = gmtime(&ora)) == 0) {
        strncpy(out, "20260101000000Z", max - 1);
        out[max - 1] = 0;
        return;
    }
    snprintf(out, max, "%04d%02d%02d%02d%02d%02dZ", g->tm_year + 1900, g->tm_mon + 1,
             g->tm_mday, g->tm_hour, g->tm_min, g->tm_sec);
}

/* --- the transport under TLS: the socket ------------------------------------------ */
static int sotto_leggi(void *s, unsigned char *d, unsigned int max, unsigned int ms)
{
    struct pollfd p;
    int r;

    (void)s;
    for (;;) {
        p.fd = g_fd; p.events = POLLIN; p.revents = 0;
        r = poll(&p, 1, (int)ms);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;                      /* silence too long */
        r = (int)recv(g_fd, d, max, 0);
        if (r < 0 && errno == EINTR) continue;
        return r;
    }
}

static int sotto_scrivi(void *s, const unsigned char *d, unsigned int n)
{
    unsigned int fatti = 0;

    (void)s;
    while (fatti < n) {
        int r = (int)send(g_fd, d + fatti, n - fatti, 0);

        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        fatti += (unsigned int)r;
    }
    return (int)n;
}

/* --- $HOME/.app/<cartella>/<nome> -------------------------------------------------- */
static int percorso(char *p, unsigned int max, const char *cartella, const char *nome, int crea)
{
    const char *casa = getenv("HOME");
    int         i;

    if (!casa || !casa[0]) casa = "/";
    if (strlen(casa) + strlen(cartella) + strlen(nome) + 10 >= max) return 0;
    strcpy(p, casa);
    i = (int)strlen(p);
    while (i > 0 && p[i - 1] == '/') p[--i] = 0;
    strcat(p, "/.app");
    if (crea && mkdir(p, 0755) != 0 && errno != EEXIST) return 0;
    strcat(p, "/");
    strcat(p, cartella);
    if (crea && mkdir(p, 0755) != 0 && errno != EEXIST) return 0;
    strcat(p, "/");
    strcat(p, nome);
    return 1;
}

/* --- the CA store ----------------------------------------------------------------- */
static long leggi_file(const char *nome, char **buf, long *n, long max)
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
    char *pem = 0;
    long  n = 0;
    char  p[200];
    int   i;

    if (g_mag) return;
    g_mag = (ExMagazzino *)calloc(1, sizeof(ExMagazzino));
    if (!g_mag) return;
    for (i = 0; dove[i]; i++)
        if (leggi_file(dove[i], &pem, &n, 4L * 1024 * 1024) > 0) break;
    if (percorso(p, sizeof(p), "exhttp", "certi.pem", 0)) leggi_file(p, &pem, &n, 256L * 1024);
    if (g_o.ca[0] && leggi_file(g_o.ca, &pem, &n, 1024L * 1024) < 0)
        messaggio("telnet: non leggo %s, le CA di sistema bastano?", g_o.ca);
    if (!pem) {
        messaggio("telnet: manca il magazzino delle CA (/exos/ssl/certi.pem): "
                  "passa solo un certificato gia' accettato");
        return;
    }
    g_der = (unsigned char *)malloc((size_t)n + 1);
    if (g_der) extls_magazzino_pem(g_mag, pem, (unsigned int)n, g_der, (unsigned int)n, 0);
    free(pem);
}

/* --- trusted certificates ------------------------------------------------------------ */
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

static int fidata_per(const char *host, unsigned char out[EXTLS_IMPRONTA])
{
    char  p[200], riga[256];
    FILE *f;
    int   trovata = 0;

    if (g_o.impronta[0] && esa_in(g_o.impronta, out)) return 1;
    if (!percorso(p, sizeof(p), "exhttp", "fidati.txt", 0)) return 0;
    f = fopen(p, "r");
    if (!f) return 0;
    while (!trovata && fgets(riga, sizeof(riga), f)) {
        char *sp = strchr(riga, ' ');

        if (riga[0] == '#' || !sp) continue;
        *sp++ = 0;
        if (strcmp(riga, host) == 0 && esa_in(sp, out)) trovata = 1;
    }
    fclose(f);
    return trovata;
}

static int fidati_scrivi(const char *host, const char *hex)
{
    char p[200], riga[256];
    int  fd, ok;

    if (!percorso(p, sizeof(p), "exhttp", "fidati.txt", 1)) return 0;
    fd = open(p, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) return 0;
    snprintf(riga, sizeof(riga), "%s %s\n", host, hex);
    ok = write(fd, riga, strlen(riga)) == (ssize_t)strlen(riga);
    close(fd);
    return ok;
}

/* --- the session tickets on disk -------------------------------------------------------- */
#define SESSIONI_N 8

typedef struct {
    char          host[120];
    unsigned int  porta;
    unsigned int  quando;                   /* time(), seconds */
    ExTlsSessione s;
} Sessione;

static int sessioni_leggi(Sessione *v)
{
    char p[200];
    int  fd, r;

    memset(v, 0, sizeof(Sessione) * SESSIONI_N);
    if (!percorso(p, sizeof(p), "telnet", "sessioni.dat", 0)) return 0;
    fd = open(p, O_RDONLY);
    if (fd < 0) return 0;
    r = (int)read(fd, v, sizeof(Sessione) * SESSIONI_N);
    close(fd);
    if (r != (int)(sizeof(Sessione) * SESSIONI_N)) { memset(v, 0, sizeof(Sessione) * SESSIONI_N); return 0; }
    return 1;
}

static void sessioni_scrivi(const Sessione *v)
{
    char p[200];
    int  fd;

    if (!percorso(p, sizeof(p), "telnet", "sessioni.dat", 1)) return;
    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) return;
    chmod(p, 0600);                         /* also when it was there before */
    if (write(fd, v, sizeof(Sessione) * SESSIONI_N) != (ssize_t)(sizeof(Sessione) * SESSIONI_N)) {
        close(fd);
        unlink(p);
        return;
    }
    close(fd);
}

static int sessione_trova(const Sessione *v)
{
    unsigned int ora = (unsigned int)time(0);
    int k;

    for (k = 0; k < SESSIONI_N; k++) {
        if (!v[k].host[0] || v[k].porta != g_porta || strcmp(v[k].host, g_host) != 0) continue;
        if (v[k].s.biglietto_n == 0 || v[k].s.biglietto_n > EXTLS_BIGLIETTO_MAX) continue;
        if (ora < v[k].quando || ora - v[k].quando >= v[k].s.durata_s) continue;
        return k;
    }
    return -1;
}

void tls_biglietti(void)
{
    Sessione      v[SESSIONI_N];
    ExTlsSessione s;
    int           k, posto = -1, vecchio = 0;

    if (!g_t || !extls_biglietto_prendi(g_t, &s)) return;
    while (extls_biglietto_prendi(g_t, &s)) { }     /* the newest one */
    sessioni_leggi(v);
    for (k = 0; k < SESSIONI_N; k++) {
        if (v[k].host[0] && v[k].porta == g_porta && strcmp(v[k].host, g_host) == 0) { posto = k; break; }
        if (!v[k].host[0] && posto < 0) posto = k;
        if (v[k].quando < v[vecchio].quando) vecchio = k;
    }
    if (posto < 0) posto = vecchio;
    memset(&v[posto], 0, sizeof(v[posto]));
    strncpy(v[posto].host, g_host, sizeof(v[posto].host) - 1);
    v[posto].porta  = g_porta;
    v[posto].quando = (unsigned int)time(0);
    v[posto].s      = s;
    sessioni_scrivi(v);
}

/* --- the handshake ----------------------------------------------------------------- */
static int chiedi_si(const char *domanda)
{
    char r[16];
    int  n;

    printf("%s", domanda);
    fflush(stdout);
    n = (int)read(0, r, sizeof(r) - 1);
    if (n <= 0) return 0;
    r[n] = 0;
    return r[0] == 's' || r[0] == 'S' || r[0] == 'y' || r[0] == 'Y';
}

int tls_ricollega(void)
{
    int r = g_ricollega;

    g_ricollega = 0;
    return r;
}

int tls_apri(int fd, const char *host, unsigned int porta, int chiedi,
             char *errore, unsigned int max)
{
    ExTlsOpzioni  o;
    unsigned char fidata[EXTLS_IMPRONTA], imp[EXTLS_IMPRONTA];
    Sessione      v[SESSIONI_N];
    char          ora[24];
    int           r, k, offerta = -1;

    errore[0] = 0;
    g_fd = fd;
    strncpy(g_host, host, sizeof(g_host) - 1);
    g_host[sizeof(g_host) - 1] = 0;
    g_porta = porta;
    magazzino();
    if (!g_mag) { snprintf(errore, max, "non c'e' memoria per le CA"); return -1; }
    if (!g_t) g_t = malloc(extls_misura());
    if (!g_t) { snprintf(errore, max, "non c'e' memoria per la connessione cifrata"); return -1; }

    g_sotto.stato  = 0;
    g_sotto.leggi  = sotto_leggi;
    g_sotto.scrivi = sotto_scrivi;
    memset(&o, 0, sizeof(o));
    o.alpn = "";                            /* no ALPN: a BBS has none */
    if (fidata_per(host, fidata)) o.fidata = fidata;
    if (sessioni_leggi(v) && (offerta = sessione_trova(v)) >= 0) {
        o.riprendi = &v[offerta].s;
        o.eta_ms   = ((unsigned int)time(0) - v[offerta].quando) * 1000u;
    }
    adesso(ora, sizeof(ora));
    r = extls_stretta_con(g_t, &g_sotto, host, g_mag, ora, casuale, &o);
    if (offerta >= 0) {                     /* a ticket is good once */
        memset(&v[offerta], 0, sizeof(v[offerta]));
        sessioni_scrivi(v);
    }
    if (r == EXTLS_OK) { tls_biglietti(); return 0; }

    if (r == EXTLS_ERR_CERTIFICATO) {
        snprintf(errore, max, "%s: %s (anello %d)", extls_perche(r),
                 excert_perche(extls_motivo(g_t)), extls_anello(g_t));
    } else {
        snprintf(errore, max, "%s", extls_perche(r));
        if (r == EXTLS_ERR_ALLERTA && extls_allarme(g_t))
            snprintf(errore + strlen(errore), max - strlen(errore), " (allarme %u)", extls_allarme(g_t));
    }

    if ((r == EXTLS_ERR_CERTIFICATO || r == EXTLS_ERR_NOME) && extls_impronta_sito(g_t, imp) == 0) {
        char hex[2 * EXTLS_IMPRONTA + 1], pr[3 * EXTLS_IMPRONTA + 1];

        for (k = 0; k < EXTLS_IMPRONTA; k++) {
            snprintf(hex + 2 * k, 3, "%02x", imp[k]);
            snprintf(pr + 3 * k, 4, "%02X%s", imp[k], k + 1 < EXTLS_IMPRONTA ? ":" : "");
        }
        printf("\nIl certificato di %s non si puo' verificare:\n  %s\n", host, errore);
        printf("Impronta SHA-256:\n  %s\n", pr);
        if (!chiedi) {
            printf("Per fidarsi: telnet -impronta %s ...\n", hex);
            return -1;
        }
        printf("! Accettalo solo se l'impronta e' quella che il gestore pubblica:\n"
               "  chi sta in mezzo presenterebbe un certificato suo.\n");
        if (chiedi_si("Fidarsi di questo certificato e ricordarlo? (s/N) ")) {
            if (fidati_scrivi(host, hex)) printf("Ricordato (%s/.app/exhttp/fidati.txt).\n",
                                                 getenv("HOME") ? getenv("HOME") : "");
            g_o.impronta[0] = 0;
            strncpy(g_o.impronta, hex, sizeof(g_o.impronta) - 1);
            g_ricollega = 1;
        }
    }
    return -1;
}

int tls_leggi(unsigned char *d, unsigned int max)
{
    int n = extls_leggi(g_t, d, max, 15000);

    tls_biglietti();
    return n;
}

int tls_manda(const unsigned char *d, unsigned int n)
{
    return extls_scrivi(g_t, d, n) == (int)n ? (int)n : -1;
}

int tls_pronto(void)  { return g_t ? extls_pronto(g_t) : 0; }
int tls_ripresa(void) { return g_t ? extls_ripresa(g_t) : 0; }

void tls_chiudi(void)
{
    if (g_t) extls_chiudi(g_t);
}
