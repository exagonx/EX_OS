/* =============================================================================
 * bin/telnet/zmodem.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * ZMODEM DOWNLOADS FROM A BBS (voce 167, the user, 7 December 2026:
 * "implementa anche ZMODEM per scaricare dalle BBS").
 *
 * The receiving side of Chuck Forsberg's ZMODEM (1986-88), as the BBSes
 * send it: the BBS starts its sz, which writes "rz\r**^XB00...", and a
 * terminal that knows ZMODEM takes over the line by itself - nobody types
 * anything. Here:
 *
 *   - the start is seen in the stream from the server ("**" ZDLE "B0"),
 *     everything before it reaches the screen, nothing after it does;
 *   - headers hex, binary with CRC-16 and binary with CRC-32, data
 *     subpackets ZCRCE/G/Q/W, ZDLE escaping, five CANs = the other side quit;
 *   - ZRINIT says full duplex, overlapped I/O, CRC-32, streaming; and
 *     ESCCTL when the server has no BINARY: see zm_inizia;
 *   - the file goes to <cartella>/<nome>.parziale and is renamed at ZEOF.
 *     A .parziale left by a broken line is RESUMED (ZRPOS at its size): on
 *     a BBS a cut at 90% was the reason ZMODEM was made. A file of the same
 *     name and size is skipped (ZSKIP), another one gets nome.1, nome.2...;
 *   - the name is cut to its last part ('/' and '\' of the sender are not
 *     ours to follow), control characters out: a BBS must not write in
 *     ~/.profile. ZCOMMAND (run a command here) is refused, always.
 *   - Ctrl+X, Ctrl+C or Esc stop it: eight CANs, as rz does.
 *
 * UPLOADS (the user, 7 December 2026: "implementa anche l'invio ZMODEM verso
 * la BBS"): the BBS's rz says ZRINIT, and we ask which files (or take the
 * ones of -invia / the menu's "invia", which also starts a Unix host's rz
 * with "rz\r" as sz does). The sending side as lrzsz's sz: binary headers
 * (CRC-32 when the receiver can), 1 KB subpackets streamed with ZCRCG, a
 * ZCRCQ every 8 KB and at most 64 KB not acknowledged (a ZRPOS costs that
 * much at worst), ZCRCW when the receiver has a small buffer; ZRPOS seeks,
 * ZSKIP goes to the next file, ZCRC answered. ! WHAT GOES OUT IS ESCAPED
 * FOR TELNET: 0xFF as ZRUB1 (no IAC to double, for servers that get it
 * wrong), and CR without BINARY, as NVT turns it into CR NUL or CR LF.
 * ============================================================================= */
#include "telnet.h"
#include <utime.h>
#include <sys/statvfs.h>

#define ZPAD   '*'
#define ZDLE   0x18
#define ZBIN   'A'
#define ZHEX   'B'
#define ZBIN32 'C'

#define ZRQINIT    0
#define ZRINIT     1
#define ZSINIT     2
#define ZACK       3
#define ZFILE      4
#define ZSKIP      5
#define ZNAK       6
#define ZABORT     7
#define ZFIN       8
#define ZRPOS      9
#define ZDATA     10
#define ZEOF      11
#define ZFERR     12
#define ZCRC      13
#define ZCHALLENGE 14
#define ZCOMPL    15
#define ZCAN      16
#define ZFREECNT  17
#define ZCOMMAND  18

#define ZCRCE 'h'                   /* end of frame, header follows */
#define ZCRCG 'i'                   /* more data follows, no ack */
#define ZCRCQ 'j'                   /* more data follows, ack wanted */
#define ZCRCW 'k'                   /* end of frame, ack wanted */
#define ZRUB0 'l'
#define ZRUB1 'm'

#define CANFDX  0x01
#define CANOVIO 0x02
#define CANFC32 0x20
#define ESCCTL  0x40

#define FRAME_E (0x100 | ZCRCE)     /* a data byte cannot be above 0xFF */

/* The parser: bytes come as the network gives them. */
enum {
    P_SPENTO,           /* not in a transfer: looking for the start */
    P_ZPAD,             /* waiting for a header: '*' */
    P_ZDLE,             /* '*' seen: ZDLE (or more '*') */
    P_TIPO,             /* ZDLE seen: A, B or C */
    P_HEX,              /* hex header: 14 digits */
    P_BIN,              /* binary header: 5 + 2 or 4 bytes, ZDLE-escaped */
    P_DATI,             /* a data subpacket */
    P_CRC,              /* its CRC after the frame end */
    P_FINE              /* our ZFIN went: the sender's "OO" */
};

static int           g_p = P_SPENTO;
static int           g_attivo = 0;
static unsigned char g_hdr[18];         /* the header being read */
static unsigned int  g_hn, g_hlen;
static int           g_h32;             /* this header (and its data) CRC-32 */
static int           g_esc;             /* the last byte was ZDLE */
static unsigned int  g_can;             /* CANs in a row */
static unsigned int  g_avvio;           /* "**" ZDLE "B0" matched so far */
static int           g_dati_per;        /* the header that wants data after it */
static unsigned char g_d[8192 + 8];     /* a subpacket: 1 KB, 8 KB from ZedZap senders (sz -8) */
static unsigned int  g_dn, g_fine, g_cn;
static unsigned char g_c[4];
static int           g_scarta;          /* a bad frame: data ignored up to the next header */
static unsigned int  g_fine_o;          /* 'O's of the "OO" */
static int           g_coda;            /* after a hex header: its CR LF to skip */
static int           g_ctl;             /* control characters come escaped: bare ones are noise */
static unsigned int  g_spazz;           /* bytes waiting for a header */
static unsigned int  g_rpos_ms;         /* when our last ZRPOS went */

/* the file */
static char          g_cart[256];
static char          g_nome[128];       /* as the sender called it, cleaned */
static char          g_part[400], g_def[400];
static int           g_fd = -1;
static unsigned long g_pos, g_tot, g_inizio_pos;
static unsigned long g_mtime;
static unsigned char g_buf[32768];
static unsigned int  g_bn;
static unsigned int  g_file_n, g_saltati;
static unsigned long g_byte_tutti;

/* the sending side */
#define M_NESSUNO 0
#define M_RICEVI  1
#define M_INVIA   2
#define I_RINIT   1                     /* our ZRQINIT went: waiting for ZRINIT */
#define I_RPOS    2                     /* ZFILE went: ZRPOS or ZSKIP */
#define I_DATI    3                     /* streaming */
#define I_ACK     4                     /* a ZCRCW went: its ZACK */
#define I_EOF     5                     /* ZEOF went: ZRINIT */
#define I_FIN     6                     /* ZFIN went: ZFIN */
#define CODA_MAX  32
static int           g_modo = M_NESSUNO;
static int           g_i;                   /* I_* */
static char          g_file[CODA_MAX][200];
static unsigned int  g_coda_n, g_coda_i;
static int           g_sfd = -1;
static unsigned long g_acked;               /* the receiver has up to here */
static unsigned long g_dal_q;               /* bytes since the last ZCRCQ */
static int           g_nuovo;               /* a ZDATA header before the next subpacket */
static int           g_s32;                 /* CRC-32 to the receiver */
static int           g_sctl;                /* escape every control character (the receiver's ESCCTL) */
static int           g_scr;                 /* escape CR: no BINARY from us, NVT */
static unsigned long g_rxbuf;               /* the receiver's buffer, 0 = streaming */
static unsigned char g_ult_out;             /* for the CR-@-CR rule */
static unsigned int  g_i_ms;                /* when the header we wait an answer for went */
static unsigned int  g_mandati;

