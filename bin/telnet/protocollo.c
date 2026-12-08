/* =============================================================================
 * bin/telnet/protocollo.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * The telnet protocol (RFC 854, 855, 1143): commands woven into the data,
 * starting with IAC (255).
 *
 * ! THE OPTIONS FOLLOW RFC 1143's "Q METHOD", four states per side (NO, YES,
 * WANTNO, WANTYES). The old client kept "already answered" only: an option
 * asked, refused and asked again went unanswered, and a server that waits
 * for the answer waits forever. We answer only what CHANGES a state - two
 * polite peers answering every answer bounce one option for ever.
 *
 * ! WHAT WE CANNOT DO IS REFUSED ALOUD: DO -> WONT, WILL -> DONT. Silence is
 * not a refusal, it is a server waiting.
 *
 * ! A COMMAND CAN BE CUT BETWEEN TWO TCP SEGMENTS: the parser's state lives
 * across calls. And CR NUL in the data is a CR: the NUL is the NVT's filler.
 * ============================================================================= */
#include "telnet.h"

#define O_BINARY    0
#define O_ECHO      1
#define O_SGA       3
#define O_STATUS    5
#define O_TM        6
#define O_LOGOUT   18
#define O_TTYPE    24
#define O_EOR      25
#define O_NAWS     31
#define O_TSPEED   32
#define O_LINEMODE 34
#define O_NEWENV   39
#define O_CHARSET  42

#define Q_NO       0
#define Q_SI       1
#define Q_VUOLE_NO 2
#define Q_VUOLE_SI 3

static unsigned char g_noi[256];      /* what WE do */
static unsigned char g_lui[256];      /* what the SERVER does */
static int           g_morto = 0;
static int           g_telnet = 0;      /* an IAC came: a telnet server */

static int           g_naws_r = 0, g_naws_c = 0;     /* last size sent */
static int           g_righe = 25, g_colonne = 80;   /* the terminal's */
static int           g_tt = 0;                       /* TTYPE cycle */

static const char *nome_opz(unsigned char o)
{
    switch (o) {
    case O_BINARY: return "BINARY";   case O_ECHO:     return "ECHO";
    case O_SGA:    return "SGA";      case O_STATUS:   return "STATUS";
    case O_TM:     return "TIMING-MARK"; case O_LOGOUT: return "LOGOUT";
    case O_TTYPE:  return "TERMINAL-TYPE"; case O_EOR: return "EOR";
    case O_NAWS:   return "NAWS";     case O_TSPEED:   return "TSPEED";
    case O_LINEMODE: return "LINEMODE"; case O_NEWENV: return "NEW-ENVIRON";
    case O_CHARSET: return "CHARSET";
    default:       return 0;
    }
}

static void manda(const unsigned char *d, unsigned int n)
{
    if (g_morto) return;
    if (rete_manda(d, n) < 0) g_morto = 1;
}

static void verbo(unsigned char v, unsigned char o)
{
    unsigned char m[3];

    m[0] = T_IAC; m[1] = v; m[2] = o;
    manda(m, 3);
}

int prot_morto(void)  { return g_morto; }
int prot_telnet(void) { return g_telnet || g_o.negozia; }

/* What we are willing to do ourselves. */
static int possiamo(unsigned char o)
{
    switch (o) {
    case O_BINARY: case O_SGA: case O_TTYPE: case O_NAWS: case O_TSPEED:
        return 1;
    case O_NEWENV:
        return g_o.utente[0] != 0;
    default:
        return 0;
    }
}

/* What we let the server do. */
static int lasciamo(unsigned char o)
{
    switch (o) {
    case O_BINARY: case O_ECHO: case O_SGA: case O_EOR:
        return 1;
    default:
        return 0;
    }
}

/* The size goes as soon as NAWS is on, and again at every change.
 * ! A 255 IN THE SIZE IS DOUBLED like any data byte: a 255-column window
 * would otherwise end the subnegotiation one byte early. */
