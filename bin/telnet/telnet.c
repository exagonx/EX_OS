/* =============================================================================
 * bin/telnet/telnet.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Telnet client (RFC 854), for Unix servers and for the BBSes.
 *
 *     telnet [opzioni] NOME|INDIRIZZO|VOCE [PORTA]
 *
 * Ctrl+] opens the menu (close, status, send BREAK/AYT, capture...).
 *
 * -----------------------------------------------------------------------------
 * 0.002, voce 167 (7 December 2026; the user: "attualmente c'e' il client
 * telnet ma e' abbastanza semplice da essere quasi inutile, puoi
 * implementare le funzioni, cache, connessione ssl, supporto per vecchie
 * BBS, e tutte quelle correzioni che servono per renderlo stabile ed
 * efficiente"). What 0.001 got wrong:
 *
 * ! IT SPOKE TO kbd.drv AND ip.drv BY HAND, and so it worked on the text
 * console only: in the ExWin terminal, or inside a telnetd/sshd session, the
 * keys never came. Now it is termios (raw), poll() and a socket: the same
 * program anywhere there is a terminal, and with a pipe too.
 *
 * ! EVERY KEY WAITED FOR THE STACK'S ANSWER (an IPC round trip per byte);
 * pasting a line was a line of round trips. Now send() and go on.
 *
 * ! A 255 TYPED (CP437 "nbsp", or a byte of UTF-8) went out bare and the
 * server took it as IAC - a command. Doubled now (protocollo.c).
 *
 * ! IT ALWAYS SAID "EXOS" AS ITS TERMINAL TYPE: no server has that name in
 * its terminfo, so every Unix server fell back to a dumb terminal.
 *
 * ! NAWS SAID 80x25 even on a 128x48 console; the real size now, and again
 * whenever it changes.
 *
 * The rest - what the screen gets - is schermo.c; TLS is cifrato.c.
 *
 * -----------------------------------------------------------------------------
 * THE CACHE ($HOME/.app/telnet/)
 *
 *     indirizzi.txt   the address every name had at its last connection:
 *                     when DNS does not answer, that one is tried (and said)
 *     sessioni.dat    the TLS session tickets (cifrato.c)
 *     rubrica.txt     the address book: "nome host [porta] [opzioni]";
 *                     /exos/telnet/rubrica.txt is the system's
 * ============================================================================= */
#include "telnet.h"
#include "sys/ioctl.h"
#include "termios.h"

/* +0.001 at every change: `telnet -version` prints it. See EX_VERSIONE in libc.h. */
EX_VERSIONE("telnet", "0.002");

Opzioni       g_o;
unsigned long g_byte_dentro = 0, g_byte_fuori = 0;

static int            g_fd = -1;
static int            g_interattivo = 0;
static int            g_crudo = 0;          /* our termios is on */
static struct termios g_tty;                /* the one to put back */
static unsigned int   g_ult_invio = 0;
static volatile int   g_esci = 0, g_misura = 0;
static char           g_host[128];
static char           g_ip[20];
static unsigned int   g_porta = 0;
static unsigned int   g_inizio_ms;

/* =============================================================================
 * Our own lines on the screen
 * ============================================================================= */
void messaggio(const char *fmt, ...)
{
    char  b[400];
    __builtin_va_list ap;
    int   n;

    schermo_tutto();
    __builtin_va_start(ap, fmt);
    n = vsnprintf(b, sizeof(b) - 3, fmt, ap);
    __builtin_va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof(b) - 3) n = (int)sizeof(b) - 3;
    /* OPOST is off in raw mode: a bare LF would not go back to column 0 */
    b[n++] = '\r'; b[n++] = '\n';
    if (write(1, b, (unsigned int)n) < 0) { }
}

/* =============================================================================
 * The network
 * ============================================================================= */
int rete_manda(const unsigned char *d, unsigned int n)
{
    unsigned int fatti = 0;

    if (g_fd < 0) return -1;
    g_ult_invio = uptime_ms();
    g_byte_fuori += n;
    if (g_o.tls) return tls_manda(d, n) < 0 ? -1 : (int)n;
    while (fatti < n) {
        int r = (int)send(g_fd, d + fatti, n - fatti, 0);

        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        fatti += (unsigned int)r;
    }
    return (int)n;
}

static int rete_leggi(unsigned char *b, unsigned int max)
{
    if (g_o.tls) return tls_leggi(b, max);
    for (;;) {
        int r = (int)recv(g_fd, b, max, 0);

        if (r < 0 && errno == EINTR) continue;
        return r;
    }
}

/* =============================================================================
 * The terminal
 * ============================================================================= */
static void crudo(int si)
{
    struct termios t;

    if (!g_interattivo) return;
    if (si && !g_crudo) {
        t = g_tty;
        cfmakeraw(&t);
        tcsetattr(0, TCSANOW, &t);
        g_crudo = 1;
    } else if (!si && g_crudo) {
        tcsetattr(0, TCSANOW, &g_tty);
        g_crudo = 0;
    }
}

static void misura(int *righe, int *colonne)
{
    struct winsize w;

    *righe = 25; *colonne = 80;
    if (ioctl(1, TIOCGWINSZ, &w) == 0 || ioctl(0, TIOCGWINSZ, &w) == 0) {
        if (w.ws_row > 0) *righe = w.ws_row;
        if (w.ws_col > 0) *colonne = w.ws_col;
    }
}

static void segnale(int s)
{
    if (s == SIGWINCH) g_misura = 1;
    else g_esci = 1;
}

/* =============================================================================
 * $HOME/.app/telnet/
 * ============================================================================= */
