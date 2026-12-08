/* =============================================================================
 * bin/telnet/schermo.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * What the server writes, on its way to the screen.
 *
 * ! THE CODE PAGE IS GUESSED AT THE FIRST BYTE ABOVE 127, and it is a safe
 * guess: CP437's box art (C4 C4 C4, DB DB, B3) is never valid UTF-8, a Unix
 * server's "è" (C3 A8) always is. The console draws CP437 itself; a UTF-8
 * server goes through the table, a CP437 BBS goes straight. -cs forces it.
 *
 * ! WE FOLLOW THE CURSOR OURSELVES, because the BBSes ask where it is:
 * ESC[6n ("where are you?", after ESC[255;255H it means "how big are
 * you?") is how Synchronet, Mystic and the others tell an ANSI terminal from
 * a dumb one. Nobody answered, so they spoke plain ASCII to us. The console
 * cannot answer (it writes, it does not read): this file keeps the cursor
 * as the console moves it and answers in its place.
 *
 * ! THE BBS RULES ARE ANSI.SYS'S (-bbs): ESC[2J clears AND goes home, ^L
 * clears, the bytes under 32 are the glyphs of the PC (smileys, arrows,
 * notes). On a Unix server those bytes are controls and are dropped, and
 * ESC(0 / SO-SI draw the DEC line set with the same CP437 boxes.
 *
 * ! BACKSPACE MOVES LEFT AND ERASES NOTHING, as on every terminal: the
 * console's own Backspace erases (it serves the shell's echo), so it goes
 * out as ESC[D. ANSI art with BS used to punch holes in itself.
 *
 * ! THE BAUD PACING IS A RING: what comes from the network is translated at
 * once - the answers to ESC[6n must not wait for the animation - and goes
 * to the screen at baud/10 bytes per second. While the ring is half full
 * the network is not read: TCP holds the rest, nothing is lost.
 * ============================================================================= */
#include "telnet.h"
#include "iconv.h"

static int g_righe = 25, g_colonne = 80;
static int g_r = 0, g_c = 0, g_sr = 0, g_sc = 0;    /* cursor, saved cursor */

/* --- the output ring -------------------------------------------------------- */
#define ANELLO     65536u
#define ANELLO_ALT 32768u

static unsigned char g_an[ANELLO];
static unsigned int  g_an_t = 0, g_an_n = 0;        /* tail, count */
static unsigned int  g_credito = 0, g_ult_ms = 0;
static int           g_log = -1;

static void scrivi_tutto(const unsigned char *d, unsigned int n)
{
    while (n > 0) {
        int r = (int)write(1, d, n);

        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return;
        d += r; n -= (unsigned int)r;
    }
}

static void anello_scrivi(unsigned int quanti)
{
    while (quanti > 0 && g_an_n > 0) {
        unsigned int q = ANELLO - g_an_t;

        if (q > g_an_n) q = g_an_n;
        if (q > quanti) q = quanti;
        scrivi_tutto(g_an + g_an_t, q);
        g_an_t = (g_an_t + q) % ANELLO;
        g_an_n -= q; quanti -= q;
    }
}

static void emetti(unsigned char b)
{
    if (g_an_n == ANELLO) anello_scrivi(ANELLO / 4);   /* never: schermo_pieno */
    g_an[(g_an_t + g_an_n) % ANELLO] = b;
    g_an_n++;
}

static void emetti_s(const char *s)
{
    while (*s) emetti((unsigned char)*s++);
}

void schermo_tutto(void) { anello_scrivi(g_an_n); }

void schermo_svuota(void)
{
    unsigned int adesso, bps;

    if (g_an_n == 0) return;
    if (g_o.baud == 0) { anello_scrivi(g_an_n); return; }
    bps = g_o.baud / 10u;
    if (bps == 0) bps = 1;
    adesso = uptime_ms();
    if (g_ult_ms == 0) g_ult_ms = adesso;
    g_credito += (adesso - g_ult_ms) * bps / 1000u;
    if (g_credito > bps / 20u + 1u) g_credito = bps / 20u + 1u;   /* 50 ms at most */
    if (adesso != g_ult_ms) g_ult_ms = adesso;
    if (g_credito == 0) return;
    {
        unsigned int q = g_credito < g_an_n ? g_credito : g_an_n;

        anello_scrivi(q);
        g_credito -= q;
    }
}