static void naws_manda(void)
{
    unsigned char m[16];
    unsigned int  i = 0, k;
    unsigned char v[4];

    if (g_noi[O_NAWS] != Q_SI) return;
    v[0] = (unsigned char)(g_colonne >> 8); v[1] = (unsigned char)g_colonne;
    v[2] = (unsigned char)(g_righe >> 8);   v[3] = (unsigned char)g_righe;
    m[i++] = T_IAC; m[i++] = T_SB; m[i++] = O_NAWS;
    for (k = 0; k < 4; k++) {
        m[i++] = v[k];
        if (v[k] == T_IAC) m[i++] = T_IAC;
    }
    m[i++] = T_IAC; m[i++] = T_SE;
    manda(m, i);
    g_naws_r = g_righe; g_naws_c = g_colonne;
}

static void attivata_noi(unsigned char o)
{
    if (o == O_NAWS) naws_manda();
}

/* --- RFC 1143, the receiving half ------------------------------------------- */
static void ricevi_will(unsigned char o)
{
    switch (g_lui[o]) {
    case Q_NO:
        if (lasciamo(o)) { g_lui[o] = Q_SI; verbo(T_DO, o); }
        else             verbo(T_DONT, o);
        break;
    case Q_VUOLE_NO:  g_lui[o] = Q_NO; break;   /* DONT answered by WILL */
    case Q_VUOLE_SI:  g_lui[o] = Q_SI; break;
    default: break;
    }
}

static void ricevi_wont(unsigned char o)
{
    switch (g_lui[o]) {
    case Q_SI:        g_lui[o] = Q_NO; verbo(T_DONT, o); break;
    case Q_VUOLE_NO:
    case Q_VUOLE_SI:  g_lui[o] = Q_NO; break;
    default: break;
    }
}

static void ricevi_do(unsigned char o)
{
    /* ! TIMING-MARK IS ANSWERED EVERY TIME and never becomes "on": it is
     * the server asking "have you got this far?". WILL means yes. */
    if (o == O_TM) { verbo(T_WILL, O_TM); return; }

    switch (g_noi[o]) {
    case Q_NO:
        if (possiamo(o)) { g_noi[o] = Q_SI; verbo(T_WILL, o); attivata_noi(o); }
        else             verbo(T_WONT, o);
        break;
    case Q_VUOLE_NO:  g_noi[o] = Q_NO; break;
    case Q_VUOLE_SI:  g_noi[o] = Q_SI; attivata_noi(o); break;
    default: break;
    }
}

static void ricevi_dont(unsigned char o)
{
    switch (g_noi[o]) {
    case Q_SI:        g_noi[o] = Q_NO; verbo(T_WONT, o); break;
    case Q_VUOLE_NO:
    case Q_VUOLE_SI:  g_noi[o] = Q_NO; break;
    default: break;
    }
}

/* --- RFC 1143, the asking half ------------------------------------------------ */
static void chiedi_noi(unsigned char o, int si)
{
    if (si && g_noi[o] == Q_NO)  { g_noi[o] = Q_VUOLE_SI; verbo(T_WILL, o); }
    if (!si && g_noi[o] == Q_SI) { g_noi[o] = Q_VUOLE_NO; verbo(T_WONT, o); }
}

static void chiedi_lui(unsigned char o, int si)
{
    if (si && g_lui[o] == Q_NO)  { g_lui[o] = Q_VUOLE_SI; verbo(T_DO, o); }
    if (!si && g_lui[o] == Q_SI) { g_lui[o] = Q_VUOLE_NO; verbo(T_DONT, o); }
}

void prot_binario(int si)
{
    chiedi_noi(O_BINARY, si);
    chiedi_lui(O_BINARY, si);
}

/* The first offers, as BSD's client makes them on the telnet port. Not on
 * any other port: a MUD or a mail server would print our IACs. */
void prot_inizio(void)
{
    memset(g_noi, 0, sizeof(g_noi));
    memset(g_lui, 0, sizeof(g_lui));
    g_tt = 0;
    if (!g_o.negozia) return;
    chiedi_lui(O_SGA, 1);
    chiedi_noi(O_TTYPE, 1);
    chiedi_noi(O_NAWS, 1);
    if (g_o.binario) prot_binario(1);
}