static int mio_file(char *p, unsigned int max, const char *nome, int crea)
{
    const char *casa = getenv("HOME");
    int         i;

    if (!casa || !casa[0]) casa = "/";
    if (strlen(casa) + strlen(nome) + 16 >= max) return 0;
    strcpy(p, casa);
    i = (int)strlen(p);
    while (i > 0 && p[i - 1] == '/') p[--i] = 0;
    strcat(p, "/.app");
    if (crea && mkdir(p, 0755) != 0 && errno != EEXIST) return 0;
    strcat(p, "/telnet");
    if (crea && mkdir(p, 0755) != 0 && errno != EEXIST) return 0;
    strcat(p, "/");
    strcat(p, nome);
    return 1;
}

/* --- the address cache --------------------------------------------------------------- */
static int cache_trova(const char *host, char *ip, unsigned int max, char *quando, unsigned int qmax)
{
    char  p[200], riga[256], h[130], i[24], q[24];
    FILE *f;
    int   ok = 0;

    if (!mio_file(p, sizeof(p), "indirizzi.txt", 0) || !(f = fopen(p, "r"))) return 0;
    while (!ok && fgets(riga, sizeof(riga), f)) {
        q[0] = 0;
        if (sscanf(riga, "%129s %23s %23s", h, i, q) >= 2 && strcmp(h, host) == 0) {
            strncpy(ip, i, max - 1); ip[max - 1] = 0;
            strncpy(quando, q, qmax - 1); quando[qmax - 1] = 0;
            ok = 1;
        }
    }
    fclose(f);
    return ok;
}

static void cache_scrivi(const char *host, const char *ip)
{
    char   p[200], nuovo[220], riga[256], h[130], *tutto = 0;
    size_t n = 0;
    FILE  *f;
    time_t ora = time(0);
    struct tm *g = gmtime(&ora);
    int    fd;

    if (strcmp(host, ip) == 0 || strlen(host) > 120) return;     /* a number is its own cache */
    if (!mio_file(p, sizeof(p), "indirizzi.txt", 1)) return;
    snprintf(nuovo, sizeof(nuovo), "%s %s %04d-%02d-%02d\n", host, ip,
             g ? g->tm_year + 1900 : 2026, g ? g->tm_mon + 1 : 1, g ? g->tm_mday : 1);
    tutto = (char *)malloc(strlen(nuovo) + 1);
    if (!tutto) return;
    strcpy(tutto, nuovo);
    n = strlen(nuovo);
    if ((f = fopen(p, "r")) != 0) {
        int righe = 0;

        while (fgets(riga, sizeof(riga), f) && righe < 500) {
            char *t;

            if (sscanf(riga, "%129s", h) != 1 || strcmp(h, host) == 0) continue;
            t = (char *)realloc(tutto, n + strlen(riga) + 1);
            if (!t) break;
            tutto = t;
            strcpy(tutto + n, riga);
            n += strlen(riga);
            righe++;
        }
        fclose(f);
    }
    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        if (write(fd, tutto, n) != (ssize_t)n) { }
        close(fd);
    }
    free(tutto);
}

/* =============================================================================
 * Options (the command line and the address book use the same words)
 * ============================================================================= */
static int carattere_fuga(const char *s)
{
    if (strcmp(s, "nessuno") == 0 || strcmp(s, "none") == 0) return -1;
    if (s[0] == '^' && s[1]) return (s[1] == '?') ? 0x7F : (s[1] & 0x1F);
    return (unsigned char)s[0];
}

static int cs_da(const char *s)
{
    if (strcasecmp(s, "utf8") == 0 || strcasecmp(s, "utf-8") == 0) return CS_UTF8;
    if (strcasecmp(s, "cp437") == 0 || strcasecmp(s, "437") == 0 || strcasecmp(s, "dos") == 0) return CS_CP437;
    if (strcasecmp(s, "auto") == 0) return CS_AUTO;
    return -1;
}

static void copia(char *d, unsigned int max, const char *s)
{
    strncpy(d, s, max - 1);
    d[max - 1] = 0;
}