/* time */
static unsigned int  g_ult, g_byte_ms, g_inizio_ms, g_mostra_ms, g_avvio_ms;
static unsigned int  g_tentativi;
static unsigned char g_ultimo[32];      /* the last header we sent, for a resend */
static unsigned int  g_ultimo_n;

/* --- CRCs ------------------------------------------------------------------ */
static unsigned short crc16(unsigned short c, unsigned char b)
{
    int i;

    c ^= (unsigned short)(b << 8);
    for (i = 0; i < 8; i++) c = (c & 0x8000) ? (unsigned short)((c << 1) ^ 0x1021) : (unsigned short)(c << 1);
    return c;
}

static unsigned int g_t32[256];

static unsigned int crc32b(unsigned int c, unsigned char b)
{
    if (!g_t32[1]) {
        unsigned int i, k, v;

        for (i = 0; i < 256; i++) {
            for (v = i, k = 0; k < 8; k++) v = (v & 1) ? (v >> 1) ^ 0xEDB88320u : v >> 1;
            g_t32[i] = v;
        }
    }
    return g_t32[(c ^ b) & 0xFF] ^ (c >> 8);
}

/* --- what we send: hex headers only ---------------------------------------- */
static void manda_hex(int tipo, unsigned long arg)
{
    static const char H[] = "0123456789abcdef";
    unsigned char h[5], m[32];
    unsigned short c = 0;
    unsigned int  i, n = 0;

    h[0] = (unsigned char)tipo;
    h[1] = (unsigned char)arg; h[2] = (unsigned char)(arg >> 8);
    h[3] = (unsigned char)(arg >> 16); h[4] = (unsigned char)(arg >> 24);
    m[n++] = ZPAD; m[n++] = ZPAD; m[n++] = ZDLE; m[n++] = ZHEX;
    for (i = 0; i < 5; i++) {
        c = crc16(c, h[i]);
        m[n++] = (unsigned char)H[h[i] >> 4]; m[n++] = (unsigned char)H[h[i] & 15];
    }
    /* ! NO TWO ZEROS HERE: lrzsz's updcrc is the augmented form, which needs
     * them; crc16() is the direct one, and already the same number */
    m[n++] = (unsigned char)H[(c >> 12) & 15]; m[n++] = (unsigned char)H[(c >> 8) & 15];
    m[n++] = (unsigned char)H[(c >> 4) & 15];  m[n++] = (unsigned char)H[c & 15];
    m[n++] = '\r'; m[n++] = '\n';
    if (tipo != ZFIN && tipo != ZACK) m[n++] = 0x11;      /* XON, as rz */
    prot_dati(m, n);
    if (tipo == ZRPOS) g_rpos_ms = uptime_ms();
    memcpy(g_ultimo, m, n);
    g_ultimo_n = n;
}

/* the flags go in ZF0, the last of the four bytes */
static unsigned long flag(unsigned int f0) { return (unsigned long)f0 << 24; }

static void annulla_linea(void)
{
    static const unsigned char can[18] = {
        0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18,
        8, 8, 8, 8, 8, 8, 8, 8
    };
    prot_dati(can, sizeof(can));
}

/* --- the screen -------------------------------------------------------------- */
static void kb(char *b, unsigned int max, unsigned long n)
{
    if (n < 10240) snprintf(b, max, "%lu byte", n);
    else if (n < 10485760) snprintf(b, max, "%lu KB", n / 1024);
    else snprintf(b, max, "%lu.%lu MB", n / 1048576, (n % 1048576) * 10 / 1048576);
}

static void mostra(int alla_fine)
{
    char a[32], b[32], v[32], r[200];
    unsigned int ms = uptime_ms() - g_inizio_ms;
    unsigned long fatti = g_pos - g_inizio_pos;
    /* ! no 64-bit division: libgcc is not linked at 32 bit (__udivdi3) */
    unsigned long al_s = !ms ? 0 : fatti < 4000000ul ? fatti * 1000ul / ms : fatti / ms * 1000ul;
    int n;

    kb(a, sizeof(a), g_pos);
    kb(b, sizeof(b), g_tot);
    kb(v, sizeof(v), al_s);
    if (g_tot)
        n = snprintf(r, sizeof(r), "\r  %-.40s  %s di %s (%u%%)  %s/s   ", g_nome, a, b,
                     (unsigned int)(g_tot < 40000000ul ? g_pos * 100ul / g_tot : g_pos / (g_tot / 100ul)), v);
    else
        n = snprintf(r, sizeof(r), "\r  %-.40s  %s  %s/s   ", g_nome, a, v);
    if (n < 0) return;
    if (n >= (int)sizeof(r)) n = (int)sizeof(r) - 1;
    schermo_tutto();
    if (write(1, r, (unsigned int)n) < 0) { }
    if (alla_fine && write(1, "\r\n", 2) < 0) { }
    g_mostra_ms = uptime_ms();
}

/* --- the file ---------------------------------------------------------------- */
static int scrivi_buf(void)
{
    unsigned int k = 0;

    while (k < g_bn) {
        int r = (int)write(g_fd, g_buf + k, g_bn - k);

        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        k += (unsigned int)r;
    }
    g_bn = 0;
    return 0;
}

static int scrivi(const unsigned char *d, unsigned int n)
{
    while (n) {
        unsigned int q = sizeof(g_buf) - g_bn;

        if (q > n) q = n;
        memcpy(g_buf + g_bn, d, q);
        g_bn += q; d += q; n -= q;
        if (g_bn == sizeof(g_buf) && scrivi_buf() < 0) return -1;
    }
    return 0;
}

static void chiudi_file(void)
{
    if (g_fd < 0) return;
    if (g_bn) scrivi_buf();
    close(g_fd);
    g_fd = -1;
}

/* The folder: -scarica, else ~/scaricati (made), else here. */
static void cartella(void)
{
    const char *c = getenv("HOME");

    if (g_o.scarica[0]) {
        snprintf(g_cart, sizeof(g_cart), "%s", g_o.scarica);
        mkdir(g_cart, 0755);                    /* the last folder, if missing */
        return;
    }
    if (c && c[0]) {
        snprintf(g_cart, sizeof(g_cart), "%s%sscaricati", c, c[strlen(c) - 1] == '/' ? "" : "/");
        if (mkdir(g_cart, 0755) == 0 || errno == EEXIST) return;
    }
    snprintf(g_cart, sizeof(g_cart), ".");
}

/* The sender's name, made safe: its last part, no control characters.
 * Also YMODEM's (xmodem.c). */
