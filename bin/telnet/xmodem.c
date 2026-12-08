/* =============================================================================
 * bin/telnet/xmodem.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * XMODEM AND YMODEM, BOTH WAYS (voce 167, 8 December 2026: what ZMODEM
 * left out - the BBSes that know only these, and the old file areas).
 *
 * Neither starts by itself as ZMODEM does: the user picks the protocol on
 * the BBS, then tells the client from the menu (Ctrl+]):
 *
 *   xscarica NOME      XMODEM, CRC-16 asked ('C'), checksum after three
 *                      unanswered tries (Christensen's 1977 receivers);
 *                      128 and 1024 byte blocks both taken, so XMODEM-1K
 *                      too. XMODEM has no name and no size: the file keeps
 *                      the sender's SUB padding of the last block.
 *   yscarica [g]       YMODEM batch: name, size and date in block 0, the
 *                      padding cut at the size; "g" = YMODEM-G, no ACKs
 *                      (on TCP the line never loses a byte, and waiting an
 *                      ACK per KB is what made YMODEM slow).
 *   xinvia [1k] FILE   XMODEM send (128 bytes, 1K with "1k").
 *   yinvia FILE...     YMODEM batch send, 1K blocks.
 *
 * Downloads go where ZMODEM's go (-scarica, ~/scaricati), to NOME.parziale
 * first, renamed at the end, and taken away if the transfer breaks: neither
 * protocol can resume. Names made safe as ZMODEM's (zm_pulisci).
 *
 * ! NEITHER ESCAPES ANYTHING: the line must be 8-bit clean. BINARY is asked
 * both ways when the server speaks telnet; without it, CR goes out as CR NUL
 * (the NVT's rule, the server takes the NUL away) and a CR NUL coming in is
 * a CR (protocollo.c). An IAC is doubled going out and undoubled coming in.
 * ============================================================================= */
#include "telnet.h"
#include <utime.h>

#define SOH  0x01
#define STX  0x02
#define EOT  0x04
#define ACK  0x06
#define NAK  0x15
#define CAN  0x18
#define SUB  0x1A

#define PROVE_MAX 10                       /* errors on one block, as everyone */
#define CODA_MAX  32

/* what we are doing */
#define X_NO      0
#define X_RICEVI  1
#define X_INVIA   2

/* receiver */
#define R_BLOCCO  0                        /* SOH, STX, EOT or CAN */
#define R_NUM     1
#define R_INV     2
#define R_DATI    3
#define R_CTL     4                        /* CRC or checksum */
#define R_SCARTA  5                        /* garbage until the line is quiet */

/* sender */
#define S_INIZIO  0                        /* waiting 'C', NAK or 'G' for a file */
#define S_ACK     1                        /* a block went, its ACK */
#define S_EOT     2
#define S_DATI    3                        /* YMODEM: block 0 acknowledged, 'C' for the data */
#define S_FINE0   4                        /* the empty block 0 went */

static int           x_modo = X_NO;
static int           x_tipo;               /* XM_X, XM_Y, XM_G */
static int           x_crc;                /* CRC-16, else the checksum */
static unsigned char x_st;
static unsigned int  x_ult;                /* the last byte that came */
static unsigned int  x_avvio_ms, x_inizio_ms, x_mostra_ms, x_chiesto_ms;
static unsigned int  x_prove, x_errori, x_can;
static unsigned int  x_file_n;
static unsigned long x_byte_tutti;

/* the file */
static int           x_fd = -1;
static unsigned long x_pos, x_tot, x_mtime;
static char          x_nome[128], x_def[400], x_part[400];

/* the block */
static unsigned char x_blk[1024 + 8];
static unsigned int  x_n, x_k;             /* its size, bytes in */
static unsigned char x_num, x_atteso;
static int           x_blocco0;            /* YMODEM: the next block is a header */
static int           x_visto;              /* a block came: no more screen bytes */

/* sending */
static char          x_coda[CODA_MAX][200];
static unsigned int  x_coda_n, x_coda_i;
static int           x_k1;                 /* 1K blocks */
static unsigned char x_out[1024 + 8];
static unsigned int  x_out_n;              /* the last block, for a NAK */
static unsigned int  x_mandati;