/* One option at v[*i]; 0 done, -1 wrong, 1 not an option. */
static int opzione(int n, char **v, int *i)
{
    const char *o = v[*i];
    const char *a = (*i + 1 < n) ? v[*i + 1] : 0;

#define ARG() do { if (!a) { printf("telnet: %s vuole un valore\n", o); return -1; } (*i)++; } while (0)

    if (o[0] != '-' || !o[1]) return 1;
    if      (!strcmp(o, "-tls") || !strcmp(o, "-ssl")) g_o.tls = 1;
    else if (!strcmp(o, "-bbs"))     g_o.bbs = 1;
    else if (!strcmp(o, "-unix"))    g_o.bbs = 0;
    else if (!strcmp(o, "-8") || !strcmp(o, "-binario")) g_o.binario = 1;
    else if (!strcmp(o, "-n"))       g_o.negozia = 0;
    else if (!strcmp(o, "-negozia")) g_o.negozia = 1;
    else if (!strcmp(o, "-q"))       g_o.quieto = 1;
    else if (!strcmp(o, "-cs")) {
        ARG();
        if ((g_o.cs_remoto = cs_da(a)) < 0) { printf("telnet: -cs auto|cp437|utf8\n"); return -1; }
    } else if (!strcmp(o, "-terminale")) {
        int c;
        ARG();
        if ((c = cs_da(a)) <= 0) { printf("telnet: -terminale cp437|utf8\n"); return -1; }
        g_o.cs_locale = c;
    } else if (!strcmp(o, "-e")) {
        ARG(); g_o.fuga = carattere_fuga(a);
    } else if (!strcmp(o, "-bs")) {
        ARG();
        if (!strcmp(a, "del") || !strcmp(a, "^?")) g_o.bs = 0x7F;
        else if (!strcmp(a, "bs") || !strcmp(a, "^H")) g_o.bs = 0x08;
        else { printf("telnet: -bs del|bs\n"); return -1; }
    } else if (!strcmp(o, "-invio")) {
        ARG();
        if (!strcasecmp(a, "crlf")) g_o.invio = 0;
        else if (!strcasecmp(a, "crnul")) g_o.invio = 1;
        else { printf("telnet: -invio crlf|crnul\n"); return -1; }
    } else if (!strcmp(o, "-eco")) {
        ARG();
        g_o.eco = !strcmp(a, "si") ? ECO_SI : !strcmp(a, "no") ? ECO_NO : ECO_AUTO;
    } else if (!strcmp(o, "-baud"))     { ARG(); g_o.baud = (unsigned int)atoi(a); }
    else if (!strcmp(o, "-k"))          { ARG(); g_o.keepalive_s = (unsigned int)atoi(a); }
    else if (!strcmp(o, "-attesa"))     { ARG(); g_o.attesa_s = (unsigned int)atoi(a); }
    else if (!strcmp(o, "-t"))          { ARG(); copia(g_o.termtipo, sizeof(g_o.termtipo), a); }
    else if (!strcmp(o, "-l"))          { ARG(); copia(g_o.utente, sizeof(g_o.utente), a); }
    else if (!strcmp(o, "-log"))        { ARG(); copia(g_o.log, sizeof(g_o.log), a); }
    else if (!strcmp(o, "-ca"))         { ARG(); copia(g_o.ca, sizeof(g_o.ca), a); }
    else if (!strcmp(o, "-impronta"))   { ARG(); copia(g_o.impronta, sizeof(g_o.impronta), a); }
    else if (!strcmp(o, "-scarica"))    { ARG(); copia(g_o.scarica, sizeof(g_o.scarica), a); }
    else if (!strcmp(o, "-nozmodem"))   g_o.zmodem = 0;
    else if (!strcmp(o, "-invia"))      { ARG(); copia(g_o.invia, sizeof(g_o.invia), a); }
    else { printf("telnet: opzione sconosciuta %s (telnet -h)\n", o); return -1; }
    return 0;
#undef ARG
}

/* --- the address book -------------------------------------------------------------- */
#define RUBRICA_SISTEMA "/exos/telnet/rubrica.txt"

/* The line of `nome`, in the person's book first. 1 found. */
static int rubrica_trova(const char *nome, char *riga, unsigned int max)
{
    char  p[200];
    const char *file[2];
    int   k;

    file[0] = mio_file(p, sizeof(p), "rubrica.txt", 0) ? p : 0;
    file[1] = RUBRICA_SISTEMA;
    for (k = 0; k < 2; k++) {
        FILE *f;
        char  r[400], primo[64];

        if (!file[k] || !(f = fopen(file[k], "r"))) continue;
        while (fgets(r, sizeof(r), f)) {
            if (r[0] == '#' || sscanf(r, "%63s", primo) != 1) continue;
            if (strcasecmp(primo, nome) == 0) {
                copia(riga, max, r);
                fclose(f);
                return 1;
            }
        }
        fclose(f);
    }
    return 0;
}

/* "nome host [porta] [opzioni]": host and port out, options applied. */
static int rubrica_usa(char *riga, char *host, unsigned int hmax, unsigned int *porta)
{
    char *v[40];
    int   n = 0, i;
    char *s = riga;

    while (n < 40) {
        while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
        if (!*s || *s == '#') break;
        v[n++] = s;
        while (*s && *s != ' ' && *s != '\t' && *s != '\r' && *s != '\n') s++;
        if (*s) *s++ = 0;
    }
    if (n < 2) return -1;
    copia(host, hmax, v[1]);
    i = 2;
    if (i < n && v[i][0] >= '0' && v[i][0] <= '9') *porta = (unsigned int)atoi(v[i++]);
    for (; i < n; i++)
        if (opzione(n, v, &i) != 0) return -1;
    return 0;
}

static void elenco(void)
{
    char  p[200], r[400];
    const char *file[2];
    int   k, quante = 0;

    file[0] = RUBRICA_SISTEMA;
    file[1] = mio_file(p, sizeof(p), "rubrica.txt", 0) ? p : 0;
    for (k = 0; k < 2; k++) {
        FILE *f;

        if (!file[k] || !(f = fopen(file[k], "r"))) continue;
        printf("%s:\n", file[k]);
        while (fgets(r, sizeof(r), f)) {
            if (r[0] == '#' || r[0] == '\n' || r[0] == '\r') continue;
            printf("  %s", r);
            if (r[strlen(r) - 1] != '\n') printf("\n");
            quante++;
        }
        fclose(f);
    }
    if (!quante) printf("Nessuna voce in rubrica (%s/.app/telnet/rubrica.txt).\n",
                        getenv("HOME") ? getenv("HOME") : "");
    if (mio_file(p, sizeof(p), "indirizzi.txt", 0)) {
        FILE *f = fopen(p, "r");

        if (f) {
            printf("Indirizzi ricordati (%s):\n", p);
            while (fgets(r, sizeof(r), f)) printf("  %s", r);
            fclose(f);
        }
    }
}