void zm_pulisci(const char *s, char *o, unsigned int max)
{
    const char *u = s, *p;
    unsigned int n = 0;

    for (p = s; *p; p++) if (*p == '/' || *p == '\\' || *p == ':') u = p + 1;
    for (p = u; *p && n < max - 1; p++) {
        unsigned char c = (unsigned char)*p;

        if (c < 32 || c == 0x7F) continue;
        o[n++] = (char)c;
    }
    o[n] = 0;
    while (n && (o[n - 1] == ' ' || o[n - 1] == '.')) o[--n] = 0;
    if (!n || o[0] == '.') {
        /* "", ".", "..", and hidden files: ".profile" must not land as one */
        char t[256];

        snprintf(t, sizeof(t), "file%.120s", o);
        snprintf(o, max, "%s", t);
    }
}

static void pulisci(const char *s) { zm_pulisci(s, g_nome, sizeof(g_nome)); }

/* the download folder, for xmodem.c too */
const char *zm_cartella(void)
{
    cartella();
    return g_cart;
}

void zm_kb(char *b, unsigned int max, unsigned long n) { kb(b, max, n); }

static int esiste(const char *p, unsigned long *dim)
{
    struct stat st;

    if (stat(p, &st) != 0) return 0;
    if (dim) *dim = (unsigned long)st.st_size;
    return 1;
}

/* ZFILE's subpacket: "name\0size mtime mode ..." (size decimal, the rest octal).
 * Answers ZRPOS (from 0, or from the .parziale), or ZSKIP. */
static void zfile(void)
{
    unsigned long dim_v = 0;
    unsigned int  i;
    const char   *info;
    char          *e;

    g_d[sizeof(g_d) - 1] = 0;
    if (g_dn < sizeof(g_d)) g_d[g_dn] = 0;
    pulisci((const char *)g_d);
    info = (const char *)g_d + strlen((const char *)g_d) + 1;
    g_tot = 0; g_mtime = 0;
    if (info < (const char *)g_d + g_dn) {
        g_tot = strtoul(info, &e, 10);
        if (e && *e == ' ') g_mtime = strtoul(e + 1, 0, 8);
    }
    cartella();

    snprintf(g_def, sizeof(g_def), "%s/%s", g_cart, g_nome);
    if (esiste(g_def, &dim_v) && g_tot && dim_v == g_tot) {
        messaggio("ZMODEM: %s c'e' gia' (%lu byte): saltato", g_def, dim_v);
        g_saltati++;
        manda_hex(ZSKIP, 0);
        return;
    }
    /* another file with that name: nome.1, nome.2... */
    for (i = 1; esiste(g_def, 0) && i < 1000; i++)
        snprintf(g_def, sizeof(g_def), "%s/%s.%u", g_cart, g_nome, i);

    /* ! THE PARTIAL ONE IS NAMED AFTER THE SENDER'S NAME, not after g_def: a
     * second try must find it whatever nome.N is free by then */
    snprintf(g_part, sizeof(g_part), "%s/%s.parziale", g_cart, g_nome);
    g_pos = 0;
    if (esiste(g_part, &dim_v) && (!g_tot || dim_v < g_tot)) g_pos = dim_v;
    g_fd = open(g_part, O_WRONLY | O_CREAT, 0644);
    if (g_fd < 0) {
        messaggio("ZMODEM: non posso scrivere %s (%s): saltato", g_part, strerror(errno));
        manda_hex(ZSKIP, 0);
        return;
    }
    if (g_pos && lseek(g_fd, (long)g_pos, SEEK_SET) != (long)g_pos) {
        g_pos = 0;
        lseek(g_fd, 0, SEEK_SET);
    }
    if (!g_pos) ftruncate(g_fd, 0);
    g_bn = 0;
    g_inizio_pos = g_pos;
    g_inizio_ms = g_mostra_ms = uptime_ms();
    {
        char t[32];

        kb(t, sizeof(t), g_tot);
        if (g_pos) messaggio("ZMODEM: %s (%s) in %s, ripreso da %lu byte", g_nome, t, g_cart, g_pos);
        else messaggio("ZMODEM: %s (%s) in %s", g_nome, g_tot ? t : "misura ignota", g_cart);
    }
    manda_hex(ZRPOS, g_pos);
}

static void zeof(void)
{
    struct utimbuf u;
    char t[32];

    chiudi_file();
    if (rename(g_part, g_def) != 0) {
        messaggio("ZMODEM: non posso rinominare %s in %s (%s)", g_part, g_def, strerror(errno));
    } else if (g_mtime) {
        u.actime = (long)g_mtime;
        u.modtime = (long)g_mtime;
        utime(g_def, &u);
    }
    mostra(1);
    kb(t, sizeof(t), g_pos);
    messaggio("ZMODEM: %s scaricato (%s)", g_def, t);
    g_file_n++;
    g_byte_tutti += g_pos - g_inizio_pos;
    g_tot = 0;
}

static void chiudi_sfd(void);

static void fine(const char *perche)
{
    unsigned int s = (uptime_ms() - g_avvio_ms) / 1000u;

    if (g_fd >= 0) {
        chiudi_file();
        if (g_o.zm_mostra) mostra(1);           /* the progress line ends, and says where */
        messaggio("ZMODEM: %s resta in %s (%lu byte): la prossima volta riprende da li'",
                  g_nome, g_part, g_pos);
    }
    if (g_modo == M_INVIA) {
        if (g_sfd >= 0 && perche && g_o.zm_mostra) mostra(1);
        chiudi_sfd();
        if (perche) messaggio("ZMODEM interrotto: %s (%u file mandat%s)", perche, g_mandati, g_mandati == 1 ? "o" : "i");
        else messaggio("ZMODEM finito: %u file mandat%s in %u s.", g_mandati, g_mandati == 1 ? "o" : "i", s);
        g_modo = M_NESSUNO;
        g_coda_n = g_coda_i = 0;
        g_attivo = 0;
        g_p = P_SPENTO;
        g_avvio = 0;
        return;
    }
    g_modo = M_NESSUNO;
    if (perche) messaggio("ZMODEM interrotto: %s", perche);
    else if (g_saltati) messaggio("ZMODEM finito: %u file scaricat%s, %u saltat%s (c'erano gia').", g_file_n,
                                  g_file_n == 1 ? "o" : "i", g_saltati, g_saltati == 1 ? "o" : "i");
    else messaggio("ZMODEM finito: %u file scaricat%s in %u s.", g_file_n, g_file_n == 1 ? "o" : "i", s);
    g_attivo = 0;
    g_p = P_SPENTO;
    g_avvio = 0;
}

/* --- a header arrived --------------------------------------------------------- */
static unsigned long arg_di(const unsigned char *h)
{
    return (unsigned long)h[1] | ((unsigned long)h[2] << 8) | ((unsigned long)h[3] << 16) |
           ((unsigned long)h[4] << 24);
}

static void zm_inizia(void);

/* =============================================================================
 * SENDING (uploads to the BBS)
 * ============================================================================= */