static const char *x_nomeproto(void)
{
    return x_tipo == XM_G ? "YMODEM-G" : x_tipo == XM_Y ? "YMODEM" : x_k1 ? "XMODEM-1K" : "XMODEM";
}

/* --- the line -------------------------------------------------------------- */
static unsigned short crc16(unsigned short c, unsigned char b)
{
    int i;

    c ^= (unsigned short)(b << 8);
    for (i = 0; i < 8; i++) c = (c & 0x8000) ? (unsigned short)((c << 1) ^ 0x1021) : (unsigned short)(c << 1);
    return c;
}

/* ! NVT: WITHOUT BINARY FROM US a CR must be followed by NUL (or LF), and
 * the server drops that NUL. A bare CR then a byte of the file is ambiguous:
 * a server may eat the byte. */
static void manda(const unsigned char *d, unsigned int n)
{
    unsigned char m[2 * sizeof(x_out)];
    unsigned int  i, t = 0;
    int nvt = prot_telnet() && !prot_binario_noi();

    for (i = 0; i < n; i++) {
        m[t++] = d[i];
        if (nvt && d[i] == '\r') m[t++] = 0;
    }
    prot_dati(m, t);
}

static void manda1(unsigned char c) { manda(&c, 1); }

static void annulla(void)
{
    static const unsigned char can[16] = {
        CAN, CAN, CAN, CAN, CAN, CAN, CAN, CAN, 8, 8, 8, 8, 8, 8, 8, 8
    };
    prot_dati(can, sizeof(can));
}

/* --- the screen ------------------------------------------------------------ */
static void mostra(int alla_fine)
{
    char a[32], b[32], v[32], r[200];
    unsigned int ms = uptime_ms() - x_inizio_ms;
    /* ! no 64-bit division: libgcc is not linked at 32 bit (__udivdi3) */
    unsigned long al_s = !ms ? 0 : x_pos < 4000000ul ? x_pos * 1000ul / ms : x_pos / ms * 1000ul;
    int n;

    if (!g_o.zm_mostra) return;
    zm_kb(a, sizeof(a), x_pos);
    zm_kb(b, sizeof(b), x_tot);
    zm_kb(v, sizeof(v), al_s);
    if (x_tot)
        n = snprintf(r, sizeof(r), "\r  %-.40s  %s di %s (%u%%)  %s/s   ", x_nome, a, b,
                     (unsigned int)(x_tot < 40000000ul ? x_pos * 100ul / x_tot : x_pos / (x_tot / 100ul)), v);
    else
        n = snprintf(r, sizeof(r), "\r  %-.40s  %s  %s/s   ", x_nome, a, v);
    if (n < 0) return;
    if (n >= (int)sizeof(r)) n = (int)sizeof(r) - 1;
    schermo_tutto();
    if (write(1, r, (unsigned int)n) < 0) { }
    if (alla_fine && write(1, "\r\n", 2) < 0) { }
    x_mostra_ms = uptime_ms();
}

/* --- the end --------------------------------------------------------------- */
static void chiudi_ricevuto(int buono)
{
    struct utimbuf u;
    char t[32];

    if (x_fd < 0) return;
    /* YMODEM knows the size: the SUB padding of the last block goes */
    if (buono && x_tot) ftruncate(x_fd, (long)x_tot);
    close(x_fd);
    x_fd = -1;
    if (x_inizio_ms) mostra(1);
    if (!buono) {
        /* ! neither protocol can resume: a half file would only mislead */
        unlink(x_part);
        messaggio("%s: %s non finito, tolto", x_nomeproto(), x_nome);
        return;
    }
    if (rename(x_part, x_def) != 0) {
        messaggio("%s: non posso rinominare %s in %s (%s)", x_nomeproto(), x_part, x_def, strerror(errno));
        return;
    }
    if (x_mtime) {
        u.actime = (long)x_mtime;
        u.modtime = (long)x_mtime;
        utime(x_def, &u);
    }
    zm_kb(t, sizeof(t), x_tot ? x_tot : x_pos);
    messaggio("%s: %s scaricato (%s)", x_nomeproto(), x_def, t);
    x_file_n++;
    x_byte_tutti += x_pos;
}

