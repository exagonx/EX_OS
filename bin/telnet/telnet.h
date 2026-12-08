/* =============================================================================
 * bin/telnet/telnet.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * The pieces of /bin/telnet (voce 167, 7 December 2026):
 *
 *     telnet.c      options, address book, cache, the loop, the Ctrl+] menu
 *     protocollo.c  the telnet protocol: options (RFC 1143), subnegotiation
 *     schermo.c     what reaches the screen: code pages, ANSI, BBS rules,
 *                   the answer to ESC[6n, the baud pacing, the capture
 *     zmodem.c      ZMODEM downloads from the BBSes, by themselves
 *     cifrato.c     TLS over the socket (lib/extls), trusted certificates,
 *                   session tickets kept on disk
 * ============================================================================= */
#ifndef TELNET_H
#define TELNET_H

#include "libc.h"

#define CS_AUTO   0          /* decided at the first byte above 127 */
#define CS_CP437  1
#define CS_UTF8   2

#define ECO_AUTO  0          /* as the server says (WILL ECHO) */
#define ECO_SI    1
#define ECO_NO    2

typedef struct {
    int      tls;            /* telnets: TLS from the first byte */
    int      bbs;            /* the ANSI.SYS rules of the BBSes */
    int      cs_remoto;      /* CS_*: the server's code page */
    int      cs_locale;      /* CS_CP437 or CS_UTF8: our terminal's */
    int      binario;        /* ask BINARY both ways */
    int      negozia;        /* offer our options first (port 23, 992, -bbs) */
    int      bs;             /* what Backspace sends: 0x08 or 0x7F */
    int      invio;          /* 0 CR LF, 1 CR NUL, -1 as the server (CR NUL if it negotiates) */
    int      fuga;           /* the escape key, -1 = none */
    int      eco;            /* ECO_* */
    unsigned baud;           /* 0 = as fast as it comes */
    unsigned keepalive_s;    /* IAC NOP after this much silence, 0 = never */
    unsigned attesa_s;       /* without a terminal: silence before leaving */
    int      quieto;
    char     termtipo[40];   /* the first terminal type offered */
    char     utente[64];     /* NEW-ENVIRON USER, "" = not offered */
    char     log[160];       /* capture file */
    char     ca[160];        /* a PEM file of CAs to trust too */
    char     impronta[72];   /* a certificate's SHA-256 accepted here */
    int      zmodem;         /* downloads taken by themselves (-nozmodem: no) */
    int      zm_mostra;      /* the progress line (a terminal) */
    char     scarica[200];   /* where they go, "" = ~/scaricati */
    char     invia[600];     /* files for the BBS's rz (-invia), "" = asked */
} Opzioni;

extern Opzioni g_o;
extern unsigned long g_byte_dentro, g_byte_fuori;

/* telnet.c: raw bytes to the server (through TLS if on). <0: the line is dead */
int  rete_manda(const unsigned char *d, unsigned int n);
void messaggio(const char *fmt, ...);      /* a line of ours, on the screen */

/* protocollo.c */
void prot_inizio(void);
void prot_ricevi(const unsigned char *d, unsigned int n);
int  prot_dati(const unsigned char *d, unsigned int n);   /* IAC doubled */
int  prot_comando(unsigned char c);
void prot_misura(int righe, int colonne);
void prot_binario(int si);
int  prot_eco_remoto(void);
int  prot_binario_noi(void);
int  prot_modo_riga(void);
void prot_stato(void);
int  prot_morto(void);                     /* a send failed */
int  prot_telnet(void);                    /* the server spoke telnet (an IAC) */
int  prot_binario_lui(void);               /* the server sends BINARY */

#define T_IAC    255
#define T_DONT   254
#define T_DO     253
#define T_WONT   252
#define T_WILL   251
#define T_SB     250
#define T_GA     249
#define T_EL     248
#define T_EC     247
#define T_AYT    246
#define T_AO     245
#define T_IP     244
#define T_BRK    243
#define T_DM     242
#define T_NOP    241
#define T_SE     240
#define T_EOR    239
#define T_ABORT  238
#define T_SUSP   237
#define T_EOF    236

/* schermo.c */
void schermo_inizio(int righe, int colonne);
void schermo_misura(int righe, int colonne);
void schermo_dati(const unsigned char *d, unsigned int n);
void schermo_svuota(void);
unsigned int schermo_attesa_ms(void);      /* to the next paced piece */
int  schermo_pieno(void);                  /* stop reading the network */
void schermo_tutto(void);                  /* everything out, pacing or not */
void schermo_fine(void);                   /* and the colours put back */
int  schermo_log(const char *file);        /* "" closes */
const char *schermo_cs_nome(void);
int  schermo_cs_remoto(void);
unsigned int schermo_tasti(const unsigned char *in, unsigned int n,
                           unsigned char *out, unsigned int max);

/* zmodem.c: what the server sends, after telnet; the screen gets the rest */
void zm_dati(const unsigned char *d, unsigned int n);
int  zm_attivo(void);
void zm_tempo(void);                       /* timeouts, the progress line */
void zm_tasto(unsigned char c);            /* Ctrl+X, Ctrl+C, Esc stop it */
void zm_accoda(const char *file);          /* -invia: for the BBS's next ZRINIT */
int  zm_invia(const char *file);           /* the menu: starts the other side's rz */
int  zm_vuole_mandare(void);               /* subpackets can go: do not wait in poll */
/* telnet.c: the files to upload, asked on the terminal. <=0: none */
int  zm_chiedi(char *r, unsigned int max);
void zm_pulisci(const char *s, char *o, unsigned int max);   /* a sender's name, made safe */
const char *zm_cartella(void);             /* where downloads go (made) */
void zm_kb(char *b, unsigned int max, unsigned long n);

/* xmodem.c: XMODEM, XMODEM-1K, YMODEM, YMODEM-G, started from the menu */
#define XM_X     0                         /* XMODEM (CRC, checksum, 1K accepted) */
#define XM_Y     1                         /* YMODEM batch */
#define XM_G     2                         /* YMODEM-G: no ACKs, for TCP */
int  xm_scarica(int tipo, const char *nome);   /* XMODEM wants a name */
int  xm_invia(int tipo, int k1, const char *file);
int  xm_attivo(void);
void xm_dati(const unsigned char *d, unsigned int n);
void xm_tempo(void);
void xm_tasto(unsigned char c);
int  xm_vuole_mandare(void);

/* cifrato.c */
int  tls_apri(int fd, const char *host, unsigned int porta, int chiedi,
              char *errore, unsigned int max);
int  tls_leggi(unsigned char *d, unsigned int max);
int  tls_manda(const unsigned char *d, unsigned int n);
int  tls_pronto(void);
void tls_chiudi(void);
int  tls_ripresa(void);
void tls_biglietti(void);
int  tls_ricollega(void);                  /* 1: certificate accepted, again */

#endif