#define ZCBIN    1                      /* ZFILE's ZF0: binary, no conversion */
#define FINESTRA 32768ul                /* not acknowledged at most */
#define OGNI_Q   4096ul                 /* a ZCRCQ this often */

/* ! EVERY BYTE IN FLIGHT AFTER AN ERROR IS GARBAGE TO rz, and rz counts an
 * error per 1.4 KB of garbage and gives up at 20 in a row (lrz.c, n = 20):
 * with 64 KB streamed between two looks at the line, a single broken byte
 * killed the upload. As lsz.c: a look at the line after every subpacket or
 * two, a ZCRCW when ZRPOS comes back to the same place, the block halved
 * when it comes back there a fifth time. */
static unsigned int  g_blk = 1024;
static unsigned long g_ultsync = 0xFFFFFFFFul;
static unsigned int  g_stesso;
static int           g_crcw;
static unsigned long g_buoni;           /* acknowledged since the block shrank */
static unsigned int  g_sync_ms;         /* when we last went back */
static int           g_eof_via;         /* this file's ZEOF went at least once */

/* One byte out, ZDLE-escaped as the line needs. */
static unsigned int metti(unsigned char *o, unsigned char c)
{
    unsigned int n = 0;
    int esc = 0;

    switch (c) {
    case ZDLE: case 0x10: case 0x11: case 0x13: case 0x90: case 0x91: case 0x93:
        esc = 1;
        break;
    case 0x0D: case 0x8D:
        esc = g_sctl || g_scr || (g_ult_out & 0x7F) == '@';   /* NVT; Telenet's CR @ CR */
        break;
    case 0xFF:
        o[n++] = ZDLE; o[n++] = ZRUB1;                    /* never an IAC */
        g_ult_out = c;
        return n;
    default:
        esc = g_sctl && !(c & 0x60);
        break;
    }
    if (esc) { o[n++] = ZDLE; o[n++] = (unsigned char)(c ^ 0x40); }
    else o[n++] = c;
    g_ult_out = c;
    return n;
}

static void manda_bin(int tipo, unsigned long arg)
{
    unsigned char h[5], m[40];
    unsigned int  i, n = 0;

    h[0] = (unsigned char)tipo;
    h[1] = (unsigned char)arg; h[2] = (unsigned char)(arg >> 8);
    h[3] = (unsigned char)(arg >> 16); h[4] = (unsigned char)(arg >> 24);
    m[n++] = ZPAD; m[n++] = ZDLE; m[n++] = g_s32 ? ZBIN32 : ZBIN;
    if (g_s32) {
        unsigned int c = 0xFFFFFFFFu;

        for (i = 0; i < 5; i++) { c = crc32b(c, h[i]); n += metti(m + n, h[i]); }
        c = ~c;
        for (i = 0; i < 4; i++) n += metti(m + n, (unsigned char)(c >> (8 * i)));
    } else {
        unsigned short c = 0;

        for (i = 0; i < 5; i++) { c = crc16(c, h[i]); n += metti(m + n, h[i]); }
        n += metti(m + n, (unsigned char)(c >> 8));
        n += metti(m + n, (unsigned char)c);
    }
    prot_dati(m, n);
}

/* A data subpacket: the bytes, ZDLE and its end, the CRC. */
static void manda_sotto(const unsigned char *d, unsigned int len, int fe)
{
    static unsigned char m[2 * 1024 + 32];
    unsigned int i, n = 0;

    for (i = 0; i < len; i++) n += metti(m + n, d[i]);
    m[n++] = ZDLE; m[n++] = (unsigned char)fe;
    if (g_s32) {
        unsigned int c = 0xFFFFFFFFu;

        for (i = 0; i < len; i++) c = crc32b(c, d[i]);
        c = ~crc32b(c, (unsigned char)fe);
        for (i = 0; i < 4; i++) n += metti(m + n, (unsigned char)(c >> (8 * i)));
    } else {
        unsigned short c = 0;

        for (i = 0; i < len; i++) c = crc16(c, d[i]);
        c = crc16(c, (unsigned char)fe);
        n += metti(m + n, (unsigned char)(c >> 8));
        n += metti(m + n, (unsigned char)c);
    }
    if (fe == ZCRCW) m[n++] = 0x11;                   /* XON, as sz */
    prot_dati(m, n);
}

/* "a b \"c d\"": the queue. 0 = nothing in it. */
static unsigned int accoda(const char *s)
{
    while (*s && g_coda_n < CODA_MAX) {
        char *o = g_file[g_coda_n];
        unsigned int k = 0;
        int virg = 0;

        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        if (*s == '"') { virg = 1; s++; }
        while (*s && (virg ? *s != '"' : (*s != ' ' && *s != '\t'))) {
            if (k < sizeof(g_file[0]) - 1) o[k++] = *s;
            s++;
        }
        if (virg && *s == '"') s++;
        o[k] = 0;
        if (k) g_coda_n++;
    }
    return g_coda_n;
}

/* ZFILE for the next file of the queue that opens; 0 = none left. */
static int prossimo_file(void)
{
    while (g_coda_i < g_coda_n) {
        const char *p = g_file[g_coda_i++], *b;
        struct stat st;
        unsigned char info[400];
        unsigned long resto = 0;
        unsigned int k, n;

        if (stat(p, &st) != 0 || !S_ISREG(st.st_mode)) {
            messaggio("ZMODEM: %s non e' un file che si possa mandare: saltato", p);
            continue;
        }
        g_sfd = open(p, O_RDONLY);
        if (g_sfd < 0) {
            messaggio("ZMODEM: non posso leggere %s (%s): saltato", p, strerror(errno));
            continue;
        }
        for (k = g_coda_i; k < g_coda_n; k++) {
            struct stat t;
            if (stat(g_file[k], &t) == 0) resto += (unsigned long)t.st_size;
        }
        b = strrchr(p, '/');
        b = b ? b + 1 : p;
        snprintf(g_nome, sizeof(g_nome), "%s", b);
        g_tot = (unsigned long)st.st_size;
        n = (unsigned int)snprintf((char *)info, sizeof(info) - 1, "%s", g_nome) + 1;
        n += (unsigned int)snprintf((char *)info + n, sizeof(info) - n - 1, "%lu %lo %o 0 %u %lu",
                                    g_tot, (unsigned long)st.st_mtime,
                                    (unsigned int)(st.st_mode & 0777) | 0100000u,
                                    g_coda_n - g_coda_i + 1, resto + g_tot);
        info[n++] = 0;
        manda_bin(ZFILE, flag(ZCBIN));
        manda_sotto(info, n, ZCRCW);
        g_i = I_RPOS;
        g_eof_via = 0;
        g_i_ms = uptime_ms();
        g_pos = g_acked = g_dal_q = 0;
        g_inizio_pos = 0;
        return 1;
    }
    return 0;
}

static void chiudi_sfd(void)
{
    if (g_sfd >= 0) close(g_sfd);
    g_sfd = -1;
}

static void dopo_file(void)
{
    chiudi_sfd();
    if (prossimo_file()) return;
    manda_bin(ZFIN, 0);
    g_i = I_FIN;
    g_i_ms = uptime_ms();
}