unsigned int schermo_attesa_ms(void)
{
    if (g_an_n == 0 || g_o.baud == 0) return 0xFFFFFFFFu;
    return 10;
}

int schermo_pieno(void) { return g_an_n >= ANELLO_ALT; }

/* --- CP437 and Unicode ------------------------------------------------------------ */
static unsigned short g_u437[256];                  /* byte -> code point */
static int            g_tab_pronta = 0;

/* The glyphs the PC draws for the control bytes (only drawn in BBS mode). */
static const unsigned short GLIFI[32] = {
    0x0000, 0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022,
    0x25D8, 0x25CB, 0x25D9, 0x2642, 0x2640, 0x266A, 0x266B, 0x263C,
    0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7, 0x25AC, 0x21A8,
    0x2191, 0x2193, 0x2192, 0x2190, 0x221F, 0x2194, 0x25B2, 0x25BC
};

/* DEC Special Graphics, 0x5F-0x7E (ESC ( 0): the line set of VT100. */
static const unsigned short DEC[32] = {
    0x00A0, 0x25C6, 0x2592, 0x2409, 0x240C, 0x240D, 0x240A, 0x00B0,
    0x00B1, 0x2424, 0x240B, 0x2518, 0x2510, 0x250C, 0x2514, 0x253C,
    0x23BA, 0x23BB, 0x2500, 0x23BC, 0x23BD, 0x251C, 0x2524, 0x2534,
    0x252C, 0x2502, 0x2264, 0x2265, 0x03C0, 0x2260, 0x00A3, 0x00B7
};

static unsigned int utf8_dec(const unsigned char *p, unsigned int n, unsigned int *u);

/* ! THE TABLE IS libc's iconv, not a second copy: CP437 is already there
 * (lib/libc_iconv.c), and two tables drift apart in silence. */
static void tabella(void)
{
    iconv_t      cd;
    unsigned int b;

    if (g_tab_pronta) return;
    g_tab_pronta = 1;
    for (b = 0; b < 128; b++) g_u437[b] = (unsigned short)b;
    for (b = 1; b < 32; b++) g_u437[b] = GLIFI[b];
    g_u437[0x7F] = 0x2302;
    cd = iconv_open("UTF-8", "CP437");
    for (b = 128; b < 256; b++) {
        char  in[1], out[8], *pi = in, *po = out;
        size_t ni = 1, no = sizeof(out);
        unsigned int u = '?';

        in[0] = (char)b;
        if (cd != (iconv_t)-1 && iconv(cd, &pi, &ni, &po, &no) != (size_t)-1)
            if (utf8_dec((unsigned char *)out, (unsigned int)(po - out), &u) == 0) u = '?';
        g_u437[b] = (unsigned short)u;
    }
    if (cd != (iconv_t)-1) iconv_close(cd);
}

/* A code point to a CP437 byte, -1 if the PC has none. Never a byte the
 * console takes as a control (BS, TAB, LF, CR, ESC). */
static int cp437_da(unsigned int u)
{
    static unsigned int ult_u = 0;
    static int          ult_b = -1;
    unsigned int b;

    if (u < 0x80) return (int)u;
    if (u == ult_u) return ult_b;
    ult_u = u; ult_b = -1;
    for (b = 128; b < 256; b++) if (g_u437[b] == u) return ult_b = (int)b;
    for (b = 1; b < 32; b++)
        if (GLIFI[b] == u && b != 8 && b != 9 && b != 10 && b != 13 && b != 27)
            return ult_b = (int)b;
    if (u == 0x2302) return ult_b = 0x7F;
    switch (u) {                    /* what the PC has something close to */
    case 0x2018: case 0x2019: case 0x201A: case 0x2032: return ult_b = '\'';
    case 0x201C: case 0x201D: case 0x201E: case 0x2033: return ult_b = '"';
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2212: return ult_b = '-';
    case 0x2026: return ult_b = '.';
    case 0x25C6: return ult_b = 0x04;                       /* the DEC diamond */
    case 0x23BA: case 0x23BB: case 0x23BC: case 0x23BD: return ult_b = 0xC4;
    case 0x20AC: return ult_b = 'E';                        /* the euro */
    case 0x2514: return ult_b = 0xC0;
    default: break;
    }
    return -1;
}

