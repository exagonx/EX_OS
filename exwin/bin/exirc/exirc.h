/* =============================================================================
 * exwin/bin/exirc/exirc.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * exirc, the IRC client of ExWin (voce 166): what the files share.
 *
 *   exirc.c      the window: tree, text, nick list, input line, menus
 *   vista.c      the text of a window: lines, mIRC colours, wrap, log
 *   rete.c       connections: socket, TLS, lines in and out, flood queue
 *   irc.c        the protocol: registration, CAP, SASL, numerics, CTCP
 *   comandi.c    the / commands, aliases, automatic actions
 *   config.c     ~/.exwin/config/exirc.cfg
 *   dialoghi.c   server list, options, channel list, channel modes
 *   dcc.c        DCC CHAT, SEND and GET
 *
 * ! NO FIXED CEILINGS: servers, windows, nicks, lines, aliases grow with
 * what comes; the lines kept per window are an option (righe=).
 * ============================================================================= */
#ifndef EXIRC_H
#define EXIRC_H

#include "libc.h"
#include <stdarg.h>
#include "exwin.h"
#include "exdlg.h"
#include "kbd_proto.h"
#include "extls.h"

#define EXIRC_VERSIONE "0.002"   /* 0.002: the channel list's buttons follow the window's edge, the list and the modes dialog drawn whole (ex_redraw does no window), the text's scroll bar follows new lines */
#define EXIRC_AUTORE   "Graziano Falcone <exagonx@hotmail.com>"

/* --- the kinds of a window ---------------------------------------------------- */
enum { V_STATO, V_CANALE, V_PRIVATO, V_DCC };

/* --- what a line is, for its colour ------------------------------------------- */
enum {
    R_TESTO,        /* someone talks                 */
    R_MIO,          /* I talk                        */
    R_AZIONE,       /* /me                           */
    R_AVVISO,       /* NOTICE                        */
    R_ENTRA,        /* join                          */
    R_ESCE,         /* part, quit, kick              */
    R_MODO,         /* modes, nick changes, topic    */
    R_INFO,         /* the server, numerics          */
    R_ERRORE,       /* errors                        */
    R_EVIDENZA,     /* my nick or a keyword          */
    R_CTCP,
    R_N
};

typedef struct {
    time_t        t;
    unsigned char tipo;
    char         *testo;            /* UTF-8, with mIRC codes */
} Riga;

typedef struct {
    char *nick;
    char  pref[8];                  /* "@+": every prefix (multi-prefix) */
    char *conto;                    /* account-notify, or 0 */
    int   via;                      /* away-notify */
} Utente;

struct Server;

typedef struct Vista {
    int            tipo;
    struct Server *srv;             /* 0 for a DCC chat */
    char          *nome;            /* "#canale", a nick, the server's name */
    char          *argomento;
    char           modi[64];        /* the channel's simple modes, "+nt" */
    char          *chiave;
    int            limite;
    Riga          *righe;
    int            n, cap;          /* lines kept */
    int            scorri;          /* lines up from the bottom, 0 = following */
    int            nuove;           /* 1 something new, 2 talk, 3 a highlight */
    int            dentro;          /* on the channel */
    Utente        *ut;
    int            n_ut, cap_ut;
    int            names_nuovo;     /* the next RPL_NAMREPLY starts again */
    char         **ban;             /* +b list (RPL_BANLIST) */
    int            n_ban;
    ExTreeItem     voce;
    int            fd_log;
    int            dcc;             /* the DCC chat's index, or -1 */
    int            chiusa;          /* left in the tree, waiting to go */
} Vista;

/* --- one server of the list, as configured --------------------------------------- */
typedef struct {
    char        *nome;              /* the network, "Libera" */
    char        *host;
    unsigned int porta;
    int          tls;
    char        *nick, *alt;        /* empty: the options' ones */
    char        *password;          /* PASS */
    char        *sasl_utente, *sasl_password;
    char        *nickserv;          /* identify after 001 */
    char        *canali;            /* "#a,#b key" joined after 001 */
    char        *comandi;           /* "/msg x y | /mode $me +i" after 001 */
    int          automatico;        /* connected when exirc starts */
    char        *impronta;          /* a self-made certificate accepted */
} ServerCfg;