static void fine(const char *perche)
{
    unsigned int s = (uptime_ms() - x_avvio_ms) / 1000u;

    if (x_modo == X_RICEVI) {
        chiudi_ricevuto(0);
        if (perche) messaggio("%s interrotto: %s (%u file scaricat%s)", x_nomeproto(), perche,
                              x_file_n, x_file_n == 1 ? "o" : "i");
        else messaggio("%s finito: %u file scaricat%s in %u s.", x_nomeproto(), x_file_n,
                       x_file_n == 1 ? "o" : "i", s);
    } else {
        if (x_fd >= 0) {
            if (perche) mostra(1);
            close(x_fd);
            x_fd = -1;
        }
        if (perche) messaggio("%s interrotto: %s (%u file mandat%s)", x_nomeproto(), perche,
                              x_mandati, x_mandati == 1 ? "o" : "i");
        else messaggio("%s finito: %u file mandat%s in %u s.", x_nomeproto(), x_mandati,
                       x_mandati == 1 ? "o" : "i", s);
    }
    x_modo = X_NO;
    x_coda_n = x_coda_i = 0;
}

/* ===========================================================================
 * RECEIVING
 * =========================================================================== */
static void chiedi(void)
{
    /* 'G' for YMODEM-G, 'C' for CRC, NAK for the checksum */
    manda1(x_tipo == XM_G ? 'G' : x_crc ? 'C' : NAK);
    x_chiesto_ms = uptime_ms();
}