int prot_eco_remoto(void)   { return g_lui[O_ECHO] == Q_SI; }
int prot_binario_noi(void)  { return g_noi[O_BINARY] == Q_SI; }
int prot_binario_lui(void)  { return g_lui[O_BINARY] == Q_SI; }

/* ! LINE MODE WHEN THE SERVER DOES NOT ECHO: what BSD's telnet does too. A
 * mail or web server, a MUD: the line is edited here and goes at Enter. */
int prot_modo_riga(void)
{
    if (g_o.eco == ECO_SI) return 1;
    if (g_o.eco == ECO_NO) return 0;
    return !prot_eco_remoto();
}

void prot_misura(int righe, int colonne)
{
    if (righe < 1 || colonne < 1) return;
    g_righe = righe; g_colonne = colonne;
    if (g_righe == g_naws_r && g_colonne == g_naws_c) return;
    naws_manda();
}

/* --- subnegotiation ------------------------------------------------------------ */
static void sb_manda(unsigned char opz, unsigned char primo, const unsigned char *d,
                     unsigned int n)
{
    unsigned char m[300];
    unsigned int  i = 0, k;

    m[i++] = T_IAC; m[i++] = T_SB; m[i++] = opz; m[i++] = primo;
    for (k = 0; k < n && i < sizeof(m) - 4; k++) {
        m[i++] = d[k];
        if (d[k] == T_IAC) m[i++] = T_IAC;
    }
    m[i++] = T_IAC; m[i++] = T_SE;
    manda(m, i);
}

/* ! THE TERMINAL TYPES GO ROUND (RFC 1091): every SEND gets the next one,
 * the last one twice means "that's all", then the first again. A BBS walks
 * the list until it finds ANSI; a Unix server takes the first. */
static const char *tipo_n(int i)
{
    static const char *bbs[]  = { "ANSI", "ANSI-BBS", "VT100" };
    static const char *unix[] = { "LINUX", "ANSI", "VT100" };
    const char **l = g_o.bbs ? bbs : unix;

    if (i == 0 && g_o.termtipo[0]) return g_o.termtipo;
    if (g_o.termtipo[0]) i--;
    return l[i < 3 ? i : 2];
}

static void sotto(const unsigned char *d, unsigned int n)
{
    if (n < 2) return;
    if (d[0] == O_TTYPE && d[1] == 1 && g_noi[O_TTYPE] == Q_SI) {
        const char *t = tipo_n(g_tt);
        int ultimo = g_o.termtipo[0] ? 4 : 3;   /* the last one twice */

        sb_manda(O_TTYPE, 0, (const unsigned char *)t, (unsigned int)strlen(t));
        g_tt = (g_tt >= ultimo) ? 0 : g_tt + 1;
        return;
    }
    if (d[0] == O_TSPEED && d[1] == 1 && g_noi[O_TSPEED] == Q_SI) {
        char v[24];

        snprintf(v, sizeof(v), "%u,%u", g_o.baud ? g_o.baud : 38400u,
                 g_o.baud ? g_o.baud : 38400u);
        sb_manda(O_TSPEED, 0, (const unsigned char *)v, (unsigned int)strlen(v));
        return;
    }
    if (d[0] == O_NEWENV && d[1] == 1 && g_noi[O_NEWENV] == Q_SI) {
        unsigned char v[100];
        unsigned int  i = 0, l = (unsigned int)strlen(g_o.utente);

        /* only USER: what we know and the person asked to give */
        v[i++] = 0;                         /* VAR */
        memcpy(v + i, "USER", 4); i += 4;
        v[i++] = 1;                         /* VALUE */
        if (l > sizeof(v) - i) l = (unsigned int)(sizeof(v) - i);
        memcpy(v + i, g_o.utente, l); i += l;
        sb_manda(O_NEWENV, 0, v, i);
        return;
    }
}

/* --- the incoming stream ---------------------------------------------------------- */
#define S_DATI  0
#define S_IAC   1
#define S_VERBO 2
#define S_SB    3
#define S_SBIAC 4

static int           g_stato = S_DATI;
static unsigned char g_verbo;
static unsigned char g_sb[512];
static unsigned int  g_sb_n;
static int           g_sb_troppo;
static int           g_cr = 0;              /* the last data byte was CR */