static void uso(void)
{
    printf("uso: telnet [opzioni] NOME|INDIRIZZO|VOCE [PORTA]\n\n");
    printf("  -tls          cifrato dal primo byte (telnets, porta di serie 992)\n");
    printf("  -bbs          regole delle BBS: CP437, ANSI.SYS, Backspace = ^H\n");
    printf("  -cs X         codifica del server: auto (di serie), cp437, utf8\n");
    printf("  -terminale X  codifica di questo terminale: cp437 o utf8\n");
    printf("  -8            BINARY nei due sensi (8 bit puliti)\n");
    printf("  -baud N       la velocita' di un modem: le animazioni ANSI tornano lente\n");
    printf("  -log FILE     cattura di quel che arriva\n");
    printf("  -e C          tasto del menu (^] di serie; nessuno = niente menu)\n");
    printf("  -bs del|bs    cosa manda Backspace;  -invio crlf|crnul\n");
    printf("  -eco auto|si|no   l'eco locale (si = modo riga)\n");
    printf("  -t TIPO       tipo di terminale da offrire per primo\n");
    printf("  -l UTENTE     nome utente offerto (NEW-ENVIRON)\n");
    printf("  -k S          NOP ogni S secondi di silenzio (240; 0 = mai)\n");
    printf("  -ca FILE      CA in piu';  -impronta HEX  certificato accettato\n");
    printf("  -n            non proporre opzioni;  -q  senza messaggi\n");
    printf("  -attesa S     senza terminale: secondi di silenzio prima di uscire\n");
    printf("  -scarica DIR  dove vanno i file ZMODEM (~/scaricati);  -nozmodem  niente\n");
    printf("  -invia \"F..\" i file da mandare quando la BBS li chiede (se no li chiede)\n");
    printf("  -elenco       rubrica e indirizzi ricordati\n\n");
    printf("Rubrica: %s e ~/.app/telnet/rubrica.txt, righe \"nome host [porta] [opzioni]\".\n", RUBRICA_SISTEMA);
    printf("Ctrl+] apre il menu: chiudi, stato, manda, log, baud, ... (aiuto).\n");
    printf("! Senza -tls tutto passa in chiaro, password compresa.\n");
}

/* =============================================================================
 * Connecting
 * ============================================================================= */
static int collega(const char *host, unsigned int porta)
{
    struct addrinfo  h, *ris = 0, *a;
    struct sockaddr_in sin;
    char   ricordato[24], quando[24];
    int    fd, rc;

    memset(&h, 0, sizeof(h));
    h.ai_family   = AF_INET;
    h.ai_socktype = SOCK_STREAM;
    rc = getaddrinfo(host, 0, &h, &ris);
    if (rc != 0 || !ris) {
        if (!cache_trova(host, ricordato, sizeof(ricordato), quando, sizeof(quando))) {
            printf("telnet: non riesco a risolvere '%s' (%s)\n", host, gai_strerror(rc));
            return -1;
        }
        printf("telnet: il DNS non risponde per '%s': provo l'indirizzo ricordato %s (%s)\n",
               host, ricordato, quando);
        memset(&sin, 0, sizeof(sin));
        sin.sin_family = AF_INET;
        sin.sin_port   = htons((unsigned short)porta);
        if (inet_aton(ricordato, &sin.sin_addr) == 0) return -1;
        fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) return -1;
        if (!g_o.quieto) printf("Connessione a %s porta %u ...\n", ricordato, porta);
        if (connect(fd, (struct sockaddr *)&sin, sizeof(sin)) != 0) {
            printf("telnet: %s: %s\n", ricordato, strerror(errno));
            close(fd);
            return -1;
        }
        copia(g_ip, sizeof(g_ip), ricordato);
        return fd;
    }
    for (a = ris; a; a = a->ai_next) {
        struct sockaddr_in *s = (struct sockaddr_in *)a->ai_addr;

        if (a->ai_family != AF_INET) continue;
        memcpy(&sin, s, sizeof(sin));
        sin.sin_port = htons((unsigned short)porta);
        copia(g_ip, sizeof(g_ip), inet_ntoa(sin.sin_addr));
        if (!g_o.quieto) printf("Connessione a %s (%s) porta %u ...\n", host, g_ip, porta);
        fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) break;
        if (connect(fd, (struct sockaddr *)&sin, sizeof(sin)) == 0) {
            freeaddrinfo(ris);
            return fd;
        }
        printf("telnet: %s: %s\n", g_ip, strerror(errno));
        close(fd);
    }
    freeaddrinfo(ris);
    return -1;
}

/* =============================================================================
 * The Ctrl+] menu
 * ============================================================================= */
static void nome_fuga(char *b, unsigned int max)
{
    if (g_o.fuga < 0) snprintf(b, max, "nessuno");
    else if (g_o.fuga < 32) snprintf(b, max, "Ctrl+%c", g_o.fuga + 64);
    else snprintf(b, max, "%c", g_o.fuga);
}

static void stato(void)
{
    unsigned int s = (uptime_ms() - g_inizio_ms) / 1000u;

    printf("Collegato a %s (%s) porta %u da %u:%02u:%02u\n", g_host, g_ip, g_porta,
           s / 3600u, (s / 60u) % 60u, s % 60u);
    printf("  %s\n", g_o.tls ? (tls_ripresa() ? "cifrato (TLS, sessione ripresa)" : "cifrato (TLS)")
                             : "in chiaro");
    printf("  ricevuti %lu byte, mandati %lu\n", g_byte_dentro, g_byte_fuori);
    printf("  codifica del server %s, del terminale %s\n", schermo_cs_nome(),
           g_o.cs_locale == CS_UTF8 ? "UTF-8" : "CP437");
    printf("  BBS %s, baud %u%s, Backspace %s, Invio %s\n", g_o.bbs ? "si" : "no", g_o.baud,
           g_o.baud ? "" : " (nessun ritmo)", g_o.bs == 0x08 ? "^H" : "DEL",
           (g_o.invio >= 0 ? g_o.invio : prot_telnet()) ? "CR NUL" : "CR LF");
    printf("  cattura: %s\n", g_o.log[0] ? g_o.log : "no");
    printf("  ZMODEM: %s%s\n", g_o.zmodem ? "scarica in " : "spento",
           g_o.zmodem ? (g_o.scarica[0] ? g_o.scarica : "~/scaricati") : "");
    fflush(stdout);
    prot_stato();
}