static int apri_ricevuto(const char *nome)
{
    const char *cart = zm_cartella();
    unsigned long d = 0;
    unsigned int i;
    struct stat st;

    zm_pulisci(nome, x_nome, sizeof(x_nome));
    snprintf(x_def, sizeof(x_def), "%s/%s", cart, x_nome);
    if (stat(x_def, &st) == 0) d = 1;
    for (i = 1; d && i < 1000; i++) {
        snprintf(x_def, sizeof(x_def), "%s/%s.%u", cart, x_nome, i);
        d = stat(x_def, &st) == 0;
    }
    snprintf(x_part, sizeof(x_part), "%s/%s.parziale", cart, x_nome);
    x_fd = open(x_part, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (x_fd < 0) {
        messaggio("%s: non posso scrivere %s (%s)", x_nomeproto(), x_part, strerror(errno));
        return -1;
    }
    x_pos = 0;
    x_inizio_ms = x_mostra_ms = uptime_ms();
    {
        char t[32];

        zm_kb(t, sizeof(t), x_tot);
        messaggio("%s: %s (%s) in %s", x_nomeproto(), x_nome, x_tot ? t : "misura ignota", cart);
    }
    return 0;
}

/* after an error or a silence: 'C' while no data block came (a NAK would
 * turn the sender to the checksum), else NAK */
static void di_nuovo(void)
{
    if (x_blocco0 || x_atteso == 1) chiedi();
    else manda1(NAK);
    x_chiesto_ms = uptime_ms();
}

static void errore(void)
{
    if (++x_errori > PROVE_MAX) {
        annulla();
        fine("troppi errori sulla linea");
        return;
    }
    if (x_tipo == XM_G) {
        /* ! YMODEM-G HAS NO WAY BACK: the sender never stops to listen */
        annulla();
        fine("un blocco rovinato (YMODEM-G non ripete: prova yscarica senza g)");
        return;
    }
    x_st = R_SCARTA;
}

/* block 0: "name\0size mtime mode ...", an empty name = no more files */
static void blocco0(void)
{
    const char *info;
    char *e;

    x_blk[x_n] = 0;
    if (!x_blk[0]) {
        manda1(ACK);
        fine(0);
        return;
    }
    info = (const char *)x_blk + strlen((const char *)x_blk) + 1;
    x_tot = x_mtime = 0;
    if (info < (const char *)x_blk + x_n && *info) {
        x_tot = strtoul(info, &e, 10);
        if (e && *e == ' ') x_mtime = strtoul(e + 1, 0, 8);
    }
    if (apri_ricevuto((const char *)x_blk) < 0) {
        annulla();
        fine("non posso scrivere il file");
        return;
    }
    x_blocco0 = 0;
    x_atteso = 1;
    manda1(ACK);
    chiedi();                                   /* and now the data */
}

static void blocco_buono(void)
{
    unsigned int n = x_n;

    if (x_blocco0) {
        if (x_num != 0) {                       /* data of a file we never saw */
            annulla();
            fine("la BBS non manda il blocco 0 di YMODEM (e' XMODEM?)");
            return;
        }
        blocco0();
        return;
    }
    if (x_num == (unsigned char)(x_atteso - 1)) {   /* our ACK was lost: again */
        if (x_tipo != XM_G) manda1(ACK);
        /* block 0 again: our 'C' after it went too - a NAK would start
         * the data with the checksum */
        if (x_num == 0 && x_tipo != XM_X) chiedi();
        return;
    }
    if (x_num != x_atteso) {
        annulla();
        fine("blocchi fuori ordine");
        return;
    }
    if (x_fd < 0 && apri_ricevuto(x_nome) < 0) {    /* XMODEM: the first block */
        annulla();
        fine("non posso scrivere il file");
        return;
    }
    if (x_tot && x_pos + n > x_tot) n = x_pos < x_tot ? (unsigned int)(x_tot - x_pos) : 0;
    if (n && write(x_fd, x_blk, n) != (int)n) {
        annulla();
        fine("errore scrivendo il file");
        return;
    }
    x_pos += n;
    x_atteso++;
    x_errori = 0;
    if (x_tipo != XM_G) manda1(ACK);
    if (uptime_ms() - x_mostra_ms >= 1000) mostra(0);
}

static void ricevi(unsigned char c)
{
    switch (x_st) {
    case R_SCARTA:
        return;                                 /* xm_tempo: quiet, then NAK */
    case R_BLOCCO:
        if (c == SOH || c == STX) {
            x_n = c == SOH ? 128 : 1024;
            x_k = 0;
            x_st = R_NUM;
            x_visto = 1;
            x_can = 0;
            return;
        }
        if (c == EOT) {
            x_visto = 1;
            if (x_blocco0) return;              /* noise */
            manda1(ACK);
            chiudi_ricevuto(1);
            if (x_tipo == XM_X) { fine(0); return; }
            x_blocco0 = 1;                      /* the next file's header */
            x_atteso = 0;
            x_tot = x_mtime = 0;
            chiedi();
            return;
        }
        if (c == CAN) {
            if (++x_can >= 2) fine("annullato dal server (CAN)");
            return;
        }
        x_can = 0;
        /* ! A BLOCK WHOSE SOH WAS BROKEN: the rest is garbage, and the
         * sender waits for our answer - ignoring it cost 10 s each time */
        if (x_visto && x_tipo != XM_G) x_st = R_SCARTA;
        return;
    case R_NUM:
        x_num = c;
        x_st = R_INV;
        return;
    case R_INV:
        if ((unsigned char)(x_num + c) != 0xFF) { errore(); return; }
        x_st = R_DATI;
        return;
    case R_DATI:
        x_blk[x_k++] = c;
        if (x_k == x_n) { x_st = R_CTL; x_k = 0; }
        return;
    case R_CTL:
        x_blk[x_n + x_k++] = c;
        if (x_k < (x_crc ? 2u : 1u)) return;
        {
            unsigned int i;
            int buono;

            if (x_crc) {
                unsigned short v = 0;

                for (i = 0; i < x_n; i++) v = crc16(v, x_blk[i]);
                buono = v == (unsigned short)((x_blk[x_n] << 8) | x_blk[x_n + 1]);
            } else {
                unsigned char v = 0;

                for (i = 0; i < x_n; i++) v = (unsigned char)(v + x_blk[i]);
                buono = v == x_blk[x_n];
            }
            x_st = R_BLOCCO;
            if (!buono) { errore(); return; }
            blocco_buono();
        }
        return;
    }
}

int xm_scarica(int tipo, const char *nome)
{
    if (xm_attivo() || zm_attivo()) return -1;
    if (tipo == XM_X && (!nome || !*nome)) return -1;
    x_modo = X_RICEVI;
    x_tipo = tipo;
    x_k1 = 0;
    x_crc = 1;
    x_st = R_BLOCCO;
    x_prove = x_errori = x_can = x_file_n = 0;
    x_byte_tutti = 0;
    x_fd = -1;
    x_tot = x_mtime = x_pos = 0;
    x_inizio_ms = 0;
    x_visto = 0;
    x_blocco0 = tipo != XM_X;
    x_atteso = x_blocco0 ? 0 : 1;
    if (tipo == XM_X) zm_pulisci(nome, x_nome, sizeof(x_nome));
    if (prot_telnet()) prot_binario(1);
    x_avvio_ms = x_ult = uptime_ms();
    messaggio("%s: ricevo in %s (Ctrl+X per fermare)", x_nomeproto(), zm_cartella());
    chiedi();
    x_prove = 1;
    return 0;
}

/* ===========================================================================
 * SENDING
 * =========================================================================== */
static void blocco(unsigned char num, const unsigned char *d, unsigned int n, unsigned int dim)
{
    unsigned int i;

    x_out[0] = dim == 1024 ? STX : SOH;
    x_out[1] = num;
    x_out[2] = (unsigned char)~num;
    memcpy(x_out + 3, d, n);
    memset(x_out + 3 + n, SUB, dim - n);
    x_out_n = 3 + dim;
    if (x_crc) {
        unsigned short v = 0;

        for (i = 0; i < dim; i++) v = crc16(v, x_out[3 + i]);
        x_out[x_out_n++] = (unsigned char)(v >> 8);
        x_out[x_out_n++] = (unsigned char)v;
    } else {
        unsigned char v = 0;

        for (i = 0; i < dim; i++) v = (unsigned char)(v + x_out[3 + i]);
        x_out[x_out_n++] = v;
    }
    manda(x_out, x_out_n);
    x_chiesto_ms = uptime_ms();
    x_prove = 0;
}

static void ripeti(void)
{
    manda(x_out, x_out_n);
    x_chiesto_ms = uptime_ms();
}

/* the next data block, or EOT */
static void prossimo_blocco(void)
{
    unsigned char d[1024];
    unsigned int dim = x_k1 ? 1024 : 128;
    int r;

    /* ! the last piece in a 128 block when it fits, as sz: less padding */
    if (dim == 1024 && x_tot - x_pos <= 896) dim = 128;
    r = (int)read(x_fd, d, dim);
    if (r <= 0) {
        x_out[0] = EOT;
        x_out_n = 1;
        manda(x_out, 1);
        x_st = S_EOT;
        x_chiesto_ms = uptime_ms();
        x_prove = 0;
        return;
    }
    x_num = (unsigned char)(x_num + 1);
    blocco(x_num, d, (unsigned int)r, dim);
    x_k = (unsigned int)r;                  /* what this block carries */
    x_st = S_ACK;
}

/* opens the next file of the queue; 0 = none left */
static int prossimo_file(void)
{
    while (x_coda_i < x_coda_n) {
        const char *p = x_coda[x_coda_i++];
        struct stat st;

        if (stat(p, &st) != 0 || !S_ISREG(st.st_mode)) {
            messaggio("%s: %s non e' un file che si possa mandare: saltato", x_nomeproto(), p);
            continue;
        }
        x_fd = open(p, O_RDONLY);
        if (x_fd < 0) {
            messaggio("%s: non posso leggere %s (%s): saltato", x_nomeproto(), p, strerror(errno));
            continue;
        }
        x_tot = (unsigned long)st.st_size;
        x_mtime = (unsigned long)st.st_mtime;
        x_pos = 0;
        {
            const char *b = strrchr(p, '/');

            snprintf(x_nome, sizeof(x_nome), "%s", b ? b + 1 : p);
        }
        x_k = (unsigned int)st.st_mode;     /* for block 0 */
        return 1;
    }
    return 0;
}

/* YMODEM's block 0 for the open file, or the empty one */
static void manda_blocco0(int vuoto)
{
    unsigned char d[1024];
    unsigned int n = 0, dim = 128, k, resto = 0;
    unsigned long byte_resto = 0;

    memset(d, 0, sizeof(d));
    if (!vuoto) {
        struct stat st;

        for (k = x_coda_i; k < x_coda_n; k++)
            if (stat(x_coda[k], &st) == 0 && S_ISREG(st.st_mode)) { resto++; byte_resto += (unsigned long)st.st_size; }
        n = (unsigned int)snprintf((char *)d, 200, "%s", x_nome) + 1;
        n += (unsigned int)snprintf((char *)d + n, sizeof(d) - n, "%lu %lo %o 0 %u %lu",
                                    x_tot, x_mtime, (x_k & 07777) | 0100000, resto + 1, x_tot + byte_resto);
        if (n > 128) dim = 1024;
    }
    x_num = 0;
    blocco(0, d, dim, dim);                     /* zeros after the text */
    x_st = vuoto ? S_FINE0 : S_ACK;
    x_blocco0 = !vuoto;
}

static void inizia_file(void)
{
    char t[32];

    zm_kb(t, sizeof(t), x_tot);
    messaggio("%s: invio %s (%s)", x_nomeproto(), x_nome, t);
    x_inizio_ms = x_mostra_ms = uptime_ms();
}

static void invia(unsigned char c)
{
    if (c == CAN) {
        if (++x_can >= 2) fine("annullato dal server (CAN)");
        return;
    }
    x_can = 0;
    switch (x_st) {
    case S_INIZIO:
        if (c != 'C' && c != NAK && c != 'G') return;
        /* YMODEM-G is for receiving only: sending would stream blind */
        if (c == 'G') {
            annulla();
            fine("la BBS vuole YMODEM-G, che qui manda solo in ricezione");
            return;
        }
        x_crc = c == 'C';
        x_visto = 1;
        if (x_tipo == XM_X) {
            x_num = 0;
            inizia_file();
            prossimo_blocco();
            return;
        }
        if (x_fd < 0 && !prossimo_file()) { manda_blocco0(1); return; }
        inizia_file();
        manda_blocco0(0);
        return;
    case S_DATI:
        if (c != 'C' && c != NAK) return;
        x_crc = c == 'C';
        x_num = 0;
        prossimo_blocco();
        return;
    case S_ACK:
        if (c == ACK) {
            if (x_blocco0) { x_blocco0 = 0; x_st = S_DATI; x_chiesto_ms = uptime_ms(); return; }
            x_pos += x_k;
            if (uptime_ms() - x_mostra_ms >= 1000) mostra(0);
            prossimo_blocco();
            return;
        }
        /* NAK, and a 'C' that crossed our first block */
        if (c == NAK || (c == 'C' && x_num <= 1)) {
            if (++x_prove > PROVE_MAX) { annulla(); fine("la BBS rifiuta sempre lo stesso blocco"); return; }
            ripeti();
        }
        return;
    case S_EOT:
        if (c == ACK) {
            mostra(1);
            close(x_fd);
            x_fd = -1;
            x_mandati++;
            messaggio("%s: %s mandato", x_nomeproto(), x_nome);
            if (x_tipo == XM_X) { fine(0); return; }
            x_st = S_INIZIO;                    /* the 'C' for the next block 0 */
            x_chiesto_ms = uptime_ms();
            return;
        }
        if (c == NAK) {
            if (++x_prove > PROVE_MAX) { annulla(); fine("la BBS non conferma la fine del file"); return; }
            ripeti();
        }
        return;
    case S_FINE0:
        if (c == ACK) fine(0);
        return;
    }
}

int xm_invia(int tipo, int k1, const char *s)
{
    if (xm_attivo() || zm_attivo() || tipo == XM_G) return -1;
    x_coda_n = x_coda_i = 0;
    while (*s && x_coda_n < CODA_MAX) {
        char *o = x_coda[x_coda_n];
        unsigned int k = 0;
        int virg = 0;

        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        if (*s == '"') { virg = 1; s++; }
        while (*s && (virg ? *s != '"' : (*s != ' ' && *s != '\t'))) {
            if (k < sizeof(x_coda[0]) - 1) o[k++] = *s;
            s++;
        }
        if (virg && *s == '"') s++;
        o[k] = 0;
        if (k) x_coda_n++;
    }
    if (!x_coda_n) return -1;
    if (tipo == XM_X && x_coda_n > 1) {
        messaggio("XMODEM manda un file solo: per piu' file yinvia");
        return -1;
    }
    x_modo = X_INVIA;
    x_tipo = tipo;
    x_k1 = tipo == XM_Y ? 1 : k1;
    x_crc = 1;
    x_fd = -1;
    x_mandati = 0;
    x_prove = x_errori = x_can = 0;
    x_blocco0 = 0;
    x_visto = 0;
    if (tipo == XM_X && !prossimo_file()) { x_modo = X_NO; return -1; }
    x_st = S_INIZIO;
    if (prot_telnet()) prot_binario(1);
    x_avvio_ms = x_ult = x_chiesto_ms = uptime_ms();
    messaggio("%s: aspetto che la BBS cominci a ricevere (Ctrl+X per fermare)", x_nomeproto());
    return 0;
}

/* ===========================================================================
 * From zmodem.c
 * =========================================================================== */
int xm_attivo(void) { return x_modo != X_NO; }

int xm_vuole_mandare(void) { return 0; }

void xm_dati(const unsigned char *d, unsigned int n)
{
    unsigned int i;

    for (i = 0; i < n && x_modo != X_NO; i++) {
        x_ult = uptime_ms();
        /* before the first block the BBS may still write ("start your
         * transfer now"): the screen gets it */
        if (x_modo == X_RICEVI) {
            if (!x_visto && d[i] != SOH && d[i] != STX && d[i] != EOT && d[i] != CAN) {
                schermo_dati(d + i, 1);
                continue;
            }
            ricevi(d[i]);
        } else {
            if (!x_visto && d[i] != 'C' && d[i] != NAK && d[i] != 'G' && d[i] != CAN) {
                schermo_dati(d + i, 1);
                continue;
            }
            invia(d[i]);
        }
    }
    /* what comes after the end goes to the screen */
    if (i < n) schermo_dati(d + i, n - i);
}

void xm_tempo(void)
{
    unsigned int ora = uptime_ms();

    if (x_modo == X_NO) return;
    if (x_inizio_ms && x_fd >= 0 && ora - x_mostra_ms >= 1000) mostra(0);
    if (ora - x_ult >= 60000 && ora - x_avvio_ms >= 60000) {
        annulla();
        fine(x_modo == X_RICEVI ? "il server non manda niente da un minuto" : "la BBS non risponde da un minuto");
        return;
    }
    if (x_modo == X_RICEVI) {
        /* the rest of a broken block: half a quiet second, then NAK. The
         * sender stops after a block for our answer, so the quiet comes */
        if (x_st == R_SCARTA) {
            if (ora - x_ult < 500) return;
            x_st = R_BLOCCO;
            di_nuovo();
            return;
        }
        /* silence inside a block: it is broken */
        if (x_st != R_BLOCCO) {
            if (ora - x_ult >= 1000) { x_ult = ora; errore(); }
            return;
        }
        /* nothing yet: 'C' every 3 s; XMODEM falls back to the checksum
         * after three, as the receivers of 1977 cannot do CRC */
        if (!x_visto) {
            if (ora - x_chiesto_ms < 3000) return;
            if (++x_prove > 20) { annulla(); fine("la BBS non ha cominciato a mandare"); return; }
            if (x_tipo == XM_X && x_prove == 4) x_crc = 0;
            chiedi();
            return;
        }
        if (ora - x_ult < 10000 || ora - x_chiesto_ms < 10000) return;
        if (++x_errori > PROVE_MAX) { annulla(); fine("il server non risponde"); return; }
        if (x_tipo == XM_G && !x_blocco0) { annulla(); fine("il server si e' fermato a meta' file"); return; }
        di_nuovo();
        return;
    }
    /* sending: the block again after 10 s without an answer */
    if (x_st == S_INIZIO || x_st == S_DATI) {
        if (ora - x_chiesto_ms >= 60000) {
            annulla();
            fine(x_visto ? "la BBS non chiede il file dopo" : "la BBS non ha cominciato a ricevere");
        }
        return;
    }
    if (ora - x_chiesto_ms < 10000) return;
    if (++x_prove > PROVE_MAX) { annulla(); fine("la BBS non risponde"); return; }
    ripeti();
}

/* Ctrl+X, Ctrl+C, Esc */
void xm_tasto(unsigned char c)
{
    if (c != 0x18 && c != 0x03 && c != 0x1B) return;
    annulla();
    fine("fermato da te");
}