/* --- a connection --------------------------------------------------------------- */
typedef struct Server {
    ServerCfg    *cfg;              /* a copy, owned */
    int           fd;
    void         *tls;              /* extls state, or 0 */
    ExTlsSotto    sotto;
    int           stato;            /* 0 off, 1 connecting, 2 registering, 3 on */
    int           voluto;           /* the user wants it on: reconnect */
    time_t        riprova;          /* when to try again, 0 none */
    int           tentativi;
    char          nick[64];
    int           nick_prova;       /* 433 answers so far */
    char         *rx;
    int           rx_n, rx_cap;
    char        **coda;             /* lines waiting for the flood timer */
    int           n_coda, cap_coda, testa_coda;
    unsigned int  credito_ms;       /* flood: what may go now */
    unsigned int  ultimo_ms;
    time_t        ultimo_rx, ping_mandato;
    char          pref_modi[16];    /* "ohv" of PREFIX=(ohv)@%+ */
    char          pref_seg[16];     /* "@%+" */
    char          tipi_canale[16];  /* CHANTYPES */
    char          modi_a[32], modi_b[32], modi_c[32], modi_d[48];
    char          rete[64];         /* NETWORK= */
    int           cap_tempo, cap_multi, cap_via, cap_conto, cap_sasl, cap_eco;
    int           cap_finito;
    int           sasl;             /* 1 AUTHENTICATE PLAIN sent, 2 + sent */
    int           via;              /* I am away */
    Vista        *v;                /* its status window */
    char        **lista;            /* /LIST: "#canale\tutenti\targomento" */
    int           n_lista, cap_lista, lista_finita;
    char        **notifica_su;      /* who of the notify list is on */
    int           n_notifica_su;
    time_t        ison_quando;
} Server;

/* --- the options --------------------------------------------------------------- */
typedef struct { char *nome, *testo; } Alias;
typedef struct { char *evento, *dove, *chi, *comando; } Azione;

typedef struct {
    char   *nick, *alt, *nome, *utente;
    char   *quit;                   /* the QUIT message */
    char   *parole;                 /* highlight keywords, comma separated */
    int     orario;                 /* [hh:mm] in front of the lines */
    int     secondi;
    int     log;                    /* every window on disk */
    char   *cartella_log;
    int     righe;                  /* lines kept per window */
    char   *cartella_dcc;
    int     dcc_auto;               /* 1 accept DCC SEND without asking */
    int     dcc_porta;              /* first port for DCC we offer, 0 any */
    int     ricollega;              /* seconds before reconnecting, 0 never */
    int     corpo;                  /* the font's size */
    int     unisci_entra;           /* 1 hide join/part/quit */
    Alias  *alias;   int n_alias;
    Azione *azioni;  int n_azioni;
    char  **ignora;  int n_ignora;  /* nick!user@host masks */
    char  **notifica; int n_notifica;
    ServerCfg *server; int n_server;
} Opzioni;

extern Opzioni   g_op;
extern Server  **g_srv;   extern int g_n_srv;
extern Vista   **g_v;     extern int g_n_v;
extern Vista    *g_att;               /* the window on show */
extern ExWindow  g_f;                 /* the main window */

/* --- exirc.c ------------------------------------------------------------------- */
void   ui_vista_nuova(Vista *v);
void   ui_vista_via(Vista *v);
void   ui_mostra(Vista *v);
void   ui_aggiorna_testo(Vista *v);   /* a line came: redraw if on show */
void   ui_aggiorna_utenti(Vista *v);
void   ui_aggiorna_titolo(void);
void   ui_aggiorna_voce(Vista *v);
void   ui_lampeggia(void);
void   ui_stato(const char *fmt, ...);
void   ui_flush(void);                /* what changed, drawn now */
unsigned int ui_ora_ms(void);