static const struct { const char *nome; unsigned char cmd; const char *cosa; } MANDABILI[] = {
    { "ayt",   T_AYT,   "Are You There: il server risponde se e' vivo" },
    { "brk",   T_BRK,   "BREAK" },
    { "ip",    T_IP,    "Interrupt Process (come Ctrl+C)" },
    { "ao",    T_AO,    "Abort Output" },
    { "ec",    T_EC,    "Erase Character" },
    { "el",    T_EL,    "Erase Line" },
    { "eof",   T_EOF,   "End Of File" },
    { "susp",  T_SUSP,  "Suspend" },
    { "abort", T_ABORT, "Abort" },
    { "nop",   T_NOP,   "niente: tiene viva la linea" },
    { 0, 0, 0 }
};

static void aiuto(void)
{
    char f[16];

    nome_fuga(f, sizeof(f));
    printf("  (Invio)              torna alla sessione\n");
    printf("  chiudi | q           chiude la connessione ed esce\n");
    printf("  stato                connessione, opzioni, contatori\n");
    printf("  manda X              ayt brk ip ao ec el eof susp abort nop, fuga (%s)\n", f);
    printf("  log FILE | log       comincia / smette di catturare\n");
    printf("  baud N               ritmo di un modem (0 = pieno)\n");
    printf("  bbs si|no            regole ANSI.SYS\n");
    printf("  cs auto|cp437|utf8   codifica del server\n");
    printf("  binario si|no        BINARY nei due sensi\n");
    printf("  eco auto|si|no       eco locale e modo riga\n");
    printf("  bs del|bs            invio crlf|crnul\n");
    printf("  scarica DIR          dove vanno i file ZMODEM; zmodem si|no\n");
    printf("  invia FILE...        manda dei file con ZMODEM (avvia rz dall'altra parte)\n");
    printf("  xscarica NOME        riceve con XMODEM (anche 1K); yscarica [g]  YMODEM (-G)\n");
    printf("  xinvia [1k] FILE     manda con XMODEM;  yinvia FILE...  con YMODEM\n");
}

/* <0: leave */
static int menu(void)
{
    char r[200];

    schermo_tutto();
    crudo(0);
    for (;;) {
        char *c, *a;
        int   n;

        printf("\ntelnet> ");
        fflush(stdout);
        n = (int)read(0, r, sizeof(r) - 1);
        if (n <= 0) { crudo(1); return -1; }
        r[n] = 0;
        while (n > 0 && (r[n - 1] == '\n' || r[n - 1] == '\r' || r[n - 1] == ' ')) r[--n] = 0;
        c = r;
        while (*c == ' ') c++;
        a = strchr(c, ' ');
        if (a) { *a++ = 0; while (*a == ' ') a++; } else a = c + strlen(c);

        if (!*c || !strcmp(c, "continua") || !strcmp(c, "c")) break;
        if (!strcmp(c, "chiudi") || !strcmp(c, "q") || !strcmp(c, "esci") ||
            !strcmp(c, "quit") || !strcmp(c, "close")) { crudo(1); return -1; }
        if (!strcmp(c, "stato") || !strcmp(c, "status")) { stato(); continue; }
        if (!strcmp(c, "aiuto") || !strcmp(c, "?") || !strcmp(c, "help")) { aiuto(); continue; }
        if (!strcmp(c, "manda") || !strcmp(c, "send")) {
            int k;

            if (!strcmp(a, "fuga") && g_o.fuga >= 0) {
                unsigned char b = (unsigned char)g_o.fuga;
                prot_dati(&b, 1);
                break;
            }
            for (k = 0; MANDABILI[k].nome; k++)
                if (!strcmp(a, MANDABILI[k].nome)) break;
            if (!MANDABILI[k].nome) {
                for (k = 0; MANDABILI[k].nome; k++) printf("  manda %-6s %s\n", MANDABILI[k].nome, MANDABILI[k].cosa);
                continue;
            }
            prot_comando(MANDABILI[k].cmd);
            break;
        }
        if (!strcmp(c, "log")) {
            copia(g_o.log, sizeof(g_o.log), a);
            if (schermo_log(g_o.log) < 0) { printf("non posso scrivere %s\n", g_o.log); g_o.log[0] = 0; }
            else printf(g_o.log[0] ? "cattura in %s\n" : "cattura finita%s\n", g_o.log);
            continue;
        }
        if (!strcmp(c, "baud"))  { g_o.baud = (unsigned int)atoi(a); continue; }
        if (!strcmp(c, "bbs"))   { g_o.bbs = !strcmp(a, "si"); continue; }
        if (!strcmp(c, "cs"))    {
            int v = cs_da(a);
            if (v < 0) printf("cs auto|cp437|utf8\n");
            else { g_o.cs_remoto = v; schermo_inizio(0, 0); }
            continue;
        }
        if (!strcmp(c, "binario")) { prot_binario(!strcmp(a, "si")); continue; }
        if (!strcmp(c, "eco")) {
            g_o.eco = !strcmp(a, "si") ? ECO_SI : !strcmp(a, "no") ? ECO_NO : ECO_AUTO;
            continue;
        }
        if (!strcmp(c, "bs"))    { g_o.bs = !strcmp(a, "bs") ? 0x08 : 0x7F; continue; }
        if (!strcmp(c, "invio")) { g_o.invio = !strcasecmp(a, "crnul"); continue; }
        if (!strcmp(c, "scarica")) {
            if (*a) copia(g_o.scarica, sizeof(g_o.scarica), a);
            printf("i file ZMODEM vanno in %s\n", g_o.scarica[0] ? g_o.scarica : "~/scaricati");
            continue;
        }
        if (!strcmp(c, "zmodem")) { g_o.zmodem = strcmp(a, "no") != 0; continue; }
        if (!strcmp(c, "invia")) {
            if (!*a) { printf("invia FILE... (\"...\" per i nomi con spazi)\n"); continue; }
            if (!g_o.zmodem) { printf("ZMODEM e' spento (zmodem si)\n"); continue; }
            if (zm_invia(a) < 0) { printf("niente da mandare, o un trasferimento in corso\n"); continue; }
            break;
        }
        if (!strcmp(c, "xscarica") || !strcmp(c, "yscarica")) {
            int y = c[0] == 'y';

            if (!y && !*a) { printf("xscarica NOME (XMODEM non dice come si chiama il file)\n"); continue; }
            if (y && *a && strcmp(a, "g")) { printf("yscarica [g]\n"); continue; }
            if (xm_scarica(!y ? XM_X : *a ? XM_G : XM_Y, a) < 0) {
                printf("un trasferimento e' gia' in corso\n");
                continue;
            }
            break;
        }
        if (!strcmp(c, "xinvia") || !strcmp(c, "yinvia")) {
            int y = c[0] == 'y', k1 = 0;

            if (!y && !strncmp(a, "1k ", 3)) { k1 = 1; a += 3; while (*a == ' ') a++; }
            if (!*a) { printf("%s\n", y ? "yinvia FILE..." : "xinvia [1k] FILE"); continue; }
            if (xm_invia(y ? XM_Y : XM_X, k1, a) < 0) {
                printf("niente da mandare, o un trasferimento in corso\n");
                continue;
            }
            break;
        }
        printf("comando sconosciuto: %s (aiuto)\n", c);
    }
    fflush(stdout);
    crudo(1);
    return prot_morto() ? -1 : 0;
}