/* The other side's ZRINIT: what it can take, then the first file. */
static void invio_parti(const unsigned char *h)
{
    unsigned int f = h[4];

    g_rxbuf = (unsigned long)h[1] | ((unsigned long)h[2] << 8);
    g_s32 = (f & CANFC32) != 0;
    /* ! WITHOUT BINARY FROM US, NVT TURNS CR INTO CR NUL OR CR LF: escape
     * it. Only CR - a NUL is only lost after a CR, 0xFF goes as ZRUB1 - and
     * not every control character: those bytes double the line, and rz drops
     * a whole file when noise turns the ZDLE 'J' of a ZDATA header into a
     * frame end (zgethdr returned 361, lrz.c) */
    g_sctl = (f & ESCCTL) != 0;
    g_scr = !prot_binario_noi();
    /* no full duplex or no overlapped I/O: a ZCRCW per KB, as sz */
    if (!g_rxbuf && !((f & CANFDX) && (f & CANOVIO))) g_rxbuf = 1024;
    if (g_rxbuf && g_rxbuf < 1024) g_rxbuf = 1024;
    if (!prossimo_file()) {
        messaggio("ZMODEM: nessun file da mandare");
        manda_bin(ZFIN, 0);
        g_i = I_FIN;
        g_i_ms = uptime_ms();
    }
}

/* Subpackets while the window allows: called by zm_tempo and after headers. */
static void pompa(void)
{
    unsigned char d[1024];
    unsigned int  giri;

    for (giri = 0; giri < 2 && g_i == I_DATI; giri++) {
        int n, fe;

        if (g_pos - g_acked >= (g_rxbuf ? g_rxbuf : FINESTRA)) return;
        if (g_nuovo) { manda_bin(ZDATA, g_pos); g_nuovo = 0; }
        n = (int)read(g_sfd, d, g_blk);
        if (n < 0) {
            messaggio("ZMODEM: lettura fallita (%s)", strerror(errno));
            annulla_linea();
            fine("file illeggibile");
            return;
        }
        g_pos += (unsigned long)n;
        g_dal_q += (unsigned long)n;
        if (n < (int)g_blk || g_pos >= g_tot) {
            /* the end: ZCRCE, then ZEOF */
            manda_sotto(d, (unsigned int)n, ZCRCE);
            manda_bin(ZEOF, g_pos);
            g_i = I_EOF;
            g_eof_via = 1;
            g_i_ms = uptime_ms();
            return;
        }
        if ((g_rxbuf && g_pos - g_acked >= g_rxbuf) || g_crcw) {
            fe = ZCRCW; g_crcw = 0; g_i = I_ACK; g_i_ms = uptime_ms();
        }
        else if (g_dal_q >= OGNI_Q) { fe = ZCRCQ; g_dal_q = 0; }
        else fe = ZCRCG;
        manda_sotto(d, (unsigned int)n, fe);
        if (fe == ZCRCW) g_nuovo = 1;
    }
}

/* ! rz SENDS A ZRPOS FOR EVERY 1.4 KB OF GARBAGE it skips after an error,
 * all for the same place. Restarting at each one, as they were read, sent a
 * new frame between them: more garbage, one more of rz's 20 errors each. As
 * sz (lsz.c, rdchk after ZRPOS): ZRPOS only moves the place, and the frame
 * goes when everything that came is read - pompa() from zm_tempo, never from
 * a header. Ignoring "echoes" for a second was worse: the stream went on,
 * garbage all of it. */
static void riposiziona(unsigned long a, int forza)
{
    (void)forza;
    if (a > g_tot) a = g_tot;
    g_sync_ms = uptime_ms();
    if (lseek(g_sfd, (long)a, SEEK_SET) != (long)a) {
        annulla_linea();
        fine("file illeggibile");
        return;
    }
    if (a == g_ultsync) {
        g_crcw = 1;
        if (++g_stesso > 4 && g_blk > 32) { g_blk /= 2; g_buoni = 0; }
    } else g_stesso = 0;
    g_ultsync = a;
    g_pos = g_acked = a;
    g_dal_q = 0;
    g_nuovo = 1;
    g_i = I_DATI;
}

static void invio_intestazione(const unsigned char *h)
{
    unsigned long a = arg_di(h);

    switch (h[0]) {
    case ZRINIT:
        if (g_i == I_RINIT) { invio_parti(h); break; }
        /* ! THE FILE IS IN once its ZEOF went and the receiver says ZRINIT,
         * whatever we are doing: a late ZRPOS may have taken us back into
         * the data, and rz, done with the file, got our ZDATA headers
         * instead of the next ZFILE - lrzsz 0.12.21 died of it ("double
         * free detected") */
        if (g_i == I_EOF || (g_eof_via && (g_i == I_DATI || g_i == I_ACK))) {
            if (g_o.zm_mostra) mostra(1);
            messaggio("ZMODEM: %s mandato", g_nome);
            g_mandati++;
            dopo_file();
            break;
        }
        /* ! old ZRINITs, repeated while we asked for the files: the ZFILE
         * went; only if it went long ago, again */
        if (g_i == I_RPOS && uptime_ms() - g_i_ms >= 3000) { g_coda_i--; chiudi_sfd(); prossimo_file(); }
        break;
    case ZRPOS:
        if (g_sfd < 0) break;
        if (g_i == I_RPOS) {
            g_ultsync = 0xFFFFFFFFul;           /* a new file: no echo yet */
            g_inizio_ms = g_mostra_ms = uptime_ms();
            g_inizio_pos = a;
            if (a) messaggio("ZMODEM: invio %s, la BBS ne ha gia' %lu byte", g_nome, a);
            else messaggio("ZMODEM: invio %s (%lu byte)", g_nome, g_tot);
        }
        riposiziona(a, 0);
        break;
    case ZACK:
        if (a > g_acked && a <= g_pos) {
            g_buoni += a - g_acked;
            g_acked = a;
            /* the line came back: the block grows again */
            if (g_blk < 1024 && g_buoni >= 16384) { g_blk *= 2; g_buoni = 0; }
        }
        if (g_i == I_ACK && a == g_pos) g_i = I_DATI;
        /* ! A ZACK SHORT OF OUR ZEOF: rz has up to there and waits for a ZDATA
         * header, ignoring a ZEOF at the wrong place without a ZRPOS - each
         * ZEOF we repeated reset its timeout, and both sat for a minute */
        if (g_i == I_EOF && a < g_pos) riposiziona(a, 1);
        break;
    case ZSKIP:
        if (g_i == I_RPOS || g_i == I_DATI || g_i == I_ACK || g_i == I_EOF) {
            messaggio("ZMODEM: la BBS non vuole %s: saltato", g_nome);
            dopo_file();
        }
        break;
    case ZCRC: {
        /* the receiver checks a file it has: our CRC of the first a bytes */
        unsigned char b[4096];
        unsigned int  c = 0xFFFFFFFFu;
        unsigned long fatti = 0;
        int n;

        if (g_sfd < 0) break;
        lseek(g_sfd, 0, SEEK_SET);
        while ((!a || fatti < a) && (n = (int)read(g_sfd, b, sizeof(b))) > 0) {
            int k;
            if (a && fatti + (unsigned long)n > a) n = (int)(a - fatti);
            for (k = 0; k < n; k++) c = crc32b(c, b[k]);
            fatti += (unsigned long)n;
        }
        manda_bin(ZCRC, ~c);
        break;
    }
    case ZNAK:
        /* our header broke on the way: say it again */
        if (g_i == I_RPOS) { g_coda_i--; chiudi_sfd(); prossimo_file(); }
        else if (g_i == I_EOF) manda_bin(ZEOF, g_pos);
        else if (g_i == I_FIN) manda_bin(ZFIN, 0);
        break;
    case ZFIN:
        if (g_i == I_FIN) {
            prot_dati((const unsigned char *)"OO", 2);
            fine(0);
        }
        break;
    case ZCAN:
    case ZABORT:
        fine("annullato dalla BBS");
        break;
    default:
        break;
    }
}