static unsigned int utf8_dec(const unsigned char *p, unsigned int n, unsigned int *u)
{
    unsigned int need, k, v;

    if (n == 0) return 0;
    if (p[0] < 0x80) { *u = p[0]; return 1; }
    if (p[0] >= 0xC2 && p[0] <= 0xDF)      { need = 1; v = p[0] & 0x1F; }
    else if (p[0] >= 0xE0 && p[0] <= 0xEF) { need = 2; v = p[0] & 0x0F; }
    else if (p[0] >= 0xF0 && p[0] <= 0xF4) { need = 3; v = p[0] & 0x07; }
    else return 0;
    if (n < need + 1) return 0;
    for (k = 1; k <= need; k++) {
        if ((p[k] & 0xC0) != 0x80) return 0;
        v = (v << 6) | (p[k] & 0x3F);
    }
    *u = v;
    return need + 1;
}

static unsigned int utf8_enc(unsigned int u, unsigned char *o)
{
    if (u < 0x80)    { o[0] = (unsigned char)u; return 1; }
    if (u < 0x800)   { o[0] = (unsigned char)(0xC0 | (u >> 6)); o[1] = (unsigned char)(0x80 | (u & 0x3F)); return 2; }
    if (u < 0x10000) { o[0] = (unsigned char)(0xE0 | (u >> 12)); o[1] = (unsigned char)(0x80 | ((u >> 6) & 0x3F));
                       o[2] = (unsigned char)(0x80 | (u & 0x3F)); return 3; }
    o[0] = (unsigned char)(0xF0 | (u >> 18)); o[1] = (unsigned char)(0x80 | ((u >> 12) & 0x3F));
    o[2] = (unsigned char)(0x80 | ((u >> 6) & 0x3F)); o[3] = (unsigned char)(0x80 | (u & 0x3F));
    return 4;
}

/* One character cell, in our terminal's code page. */
static void emetti_car(unsigned int u)
{
    if (g_o.cs_locale == CS_UTF8) {
        unsigned char o[4];
        unsigned int  n = utf8_enc(u, o), k;

        for (k = 0; k < n; k++) emetti(o[k]);
    } else {
        int b = cp437_da(u);

        emetti((unsigned char)(b < 0 ? '?' : b));
    }
}

/* --- the cursor, as the console moves it ------------------------------------------- */
static void giu(void)  { if (g_r < g_righe - 1) g_r++; }

static void stampa(unsigned int u)
{
    emetti_car(u);
    if (++g_c >= g_colonne) { g_c = 0; giu(); }     /* the console wraps at once */
}

static void rispondi(const char *s)
{
    prot_dati((const unsigned char *)s, (unsigned int)strlen(s));
}

/* --- the escape sequences ---------------------------------------------------------- */
#define A_NORMALE   0
#define A_ESC       1
#define A_CSI       2
#define A_DESIGNA0  3
#define A_DESIGNA1  4
#define A_SALTA     5
#define A_STRINGA   6
#define A_STR_ESC   7

static int           g_a = A_NORMALE;
static unsigned char g_seq[48];
static unsigned int  g_seq_n;
static int           g_par[16];
static unsigned int  g_par_n;
static int           g_par_vuoto;
static char          g_priv;
static int           g_g0_dec = 0, g_g1_dec = 0, g_so = 0;
static int           g_alt = 0, g_regione = 0, g_colori = 0;

static int par(unsigned int i, int def)
{
    if (i >= g_par_n || g_par[i] == 0) return def;
    return g_par[i];
}

static void emetti_seq(void)
{
    unsigned int k;

    for (k = 0; k < g_seq_n; k++) emetti(g_seq[k]);
}

static void limita(void)
{
    if (g_r < 0) g_r = 0;
    if (g_r >= g_righe) g_r = g_righe - 1;
    if (g_c < 0) g_c = 0;
    if (g_c >= g_colonne) g_c = g_colonne - 1;
}