/* The BBS's rz is waiting: which files. The terminal in cooked mode for the
 * line, as the menu. Without a terminal there is nobody to ask. */
int zm_chiedi(char *r, unsigned int max)
{
    int n;

    if (!g_interattivo) return -1;
    schermo_tutto();
    crudo(0);
    printf("File da mandare (piu' d'uno separati da spazi, \"...\" se il nome ne ha;\n"
           "Invio da solo = annulla): ");
    fflush(stdout);
    n = (int)read(0, r, max - 1);
    crudo(1);
    if (n <= 0) return -1;
    r[n] = 0;
    while (n > 0 && (r[n - 1] == '\n' || r[n - 1] == '\r' || r[n - 1] == ' ')) r[--n] = 0;
    return n;
}

/* =============================================================================
 * The keys
 * ============================================================================= */
static unsigned char g_riga[1024];
static unsigned int  g_riga_n = 0;
static int           g_riga_esc = 0;        /* skipping an ESC [ ... sequence */

static int manda_testo(const unsigned char *d, unsigned int n)
{
    unsigned char c[4096];
    unsigned int  k = 0;

    while (k < n) {
        unsigned int q = n - k > 1000 ? 1000 : n - k;
        unsigned int m = schermo_tasti(d + k, q, c, sizeof(c));

        if (m && prot_dati(c, m) < 0) return -1;
        k += q;
    }
    return 0;
}

static int manda_invio(void)
{
    static const unsigned char crlf[2] = { '\r', '\n' }, crnul[2] = { '\r', 0 };

    if (prot_binario_noi()) return prot_dati(crlf, 1);
    /* ! CR NUL to a telnet server (the NVT's Enter), CR LF to anything else:
     * a MUD or a mail server on its own port would read the NUL */
    int nul = g_o.invio >= 0 ? g_o.invio : prot_telnet();

    return prot_dati(nul ? crnul : crlf, 2);
}

static void eco(const char *s, unsigned int n)
{
    schermo_tutto();
    if (write(1, s, n) < 0) { }
}

/* Line mode: the line is made here (BS, Ctrl+U) and goes at Enter. */
static int tasto_riga(unsigned char c)
{
    if (g_riga_esc) {
        if (g_riga_esc == 1) g_riga_esc = (c == '[' || c == 'O') ? 2 : 0;
        else if (c >= 0x40 && c <= 0x7E) g_riga_esc = 0;
        return 0;
    }
    switch (c) {
    case '\r': case '\n':
        eco("\r\n", 2);
        if (g_riga_n && manda_testo(g_riga, g_riga_n) < 0) return -1;
        g_riga_n = 0;
        /* ! a line goes with CR LF: no Unix line discipline over there */
        return prot_dati((const unsigned char *)"\r\n", 2) < 0 ? -1 : 0;
    case 0x08: case 0x7F:
        if (g_riga_n) {
            g_riga_n--;
            if (g_o.cs_locale == CS_UTF8)
                while (g_riga_n && (g_riga[g_riga_n] & 0xC0) == 0x80) g_riga_n--;
            eco("\b \b", 3);
        }
        return 0;
    case 0x15:                                      /* Ctrl+U */
        while (g_riga_n) { g_riga_n--; eco("\b \b", 3); }
        return 0;
    case 0x03:                                      /* Ctrl+C */
        g_riga_n = 0;
        eco("^C\r\n", 4);
        return prot_comando(T_IP) < 0 ? -1 : 0;
    case 0x04:                                      /* Ctrl+D */
        if (g_riga_n == 0) return prot_comando(T_EOF) < 0 ? -1 : 0;
        return 0;
    case 0x1B:
        g_riga_esc = 1;
        return 0;
    default:
        if (c < 0x20 && c != '\t') return 0;
        if (g_riga_n < sizeof(g_riga)) {
            g_riga[g_riga_n++] = c;
            eco((const char *)&c, 1);
        }
        return 0;
    }
}