/* The BBS's rz asked (ZRINIT), or our menu did. 0 = nothing to send. */
static int invio_inizia(void)
{
    char r[600];

    if (!g_coda_n) {
        if (zm_chiedi(r, sizeof(r)) <= 0 || !accoda(r)) return 0;
    }
    g_modo = M_INVIA;
    g_coda_i = 0;
    g_mandati = 0;
    g_avvio_ms = g_byte_ms = uptime_ms();       /* the time spent answering is not the line's */
    g_ult_out = 0;
    g_sfd = -1;
    g_blk = 1024;
    g_ultsync = 0xFFFFFFFFul;
    g_stesso = 0;
    g_crcw = 0;
    return 1;
}

static void intestazione(const unsigned char *h)
{
    unsigned long a = arg_di(h);

    g_tentativi = 0;
    g_scarta = 0;
    g_spazz = 0;
    g_p = P_ZPAD;
    if (g_modo == M_INVIA) { invio_intestazione(h); return; }
    switch (h[0]) {
    case ZRQINIT:
        zm_inizia();
        break;
    case ZSINIT:
        if (h[4] & ESCCTL) g_ctl = 1;           /* TESCCTL: the sender escapes them */
        /* fall through */
    case ZFILE:
        g_dati_per = h[0];
        g_p = P_DATI; g_dn = 0; g_esc = 0;
        break;
    case ZDATA:
        if (g_fd < 0) { manda_hex(ZSKIP, 0); break; }
        if (a != g_pos) {
            /* ! data from somewhere else: say where we are, and ignore
             * everything up to the header that comes back with it */
            manda_hex(ZRPOS, g_pos);
            g_scarta = 1;
            break;
        }
        g_dati_per = ZDATA;
        g_p = P_DATI; g_dn = 0; g_esc = 0;
        break;
    case ZEOF:
        if (g_fd < 0) { manda_hex(ZRINIT, flag(CANFDX | CANOVIO | CANFC32)); break; }
        if (a != g_pos) {
            /* ! as rz: an old ZEOF may have left before our ZRPOS, and the
             * sender comes back by itself; if we asked nothing lately, ask */
            if (uptime_ms() - g_rpos_ms >= 2000) manda_hex(ZRPOS, g_pos);
            break;
        }
        zeof();
        zm_inizia();
        break;
    case ZFIN:
        manda_hex(ZFIN, 0);
        fine(0);
        g_attivo = 1;               /* only for the "OO": see zm_dati */
        g_p = P_FINE;
        g_fine_o = 0;
        break;
    case ZFREECNT: {
        struct statvfs v;
        unsigned long libero = 0;

        if (statvfs(g_cart[0] ? g_cart : ".", &v) == 0)
            libero = (v.f_frsize && v.f_bavail > 0xFFFFFFFFul / v.f_frsize) ? 0xFFFFFFFFul
                   : (unsigned long)(v.f_bavail * v.f_frsize);
        manda_hex(ZACK, libero);
        break;
    }
    case ZCOMMAND:
        /* never: a BBS does not run commands here */
        messaggio("ZMODEM: il server chiedeva di eseguire un comando: rifiutato");
        g_dati_per = -1;
        g_p = P_DATI; g_dn = 0; g_esc = 0;
        manda_hex(ZCOMPL, 1);
        break;
    case ZRINIT:
        if (g_modo == M_RICEVI) break;          /* an echo of ours */
        messaggio("");
        messaggio("ZMODEM: la BBS aspetta dei file da te");
        if (!invio_inizia()) {
            annulla_linea();
            fine("nessun file scelto");
            break;
        }
        g_i = I_RINIT;
        invio_parti(h);
        break;
    case ZCAN:
    case ZABORT:
        manda_hex(ZFIN, 0);
        fine("annullato dal server");
        break;
    case ZSKIP:
    case ZNAK:
    case ZACK:
    default:
        break;
    }
}

/* --- a data subpacket arrived ------------------------------------------------- */
static void sottopacchetto(int fe)
{
    if (g_scarta) return;
    switch (g_dati_per) {
    case ZSINIT:
        manda_hex(ZACK, 1);
        break;
    case ZFILE:
        zfile();
        break;
    case ZDATA:
        if (g_fd < 0) break;
        if (scrivi(g_d, g_dn) < 0) {
            messaggio("ZMODEM: scrittura fallita (%s)", strerror(errno));
            annulla_linea();
            fine("disco pieno o non scrivibile");
            return;
        }
        g_pos += g_dn;
        if (fe == ZCRCQ || fe == ZCRCW) manda_hex(ZACK, g_pos);
        if (g_o.zm_mostra && uptime_ms() - g_mostra_ms >= 500) mostra(0);
        break;
    default:
        break;
    }
}

static void crc_errato(void)
{
    if (g_dati_per == ZDATA) {
        /* ! garbage up to the next header, then from where we are */
        g_scarta = 1;
        g_p = P_ZPAD;
        manda_hex(ZRPOS, g_pos);
    } else {
        manda_hex(ZNAK, 0);
        g_p = P_ZPAD;
    }
}