static void csi(unsigned char fin)
{
    char r[40];
    int  n = par(0, 1);

    if (g_priv == '>' || g_priv == '=' || g_priv == '<') return;   /* xterm/CTerm queries */
    if (g_priv == '?') {
        if (fin == 'n' && par(0, 0) == 6) {
            snprintf(r, sizeof(r), "\x1B[?%d;%dR", g_r + 1, g_c + 1);
            rispondi(r);
            return;
        }
        if (fin == 'h' || fin == 'l') {
            int p = par(0, 0);
            if (p == 1049 || p == 1047 || p == 47) {
                g_alt = (fin == 'h');
                if (g_alt && p == 1049) { g_sr = g_r; g_sc = g_c; }
            }
        }
        emetti_seq();
        return;
    }
    switch (fin) {
    case 'n':
        if (par(0, 0) == 6) {
            snprintf(r, sizeof(r), "\x1B[%d;%dR", g_r + 1, g_c + 1);
            rispondi(r);
        } else if (par(0, 0) == 5) {
            rispondi("\x1B[0n");
        }
        return;
    case 'c':
        if (par(0, 0) == 0) rispondi("\x1B[?1;2c");      /* a VT100 with AVO */
        return;
    case 't':                                           /* xterm window reports */
        return;
    case 'H': case 'f':
        g_r = par(0, 1) - 1; g_c = par(1, 1) - 1; limita();
        break;
    case 'A': g_r -= n; limita(); break;
    case 'B': g_r += n; limita(); break;
    case 'C': g_c += n; limita(); break;
    case 'D': g_c -= n; limita(); break;
    case 'E': g_r += n; g_c = 0; limita(); break;
    case 'F': g_r -= n; g_c = 0; limita(); break;
    case 'G': case '`': g_c = n - 1; limita(); break;
    case 'd': g_r = n - 1; limita(); break;
    case 's': g_sr = g_r; g_sc = g_c; break;
    case 'u': g_r = g_sr; g_c = g_sc; limita(); break;
    case 'r':
        g_regione = !(g_par_n == 0 || (par(0, 1) == 1 && par(1, g_righe) >= g_righe));
        g_r = g_c = 0;                                  /* the console homes */
        break;
    case 'm':
        g_colori = 1;
        break;
    case 'J':
        if (g_o.bbs && par(0, 0) == 2) {
            /* ANSI.SYS: clear and go home */
            emetti_seq();
            emetti_s("\x1B[H");
            g_r = g_c = 0;
            return;
        }
        break;
    default:
        break;
    }
    emetti_seq();
}

static void controllo(unsigned int c)
{
    switch (c) {
    case 0x00: return;
    case 0x07: return;                                  /* BEL: no glyph */
    case 0x08:
        if (g_c > 0) { g_c--; emetti_s("\x1B[D"); }
        return;
    case 0x09: {
        int nc = (g_c + 8) & ~7;

        emetti('\t');
        if (nc >= g_colonne) { g_c = 0; giu(); } else g_c = nc;
        return;
    }
    case 0x0A: emetti('\n'); giu(); return;
    case 0x0D: emetti('\r'); g_c = 0; return;
    default: break;
    }
    if (g_o.bbs) {
        if (c == 0x0C) { emetti_s("\x1B[2J\x1B[H"); g_r = g_c = 0; return; }
        stampa(c == 0x7F ? 0x2302u : GLIFI[c]);
        return;
    }
    if (c == 0x0E) { g_so = 1; return; }
    if (c == 0x0F) { g_so = 0; return; }
    if (c == 0x0B) { emetti('\n'); giu(); return; }
    /* the other controls mean nothing on a Unix terminal: dropped */
}

/* One character, after the code page. `alto`: it came from a byte above 127
 * (a glyph, never a control). */