void prot_ricevi(const unsigned char *d, unsigned int n)
{
    unsigned char testo[4096];
    unsigned int  t = 0, i;

#define FUORI() do { if (t) { zm_dati(testo, t); t = 0; } } while (0)

    for (i = 0; i < n; i++) {
        unsigned char c = d[i];

        switch (g_stato) {
        case S_DATI:
            if (c == T_IAC) { g_stato = S_IAC; break; }
            /* CR NUL is CR (not in BINARY: there a NUL is a NUL) */
            if (c == 0 && g_cr && g_lui[O_BINARY] != Q_SI) { g_cr = 0; break; }
            g_cr = (c == '\r');
            if (t == sizeof(testo)) FUORI();
            testo[t++] = c;
            break;
        case S_IAC:
            g_stato = S_DATI;
            if (c != T_IAC) g_telnet = 1;
            if (c == T_IAC) {
                g_cr = 0;
                if (t == sizeof(testo)) FUORI();
                testo[t++] = T_IAC;
            } else if (c == T_SB) {
                g_stato = S_SB; g_sb_n = 0; g_sb_troppo = 0;
            } else if (c == T_WILL || c == T_WONT || c == T_DO || c == T_DONT) {
                g_verbo = c; g_stato = S_VERBO;
            }
            /* GA, EOR, NOP, DM, AYT from the server: nothing to do */
            break;
        case S_VERBO:
            /* ! THE TEXT BEFORE GOES OUT FIRST: the answer may be slow, and
             * the screen must keep the order the server wrote in */
            FUORI();
            if      (g_verbo == T_WILL) ricevi_will(c);
            else if (g_verbo == T_WONT) ricevi_wont(c);
            else if (g_verbo == T_DO)   ricevi_do(c);
            else                        ricevi_dont(c);
            g_stato = S_DATI;
            break;
        case S_SB:
            if (c == T_IAC) g_stato = S_SBIAC;
            else if (g_sb_n < sizeof(g_sb)) g_sb[g_sb_n++] = c;
            else g_sb_troppo = 1;
            break;
        case S_SBIAC:
            if (c == T_SE) {
                FUORI();
                if (!g_sb_troppo) sotto(g_sb, g_sb_n);
                g_stato = S_DATI;
            } else {
                /* IAC IAC inside is a 255; anything else is a broken SB -
                 * keep the byte, as BSD does, and go on */
                if (g_sb_n < sizeof(g_sb)) g_sb[g_sb_n++] = c;
                else g_sb_troppo = 1;
                g_stato = S_SB;
            }
            break;
        }
    }
    FUORI();
#undef FUORI
}

/* User data: IAC doubled. 0 or <0 when the line is dead. */
int prot_dati(const unsigned char *d, unsigned int n)
{
    unsigned char m[1024];
    unsigned int  i, t = 0;

    for (i = 0; i < n; i++) {
        if (t + 2 > sizeof(m)) { manda(m, t); t = 0; }
        m[t++] = d[i];
        if (d[i] == T_IAC) m[t++] = T_IAC;
    }
    if (t) manda(m, t);
    return g_morto ? -1 : 1;
}

int prot_comando(unsigned char c)
{
    unsigned char m[2];

    m[0] = T_IAC; m[1] = c;
    manda(m, 2);
    return g_morto ? -1 : 1;
}

static const char *q_nome(unsigned char q)
{
    return q == Q_SI ? "si" : q == Q_VUOLE_SI ? "chiesta" : q == Q_VUOLE_NO ? "in chiusura" : "no";
}

void prot_stato(void)
{
    unsigned int o;

    for (o = 0; o < 256; o++) {
        const char *nome = nome_opz((unsigned char)o);

        if (!g_noi[o] && !g_lui[o]) continue;
        messaggio("  %-14s noi %-11s server %s", nome ? nome : "?",
                  q_nome(g_noi[o]), q_nome(g_lui[o]));
    }
    messaggio("  modo: %s", prot_modo_riga() ? "riga (si scrive qui, parte con Invio)"
                                             : "carattere (ogni tasto parte subito)");
}