static int tasti(const unsigned char *b, unsigned int n)
{
    unsigned char acc[512];
    unsigned int  a = 0, i;

#define VIA() do { if (a) { if (manda_testo(acc, a) < 0) return -1; a = 0; } } while (0)

    for (i = 0; i < n; i++) {
        unsigned char c = b[i];

        if (g_o.fuga >= 0 && c == (unsigned char)g_o.fuga) {
            VIA();
            if (menu() < 0) return -1;
            continue;
        }
        /* during a download the keys are ours: Ctrl+X stops it */
        if (zm_attivo()) { VIA(); zm_tasto(c); continue; }
        if (prot_modo_riga()) {
            VIA();
            if (tasto_riga(c) < 0) return -1;
            continue;
        }
        if (g_riga_n) {                             /* left from line mode */
            if (manda_testo(g_riga, g_riga_n) < 0) return -1;
            g_riga_n = 0;
        }
        if (c == '\r') { VIA(); if (manda_invio() < 0) return -1; continue; }
        if (c == 0x7F || c == 0x08) c = (unsigned char)g_o.bs;
        if (a == sizeof(acc)) VIA();
        acc[a++] = c;
    }
    VIA();
    return 0;
#undef VIA
}

/* Without a terminal (a pipe, a file): lines, LF is Enter. */
static int da_tubo(const unsigned char *b, unsigned int n)
{
    unsigned int i, ini = 0;

    for (i = 0; i < n; i++) {
        if (b[i] != '\n') continue;
        {
            unsigned int fine = i;

            if (fine > ini && b[fine - 1] == '\r') fine--;
            if (fine > ini && manda_testo(b + ini, fine - ini) < 0) return -1;
            if (prot_dati((const unsigned char *)"\r\n", 2) < 0) return -1;
        }
        ini = i + 1;
    }
    if (ini < n && manda_testo(b + ini, n - ini) < 0) return -1;
    return 0;
}

/* =============================================================================
 * main
 * ============================================================================= */