static void carattere(unsigned int u, int alto)
{
    switch (g_a) {
    case A_NORMALE:
        if (!alto && u == 0x1B) { g_a = A_ESC; g_seq[0] = 0x1B; g_seq_n = 1; return; }
        if (!alto && (u < 0x20 || u == 0x7F)) { controllo(u); return; }
        if (!alto && u >= 0x5F && u <= 0x7E && (g_so ? g_g1_dec : g_g0_dec)) u = DEC[u - 0x5F];
        stampa(u);
        return;

    case A_ESC:
        g_a = A_NORMALE;
        if (alto) { stampa(u); return; }
        switch (u) {
        case '[':
            g_a = A_CSI; g_seq[1] = '['; g_seq_n = 2;
            g_par_n = 0; g_par[0] = 0; g_par_vuoto = 1; g_priv = 0;
            return;
        case ']': case 'P': case '_': case '^': case 'X':
            g_a = A_STRINGA; return;                    /* titles and the like */
        case '(': g_a = A_DESIGNA0; return;
        case ')': g_a = A_DESIGNA1; return;
        case '*': case '+': case '#': case '%': case ' ':
            g_a = A_SALTA; return;
        case '7': g_sr = g_r; g_sc = g_c; emetti_s("\x1B" "7"); return;
        case '8': g_r = g_sr; g_c = g_sc; emetti_s("\x1B" "8"); return;
        case 'c':
            g_r = g_c = 0; g_so = g_g0_dec = g_g1_dec = 0; g_alt = g_regione = 0;
            emetti_s("\x1B" "c");
            return;
        case 'D': giu(); emetti_s("\x1B" "D"); return;
        case 'E': g_c = 0; giu(); emetti_s("\x1B" "E"); return;
        case 'M': if (g_r > 0) g_r--; emetti_s("\x1B" "M"); return;
        default: return;                                /* = > and the rest */
        }

    case A_DESIGNA0: g_g0_dec = (u == '0'); g_a = A_NORMALE; return;
    case A_DESIGNA1: g_g1_dec = (u == '0'); g_a = A_NORMALE; return;
    case A_SALTA:    g_a = A_NORMALE; return;

    case A_STRINGA:
        if (u == 0x07) g_a = A_NORMALE;
        else if (u == 0x1B) g_a = A_STR_ESC;
        return;
    case A_STR_ESC:
        g_a = (u == '\\') ? A_NORMALE : A_STRINGA;
        return;

    case A_CSI:
        if (alto || u < 0x20) {
            /* ! A CONTROL INSIDE A SEQUENCE IS DONE THERE AND THEN (ECMA-48),
             * a byte above 127 breaks it off */
            if (!alto && u != 0x1B) { controllo(u); return; }
            g_a = A_NORMALE;
            carattere(u, alto);
            return;
        }
        if (g_seq_n < sizeof(g_seq)) g_seq[g_seq_n++] = (unsigned char)u;
        else { g_a = A_NORMALE; return; }               /* too long: dropped */
        if ((u == '?' || u == '>' || u == '=' || u == '<') && g_par_n == 0 && g_par_vuoto && !g_priv) {
            g_priv = (char)u;
            return;
        }
        if (u >= '0' && u <= '9') {
            if (g_par_n < 16 && g_par[g_par_n] < 10000) g_par[g_par_n] = g_par[g_par_n] * 10 + (int)(u - '0');
            g_par_vuoto = 0;
            return;
        }
        if (u == ';') {
            if (g_par_n < 15) { g_par_n++; g_par[g_par_n] = 0; }
            g_par_vuoto = 1;
            return;
        }
        if (u >= 0x40 && u <= 0x7E) {
            if (!g_par_vuoto || g_par_n > 0) g_par_n++;
            g_a = A_NORMALE;
            csi((unsigned char)u);
        }
        return;                                         /* intermediates */
    }
}

/* --- the code page of the server ------------------------------------------------------ */
static int           g_cs = CS_AUTO;
static unsigned char g_pend[4];
static unsigned int  g_pend_n = 0;

int schermo_cs_remoto(void)
{
    if (g_cs != CS_AUTO) return g_cs;
    return g_o.bbs ? CS_CP437 : CS_UTF8;            /* not decided yet */
}

const char *schermo_cs_nome(void)
{
    if (g_cs == CS_CP437) return g_o.cs_remoto == CS_AUTO ? "CP437 (riconosciuto)" : "CP437";
    if (g_cs == CS_UTF8)  return g_o.cs_remoto == CS_AUTO ? "UTF-8 (riconosciuto)" : "UTF-8";
    return "da riconoscere";
}

static void alto_437(unsigned char b) { carattere(g_u437[b], 1); }

/* The bytes waiting for a decision, or a broken UTF-8 sequence. */
static void pend_svuota_437(void)
{
    unsigned int k;

    for (k = 0; k < g_pend_n; k++) alto_437(g_pend[k]);
    g_pend_n = 0;
}