/* --- bytes ------------------------------------------------------------------- */
static int esadecimale(unsigned char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* ZDLE decoding: <0 nothing yet, FRAME_E|x a frame end, else a byte. */
static int dle(unsigned char c)
{
    if (!g_esc) {
        if (c == ZDLE) { g_esc = 1; return -1; }
        if ((c & 0x7F) == 0x11 || (c & 0x7F) == 0x13) return -1;     /* XON, XOFF */
        /* ! with ESCCTL every control character of the data comes escaped:
         * a bare one is the line's (a telnet NUL after CR), as lrzsz's
         * zdlread throws them away */
        if (g_ctl && !(c & 0x60)) return -1;
        return c;
    }
    if ((c & 0x7F) == 0x11 || (c & 0x7F) == 0x13) return -1;         /* still escaping */
    if (g_ctl && !(c & 0x60)) return -1;
    g_esc = 0;
    if (c == ZDLE) { g_esc = 1; return -1; }      /* CANs: counted by the caller */
    if (c == ZCRCE || c == ZCRCG || c == ZCRCQ || c == ZCRCW) return 0x100 | c;
    if (c == ZRUB0) return 0x7F;
    if (c == ZRUB1) return 0xFF;
    if ((c & 0x60) == 0x40) return c ^ 0x40;
    return -2;                                    /* bad escape */
}

/* A header that failed its CRC. ! IN A FILE IT IS A ZRPOS, NOT A ZNAK: the
 * lost header may have been a ZDATA, and the data streaming after it is
 * read by nobody - lrzsz's rz does the same. While skipping a bad frame it
 * is no header at all: escaped data has "*" ZDLE "A" in it (a '*' and an
 * escaped 0x01), and the sender already has our ZRPOS. */
static void nak(void)
{
    g_p = P_ZPAD;
    if (g_scarta) return;
    if (g_fd >= 0) { manda_hex(ZRPOS, g_pos); g_scarta = 1; }
    else manda_hex(ZNAK, 0);
}

/* ! STREAMING WITH NOBODY READING: a ZDATA header that never arrived (or
 * our ZRPOS lost) leaves the sender sending subpackets we skip, until its
 * ZEOF - which we cannot take, at the wrong place - and then both sides
 * wait. rz counts the garbage too; one ZRPOS per 4 KB of it, a second at
 * most, as the sender may still be emptying its buffers. */
static void spazzatura(void)
{
    if (++g_spazz < 4096 || g_fd < 0) return;
    g_spazz = 0;
    if (uptime_ms() - g_rpos_ms < 1000) return;
    manda_hex(ZRPOS, g_pos);
    g_scarta = 1;
}

static void byte(unsigned char c)
{
    int v;

    if (c == ZDLE) {
        if (++g_can >= 5) {
            annulla_linea();
            fine("annullato dal server (CAN)");
            return;
        }
    } else g_can = 0;

    switch (g_p) {
    case P_ZPAD:
        if (c == ZPAD) g_p = P_ZDLE;
        else spazzatura();
        break;
    case P_ZDLE:
        if (c == ZDLE) g_p = P_TIPO;
        else if (c != ZPAD) g_p = P_ZPAD;
        break;
    case P_TIPO:
        g_hn = 0; g_esc = 0;
        if (c == ZHEX) { g_p = P_HEX; break; }
        if (c == ZBIN) { g_p = P_BIN; g_h32 = 0; g_hlen = 7; break; }
        if (c == ZBIN32) { g_p = P_BIN; g_h32 = 1; g_hlen = 9; break; }
        g_p = (c == ZPAD) ? P_ZDLE : P_ZPAD;
        break;
    case P_HEX: {
        int k = esadecimale(c);

        if (k < 0) { g_p = P_ZPAD; break; }
        if (g_hn & 1) g_hdr[g_hn / 2] = (unsigned char)(g_hdr[g_hn / 2] | k);
        else g_hdr[g_hn / 2] = (unsigned char)(k << 4);
        if (++g_hn == 14) {
            unsigned short cr = 0;
            unsigned int i;

            for (i = 0; i < 7; i++) cr = crc16(cr, g_hdr[i]);
            g_h32 = 0;
            if (cr) { nak(); break; }
            /* ! A HEX HEADER ENDS WITH CR LF (0x0D 0x8A from sz): before a
             * subpacket (ZSINIT, ZFILE as hex) they are not data. Found
             * with sz -e, whose ZSINIT never passed its CRC. */
            g_coda = 2;
            intestazione(g_hdr);
        }
        break;
    }
    case P_BIN:
        g_coda = 0;
        v = dle(c);
        if (v == -1) break;
        if (v < 0 || v > 0xFF) { g_p = P_ZPAD; break; }
        g_hdr[g_hn++] = (unsigned char)v;
        if (g_hn == g_hlen) {
            unsigned int i;

            if (g_h32) {
                unsigned int cr = 0xFFFFFFFFu;

                for (i = 0; i < 9; i++) cr = crc32b(cr, g_hdr[i]);
                if (cr != 0xDEBB20E3u) { nak(); break; }
            } else {
                unsigned short cr = 0;

                for (i = 0; i < 7; i++) cr = crc16(cr, g_hdr[i]);
                if (cr) { nak(); break; }
            }
            intestazione(g_hdr);
        }
        break;
    case P_DATI:
        if (g_coda && !g_esc && g_dn == 0) {
            if (g_coda == 2 && (c & 0x7F) == '\r') { g_coda = 1; break; }
            g_coda = 0;
            if ((c & 0x7F) == '\n') break;
        }
        v = dle(c);
        if (v == -1) break;
        if (v == -2) { crc_errato(); break; }
        if (v > 0xFF) {
            g_fine = (unsigned int)(v & 0xFF);
            g_cn = 0;
            g_p = P_CRC;
            break;
        }
        if (g_dn >= sizeof(g_d) - 8) { crc_errato(); break; }     /* too long: broken */
        g_d[g_dn++] = (unsigned char)v;
        break;
    case P_CRC:
        v = dle(c);
        if (v == -1) break;
        if (v < 0 || v > 0xFF) { crc_errato(); break; }
        g_c[g_cn++] = (unsigned char)v;
        if (g_cn == (g_h32 ? 4u : 2u)) {
            unsigned int i, ok;

            if (g_h32) {
                unsigned int cr = 0xFFFFFFFFu;

                for (i = 0; i < g_dn; i++) cr = crc32b(cr, g_d[i]);
                cr = crc32b(cr, (unsigned char)g_fine);
                for (i = 0; i < 4; i++) cr = crc32b(cr, g_c[i]);
                ok = (cr == 0xDEBB20E3u);
            } else {
                unsigned short cr = 0;

                for (i = 0; i < g_dn; i++) cr = crc16(cr, g_d[i]);
                cr = crc16(cr, (unsigned char)g_fine);
                cr = crc16(crc16(cr, g_c[0]), g_c[1]);
                ok = (cr == 0);
            }
            if (!ok) { crc_errato(); break; }
            sottopacchetto((int)g_fine);
            if (!g_attivo) return;
            if (g_fine == ZCRCG || g_fine == ZCRCQ) { g_p = P_DATI; g_dn = 0; }
            else if (g_p == P_CRC) g_p = P_ZPAD;      /* zfile may have moved it */
        }
        break;
    default:
        break;
    }
}

/* =============================================================================
 * From protocollo.c
 * ============================================================================= */
static void zm_inizia(void)
{
    unsigned int f = CANFDX | CANOVIO | CANFC32;

    if (g_modo != M_RICEVI) {
        g_modo = M_RICEVI;
        messaggio("");
        messaggio("ZMODEM: il server manda dei file, in %s (Ctrl+X per fermare)", g_cart);
    }
    /* ! WITHOUT BINARY THE LINE IS NOT 8-BIT CLEAN: a telnet server in NVT
     * mode sends CR as CR NUL and we drop the NUL; one that does not sends
     * a bare CR and we would drop a NUL of the file. Asking the sender to
     * escape every control character takes CR and NUL off the line. */
    if (!prot_binario_lui()) { f |= ESCCTL; g_ctl = 1; }
    manda_hex(ZRINIT, flag(f));
    g_p = P_ZPAD;
}

int zm_attivo(void)
{
    return xm_attivo() || (g_attivo && g_p != P_FINE);
}

/* Everything the server sends, after telnet: what is not ZMODEM goes to the
 * screen. */
void zm_dati(const unsigned char *d, unsigned int n)
{
    static const unsigned char INIZIO[5] = { ZPAD, ZPAD, ZDLE, ZHEX, '0' };
    unsigned int i, da = 0;

    if (xm_attivo()) { xm_dati(d, n); return; }      /* XMODEM/YMODEM from the menu */
    if (!g_o.zmodem) { schermo_dati(d, n); return; }
    for (i = 0; i < n; i++) {
        unsigned char c = d[i];

        if (g_attivo && g_p == P_FINE) {
            /* the sender's "OO", then the screen again */
            if (c == 'O' && g_fine_o < 2) {
                g_fine_o++;
                da = i + 1;
                if (g_fine_o == 2) { g_attivo = 0; g_p = P_SPENTO; }
                continue;
            }
            g_attivo = 0;
            g_p = P_SPENTO;
            da = i;
        }
        if (g_attivo) {
            g_ult = g_byte_ms = uptime_ms();
            byte(c);
            if (!g_attivo) da = i + 1;
            continue;
        }
        /* looking for "**" ZDLE "B0" */
        if (c == INIZIO[g_avvio]) g_avvio++;
        else g_avvio = (c == ZPAD) ? (g_avvio >= 2 ? 2 : 1) : 0;
        if (g_avvio == 5) {
            /* the screen gets what came before ("rz\r"), not the "**" */
            if (i + 1 >= da + 5) schermo_dati(d + da, i + 1 - 5 - da);
            g_avvio = 0;
            g_attivo = 1;
            g_file_n = g_saltati = 0;
            g_byte_tutti = 0;
            g_tentativi = 0;
            g_fd = -1;
            g_inizio_ms = g_ult = g_byte_ms = uptime_ms();
            g_cart[0] = 0;
            g_ctl = 0;
            g_avvio_ms = uptime_ms();
            cartella();
            /* "**" ZDLE "B0" eaten: the rest of the hex header follows */
            g_p = P_HEX;
            g_hn = 1;
            g_hdr[0] = 0;
            da = i + 1;
        }
    }
    if (!g_attivo && da < n) schermo_dati(d + da, n - da);
}

/* Once a second or so: a silent sender gets our last word again. */
void zm_tempo(void)
{
    unsigned int ora = uptime_ms();

    if (xm_attivo()) { xm_tempo(); return; }
    if (!g_attivo) return;
    if (g_p == P_FINE) {
        if (ora - g_ult >= 2000) { g_attivo = 0; g_p = P_SPENTO; }
        return;
    }
    if (g_modo == M_INVIA) {
        pompa();
        if (g_sfd >= 0 && g_o.zm_mostra && g_i == I_DATI && ora - g_mostra_ms >= 1000) mostra(0);
        if (ora - g_byte_ms >= 60000) {
            annulla_linea();
            fine("la BBS non risponde da un minuto");
            return;
        }
        /* ! 4 s, NOT rz's 10: a header of ours that noise broke (ZEOF, ZFILE,
         * ZFIN) is never answered, and both sides would sit out rz's timeout */
        if (g_i == I_DATI || ora - g_i_ms < (g_i == I_RINIT ? 10000u : 4000u)) return;
        g_i_ms = ora;
        /* an answer that did not come: the question again */
        if (g_i == I_RINIT) {
            if (ora - g_avvio_ms >= 25000) { fine("la BBS non ha avviato la ricezione"); return; }
            manda_hex(ZRQINIT, 0);
        } else if (g_i == I_RPOS) { g_coda_i--; chiudi_sfd(); prossimo_file(); }
        else if (g_i == I_ACK) riposiziona(g_acked, 1);     /* the frame again */
        else if (g_i == I_EOF && g_acked < g_pos && g_acked) riposiziona(g_acked, 1);
        else if (g_i == I_EOF) manda_bin(ZEOF, g_pos);
        else if (g_i == I_FIN) manda_bin(ZFIN, 0);
        return;
    }
    if (g_fd >= 0 && g_o.zm_mostra && ora - g_mostra_ms >= 1000) mostra(0);
    /* ! SILENCE IN THE MIDDLE OF A SUBPACKET: its frame end was hit by
     * noise, the sender waits for the ZACK of a ZCRCW that we never saw
     * end, and we wait for the rest of it. rz notices when the data passes
     * 1 KB; we take 8 KB, so: two seconds without a byte, and it is broken. */
    if ((g_p == P_DATI || g_p == P_CRC) && g_fd >= 0 && ora - g_ult >= 2000) {
        g_ult = ora;
        crc_errato();
        return;
    }
    /* in a file the sender is streaming: four seconds of silence is a ZRPOS
     * or a ZACK lost, not a slow line; before it, 10 s as rz */
    if (ora - g_ult < (g_fd >= 0 ? 4000u : 10000u)) return;
    g_ult = ora;
    g_tentativi++;
    if (ora - g_byte_ms >= 60000) {
        annulla_linea();
        fine("il server non risponde da un minuto");
        return;
    }
    if (g_fd >= 0) manda_hex(ZRPOS, g_pos);
    else if (g_ultimo_n) prot_dati(g_ultimo, g_ultimo_n);
}

/* The files of -invia: kept for the BBS's next ZRINIT. */
void zm_accoda(const char *file)
{
    accoda(file);
}

/* The menu's "invia": the files, then "rz\r" and ZRQINIT as sz does - a
 * Unix host starts its rz, a BBS already receiving answers ZRINIT. */
int zm_invia(const char *file)
{
    static const unsigned char rz[3] = { 'r', 'z', '\r' };

    if (g_attivo || xm_attivo()) return -1;
    g_coda_n = 0;
    if (!accoda(file)) return -1;
    if (!invio_inizia()) return -1;
    g_attivo = 1;
    g_p = P_ZPAD;
    g_i = I_RINIT;
    g_ctl = 0;
    g_inizio_ms = g_ult = g_byte_ms = g_i_ms = g_avvio_ms = uptime_ms();
    prot_dati(rz, sizeof(rz));
    manda_hex(ZRQINIT, 0);
    return 0;
}

/* The main loop polls without waiting while subpackets can go. */
int zm_vuole_mandare(void)
{
    if (xm_attivo()) return xm_vuole_mandare();
    return g_attivo && g_modo == M_INVIA && g_i == I_DATI && g_pos - g_acked < (g_rxbuf ? g_rxbuf : FINESTRA);
}

/* A key during a transfer: Ctrl+X, Ctrl+C, Esc stop it, the rest is lost. */
void zm_tasto(unsigned char c)
{
    if (xm_attivo()) { xm_tasto(c); return; }
    if (c != 0x18 && c != 0x03 && c != 0x1B) return;
    annulla_linea();
    fine("fermato da te");
}