int main(int argc, char **argv)
{
    char          riga[400], errore[200], f[16];
    const char   *posiz[2] = { 0, 0 };
    int           np = 0, i, r, righe, colonne, fine_stdin = 0, chiuso = 0, uscito = 0;
    unsigned int  porta_cli = 0, porta_rub = 0, ult_dato, ult_misura, fine_stdin_ms = 0;
    struct sigaction sa;
    unsigned char buf[8192];
    const char   *lang;

    memset(&g_o, 0, sizeof(g_o));
    g_o.negozia = -1; g_o.bs = -1; g_o.invio = -1; g_o.fuga = 0x1D;
    g_o.keepalive_s = 240; g_o.attesa_s = 5; g_o.zmodem = 1;
    g_o.cs_remoto = CS_AUTO; g_o.cs_locale = CS_CP437;
    lang = getenv("LC_ALL");
    if (!lang || !lang[0]) lang = getenv("LC_CTYPE");
    if (!lang || !lang[0]) lang = getenv("LANG");
    if (lang && (strstr(lang, "UTF-8") || strstr(lang, "utf8") || strstr(lang, "UTF8") || strstr(lang, "utf-8")))
        g_o.cs_locale = CS_UTF8;

    if (argc < 2) { uso(); return 1; }
    if (!strcmp(argv[1], "-h") || !strcmp(argv[1], "--help") || !strcmp(argv[1], "-aiuto")) { uso(); return 0; }
    if (!strcmp(argv[1], "-elenco")) { elenco(); return 0; }

    /* the address book first, the command line over it */
    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1]) {
            const char *o = argv[i];
            /* options with a value: skip it */
            if (!strcmp(o, "-cs") || !strcmp(o, "-terminale") || !strcmp(o, "-e") ||
                !strcmp(o, "-bs") || !strcmp(o, "-invio") || !strcmp(o, "-eco") ||
                !strcmp(o, "-baud") || !strcmp(o, "-k") || !strcmp(o, "-attesa") ||
                !strcmp(o, "-t") || !strcmp(o, "-l") || !strcmp(o, "-log") ||
                !strcmp(o, "-ca") || !strcmp(o, "-impronta") || !strcmp(o, "-scarica") ||
                !strcmp(o, "-invia")) i++;
            continue;
        }
        if (np < 2) posiz[np++] = argv[i];
    }
    if (!posiz[0]) { uso(); return 1; }
    copia(g_host, sizeof(g_host), posiz[0]);
    if (rubrica_trova(posiz[0], riga, sizeof(riga))) {
        if (rubrica_usa(riga, g_host, sizeof(g_host), &porta_rub) < 0) {
            printf("telnet: la voce '%s' della rubrica non si capisce\n", posiz[0]);
            return 1;
        }
    }
    for (i = 1; i < argc; i++) {
        r = opzione(argc, argv, &i);
        if (r < 0) return 1;
    }
    if (posiz[1]) porta_cli = (unsigned int)atoi(posiz[1]);
    g_porta = porta_cli ? porta_cli : porta_rub ? porta_rub : (g_o.tls ? 992u : 23u);
    if (g_porta == 0 || g_porta > 65535) { printf("telnet: porta sbagliata\n"); return 1; }
    if (g_o.negozia < 0) g_o.negozia = (g_porta == 23 || g_porta == 992 || g_o.bbs);
    if (g_o.bs < 0)      g_o.bs = g_o.bbs ? 0x08 : 0x7F;

    g_interattivo = isatty(0);
    if (g_interattivo && tcgetattr(0, &g_tty) != 0) g_interattivo = 0;
    g_o.zm_mostra = g_interattivo;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = segnale;
    sigaction(SIGTERM, &sa, 0);
    sigaction(SIGHUP, &sa, 0);
    sigaction(SIGWINCH, &sa, 0);
    sa.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &sa, 0);

    for (;;) {
        g_fd = collega(g_host, g_porta);
        if (g_fd < 0) return 1;
        if (!g_o.tls) break;
        if (!g_o.quieto) { printf("Stretta di mano TLS...\n"); fflush(stdout); }
        if (tls_apri(g_fd, g_host, g_porta, g_interattivo, errore, sizeof(errore)) == 0) break;
        close(g_fd);
        g_fd = -1;
        if (tls_ricollega()) continue;              /* the certificate was accepted */
        printf("telnet: TLS: %s\n", errore);
        return 1;
    }
    cache_scrivi(g_host, g_ip);

    nome_fuga(f, sizeof(f));
    if (!g_o.quieto) {
        printf("Connesso%s.", g_o.tls ? (tls_ripresa() ? ", cifrato (sessione ripresa)" : ", cifrato") : "");
        if (g_interattivo && g_o.fuga >= 0) printf(" %s apre il menu.", f);
        printf("\n");
        if (!g_o.tls) printf("! In chiaro: quel che scrivi, password compresa, passa leggibile.\n");
        printf("\n");
    }
    fflush(stdout);
    if (g_o.log[0] && schermo_log(g_o.log) < 0) printf("telnet: non posso scrivere %s\n", g_o.log);
    if (g_o.invia[0]) zm_accoda(g_o.invia);

    misura(&righe, &colonne);
    crudo(1);
    schermo_inizio(righe, colonne);
    prot_misura(righe, colonne);
    prot_inizio();
    g_inizio_ms = uptime_ms();
    ult_dato = ult_misura = g_ult_invio = g_inizio_ms;

    while (!g_esci && !prot_morto()) {
        struct pollfd p[2];
        unsigned int  adesso, t = 1000, k;
        int           np2 = 0, i_in = -1, i_rete = -1, pronto = 0;

        k = schermo_attesa_ms();
        if (k < t) t = k;
        if (g_o.keepalive_s && prot_telnet()) {
            int resto = (int)(g_ult_invio + g_o.keepalive_s * 1000u - uptime_ms());

            if (resto < 0) resto = 0;
            if ((unsigned int)resto < t) t = (unsigned int)resto;
        }
        if (g_o.tls && tls_pronto() > 0) { pronto = 1; t = 0; }
        if (zm_vuole_mandare()) t = 0;              /* an upload streaming */
        if (zm_attivo() && t > 200) t = 200;        /* transfer timeouts are short */
        if (!fine_stdin) { p[np2].fd = 0; p[np2].events = POLLIN; p[np2].revents = 0; i_in = np2++; }
        if (!schermo_pieno() && !pronto) {
            p[np2].fd = g_fd; p[np2].events = POLLIN; p[np2].revents = 0; i_rete = np2++;
        }
        r = poll(p, (unsigned int)np2, (int)t);
        if (r < 0 && errno != EINTR) break;
        if (r < 0) { r = 0; np2 = 0; }

        if (pronto || (i_rete >= 0 && r > 0 && (p[i_rete].revents & (POLLIN | POLLHUP | POLLERR)))) {
            int n = rete_leggi(buf, sizeof(buf));

            if (n <= 0) { chiuso = 1; break; }
            ult_dato = uptime_ms();
            prot_ricevi(buf, (unsigned int)n);
        }
        if (i_in >= 0 && r > 0 && (p[i_in].revents & (POLLIN | POLLHUP | POLLERR))) {
            int n = (int)read(0, buf, sizeof(buf));

            if (n < 0 && errno == EINTR) n = -2;            /* a signal: again */
            if (n == 0 || n == -1) {
                if (g_interattivo) { uscito = 1; break; }
                fine_stdin = 1;
                fine_stdin_ms = uptime_ms();
            } else if (n > 0) {
                if (g_interattivo ? tasti(buf, (unsigned int)n) < 0 : da_tubo(buf, (unsigned int)n) < 0) {
                    uscito = 1;
                    break;
                }
            }
        }
        schermo_svuota();
        zm_tempo();

        adesso = uptime_ms();
        if (g_misura || adesso - ult_misura >= 1000) {
            int rr, cc;

            g_misura = 0;
            ult_misura = adesso;
            misura(&rr, &cc);
            if (rr != righe || cc != colonne) {
                righe = rr; colonne = cc;
                schermo_misura(righe, colonne);
                prot_misura(righe, colonne);
            }
        }
        /* a NOP is garbage to what is not a telnet server */
        if (g_o.keepalive_s && prot_telnet() && adesso - g_ult_invio >= g_o.keepalive_s * 1000u)
            prot_comando(T_NOP);
        if (fine_stdin) {
            unsigned int da = ult_dato > fine_stdin_ms ? ult_dato : fine_stdin_ms;
            if (adesso - da >= g_o.attesa_s * 1000u) { uscito = 1; break; }
        }
    }

    schermo_fine();
    crudo(0);
    if (g_o.tls) tls_chiudi();
    if (g_fd >= 0) close(g_fd);
    if (!g_o.quieto) {
        if (chiuso)            printf("\nConnessione chiusa dal server.\n");
        else if (prot_morto()) printf("\nInvio fallito: connessione persa.\n");
        else if (g_esci)       printf("\nInterrotto.\n");
        else if (uscito && g_interattivo) printf("\nChiuso.\n");
    }
    return prot_morto() ? 1 : 0;
}