static void byte_remoto(unsigned char b)
{
    unsigned int u, need;

    if (g_cs == CS_CP437) {
        if (b < 0x80) carattere(b, 0); else alto_437(b);
        return;
    }
    if (g_pend_n == 0) {
        if (b < 0x80) { carattere(b, 0); return; }
        if (b < 0xC2 || b > 0xF4) {
            if (g_cs == CS_AUTO) { g_cs = CS_CP437; alto_437(b); return; }
            carattere(0xFFFD, 1);
            return;
        }
        g_pend[g_pend_n++] = b;
        return;
    }
    need = g_pend[0] >= 0xF0 ? 4u : g_pend[0] >= 0xE0 ? 3u : 2u;
    if ((b & 0xC0) != 0x80) {
        /* the sequence broke off */
        if (g_cs == CS_AUTO) { g_cs = CS_CP437; pend_svuota_437(); byte_remoto(b); return; }
        g_pend_n = 0;
        carattere(0xFFFD, 1);
        byte_remoto(b);
        return;
    }
    g_pend[g_pend_n++] = b;
    if (g_pend_n < need) return;
    if (utf8_dec(g_pend, g_pend_n, &u) == g_pend_n) {
        if (g_cs == CS_AUTO) g_cs = CS_UTF8;
        g_pend_n = 0;
        carattere(u, 1);
    } else {
        if (g_cs == CS_AUTO) { g_cs = CS_CP437; pend_svuota_437(); return; }
        g_pend_n = 0;
        carattere(0xFFFD, 1);
    }
}

void schermo_dati(const unsigned char *d, unsigned int n)
{
    unsigned int i;

    g_byte_dentro += n;
    if (g_log >= 0) {
        if (write(g_log, d, n) != (ssize_t)n) { close(g_log); g_log = -1; }
    }
    for (i = 0; i < n; i++) byte_remoto(d[i]);
}

/* The keys, from our code page to the server's. */
unsigned int schermo_tasti(const unsigned char *in, unsigned int n,
                           unsigned char *out, unsigned int max)
{
    static unsigned char p[4];
    static unsigned int  pn = 0;
    int          cs = schermo_cs_remoto();
    unsigned int i, o = 0;

    for (i = 0; i < n && o + 4 <= max; i++) {
        unsigned char b = in[i];
        unsigned int  u;

        if (b < 0x80 && pn == 0) { out[o++] = b; continue; }
        if (g_o.cs_locale == CS_CP437) {
            if (cs == CS_UTF8) o += utf8_enc(g_u437[b], out + o);
            else out[o++] = b;
            continue;
        }
        /* our terminal speaks UTF-8 */
        if (cs == CS_UTF8) { out[o++] = b; continue; }
        if (b < 0x80) { out[o++] = '?'; pn = 0; out[o++] = b; continue; }  /* broken off */
        p[pn++] = b;
        if (utf8_dec(p, pn, &u) == pn) {
            int c = cp437_da(u);
            out[o++] = (unsigned char)(c < 0 ? '?' : c);
            pn = 0;
        } else if (pn == 4 || (p[0] & 0xC0) == 0x80 || ((b & 0xC0) != 0x80 && pn > 1)) {
            out[o++] = '?';
            pn = 0;
        }
    }
    return o;
}

/* --- start, size, end ------------------------------------------------------------------- */
void schermo_inizio(int righe, int colonne)
{
    tabella();
    g_cs = g_o.cs_remoto;
    schermo_misura(righe, colonne);
}

void schermo_misura(int righe, int colonne)
{
    if (righe > 0)   g_righe = righe;
    if (colonne > 0) g_colonne = colonne;
    limita();
}

void schermo_fine(void)
{
    schermo_tutto();
    /* what the server left on: alternate screen, a region, colours */
    if (g_alt) emetti_s("\x1B[?1049l");
    if (g_regione) {
        char r[24];

        emetti_s("\x1B[r");
        snprintf(r, sizeof(r), "\x1B[%d;1H", g_righe);
        emetti_s(r);
    }
    if (g_colori) emetti_s("\x1B[0m");
    emetti_s("\x1B[?25h");
    g_alt = g_regione = g_colori = 0;
    schermo_tutto();
    if (g_log >= 0) { close(g_log); g_log = -1; }
}

int schermo_log(const char *file)
{
    if (g_log >= 0) { close(g_log); g_log = -1; }
    if (!file || !file[0]) return 0;
    g_log = open(file, O_WRONLY | O_CREAT | O_APPEND, 0644);
    return g_log >= 0 ? 0 : -1;
}