/* --- vista.c --------------------------------------------------------------------- */
Vista *vista_nuova(Server *s, int tipo, const char *nome);
Vista *vista_trova(Server *s, const char *nome);
Vista *vista_di(Server *s, const char *nome, int tipo);   /* found or made */
void   vista_chiudi(Vista *v);
void   vista_scrivi(Vista *v, int tipo, const char *fmt, ...);
void   vista_scrivi_t(Vista *v, int tipo, time_t t, const char *testo);
void   vista_svuota(Vista *v);
Utente *vista_utente(Vista *v, const char *nick);
Utente *vista_utente_metti(Vista *v, const char *nick, const char *pref);
void   vista_utente_via(Vista *v, const char *nick);
void   vista_utenti_ordina(Vista *v);
int    vista_rango(const Server *s, const Utente *u);
void   vista_disegna(Vista *v, int x, int y, int w, int h, int sel_a, int sel_b);
int    vista_righe_video(Vista *v, int w);           /* wrapped rows */
char  *vista_riga_piana(const char *s);              /* codes away, malloc */
const char *vista_parola_a(Vista *v, int x, int y, int w, int h, int mx, int my, char *out, unsigned int max);
int    vista_riga_a(Vista *v, int y, int w, int h, int my);
void   vista_log_apri(Vista *v);
ExFont vista_font(int grassetto);
int    vista_alto_riga(void);

/* --- rete.c --------------------------------------------------------------------- */
Server *srv_nuovo(const ServerCfg *c);
int    srv_collega(Server *s);
void   srv_scollega(Server *s, const char *perche);
void   srv_manda(Server *s, const char *fmt, ...);   /* through the flood queue */
void   srv_manda_subito(Server *s, const char *fmt, ...);
void   srv_giro(void);                                /* every 200 ms */
Server *srv_trova(const char *nome);
void   srv_via(Server *s);
int    rete_connetti(const char *host, unsigned int porta, char *err, unsigned int max);
int    rete_ascolta(unsigned int *porta);
unsigned int rete_mio_ip(int fd);

/* --- irc.c ---------------------------------------------------------------------- */
void   irc_riga(Server *s, char *riga);
void   irc_registra(Server *s);
int    irc_e_canale(const Server *s, const char *nome);
int    irc_ignorato(const char *prefisso);
void   irc_nick_da(const char *prefisso, char *nick, unsigned int max);
int    irc_maschera(const char *maschera, const char *testo);   /* * and ? */
int    irc_ugualenick(const char *a, const char *b);
void   irc_notifica_giro(Server *s);

/* --- comandi.c ------------------------------------------------------------------ */
void   cmd_esegui(Vista *v, const char *riga);          /* typed */
void   cmd_esegui_da(Vista *v, const char *riga, const char *nick, const char *canale, int prof);
void   cmd_azioni(Server *s, const char *evento, const char *dove, const char *chi,
                  const char *testo);
void   cmd_dopo_001(Server *s);
const char *cmd_completa(Vista *v, const char *parola, int giro);

/* --- config.c ------------------------------------------------------------------- */
void   cfg_carica(void);
void   cfg_salva(void);
char  *cfg_dup(const char *s);
void   cfg_server_copia(ServerCfg *d, const ServerCfg *o);
void   cfg_server_libera(ServerCfg *c);
const char *cfg_casa(void);
char  *cfg_espandi(const char *percorso);               /* ~/ -> $HOME/, malloc */

/* --- dialoghi.c ----------------------------------------------------------------- */
void   dlg_server(void);
int    dlg_server_modifica(ServerCfg *c, int nuovo);
void   dlg_opzioni(void);
void   dlg_lista_canali(Server *s);
void   dlg_lista_aggiorna(Server *s);
void   dlg_modi_canale(Vista *v);
void   dlg_info(void);

/* --- dcc.c ---------------------------------------------------------------------- */
void   dcc_ctcp(Server *s, const char *nick, const char *testo);   /* "DCC ..." */
void   dcc_manda_file(Server *s, const char *nick, const char *percorso);
void   dcc_chat_chiedi(Server *s, const char *nick);
void   dcc_chat_scrivi(Vista *v, const char *testo);
void   dcc_chiudi_vista(Vista *v);
void   dcc_giro(void);
void   dcc_elenco(Vista *v);
void   dcc_ferma(int i);

/* --- small helpers (vista.c) ------------------------------------------------------ */
void  *mem_cresci(void *p, int *cap, int voglio, size_t elem);
char  *a_utf8(const char *s, int n);     /* valid UTF-8 or latin-1 -> UTF-8, malloc */
void   copia(char *d, unsigned int max, const char *s);

#endif /* EXIRC_H */
